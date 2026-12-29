#include "autostart.h"

#include <windows.h>

#include "fsutil.h"

namespace {

const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
const wchar_t* kValueName = L"MosClick";

std::wstring quotedExe() { return L"\"" + autostartExePath() + L"\""; }

bool readRunValue(std::wstring& value) {
    value.clear();
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_READ, &key) != ERROR_SUCCESS) return false;
    DWORD type = 0;
    DWORD size = 0;
    LONG r = RegQueryValueExW(key, kValueName, nullptr, &type, nullptr, &size);
    if (r != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) || size == 0) {
        RegCloseKey(key);
        return false;
    }
    std::wstring buf(size / sizeof(wchar_t) + 1, L'\0');
    r = RegQueryValueExW(key, kValueName, nullptr, &type, (LPBYTE)buf.data(), &size);
    RegCloseKey(key);
    if (r != ERROR_SUCCESS) return false;
    buf.resize(wcslen(buf.c_str()));
    value = buf;
    return true;
}

}  // namespace

std::wstring autostartExePath() {
    wchar_t buf[MAX_PATH * 4];
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH * 4);
    if (n == 0) return L"";
    return std::wstring(buf, n);
}

bool isAutostartEnabled() {
    std::wstring v;
    if (!readRunValue(v)) return false;
    return !v.empty();
}

bool setAutostart(bool on) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) !=
        ERROR_SUCCESS)
        return false;
    bool ok = false;
    if (on) {
        std::wstring cmd = quotedExe();
        ok = RegSetValueExW(key, kValueName, 0, REG_SZ, (const BYTE*)cmd.c_str(),
                            (DWORD)((cmd.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
    } else {
        LONG r = RegDeleteValueW(key, kValueName);
        ok = (r == ERROR_SUCCESS || r == ERROR_FILE_NOT_FOUND);
    }
    RegCloseKey(key);
    return ok;
}

bool ensureAutostartRegistered() {
    std::wstring exe = autostartExePath();
    if (exe.empty()) return false;
    std::wstring want = L"\"" + exe + L"\"";
    std::wstring cur;
    if (readRunValue(cur) && cur == want) return true;
    return setAutostart(true);
}
