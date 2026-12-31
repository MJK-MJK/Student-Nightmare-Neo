#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <objbase.h>
#include <uxtheme.h>
#include <vssym32.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <string>
#include <vector>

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

#ifdef SNN_DEBUG
void Dbg(const wchar_t* s) {
    HANDLE h = CreateFileW(L"C:\\MJK\\snn_inst_dbg.txt", FILE_APPEND_DATA, 0, nullptr,
                           OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD n = 0;
        WriteFile(h, s, static_cast<DWORD>(wcslen(s) * sizeof(wchar_t)), &n, nullptr);
        WriteFile(h, L"\r\n", 4, &n, nullptr);
        CloseHandle(h);
    }
}
#define DBG(x) Dbg(x)
#else
#define DBG(x) ((void)0)
#endif

/* LZX CAB extraction through Windows built-in cabinet.dll (loaded dynamically;
   no third-party import or static library). */
struct FdiErf { int erfOper; int erfType; BOOL fError; };
struct FdiNotification {
    long cb;
    char* psz1;
    char* psz2;
    char* psz3;
    void* pv;
    intptr_t hf;
    unsigned short date;
    unsigned short time;
    unsigned short attribs;
    char setID[36];
    unsigned short iCabinet;
    unsigned short iFolder;
    int fdie;
};
typedef void* HFDI;
typedef void* (CALLBACK *FdiAllocFn)(size_t);
typedef void (CALLBACK *FdiFreeFn)(void*);
typedef int (CALLBACK *FdiOpenFn)(char*, int, int);
typedef unsigned int (CALLBACK *FdiReadFn)(int, void*, unsigned int);
typedef unsigned int (CALLBACK *FdiWriteFn)(int, void*, unsigned int);
typedef int (CALLBACK *FdiCloseFn)(int);
typedef long (CALLBACK *FdiSeekFn)(int, long, int);
typedef int (CALLBACK *FdiNotifyFn)(int, FdiNotification*);
typedef HFDI (CALLBACK *FdiCreateFn)(FdiAllocFn, FdiFreeFn, FdiOpenFn,
                                     FdiReadFn, FdiWriteFn, FdiCloseFn,
                                     FdiSeekFn, int, FdiErf*);
typedef BOOL (CALLBACK *FdiCopyFn)(HFDI, char*, char*, int, FdiNotifyFn, void*, void*);
typedef BOOL (CALLBACK *FdiDestroyFn)(HFDI);

const char* kCabName = "snn_payload.cab";
const char* kStreamName = "payload_stream.bin";
const int kCabInputHandle = 1;
const int kStreamOutputHandle = 2;

struct CabStreamCtx {
    const BYTE* data;
    DWORD size;
    DWORD pos;
    HANDLE hOut;
    std::wstring outPath;
};
CabStreamCtx* g_cabCtx = nullptr;

struct ArchiveEntry {
    std::wstring path;
    uint64_t size;
    uint64_t offset;
    uint32_t crc;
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
DWORD g_estimatedSizeKb = 320000;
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

bool ReadExact(HANDLE h, void* buf, DWORD len) {
    BYTE* p = static_cast<BYTE*>(buf);
    while (len > 0) {
        DWORD got = 0;
        if (!ReadFile(h, p, len, &got, nullptr) || got == 0) return false;
        p += got;
        len -= got;
    }
    return true;
}

bool WriteExact(HANDLE h, const void* buf, DWORD len) {
#ifdef SNN_DRYRUN
    (void)h; (void)buf; (void)len;
    return true;
#endif
    const BYTE* p = static_cast<const BYTE*>(buf);
    while (len > 0) {
        DWORD put = 0;
        if (!WriteFile(h, p, len, &put, nullptr) || put == 0) return false;
        p += put;
        len -= put;
    }
    return true;
}

bool SeekTo(HANDLE h, uint64_t pos) {
    LARGE_INTEGER li;
    li.QuadPart = static_cast<LONGLONG>(pos);
    return SetFilePointerEx(h, li, nullptr, FILE_BEGIN) != 0;
}

uint32_t Crc32Update(uint32_t crc, const BYTE* buf, DWORD len) {
    static uint32_t table[256];
    static bool ready = false;
    if (!ready) {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[i] = c;
        }
        ready = true;
    }
    for (DWORD i = 0; i < len; ++i) crc = table[(crc ^ buf[i]) & 0xFF] ^ (crc >> 8);
    return crc;
}

std::wstring Utf8ToWide(const char* s, int len) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, len, nullptr, 0);
    std::wstring out(static_cast<size_t>(n), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s, len, &out[0], n);
    return out;
}

void* CALLBACK FdiAlloc(size_t cb) { return std::malloc(cb); }
void CALLBACK FdiFree(void* p) { std::free(p); }

int CALLBACK FdiOpen(char* name, int oflag, int pmode) {
    (void)oflag; (void)pmode;
    CabStreamCtx* c = g_cabCtx;
    if (!c || !name) return -1;
    if (std::strcmp(name, kCabName) == 0) {
        c->pos = 0;
        return kCabInputHandle;
    }
    return -1;
}

unsigned int CALLBACK FdiRead(int hf, void* pv, unsigned int cb) {
    CabStreamCtx* c = g_cabCtx;
    if (!c || hf != kCabInputHandle) return 0;
    DWORD avail = c->size > c->pos ? c->size - c->pos : 0;
    DWORD take = cb < avail ? cb : avail;
    if (take) std::memcpy(pv, c->data + c->pos, take);
    c->pos += take;
    return take;
}

unsigned int CALLBACK FdiWrite(int hf, void* pv, unsigned int cb) {
    CabStreamCtx* c = g_cabCtx;
    if (!c || hf != kStreamOutputHandle || c->hOut == INVALID_HANDLE_VALUE) return 0;
    return WriteExact(c->hOut, pv, cb) ? cb : 0;
}

int CALLBACK FdiClose(int hf) {
    CabStreamCtx* c = g_cabCtx;
    if (hf == kStreamOutputHandle && c && c->hOut != INVALID_HANDLE_VALUE) {
        CloseHandle(c->hOut);
        c->hOut = INVALID_HANDLE_VALUE;
        return 0;
    }
    if (hf == kCabInputHandle) return 0;
    return -1;
}

long CALLBACK FdiSeek(int hf, long dist, int seektype) {
    CabStreamCtx* c = g_cabCtx;
    if (!c || hf != kCabInputHandle) return -1;
    int64_t base = 0;
    if (seektype == SEEK_CUR) base = c->pos;
    else if (seektype == SEEK_END) base = c->size;
    else if (seektype != SEEK_SET) return -1;
    int64_t np = base + dist;
    if (np < 0 || np > c->size) return -1;
    c->pos = static_cast<DWORD>(np);
    return static_cast<long>(np);
}

int CALLBACK FdiNotify(int fdint, FdiNotification* n) {
    if (fdint == 2) {  /* fdintCOPY_FILE: return handle for output stream */
        if (!n->psz1 || std::strcmp(n->psz1, kStreamName) != 0) return -1;
        CabStreamCtx* c = g_cabCtx;
        if (!c) return -1;
        c->hOut = CreateFileW(c->outPath.c_str(), GENERIC_WRITE, 0, nullptr,
                              CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        return c->hOut == INVALID_HANDLE_VALUE ? -1 : kStreamOutputHandle;
    }
    if (fdint == 3) {  /* fdintCLOSE_FILE_INFO: close output stream */
        return FdiClose(kStreamOutputHandle) == 0 ? 1 : -1;
    }
    return 0;  /* fdintCABINET_INFO / fdintPARTIAL_FILE / fdintNEXT_CABINET */
}

bool ExtractCabToStream(const BYTE* cabData, DWORD cabSize, const std::wstring& outPath) {
    HMODULE cab = LoadLibraryW(L"cabinet.dll");  /* Windows built-in */
    if (!cab) { DBG(L"no cabinet.dll"); return false; }
    FdiCreateFn create = reinterpret_cast<FdiCreateFn>(GetProcAddress(cab, "FDICreate"));
    FdiCopyFn copy = reinterpret_cast<FdiCopyFn>(GetProcAddress(cab, "FDICopy"));
    FdiDestroyFn destroy = reinterpret_cast<FdiDestroyFn>(GetProcAddress(cab, "FDIDestroy"));
    if (!create || !copy || !destroy) { DBG(L"no FDI exports"); FreeLibrary(cab); return false; }

    CabStreamCtx ctx = {};
    ctx.data = cabData;
    ctx.size = cabSize;
    ctx.pos = 0;
    ctx.hOut = INVALID_HANDLE_VALUE;
    ctx.outPath = outPath;
    g_cabCtx = &ctx;

    FdiErf erf = {};
    HFDI hfdi = create(FdiAlloc, FdiFree, FdiOpen, FdiRead, FdiWrite,
                       FdiClose, FdiSeek, 0, &erf);
    bool ok = false;
    if (hfdi) {
        char cabName[] = "snn_payload.cab";
        char cabPath[] = "";
        BOOL r = copy(hfdi, cabName, cabPath, 0, FdiNotify, nullptr, nullptr);
        ok = (r == TRUE) && erf.fError == FALSE;
        if (!ok) {
            wchar_t buf[160];
            swprintf(buf, 160, L"FDICopy failed r=%d erf=%d/%d", (int)r, erf.erfOper, erf.erfType);
            DBG(buf);
        }
        destroy(hfdi);
    } else {
        DBG(L"FDICreate failed");
    }
    if (ctx.hOut != INVALID_HANDLE_VALUE) CloseHandle(ctx.hOut);
    g_cabCtx = nullptr;
    FreeLibrary(cab);
    return ok;
}

/* Decompress the LZX CAB embedded as RCDATA and release every file. */
bool ExtractPayloadArchive(const std::wstring& dir, uint64_t* outInstalledBytes) {
    DBG(L"extract start");
    HRSRC hRes = FindResourceW(g_hInst, MAKEINTRESOURCEW(IDR_PAYLOAD_ARCHIVE),
                               reinterpret_cast<LPCWSTR>(RT_RCDATA));
    if (!hRes) { DBG(L"FindResourceW failed"); return false; }
    HGLOBAL hGlobal = LoadResource(g_hInst, hRes);
    if (!hGlobal) { DBG(L"LoadResource failed"); return false; }
    const DWORD size = SizeofResource(g_hInst, hRes);
    const BYTE* data = static_cast<const BYTE*>(LockResource(hGlobal));
    if (!data || size < 32 || std::memcmp(data, "MSCF", 4) != 0) { DBG(L"bad CAB resource"); return false; }
    wchar_t dbgbuf[160];
    swprintf(dbgbuf, 160, L"CAB resource size=%u", size);
    DBG(dbgbuf);

    const std::wstring tmpPath = JoinPath(dir, L"snn_payload.tmp");
    if (!ExtractCabToStream(data, size, tmpPath)) { DBG(L"CAB extract failed"); return false; }
    DBG(L"CAB extract OK");

    HANDLE hTmp = CreateFileW(tmpPath.c_str(), GENERIC_READ, 0, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hTmp == INVALID_HANDLE_VALUE) { DBG(L"open stream failed"); DeleteFileW(tmpPath.c_str()); return false; }
    LARGE_INTEGER liFileSize = {};
    if (!GetFileSizeEx(hTmp, &liFileSize)) { CloseHandle(hTmp); DeleteFileW(tmpPath.c_str()); return false; }

    uint32_t fileCount = 0;
    if (!ReadExact(hTmp, &fileCount, 4)) { DBG(L"bad manifest"); CloseHandle(hTmp); DeleteFileW(tmpPath.c_str()); return false; }
    std::vector<ArchiveEntry> entries;
    entries.reserve(fileCount);
    uint64_t dataOffset = 4;
    for (uint32_t i = 0; i < fileCount; ++i) {
        uint16_t nameLen = 0;
        if (!ReadExact(hTmp, &nameLen, 2)) { CloseHandle(hTmp); DeleteFileW(tmpPath.c_str()); return false; }
        std::string name(nameLen, '\0');
        if (!ReadExact(hTmp, &name[0], nameLen)) { CloseHandle(hTmp); DeleteFileW(tmpPath.c_str()); return false; }
        ArchiveEntry e;
        e.path = Utf8ToWide(name.data(), nameLen);
        if (!ReadExact(hTmp, &e.size, 8) || !ReadExact(hTmp, &e.crc, 4)) {
            CloseHandle(hTmp); DeleteFileW(tmpPath.c_str()); return false;
        }
        dataOffset += 2 + nameLen + 12;  /* manifest entry size */
        e.offset = 0;  /* assigned after the whole manifest is parsed */
        entries.push_back(e);
    }
    uint64_t fileDataStart = dataOffset;
    for (size_t i = 0; i < entries.size(); ++i) {
        entries[i].offset = dataOffset;
        dataOffset += entries[i].size;
    }
    if (dataOffset != static_cast<uint64_t>(liFileSize.QuadPart)) {
        DBG(L"manifest total mismatch");
        CloseHandle(hTmp); DeleteFileW(tmpPath.c_str()); return false;
    }
    swprintf(dbgbuf, 160, L"manifest files=%u total=%llu", fileCount,
             static_cast<unsigned long long>(dataOffset));
    DBG(dbgbuf);

    std::vector<BYTE> copyBuf(256 * 1024);
    bool ok = true;
    for (size_t i = 0; i < entries.size() && ok; ++i) {
        const ArchiveEntry& e = entries[i];
        if (e.path.empty() || e.path.find(L"..") != std::wstring::npos) { DBG(L"bad path"); ok = false; break; }
        std::wstring target = JoinPath(dir, e.path);
        size_t sep = target.find_last_of(L'\\');
        std::wstring parent = (sep == std::wstring::npos) ? dir : target.substr(0, sep);
        if (!EnsureDir(parent)) { DBG((L"EnsureDir failed: " + parent).c_str()); ok = false; break; }
        HANDLE hOut = CreateFileW(target.c_str(), GENERIC_WRITE, 0, nullptr,
                                  CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hOut == INVALID_HANDLE_VALUE) { DBG((L"CreateFile failed: " + target).c_str()); ok = false; break; }
        if (!SeekTo(hTmp, e.offset)) { CloseHandle(hOut); DBG(L"SeekTo failed"); ok = false; break; }
        uint64_t rem = e.size;
        uint32_t crc = 0xFFFFFFFFu;
        while (rem > 0 && ok) {
            DWORD chunk = static_cast<DWORD>(rem > copyBuf.size() ? copyBuf.size() : rem);
            if (!ReadExact(hTmp, copyBuf.data(), chunk) ||
                !WriteExact(hOut, copyBuf.data(), chunk)) {
                DBG((L"copy failed: " + e.path).c_str());
                ok = false;
                break;
            }
            crc = Crc32Update(crc, copyBuf.data(), chunk);
            rem -= chunk;
        }
        CloseHandle(hOut);
        crc ^= 0xFFFFFFFFu;
        if (crc != e.crc) {
            swprintf(dbgbuf, 160, L"CRC mismatch: %.*ls (got %08X want %08X)",
                     static_cast<int>(e.path.size()), e.path.c_str(), crc, e.crc);
            DBG(dbgbuf);
            ok = false;
        }
    }

    CloseHandle(hTmp);
#ifndef SNN_DEBUG
    DeleteFileW(tmpPath.c_str());
#endif
    DBG(ok ? L"extract OK" : L"extract FAILED");
    if (outInstalledBytes) *outInstalledBytes = dataOffset;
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
    SetRegDword(hKey, L"EstimatedSize", g_estimatedSizeKb);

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

    uint64_t installedBytes = 0;
    if (!ExtractPayloadArchive(dir, &installedBytes)) return false;
    g_estimatedSizeKb = static_cast<DWORD>(installedBytes / 1024);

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
    DBG(L"WinMain start");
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
