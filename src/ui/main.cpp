#include <windows.h>
#include <shellapi.h>
#include <objbase.h>
#include <objidl.h>
#include <gdiplus.h>

#include <string>

#include "app.h"
#include "../core/secrets.h"
#include "../core/strutil.h"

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

    int rc = 1;
    {
        App app;
        if (app.create(inst, opt)) rc = app.run();
    }
    CoUninitialize();
    Gdiplus::GdiplusShutdown(token);
    return rc;
}
