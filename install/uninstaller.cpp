#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h>

#include <string>

namespace {

const wchar_t* kAppName = L"Student-Nightmare-Neo";
const wchar_t* kUninstallKey =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Student-Nightmare-Neo";

std::wstring JoinPath(const std::wstring& base, const std::wstring& child) {
    if (!base.empty() && base.back() == L'\\') return base + child;
    return base + L"\\" + child;
}

bool GetSpecialDir(int csidl, std::wstring& out) {
    wchar_t buf[MAX_PATH] = {0};
    if (FAILED(SHGetFolderPathW(nullptr, csidl, nullptr, 0, buf))) return false;
    out = buf;
    return true;
}

std::string ToAnsi(const std::wstring& s) {
    int len = WideCharToMultiByte(CP_ACP, 0, s.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (len <= 0) return std::string();
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_ACP, 0, s.c_str(), -1, &out[0], len, nullptr, nullptr);
    if (!out.empty() && out.back() == '\0') out.pop_back();
    return out;
}

void RemoveShortcuts() {
    const int desktopIds[] = { CSIDL_DESKTOPDIRECTORY, CSIDL_COMMON_DESKTOPDIRECTORY };
    for (int id : desktopIds) {
        std::wstring folder;
        if (GetSpecialDir(id, folder))
            DeleteFileW(JoinPath(folder, L"学生噩梦.lnk").c_str());
    }

    const int programIds[] = { CSIDL_PROGRAMS, CSIDL_COMMON_PROGRAMS };
    for (int id : programIds) {
        std::wstring programs;
        if (!GetSpecialDir(id, programs)) continue;
        std::wstring folder = JoinPath(programs, kAppName);
        DeleteFileW(JoinPath(folder, L"学生噩梦.lnk").c_str());
        DeleteFileW(JoinPath(folder, L"卸载 Student-Nightmare-Neo.lnk").c_str());
        RemoveDirectoryW(folder.c_str());
    }
}

bool WriteCleanupBatch(const std::wstring& installDir, std::wstring& batchPath) {
    wchar_t tempDir[MAX_PATH] = {0};
    if (!GetTempPathW(MAX_PATH, tempDir)) return false;
    batchPath = JoinPath(tempDir,
                         L"snn_uninstall_" + std::to_wstring(GetCurrentProcessId()) + L".bat");

    std::string content =
        "@echo off\r\n"
        "taskkill /f /im Student-Nightmare-Neo.exe >nul 2>&1\r\n"
        "ping -n 3 127.0.0.1 >nul 2>&1\r\n"
        "rmdir /s /q \"" + ToAnsi(installDir) + "\"\r\n"
        "del \"%~f0\"\r\n";

    HANDLE hFile = CreateFileW(batchPath.c_str(), GENERIC_WRITE, 0, nullptr,
                               CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    bool ok = WriteFile(hFile, content.c_str(), static_cast<DWORD>(content.size()),
                        &written, nullptr) && written == content.size();
    CloseHandle(hFile);
    return ok;
}

void LaunchCleanupBatch(const std::wstring& batchPath) {
    std::wstring commandLine = L"cmd.exe /c \"" + batchPath + L"\"";
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi = {};
    if (CreateProcessW(nullptr, &commandLine[0], nullptr, nullptr, FALSE,
                       CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        if (pi.hThread) CloseHandle(pi.hThread);
        if (pi.hProcess) CloseHandle(pi.hProcess);
    }
}

}  // namespace

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    std::wstring cmd = GetCommandLineW();
    bool silent = cmd.find(L"/S") != std::wstring::npos;

    if (!silent) {
        int answer = MessageBoxW(nullptr,
            L"确定要卸载 Student-Nightmare-Neo（学生噩梦）吗？\n\n"
            L"这会删除安装文件夹中的程序文件、快捷方式以及您的练习进度（data.dat）。",
            L"卸载 Student-Nightmare-Neo",
            MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2);
        if (answer != IDYES) return 0;
    }

    wchar_t modulePath[MAX_PATH] = {0};
    DWORD length = GetModuleFileNameW(nullptr, modulePath, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) return 1;

    std::wstring self(modulePath, length);
    size_t sep = self.find_last_of(L'\\');
    std::wstring installDir = (sep == std::wstring::npos) ? std::wstring() : self.substr(0, sep);

    // Safety: refuse to continue unless this is a real install folder.
    if (installDir.size() <= 3 ||
        GetFileAttributesW(JoinPath(installDir, L"uninstall.exe").c_str()) ==
            INVALID_FILE_ATTRIBUTES) {
        if (!silent)
            MessageBoxW(nullptr, L"无法确定安装文件夹，卸载已取消。", L"卸载",
                        MB_OK | MB_ICONERROR);
        return 1;
    }

    RemoveShortcuts();
    RegDeleteTreeW(HKEY_CURRENT_USER, kUninstallKey);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, kUninstallKey);

    std::wstring batchPath;
    bool scheduled = WriteCleanupBatch(installDir, batchPath);
    if (scheduled) LaunchCleanupBatch(batchPath);

    if (!silent) {
        MessageBoxW(nullptr,
            scheduled ? L"卸载完成。" : L"卸载信息已移除，但自动清理失败，请手动删除安装文件夹。",
            L"卸载", MB_OK | (scheduled ? MB_ICONINFORMATION : MB_ICONWARNING));
    }

    return scheduled ? 0 : 1;
}
