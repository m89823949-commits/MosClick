#include <windows.h>
#include <shellapi.h>
#include <objbase.h>
#include <objidl.h>
#include <gdiplus.h>

#include <string>
#include <vector>

#include "app.h"
#include "../core/autostart.h"
#include "../core/fsutil.h"
#include "../core/secrets.h"
#include "../core/strutil.h"
#include "../core/updater.h"
#include "../core/version.h"

static void cliOut(const std::wstring& s) {
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!h || h == INVALID_HANDLE_VALUE) return;
    std::string u = wtoU8(s);
    DWORD w = 0;
    WriteFile(h, u.data(), (DWORD)u.size(), &w, nullptr);
}

static bool sameFileBytes(const std::wstring& a, const std::wstring& b) {
    std::vector<uint8_t> x, y;
    if (!readFileBytes(a, x) || !readFileBytes(b, y)) return false;
    return !x.empty() && x == y;
}

// Downloads the latest release into a temp folder, runs the real updater script against a fake
// install folder and checks that MosClick.exe was replaced while data\ stayed untouched.
static int runUpdateSelfTest() {
    UpdateInfo info;
    std::wstring err;
    if (!checkForUpdate(info, err)) {
        cliOut(L"check failed: " + err + L"\n");
        return 1;
    }
    cliOut(L"current " + appVersion() + L" latest " + info.tag + L" available=" + (info.available ? L"1" : L"0") +
           L" size=" + std::to_wstring(info.size) + L"\n");
    if (info.url.empty()) {
        cliOut(L"no MosClick-win64.zip asset in latest release\n");
        return 1;
    }
    wchar_t tmp[MAX_PATH] = {0};
    GetTempPathW(MAX_PATH, tmp);
    std::wstring root = std::wstring(tmp) + L"mosclick_selftest";
    CreateDirectoryW(root.c_str(), nullptr);
    std::wstring zip = root + L"\\MosClick-win64.zip";
    DeleteFileW(zip.c_str());
    if (!downloadUpdate(info.url, zip, info.size, err)) {
        cliOut(L"download failed: " + err + L"\n");
        return 1;
    }
    std::wstring pkg = root + L"\\pkg";
    if (!extractUpdate(zip, pkg, err)) {
        cliOut(L"extract failed: " + err + L"\n");
        return 1;
    }
    std::wstring inst = root + L"\\install";
    CreateDirectoryW(inst.c_str(), nullptr);
    std::wstring instExe = inst + L"\\MosClick.exe";
    CopyFileW(autostartExePath().c_str(), instExe.c_str(), FALSE);
    CreateDirectoryW((inst + L"\\data").c_str(), nullptr);
    const char* marker = "{\"marker\":1}";
    writeFileBytes(inst + L"\\data\\accounts.json", (const uint8_t*)marker, strlen(marker));
    std::wstring upd = root + L"\\update";
    if (!launchUpdateInstaller(upd, pkg, inst, 0, false, err)) {
        cliOut(L"installer failed: " + err + L"\n");
        return 1;
    }
    for (int i = 0; i < 40; ++i) {
        Sleep(500);
        if (sameFileBytes(pkg + L"\\MosClick.exe", instExe)) {
            std::vector<uint8_t> mk;
            readFileBytes(inst + L"\\data\\accounts.json", mk);
            bool dataOk = std::string(mk.begin(), mk.end()) == marker;
            cliOut(std::wstring(L"selftest ") + (dataOk ? L"PASS" : L"FAIL(data changed)") + L"\n");
            return dataOk ? 0 : 1;
        }
    }
    cliOut(L"selftest FAIL: exe was not replaced\n");
    return 1;
}

static std::wstring toLower(std::wstring s) {
    for (auto& c : s)
        if (c >= L'A' && c <= L'Z') c = (wchar_t)(c - L'A' + L'a');
    return s;
}

static void enableDpiAwareness() {
    using Fn = BOOL(WINAPI*)(HANDLE);
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    auto fn = user32 ? (Fn)GetProcAddress(user32, "SetProcessDpiAwarenessContext") : nullptr;
    if (fn) {
        fn((HANDLE)-4);  // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
    } else {
        SetProcessDPIAware();
    }
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    enableDpiAwareness();
    Gdiplus::GdiplusStartupInput gsi;
    ULONG_PTR token = 0;
    if (Gdiplus::GdiplusStartup(&token, &gsi, nullptr) != Gdiplus::Ok) return 1;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    AppOptions opt;
    std::wstring setKeyName, setKeyValue;
    if (argv) {
        for (int i = 1; i < argc; ++i) {
            std::wstring a = toLower(argv[i]);
            if (a == L"--auto-ask" && i + 1 < argc) {
                opt.autoMode = L"ask";
                opt.autoArg = argv[++i];
            } else if (a == L"--auto-photo" && i + 1 < argc) {
                opt.autoMode = L"photo";
                opt.autoArg = argv[++i];
            } else if (a == L"--auto-region" && i + 1 < argc) {
                opt.autoMode = L"region";
                opt.autoArg = argv[++i];
            } else if (a == L"--auto-wav" && i + 1 < argc) {
                opt.autoMode = L"wav";
                opt.autoArg = argv[++i];
            } else if (a == L"--auto-mic") {
                opt.autoMode = L"mic";
            } else if (a == L"--auto-onboarding") {
                opt.autoMode = L"onboarding";
            } else if (a == L"--auto-login") {
                opt.autoMode = L"login";
            } else if (a == L"--auto-accounts") {
                opt.autoMode = L"accounts";
            } else if (a == L"--auto-added") {
                opt.autoMode = L"added";
            } else if (a == L"--auto-onblogin") {
                opt.autoMode = L"onblogin";
            } else if (a == L"--auto-whale") {
                opt.autoMode = L"whale";
            } else if (a == L"--auto-chat2" && i + 2 < argc) {
                opt.autoMode = L"chat2";
                opt.autoArg = argv[++i];
                opt.autoQuestion = argv[++i];
            } else if (a == L"--auto-collapse" && i + 1 < argc) {
                opt.autoMode = L"collapse";
                opt.autoArg = argv[++i];
            } else if (a == L"--auto-refresh") {
                opt.autoMode = L"refresh";
            } else if (a == L"--accounts-file" && i + 1 < argc) {
                opt.accountsFile = argv[++i];
            } else if (a == L"--auto-scroll" && i + 1 < argc) {
                opt.autoMode = L"scroll";
                opt.autoArg = argv[++i];
            } else if (a == L"--auto-type" && i + 1 < argc) {
                opt.autoMode = L"type";
                opt.autoArg = argv[++i];
            } else if (a == L"--auto-overlay") {
                opt.autoMode = L"overlay";
                opt.autoArg = L"x";
            } else if (a == L"--auto-drag" && i + 1 < argc) {
                opt.autoMode = L"drag";
                opt.autoArg = argv[++i];
            } else if (a == L"--question" && i + 1 < argc) {
                opt.autoQuestion = argv[++i];
            } else if (a == L"--shot" && i + 1 < argc) {
                opt.shotPath = argv[++i];
            } else if (a == L"--set-key" && i + 2 < argc) {
                setKeyName = argv[++i];
                setKeyValue = argv[++i];
            } else if (a == L"--version") {
                opt.showVersion = true;
            } else if (a == L"--check-update") {
                opt.checkUpdate = true;
            } else if (a == L"--test-update") {
                opt.testUpdate = true;
            }
        }
        LocalFree(argv);
    }

    if (!setKeyName.empty()) {
        bool ok = setSecretKey(wtoU8(setKeyName), wtoU8(setKeyValue));
        CoUninitialize();
        Gdiplus::GdiplusShutdown(token);
        return ok ? 0 : 1;
    }
    if (opt.showVersion) {
        cliOut(L"MosClick " + appVersion() + L"\n");
        CoUninitialize();
        Gdiplus::GdiplusShutdown(token);
        return 0;
    }
    if (opt.checkUpdate) {
        UpdateInfo info;
        std::wstring err;
        bool ok = checkForUpdate(info, err);
        if (!ok) cliOut(L"check failed: " + err + L"\n");
        else cliOut(L"current " + appVersion() + L" latest " + info.tag + L" available=" +
                    (info.available ? L"1" : L"0") + L" url=" + info.url + L"\n");
        CoUninitialize();
        Gdiplus::GdiplusShutdown(token);
        return ok ? 0 : 1;
    }
    if (opt.testUpdate) {
        int rc = runUpdateSelfTest();
        CoUninitialize();
        Gdiplus::GdiplusShutdown(token);
        return rc;
    }

    // Single instance: bring the already running window to front instead of starting a second copy.
    HANDLE singleMutex = nullptr;
    bool testMode = !opt.accountsFile.empty() || !opt.autoMode.empty();
    if (!testMode) {
        singleMutex = CreateMutexW(nullptr, FALSE, L"Local\\MosClick_SingleInstance");
        if (singleMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
            HWND existing = FindWindowW(L"MosClickWindow", nullptr);
            if (existing) {
                PostMessageW(existing, WM_APP + 10, 0, 0);
            } else {
                MessageBoxW(nullptr, L"MosClick уже запущен (иконка в трее).", L"MosClick", MB_OK | MB_ICONINFORMATION);
            }
            CloseHandle(singleMutex);
            CoUninitialize();
            Gdiplus::GdiplusShutdown(token);
            return 0;
        }
    }

    int rc = 1;
    {
        App app;
        if (app.create(inst, opt)) rc = app.run();
    }
    if (singleMutex) CloseHandle(singleMutex);
    CoUninitialize();
    Gdiplus::GdiplusShutdown(token);
    return rc;
}
