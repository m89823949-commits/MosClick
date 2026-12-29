#include "fsutil.h"

#include <windows.h>

#include <fstream>
#include <sstream>

std::wstring envVar(const wchar_t* name) {
    wchar_t buf[4096];
    DWORD n = GetEnvironmentVariableW(name, buf, 4096);
    if (n == 0 || n >= 4096) return L"";
    return std::wstring(buf, n);
}

std::wstring exeDir() {
    wchar_t buf[MAX_PATH * 4];
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH * 4);
    if (n == 0) return L"";
    std::wstring full(buf, n);
    size_t slash = full.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"" : full.substr(0, slash);
}

bool readFileBytes(const std::wstring& path, std::vector<uint8_t>& out) {
    std::ifstream f(path.c_str(), std::ios::binary);
    if (!f) return false;
    f.seekg(0, std::ios::end);
    std::streamoff size = f.tellg();
    if (size < 0) return false;
    f.seekg(0, std::ios::beg);
    out.resize((size_t)size);
    if (size > 0) f.read((char*)out.data(), size);
    return f.good() || f.eof();
}

bool readFileText(const std::wstring& path, std::string& out) {
    std::ifstream f(path.c_str(), std::ios::binary);
    if (!f) return false;
    std::stringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}

bool writeFileBytes(const std::wstring& path, const uint8_t* data, size_t len) {
    std::ofstream f(path.c_str(), std::ios::binary | std::ios::trunc);
    if (!f) return false;
    if (len) f.write((const char*)data, (std::streamsize)len);
    return f.good();
}

static bool fileExists(const std::wstring& path) {
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static std::wstring findNearExe(const wchar_t* fileName) {
    std::wstring dir = exeDir();
    for (int i = 0; i < 5 && !dir.empty(); ++i) {
        std::wstring candidate = dir + L"\\data\\" + fileName;
        if (fileExists(candidate)) return candidate;
        size_t slash = dir.find_last_of(L"\\/");
        if (slash == std::wstring::npos) break;
        dir = dir.substr(0, slash);
    }
    return L"";
}

std::wstring findDeepSeekFile() {
    std::wstring env = envVar(L"DEEPSEEK_SESSION_FILE");
    if (!env.empty()) return env;
    std::wstring found = findNearExe(L"deepseek-session.json");
    if (!found.empty()) return found;
    std::wstring appdata = envVar(L"APPDATA");
    if (!appdata.empty()) return appdata + L"\\MosClick\\deepseek-session.json";
    return L"data\\deepseek-session.json";
}

std::wstring findDataFile(const wchar_t* name) {
    std::wstring found = findNearExe(name);
    if (!found.empty()) return found;
    std::wstring dir = exeDir();
    for (int i = 0; i < 5 && !dir.empty(); ++i) {
        std::wstring dataDir = dir + L"\\data";
        DWORD a = GetFileAttributesW(dataDir.c_str());
        if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) return dataDir + L"\\" + name;
        size_t slash = dir.find_last_of(L"\\/");
        if (slash == std::wstring::npos) break;
        dir = dir.substr(0, slash);
    }
    std::wstring appdata = envVar(L"APPDATA");
    if (!appdata.empty()) return appdata + L"\\MosClick\\" + name;
    return std::wstring(L"data\\") + name;
}

std::wstring findAccountsFile() {
    std::wstring env = envVar(L"MOSCLICK_ACCOUNTS_FILE");
    if (!env.empty()) return env;
    return findDataFile(L"accounts.json");
}

std::wstring settingsFile() {
    std::wstring appdata = envVar(L"APPDATA");
    if (!appdata.empty()) return appdata + L"\\MosClick\\settings.json";
    return L"data\\settings.json";
}
