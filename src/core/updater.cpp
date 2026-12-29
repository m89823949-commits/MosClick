#include "updater.h"

#include <windows.h>

#include <cstdio>
#include <vector>

#include "fsutil.h"
#include "http.h"
#include "json.h"
#include "strutil.h"
#include "version.h"

namespace {

const wchar_t* kLatestReleaseUrl = L"https://api.github.com/repos/m89823949-commits/MosClick/releases/latest";
const wchar_t* kAssetName = L"MosClick-win64.zip";

bool fileExistsW(const std::wstring& path) {
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

bool dirExistsW(const std::wstring& path) {
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring dirOfW(const std::wstring& path) {
    size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash);
}

bool ensureDirW(const std::wstring& dir) {
    if (dir.empty()) return false;
    if (dirExistsW(dir)) return true;
    std::wstring parent = dirOfW(dir);
    if (!parent.empty() && parent != dir) ensureDirW(parent);
    if (CreateDirectoryW(dir.c_str(), nullptr)) return true;
    return GetLastError() == ERROR_ALREADY_EXISTS;
}

void deleteTreeW(const std::wstring& dir) {
    if (dir.empty() || !dirExistsW(dir)) return;
    std::wstring pattern = dir + L"\\*";
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(pattern.c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            std::wstring name = fd.cFileName;
            if (name == L"." || name == L"..") continue;
            std::wstring full = dir + L"\\" + name;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                deleteTreeW(full);
            } else {
                SetFileAttributesW(full.c_str(), FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(full.c_str());
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(dir.c_str());
}

bool runHidden(const std::wstring& cmdline, DWORD timeoutMs, DWORD& exitCode) {
    exitCode = (DWORD)-1;
    std::vector<wchar_t> buf(cmdline.begin(), cmdline.end());
    buf.push_back(L'\0');
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
        return false;
    DWORD w = WaitForSingleObject(pi.hProcess, timeoutMs);
    if (w == WAIT_TIMEOUT) {
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 2000);
    } else {
        GetExitCodeProcess(pi.hProcess, &exitCode);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return w != WAIT_TIMEOUT;
}

}  // namespace

std::wstring appVersion() { return std::wstring(MOSCLICK_VERSION); }

bool parseVersion(const std::wstring& s, int out[3]) {
    out[0] = out[1] = out[2] = 0;
    std::wstring t = trimW(s);
    if (!t.empty() && (t[0] == L'v' || t[0] == L'V')) t.erase(0, 1);
    int part = 0;
    int cur = 0;
    bool any = false;
    for (size_t i = 0; i <= t.size(); ++i) {
        wchar_t c = i < t.size() ? t[i] : L'.';
        if (c >= L'0' && c <= L'9') {
            cur = cur * 10 + (int)(c - L'0');
            any = true;
        } else if (c == L'.') {
            if (part < 3) out[part] = cur;
            part++;
            cur = 0;
            if (part >= 3) break;
        } else {
            break;
        }
    }
    if (part < 3 && part >= 0 && any) {
        // already stored on '.'; a plain number "1" lands here with part == 0
        if (part == 0) out[0] = cur;
    }
    return any;
}

int compareVersions(const int a[3], const int b[3]) {
    for (int i = 0; i < 3; ++i) {
        if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
    }
    return 0;
}

bool checkForUpdate(UpdateInfo& out, std::wstring& err) {
    out = UpdateInfo{};
    err.clear();
    HttpClient http(L"MosClick-Updater/" + appVersion());
    http.rawHeaders = true;
    http.serviceName = L"GitHub";
    std::vector<std::pair<std::wstring, std::wstring>> headers = {
        {L"Accept", L"application/vnd.github+json"},
        {L"X-GitHub-Api-Version", L"2022-11-28"},
    };
    HttpResult r = http.request(L"GET", kLatestReleaseUrl, headers, nullptr);
    if (!r.ok()) {
        err = r.error;
        return false;
    }
    if (r.status == 403 || r.status == 429) {
        err = L"GitHub API: превышен лимит запросов";
        return false;
    }
    if (r.status == 404) {
        err = L"релизы не найдены";
        return false;
    }
    if (r.status != 200) {
        err = L"GitHub API вернул HTTP " + std::to_wstring(r.status);
        return false;
    }
    JVal root;
    if (!jsonParse(r.body, root) || root.type != JVal::Obj) {
        err = L"GitHub API: некорректный ответ";
        return false;
    }
    std::wstring tag;
    if (const JVal* t = root.get("tag_name")) tag = u8toW(t->asStr());
    if (tag.empty()) {
        err = L"в релизе нет тега версии";
        return false;
    }
    out.tag = tag;
    int rv[3] = {0, 0, 0};
    int cv[3] = {MOSCLICK_VERSION_MAJOR, MOSCLICK_VERSION_MINOR, MOSCLICK_VERSION_PATCH};
    if (!parseVersion(tag, rv)) {
        err = L"не удалось разобрать версию " + tag;
        return false;
    }
    out.version = std::to_wstring(rv[0]) + L"." + std::to_wstring(rv[1]) + L"." + std::to_wstring(rv[2]);
    if (const JVal* b = root.get("body")) out.notes = u8toW(b->asStr());
    if (const JVal* assets = root.get("assets")) {
        if (assets->type == JVal::Arr) {
            for (const auto& a : assets->arr) {
                if (a.type != JVal::Obj) continue;
                std::wstring name;
                if (const JVal* n = a.get("name")) name = u8toW(n->asStr());
                if (name != kAssetName) continue;
                if (const JVal* u = a.get("browser_download_url")) out.url = u8toW(u->asStr());
                long long sz = 0;
                if (const JVal* s = a.get("size")) s->asInt(sz);
                out.size = sz;
                break;
            }
        }
    }
    out.available = compareVersions(rv, cv) > 0 && !out.url.empty();
    return true;
}

bool downloadUpdate(const std::wstring& url, const std::wstring& destPath, long long expectSize, std::wstring& err) {
    err.clear();
    if (url.empty()) {
        err = L"пустая ссылка на обновление";
        return false;
    }
    HttpClient http(L"MosClick-Updater/" + appVersion());
    http.rawHeaders = true;
    http.serviceName = L"GitHub";
    std::vector<std::pair<std::wstring, std::wstring>> headers = {
        {L"Accept", L"application/octet-stream"},
    };
    HttpResult r = http.request(L"GET", url, headers, nullptr);
    if (!r.ok()) {
        err = L"не удалось скачать: " + r.error;
        return false;
    }
    if (r.status != 200) {
        err = L"GitHub вернул HTTP " + std::to_wstring(r.status);
        return false;
    }
    if (r.body.size() < 4 || r.body.compare(0, 2, "PK") != 0) {
        err = L"скачанный файл повреждён";
        return false;
    }
    if (expectSize > 0 && (long long)r.body.size() != expectSize) {
        err = L"размер обновления не совпал";
        return false;
    }
    ensureDirW(dirOfW(destPath));
    std::wstring part = destPath + L".part";
    if (!writeFileBytes(part, (const uint8_t*)r.body.data(), r.body.size())) {
        err = L"не удалось записать файл обновления";
        return false;
    }
    if (!MoveFileExW(part.c_str(), destPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(destPath.c_str());
        if (!MoveFileExW(part.c_str(), destPath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            DeleteFileW(part.c_str());
            err = L"не удалось сохранить файл обновления";
            return false;
        }
    }
    return true;
}

bool extractUpdate(const std::wstring& zipPath, const std::wstring& destDir, std::wstring& err) {
    err.clear();
    deleteTreeW(destDir);
    if (!ensureDirW(destDir)) {
        err = L"не удалось создать папку для распаковки";
        return false;
    }
    bool ok = false;
    std::wstring tar = L"C:\\Windows\\System32\\tar.exe";
    if (fileExistsW(tar)) {
        DWORD code = (DWORD)-1;
        std::wstring cmd = L"\"" + tar + L"\" -xf \"" + zipPath + L"\" -C \"" + destDir + L"\"";
        if (runHidden(cmd, 120000, code) && code == 0) ok = fileExistsW(destDir + L"\\MosClick.exe");
    }
    if (!ok) {
        DWORD code = (DWORD)-1;
        std::wstring cmd = L"powershell.exe -NoProfile -ExecutionPolicy Bypass -Command \"Expand-Archive -LiteralPath '";
        cmd += zipPath + L"' -DestinationPath '" + destDir + L"' -Force\"";
        if (runHidden(cmd, 120000, code) && code == 0) ok = fileExistsW(destDir + L"\\MosClick.exe");
    }
    if (!ok) {
        err = L"не удалось распаковать обновление";
        return false;
    }
    return true;
}

std::wstring updateRootDir() {
    std::wstring base = envVar(L"LOCALAPPDATA");
    if (!base.empty()) return base + L"\\MosClick\\update";
    return exeDir() + L"\\update";
}

bool launchUpdateInstaller(const std::wstring& updateDir, const std::wstring& pkgDir, const std::wstring& installDir,
                           unsigned long pid, bool restart, std::wstring& err) {
    err.clear();
    if (!fileExistsW(pkgDir + L"\\MosClick.exe")) {
        err = L"нет файла MosClick.exe в распакованном обновлении";
        return false;
    }
    if (!ensureDirW(updateDir)) {
        err = L"не удалось создать папку обновления";
        return false;
    }
    std::wstring script = updateDir + L"\\apply_update.cmd";
    std::wstring s;
    s += L"@echo off\r\n";
    s += L"setlocal\r\n";
    s += L"set \"PKG=" + pkgDir + L"\"\r\n";
    s += L"set \"DST=" + installDir + L"\"\r\n";
    s += L"set /a TRIES=0\r\n";
    s += L":wait\r\n";
    if (pid != 0) {
        std::wstring p = std::to_wstring(pid);
        s += L"tasklist /FI \"PID eq " + p + L"\" /NH 2>nul | find /I \"" + p + L"\" >nul\r\n";
        s += L"if errorlevel 1 goto docopy\r\n";
        s += L"set /a TRIES+=1\r\n";
        s += L"if %TRIES% GEQ 240 goto docopy\r\n";
        s += L"ping -n 2 127.0.0.1 >nul\r\n";
        s += L"goto wait\r\n";
    } else {
        s += L"goto docopy\r\n";
    }
    s += L":docopy\r\n";
    s += L"ping -n 2 127.0.0.1 >nul\r\n";
    s += L"copy /Y \"%PKG%\\MosClick.exe\" \"%DST%\\MosClick.exe\" >nul\r\n";
    s += L"if errorlevel 1 goto fail\r\n";
    s += L"if exist \"%PKG%\\WebView2Loader.dll\" copy /Y \"%PKG%\\WebView2Loader.dll\" \"%DST%\\WebView2Loader.dll\" >nul\r\n";
    s += L"goto done\r\n";
    s += L":fail\r\n";
    if (restart) s += L"start \"\" \"%DST%\\MosClick.exe\"\r\n";
    s += L"goto end\r\n";
    s += L":done\r\n";
    if (restart) s += L"start \"\" \"%DST%\\MosClick.exe\"\r\n";
    s += L":end\r\n";
    s += L"(goto) 2>nul & del \"%~f0\"\r\n";

    // Batch files are parsed in the console OEM code page, so encode paths accordingly.
    int n = WideCharToMultiByte(CP_OEMCP, 0, s.c_str(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    if (n <= 0) {
        err = L"не удалось подготовить скрипт обновления";
        return false;
    }
    std::string bytes((size_t)n, '\0');
    WideCharToMultiByte(CP_OEMCP, 0, s.c_str(), (int)s.size(), bytes.data(), n, nullptr, nullptr);
    if (!writeFileBytes(script, (const uint8_t*)bytes.data(), bytes.size())) {
        err = L"не удалось записать скрипт обновления";
        return false;
    }
    std::wstring cmd = L"cmd.exe /d /c \"\"" + script + L"\"\"";
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(L'\0');
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        err = L"не удалось запустить установщик обновления";
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}
