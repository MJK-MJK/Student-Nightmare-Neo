#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <objbase.h>
#include <uxtheme.h>
#include <vssym32.h>

#include <cwchar>
#include <string>

#include "resource.h"
#include "version.h"

namespace {

HINSTANCE g_hInst = nullptr;

const wchar_t* kAppName = L"Student-Nightmare-Neo";
const wchar_t* kUninstallKey =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Student-Nightmare-Neo";
const wchar_t* kWindowClass = L"StudentNightmareNeoInstaller";

/* Golden-ratio layout: 440 x 272 (440 / 272 = 1.6176 ~= phi) */
const int kClientW = 440;
const int kClientH = 272;
const int kMargin = 24;
const int kRight = kClientW - kMargin;

struct PayloadFile {
    int id;
    const wchar_t* relativePath;
};

const PayloadFile kPayload[] = {
    { IDR_APP_EXE,         L"Student-Nightmare-Neo.exe" },
    { IDR_WV2_LOADER,      L"WebView2Loader.dll" },
    { IDR_LIBGCC,          L"libgcc_s_seh-1.dll" },
    { IDR_LIBSTDCXX,       L"libstdc++-6.dll" },
    { IDR_LIBWINPTHREAD,   L"libwinpthread-1.dll" },
    { IDR_UI_HTML,         L"ui\\index.html" },
    { IDR_UI_CSS,          L"ui\\style.css" },
    { IDR_UI_JS,           L"ui\\app.js" },
    { IDR_APP_ICO,         L"resources\\app.ico" },
    { IDR_HELP_MD,         L"resources\\Help.md" },
    { IDR_HOMEWORK_DOCX,   L"resources\\HomeWork.docx" },
    { IDR_THANKS_MP4,      L"resources\\Thanks.mp4" },
    { IDR_HOMEWORK_TXT,    L"resources\\HomeWork.txt" },
    { IDR_LICENSE_TXT,     L"LICENSE.txt" },
    { IDR_README_MD,       L"README.md" },
    { IDR_UNINSTALLER_EXE, L"uninstall.exe" },
};

/* UI state */
HWND g_hwndPath = nullptr;
HWND g_hwndBrowse = nullptr;
bool g_desktopChecked = true;
bool g_startChecked = true;
bool g_installing = false;
HWND g_hwndInstall = nullptr;
HWND g_hwndCancel = nullptr;
HFONT g_fontTitle = nullptr;
HFONT g_fontBody = nullptr;
HFONT g_fontSmall = nullptr;
HICON g_iconLarge = nullptr;
HBRUSH g_brushWhite = nullptr;
HBRUSH g_brushLine = nullptr;
HTHEME g_hTheme = nullptr;
bool g_existingInstall = false;
std::wstring g_statusText;

std::wstring JoinPath(const std::wstring& base, const std::wstring& child) {
    if (!base.empty() && base.back() == L'\\') return base + child;
    return base + L"\\" + child;
}

bool EnsureDir(const std::wstring& path) {
    DWORD r = SHCreateDirectoryExW(nullptr, path.c_str(), nullptr);
    return r == ERROR_SUCCESS || r == ERROR_ALREADY_EXISTS;
}

bool GetSpecialDir(int csidl, std::wstring& out) {
    wchar_t buf[MAX_PATH] = {0};
    if (FAILED(SHGetFolderPathW(nullptr, csidl, nullptr, 0, buf))) return false;
    out = buf;
    return true;
}

bool GetDefaultInstallDir(std::wstring& out) {
    std::wstring localAppData;
    if (!GetSpecialDir(CSIDL_LOCAL_APPDATA, localAppData)) {
        out = L"C:\\Student-Nightmare-Neo";
        return true;
    }
    out = JoinPath(JoinPath(localAppData, L"Programs"), kAppName);
    return true;
}

bool WriteResourceToFile(int resourceId, const std::wstring& targetPath) {
    HRSRC hRes = FindResourceW(g_hInst, MAKEINTRESOURCEW(resourceId),
                               reinterpret_cast<LPCWSTR>(RT_RCDATA));
    if (!hRes) return false;
    HGLOBAL hGlobal = LoadResource(g_hInst, hRes);
    if (!hGlobal) return false;
    DWORD size = SizeofResource(g_hInst, hRes);
    void* data = LockResource(hGlobal);
    if (!data || size == 0) return false;

    HANDLE hFile = CreateFileW(targetPath.c_str(), GENERIC_WRITE, 0, nullptr,
                               CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return false;

    DWORD written = 0;
    bool ok = WriteFile(hFile, data, size, &written, nullptr) && written == size;
    CloseHandle(hFile);

    if (!ok) DeleteFileW(targetPath.c_str());
    return ok;
}

bool CreateShortcut(const std::wstring& linkPath, const std::wstring& target,
                    const std::wstring& arguments, const std::wstring& workingDir,
                    const std::wstring& iconPath) {
    IShellLinkW* pLink = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_IShellLinkW, reinterpret_cast<void**>(&pLink));
    if (FAILED(hr) || !pLink) return false;

    pLink->SetPath(target.c_str());
    if (!arguments.empty()) pLink->SetArguments(arguments.c_str());
    if (!workingDir.empty()) pLink->SetWorkingDirectory(workingDir.c_str());
    if (!iconPath.empty()) pLink->SetIconLocation(iconPath.c_str(), 0);

    IPersistFile* pPersist = nullptr;
    hr = pLink->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&pPersist));
    bool ok = false;
    if (SUCCEEDED(hr) && pPersist) {
        ok = SUCCEEDED(pPersist->Save(linkPath.c_str(), TRUE));
        pPersist->Release();
    }
    pLink->Release();
    return ok;
}

void SetRegString(HKEY hKey, const wchar_t* name, const std::wstring& value) {
    RegSetValueExW(hKey, name, 0, REG_SZ,
                   reinterpret_cast<const BYTE*>(value.c_str()),
                   static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
}

void SetRegDword(HKEY hKey, const wchar_t* name, DWORD value) {
    RegSetValueExW(hKey, name, 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&value), sizeof(value));
}

bool WriteUninstallRegistry(const std::wstring& installDir) {
    HKEY hKey = nullptr;
    LONG r = RegCreateKeyExW(HKEY_CURRENT_USER, kUninstallKey, 0, nullptr, 0,
                             KEY_SET_VALUE, nullptr, &hKey, nullptr);
    if (r != ERROR_SUCCESS || !hKey) return false;

    std::wstring exe = JoinPath(installDir, L"Student-Nightmare-Neo.exe");
    std::wstring icon = JoinPath(JoinPath(installDir, L"resources"), L"app.ico");
    std::wstring uninst = L"\"" + JoinPath(installDir, L"uninstall.exe") + L"\"";

    SetRegString(hKey, L"DisplayName", APP_DISPLAY_NAME);
    SetRegString(hKey, L"DisplayIcon", icon);
    SetRegString(hKey, L"UninstallString", uninst);
    SetRegString(hKey, L"QuietUninstallString", uninst + L" /S");
    SetRegString(hKey, L"InstallLocation", installDir);
    SetRegString(hKey, L"Publisher", APP_PUBLISHER);
    SetRegString(hKey, L"DisplayVersion", APP_VERSION_STR);
    SetRegString(hKey, L"HelpLink", L"https://github.com/MJK-MJK/Student-Nightmare-Neo");
    SYSTEMTIME now = {};
    GetLocalTime(&now);
    wchar_t dateBuf[16] = {0};
    swprintf(dateBuf, 16, L"%04d%02d%02d", now.wYear, now.wMonth, now.wDay);
    SetRegString(hKey, L"InstallDate", dateBuf);
    SetRegDword(hKey, L"NoModify", 1);
    SetRegDword(hKey, L"NoRepair", 1);
    SetRegDword(hKey, L"EstimatedSize", 15000);

    RegCloseKey(hKey);
    return true;
}

bool DoInstall(const std::wstring& requestedDir, bool desktopShortcut, bool startShortcut) {
    std::wstring dir = requestedDir;
    while (!dir.empty() && dir.back() == L'\\') dir.pop_back();
    while (!dir.empty() && dir.back() == L' ') dir.pop_back();
    if (dir.empty()) return false;

    if (!EnsureDir(dir)) return false;
    EnsureDir(JoinPath(dir, L"ui"));
    EnsureDir(JoinPath(dir, L"resources"));
    EnsureDir(JoinPath(dir, L"logs"));

    for (const PayloadFile& file : kPayload) {
        std::wstring target = JoinPath(dir, file.relativePath);
        size_t sep = target.find_last_of(L'\\');
        std::wstring parent = (sep == std::wstring::npos) ? dir : target.substr(0, sep);
        if (!EnsureDir(parent)) return false;
        if (!WriteResourceToFile(file.id, target)) return false;
    }

    std::wstring exe = JoinPath(dir, L"Student-Nightmare-Neo.exe");
    std::wstring icon = JoinPath(JoinPath(dir, L"resources"), L"app.ico");
    std::wstring uninst = JoinPath(dir, L"uninstall.exe");

    if (desktopShortcut) {
        std::wstring desktop;
        if (GetSpecialDir(CSIDL_DESKTOPDIRECTORY, desktop))
            CreateShortcut(JoinPath(desktop, L"学生噩梦.lnk"), exe, L"", dir, icon);
    }

    if (startShortcut) {
        std::wstring programs;
        if (GetSpecialDir(CSIDL_PROGRAMS, programs)) {
            std::wstring folder = JoinPath(programs, kAppName);
            if (EnsureDir(folder)) {
                CreateShortcut(JoinPath(folder, L"学生噩梦.lnk"), exe, L"", dir, icon);
                CreateShortcut(JoinPath(folder, L"卸载 Student-Nightmare-Neo.lnk"),
                               uninst, L"", dir, icon);
            }
        }
    }

    return WriteUninstallRegistry(dir);
}

HFONT MakeFont(int pixelHeight, int weight) {
    return CreateFontW(-pixelHeight, 0, 0, 0, weight, 0, 0, 0,
                       DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                       CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                       L"Microsoft YaHei UI");
}

void DrawTextAt(HDC hdc, HFONT font, COLORREF color, const std::wstring& text,
                int x, int y, int w, int h) {
    SelectObject(hdc, font);
    SetTextColor(hdc, color);
    RECT rect = { x, y, x + w, y + h };
    DrawTextW(hdc, text.c_str(), -1, &rect,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOCLIP);
}

void DrawCheckBox(HDC hdc, int x, int y, int size, bool checked) {
    RECT rect = { x, y, x + size, y + size };
    if (g_hTheme) {
        int state = checked ? CBS_CHECKEDNORMAL : CBS_UNCHECKEDNORMAL;
        DrawThemeBackground(g_hTheme, hdc, BP_CHECKBOX, state, &rect, nullptr);
        return;
    }
    /* Fallback when visual styles are unavailable */
    HBRUSH oldBrush = static_cast<HBRUSH>(SelectObject(hdc, g_brushWhite));
    HPEN border = CreatePen(PS_SOLID, 1, RGB(140, 140, 140));
    HPEN oldPen = static_cast<HPEN>(SelectObject(hdc, border));
    Rectangle(hdc, x, y, x + size, y + size);
    DeleteObject(border);
    if (checked) {
        HBRUSH blue = CreateSolidBrush(RGB(0, 120, 215));
        RECT fill = { x + 2, y + 2, x + size - 1, y + size - 1 };
        SelectObject(hdc, blue);
        FillRect(hdc, &fill, blue);
        DeleteObject(blue);
    }
    SelectObject(hdc, oldPen);
    SelectObject(hdc, oldBrush);
}

void PaintWindow(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    HFONT oldFont = static_cast<HFONT>(SelectObject(hdc, g_fontBody));

    RECT client;
    GetClientRect(hwnd, &client);
    FillRect(hdc, &client, g_brushWhite);
    SetBkMode(hdc, TRANSPARENT);

    /* Header zone: 272 / phi^2 ~= 104px */
    DrawTextAt(hdc, g_fontTitle, RGB(24, 24, 24), L"安装选项", kMargin, 16, 280, 28);
    DrawTextAt(hdc, g_fontBody, RGB(90, 90, 90), L"选择安装位置与快捷方式",
               kMargin, 48, 280, 20);
    if (g_iconLarge)
        DrawIconEx(hdc, kRight - 40, 16, g_iconLarge, 40, 40, 0, nullptr, DI_NORMAL);

    RECT line = { kMargin, 104, kRight, 105 };
    FillRect(hdc, &line, g_brushLine);

    /* Body zone: 104px (168 / phi) */
    DrawTextAt(hdc, g_fontBody, RGB(38, 38, 38), L"请选择安装位置与快捷方式：",
               kMargin, 114, 370, 20);

    DrawCheckBox(hdc, kMargin, 169, 14, g_desktopChecked);
    DrawTextAt(hdc, g_fontBody, RGB(38, 38, 38), L"在桌面创建快捷方式",
               kMargin + 20, 168, 250, 18);
    DrawCheckBox(hdc, kMargin, 189, 14, g_startChecked);
    DrawTextAt(hdc, g_fontBody, RGB(38, 38, 38), L"在开始菜单创建快捷方式",
               kMargin + 20, 188, 260, 18);

    if (g_existingInstall)
        DrawTextAt(hdc, g_fontSmall, RGB(120, 120, 120),
                   L"已存在一个安装到当前用户的安装，即将重新安装/升级。",
                   kMargin, 70, 392, 15);
    std::wstring info = g_statusText.empty()
        ? std::wstring(L"安装后可在 Windows“设置 - 应用”或“控制面板 - 程序和功能”中卸载。")
        : g_statusText;
    DrawTextAt(hdc, g_fontSmall, RGB(120, 120, 120), info, kMargin, 87, 395, 15);

    /* Footer zone: 64px = 168 / phi^2 */
    line = { kMargin, 208, kRight, 209 };
    FillRect(hdc, &line, g_brushLine);
    DrawTextAt(hdc, g_fontSmall, RGB(140, 140, 140),
               std::wstring(L"Student-Nightmare-Neo ") + APP_VERSION_STR,
               kMargin, 222, 200, 20);

    SelectObject(hdc, oldFont);
    EndPaint(hwnd, &ps);
}

void StartInstall(HWND hwnd) {
    wchar_t buf[MAX_PATH] = {0};
    GetWindowTextW(g_hwndPath, buf, MAX_PATH);
    std::wstring dir = buf;
    while (!dir.empty() && (dir.back() == L'\\' || dir.back() == L' ')) dir.pop_back();
    if (dir.empty()) {
        MessageBoxW(hwnd, L"请先选择或输入安装文件夹。", L"安装", MB_OK | MB_ICONWARNING);
        return;
    }

    bool desktop = g_desktopChecked;
    bool start = g_startChecked;
    g_installing = true;

    g_statusText = L"正在安装，请稍候…";
    EnableWindow(g_hwndPath, FALSE);
    EnableWindow(g_hwndBrowse, FALSE);
    EnableWindow(g_hwndInstall, FALSE);
    EnableWindow(g_hwndCancel, FALSE);
    InvalidateRect(hwnd, nullptr, FALSE);
    UpdateWindow(hwnd);

    bool ok = DoInstall(dir, desktop, start);
    if (ok) {
        g_statusText = L"安装完成。";
        MessageBoxW(hwnd,
            (std::wstring(L"Student-Nightmare-Neo ") + APP_VERSION_STR +
             L" 已安装完成！\n\n安装位置：\n" + dir +
             L"\n\n您可以在“设置 - 应用”或“控制面板 - 程序和功能”中卸载本程序。").c_str(),
            L"安装完成", MB_OK | MB_ICONINFORMATION);
        DestroyWindow(hwnd);
    } else {
        g_statusText.clear();
        g_installing = false;
        EnableWindow(g_hwndPath, TRUE);
        EnableWindow(g_hwndBrowse, TRUE);
        EnableWindow(g_hwndInstall, TRUE);
        EnableWindow(g_hwndCancel, TRUE);
        InvalidateRect(hwnd, nullptr, FALSE);
        MessageBoxW(hwnd,
            L"安装失败。\n\n请确认目标路径可写，或换一个安装文件夹后重试。",
            L"安装失败", MB_OK | MB_ICONERROR);
    }
}

HWND CreateControl(HWND parent, const wchar_t* className, const wchar_t* text,
                   DWORD style, int x, int y, int w, int h, int id) {
    HWND hwnd = CreateWindowExW(0, className, text,
                                WS_CHILD | WS_VISIBLE | style,
                                x, y, w, h, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                g_hInst, nullptr);
    if (hwnd) SendMessageW(hwnd, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontBody), TRUE);
    return hwnd;
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        g_fontTitle = MakeFont(19, FW_BOLD);
        g_fontBody = MakeFont(12, FW_NORMAL);
        g_fontSmall = MakeFont(11, FW_NORMAL);
        g_brushWhite = CreateSolidBrush(RGB(255, 255, 255));
        g_brushLine = CreateSolidBrush(RGB(226, 226, 226));
        g_hTheme = OpenThemeData(hwnd, L"Button");
        g_iconLarge = static_cast<HICON>(LoadImageW(g_hInst, MAKEINTRESOURCEW(1),
                                                   IMAGE_ICON, 40, 40, LR_DEFAULTCOLOR));
        HICON iconSmall = static_cast<HICON>(LoadImageW(g_hInst, MAKEINTRESOURCEW(1),
                                                       IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR));
        if (iconSmall) SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(iconSmall));
        if (g_iconLarge) SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(g_iconLarge));

        HKEY hKey = nullptr;
        g_existingInstall = RegOpenKeyExW(HKEY_CURRENT_USER, kUninstallKey, 0,
                                          KEY_READ, &hKey) == ERROR_SUCCESS;
        if (g_existingInstall) RegCloseKey(hKey);

        g_hwndPath = CreateControl(hwnd, L"Edit", L"",
            WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, kMargin, 138, 237, 22, IDC_TARGET_PATH);
        std::wstring defaultDir;
        if (GetDefaultInstallDir(defaultDir)) SetWindowTextW(g_hwndPath, defaultDir.c_str());
        SendMessageW(g_hwndPath, EM_SETSEL, 0, 0);

        g_hwndBrowse = CreateControl(hwnd, L"Button", L"浏览(B)",
            BS_PUSHBUTTON | WS_TABSTOP, 269, 138, 147, 22, IDC_BROWSE);

        g_hwndInstall = CreateControl(hwnd, L"Button", L"安装(I) >",
            BS_PUSHBUTTON | WS_TABSTOP, 251, 230, 96, 28, IDC_INSTALL_BTN);
        g_hwndCancel = CreateControl(hwnd, L"Button", L"取消(C)",
            BS_PUSHBUTTON | WS_TABSTOP, 357, 230, 59, 28, IDC_CANCEL_BTN);
        return 0;
    }
    case WM_PAINT:
        PaintWindow(hwnd);
        return 0;
    case WM_ERASEBKGND:
        return TRUE;
    case WM_LBUTTONDOWN: {
        if (g_installing) return 0;
        int x = LOWORD(lParam);
        int y = HIWORD(lParam);
        bool hit = false;
        if (x >= kMargin && x < kMargin + 250 && y >= 166 && y < 184) {
            g_desktopChecked = !g_desktopChecked;
            hit = true;
        } else if (x >= kMargin && x < kMargin + 280 && y >= 186 && y < 204) {
            g_startChecked = !g_startChecked;
            hit = true;
        }
        if (hit) {
            RECT rect = { kMargin, 164, kRight, 206 };
            InvalidateRect(hwnd, &rect, FALSE);
        }
        return 0;
    }
    case WM_CTLCOLORBTN:
        SetBkMode(reinterpret_cast<HDC>(wParam), TRANSPARENT);
        return reinterpret_cast<LRESULT>(g_brushWhite);
    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case IDC_BROWSE: {
            wchar_t displayName[MAX_PATH] = {0};
            BROWSEINFOW bi = {};
            bi.hwndOwner = hwnd;
            bi.pszDisplayName = displayName;
            bi.lpszTitle = L"选择安装文件夹";
            bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_EDITBOX;
            LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
            if (pidl) {
                wchar_t path[MAX_PATH] = {0};
                if (SHGetPathFromIDListW(pidl, path)) SetWindowTextW(g_hwndPath, path);
                CoTaskMemFree(pidl);
            }
            return 0;
        }
        case IDC_INSTALL_BTN:
            StartInstall(hwnd);
            return 0;
        case IDC_CANCEL_BTN:
            DestroyWindow(hwnd);
            return 0;
        }
        return 0;
    case WM_KEYDOWN:
        if (wParam == VK_RETURN) StartInstall(hwnd);
        else if (wParam == VK_ESCAPE) DestroyWindow(hwnd);
        return 0;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        if (g_fontTitle) DeleteObject(g_fontTitle);
        if (g_fontBody) DeleteObject(g_fontBody);
        if (g_fontSmall) DeleteObject(g_fontSmall);
        if (g_brushWhite) DeleteObject(g_brushWhite);
        if (g_brushLine) DeleteObject(g_brushLine);
        if (g_hTheme) CloseThemeData(g_hTheme);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool HasSwitch(const std::wstring& cmd, const wchar_t* name, std::wstring* value) {
    size_t pos = cmd.find(name);
    if (pos == std::wstring::npos) return false;
    if (!value) return true;
    size_t start = pos + wcslen(name);
    std::wstring v;
    if (start < cmd.size() && cmd[start] == L'"') {
        size_t end = cmd.find(L'"', start + 1);
        if (end != std::wstring::npos) v = cmd.substr(start + 1, end - start - 1);
    } else {
        v = cmd.substr(start);
        while (!v.empty() && (v.back() == L' ' || v.back() == L'"')) v.pop_back();
    }
    *value = v;
    return true;
}

}  // namespace

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int) {
    g_hInst = hInst;
    INITCOMMONCONTROLSEX icc = {};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_STANDARD_CLASSES | ICC_BAR_CLASSES;
    InitCommonControlsEx(&icc);
    CoInitialize(nullptr);

    std::wstring cmd = GetCommandLineW();
    bool silent = HasSwitch(cmd, L"/S", nullptr);
    std::wstring dir;
    HasSwitch(cmd, L"/D=", &dir);

    if (silent) {
        if (dir.empty()) GetDefaultInstallDir(dir);
        bool ok = DoInstall(dir, true, true);
        CoUninitialize();
        return ok ? 0 : 1;
    }

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hIcon = static_cast<HICON>(LoadImageW(hInst, MAKEINTRESOURCEW(1),
                                             IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR));
    wc.hIconSm = static_cast<HICON>(LoadImageW(hInst, MAKEINTRESOURCEW(1),
                                               IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR));
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = kWindowClass;
    RegisterClassExW(&wc);

    DWORD style = WS_OVERLAPPEDWINDOW & ~WS_THICKFRAME;
    RECT rc = { 0, 0, kClientW, kClientH };
    AdjustWindowRectEx(&rc, style, FALSE, 0);
    int width = rc.right - rc.left;
    int height = rc.bottom - rc.top;
    int x = (GetSystemMetrics(SM_CXSCREEN) - width) / 2;
    int y = (GetSystemMetrics(SM_CYSCREEN) - height) / 2;

    HWND hwnd = CreateWindowExW(0, kWindowClass, L"Student-Nightmare-Neo 安装",
                                style, x, y, width, height, nullptr, nullptr, hInst, nullptr);
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    MSG msg = {};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    CoUninitialize();
    return 0;
}
