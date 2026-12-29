#include "webauth.h"

#include <dwmapi.h>
#include <objbase.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <functional>

#include "../../third_party/webview2/WebView2.h"
#include "../core/fsutil.h"
#include "../core/json.h"
#include "../core/strutil.h"
#include "gfx.h"

using namespace Gdiplus;

#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWA_BORDER_COLOR
#define DWMWA_BORDER_COLOR 34
#endif

namespace {

const wchar_t* kAuthClass = L"MosClickAuthWindow";
const wchar_t* kLoginUrl = L"https://chat.deepseek.com/sign_in";
const wchar_t* kHomeUrl = L"https://chat.deepseek.com/";
const UINT kMsgFinish = WM_APP + 20;

void wvLog(const std::string& line) {
    wchar_t tmp[MAX_PATH];
    DWORD n = GetTempPathW(MAX_PATH, tmp);
    if (!n) return;
    std::wstring path = std::wstring(tmp) + L"mosclick_wv2.log";
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"ab") == 0 && f) {
        fwrite(line.data(), 1, line.size(), f);
        fputc('\n', f);
        fclose(f);
    }
}

using CreateEnvFn = HRESULT(STDMETHODCALLTYPE*)(PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions*,
                                                ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*);
using VersionFn = HRESULT(STDMETHODCALLTYPE*)(PCWSTR, LPWSTR*);

HMODULE loadLoader() {
    static HMODULE mod = nullptr;
    static bool tried = false;
    if (tried) return mod;
    tried = true;
    std::wstring local = exeDir() + L"\\WebView2Loader.dll";
    mod = LoadLibraryW(local.c_str());
    if (!mod) mod = LoadLibraryW(L"WebView2Loader.dll");
    return mod;
}

void ensureDir(const std::wstring& dir) {
    if (dir.empty()) return;
    for (size_t i = 3; i <= dir.size(); ++i) {
        if (i == dir.size() || dir[i] == L'\\' || dir[i] == L'/')
            CreateDirectoryW(dir.substr(0, i).c_str(), nullptr);
    }
}


// ------------------------------------------------------------------ COM handlers

class EnvHandler : public ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler {
public:
    ULONG ref = 1;
    std::function<void(HRESULT, ICoreWebView2Environment*)> fn;
    explicit EnvHandler(std::function<void(HRESULT, ICoreWebView2Environment*)> f) : fn(std::move(f)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (IsEqualIID(riid, IID_IUnknown) ||
            IsEqualIID(riid, IID_ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler)) {
            *ppv = static_cast<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = --ref;
        if (!r) delete this;
        return r;
    }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, ICoreWebView2Environment* env) override {
        if (fn) fn(hr, env);
        return S_OK;
    }
};

class ControllerHandler : public ICoreWebView2CreateCoreWebView2ControllerCompletedHandler {
public:
    ULONG ref = 1;
    std::function<void(HRESULT, ICoreWebView2Controller*)> fn;
    explicit ControllerHandler(std::function<void(HRESULT, ICoreWebView2Controller*)> f) : fn(std::move(f)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (IsEqualIID(riid, IID_IUnknown) ||
            IsEqualIID(riid, IID_ICoreWebView2CreateCoreWebView2ControllerCompletedHandler)) {
            *ppv = static_cast<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = --ref;
        if (!r) delete this;
        return r;
    }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, ICoreWebView2Controller* c) override {
        if (fn) fn(hr, c);
        return S_OK;
    }
};

class ScriptHandler : public ICoreWebView2ExecuteScriptCompletedHandler {
public:
    ULONG ref = 1;
    std::function<void(HRESULT, LPCWSTR)> fn;
    explicit ScriptHandler(std::function<void(HRESULT, LPCWSTR)> f) : fn(std::move(f)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ICoreWebView2ExecuteScriptCompletedHandler)) {
            *ppv = static_cast<ICoreWebView2ExecuteScriptCompletedHandler*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = --ref;
        if (!r) delete this;
        return r;
    }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, LPCWSTR result) override {
        if (fn) fn(hr, result);
        return S_OK;
    }
};

class NavHandler : public ICoreWebView2NavigationCompletedEventHandler {
public:
    ULONG ref = 1;
    std::function<void(HRESULT, ICoreWebView2NavigationCompletedEventArgs*)> fn;
    explicit NavHandler(std::function<void(HRESULT, ICoreWebView2NavigationCompletedEventArgs*)> f)
        : fn(std::move(f)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ICoreWebView2NavigationCompletedEventHandler)) {
            *ppv = static_cast<ICoreWebView2NavigationCompletedEventHandler*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = --ref;
        if (!r) delete this;
        return r;
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2NavigationCompletedEventArgs* args) override {
        if (fn) fn(S_OK, args);
        return S_OK;
    }
};

class FailHandler : public ICoreWebView2ProcessFailedEventHandler {
public:
    ULONG ref = 1;
    std::function<void(ICoreWebView2ProcessFailedEventArgs*)> fn;
    explicit FailHandler(std::function<void(ICoreWebView2ProcessFailedEventArgs*)> f) : fn(std::move(f)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ICoreWebView2ProcessFailedEventHandler)) {
            *ppv = static_cast<ICoreWebView2ProcessFailedEventHandler*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = --ref;
        if (!r) delete this;
        return r;
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2ProcessFailedEventArgs* args) override {
        if (fn) fn(args);
        return S_OK;
    }
};

class CookiesHandler : public ICoreWebView2GetCookiesCompletedHandler {
public:
    ULONG ref = 1;
    std::function<void(HRESULT, ICoreWebView2CookieList*)> fn;
    explicit CookiesHandler(std::function<void(HRESULT, ICoreWebView2CookieList*)> f) : fn(std::move(f)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ICoreWebView2GetCookiesCompletedHandler)) {
            *ppv = static_cast<ICoreWebView2GetCookiesCompletedHandler*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = --ref;
        if (!r) delete this;
        return r;
    }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, ICoreWebView2CookieList* list) override {
        if (fn) fn(hr, list);
        return S_OK;
    }
};

}  // namespace

// ------------------------------------------------------------------ AuthSession

class AuthSession {
public:
    enum Mode { Login, Refresh };

    AuthSession(WebAuth* owner, HINSTANCE inst, Mode mode, std::wstring profileDir, WebAuth::DoneFn done)
        : owner_(owner), inst_(inst), mode_(mode), profileDir_(std::move(profileDir)), done_(std::move(done)) {}

    ~AuthSession() {
        releaseCom();
        if (hwnd_) {
            HWND h = hwnd_;
            hwnd_ = nullptr;
            DestroyWindow(h);
        }
    }

    bool start() {
        registerClass();
        S_ = (float)GetDpiForSystem() / 96.f;
        int lw = mode_ == Login ? 420 : 480;
        int lh = mode_ == Login ? 640 : 640;
        w_ = (int)lroundf(lw * S_);
        h_ = (int)lroundf(lh * S_);
        titleH_ = (int)lroundf(46.f * S_);
        int x = 0, y = 0;
        if (mode_ == Login) {
            RECT work;
            SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
            x = work.left + ((work.right - work.left) - w_) / 2;
            y = work.top + ((work.bottom - work.top) - h_) / 2;
        } else {
            x = -32000;
            y = -32000;
        }
        DWORD ex = WS_EX_TOOLWINDOW | (mode_ == Login ? WS_EX_APPWINDOW : 0);
        hwnd_ = CreateWindowExW(ex, kAuthClass, L"MosClick", WS_POPUP, x, y, w_, h_, nullptr, nullptr, inst_, this);
        if (!hwnd_) return false;
        DWORD pref = 2;  // DWMWCP_ROUND
        DwmSetWindowAttribute(hwnd_, DWMWA_WINDOW_CORNER_PREFERENCE, &pref, sizeof(pref));
        COLORREF border = RGB(0x2A, 0x2A, 0x30);
        DwmSetWindowAttribute(hwnd_, DWMWA_BORDER_COLOR, &border, sizeof(border));
        if (mode_ == Login) {
            ShowWindow(hwnd_, SW_SHOW);
            SetForegroundWindow(hwnd_);
        } else {
            ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
        }
        startTick_ = GetTickCount64();

        HMODULE mod = loadLoader();
        if (!mod) {
            err_ = L"WebView2Loader.dll не найден";
            return false;
        }
        auto createEnv = (CreateEnvFn)GetProcAddress(mod, "CreateCoreWebView2EnvironmentWithOptions");
        if (!createEnv) {
            err_ = L"WebView2Loader.dll повреждён";
            return false;
        }
        ensureDir(profileDir_);
        auto* h = new EnvHandler([this](HRESULT hr, ICoreWebView2Environment* env) { onEnv(hr, env); });
        HRESULT hr = createEnv(nullptr, profileDir_.c_str(), nullptr, h);
        h->Release();
        if (FAILED(hr)) {
            err_ = L"WebView2 не установлен";
            return false;
        }
        return true;
    }

    void abort() {
        finished_ = true;
        completed_ = true;
        if (hwnd_) {
            KillTimer(hwnd_, 1);
            KillTimer(hwnd_, 2);
        }
        releaseCom();
        if (hwnd_) {
            HWND h = hwnd_;
            hwnd_ = nullptr;
            DestroyWindow(h);
        }
    }

    WebAuth::DoneFn done_;
    std::wstring err_;

private:
    static void registerClass() {
        static bool done = false;
        if (done) return;
        done = true;
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = WndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kAuthClass;
        RegisterClassExW(&wc);
    }

    static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
        AuthSession* self = nullptr;
        if (msg == WM_NCCREATE) {
            auto* cs = (CREATESTRUCTW*)lp;
            self = (AuthSession*)cs->lpCreateParams;
            SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)self);
            if (self) self->hwnd_ = h;
        } else {
            self = (AuthSession*)GetWindowLongPtrW(h, GWLP_USERDATA);
        }
        if (self) return self->proc(h, msg, wp, lp);
        return DefWindowProcW(h, msg, wp, lp);
    }

    void releaseCom() {
        if (controller_) {
            controller_->Close();
            controller_->Release();
            controller_ = nullptr;
        }
        if (webview_) {
            webview_->Release();
            webview_ = nullptr;
        }
        if (env_) {
            env_->Release();
            env_ = nullptr;
        }
    }

    // Never tear WebView2 down inside its own callback: remember the result and
    // finish on the next message-loop turn.
    void finish(bool ok, const std::wstring& err) {
        if (finished_) return;
        finished_ = true;
        pendingOk_ = ok;
        pendingErr_ = err;
        if (hwnd_) {
            KillTimer(hwnd_, 1);
            KillTimer(hwnd_, 2);
            PostMessageW(hwnd_, kMsgFinish, 0, 0);
        } else {
            completeFinish();
        }
    }

    void completeFinish() {
        if (completed_) return;
        completed_ = true;
        WebAuthResult r;
        r.ok = pendingOk_;
        r.token = token_;
        r.cookies = cookies_;
        r.userAgent = ua_;
        r.error = pendingErr_;
        releaseCom();
        if (hwnd_) {
            HWND h = hwnd_;
            hwnd_ = nullptr;
            DestroyWindow(h);
        }
        if (owner_) owner_->onSessionDone(this, r);
    }

    void onEnv(HRESULT hr, ICoreWebView2Environment* env) {
        if (finished_) return;
        wvLog("env hr=" + std::to_string((long)hr) + " env=" + (env ? "1" : "0"));
        if (FAILED(hr) || !env) {
            finish(false, L"Не удалось запустить WebView2");
            return;
        }
        env_ = env;
        env_->AddRef();
        auto* h = new ControllerHandler([this](HRESULT hr2, ICoreWebView2Controller* c) { onController(hr2, c); });
        HRESULT hr3 = env_->CreateCoreWebView2Controller(hwnd_, h);
        h->Release();
        if (FAILED(hr3)) finish(false, L"Не удалось создать окно WebView2");
    }

    void onController(HRESULT hr, ICoreWebView2Controller* c) {
        if (finished_) return;
        wvLog("controller hr=" + std::to_string((long)hr) + " c=" + (c ? "1" : "0"));
        if (FAILED(hr) || !c) {
            finish(false, L"Не удалось создать окно WebView2");
            return;
        }
        controller_ = c;
        controller_->AddRef();
        controller_->get_CoreWebView2(&webview_);
        if (!webview_) {
            finish(false, L"WebView2 недоступен");
            return;
        }
        COREWEBVIEW2_COLOR bg{255, 0x0E, 0x0E, 0x12};
        ICoreWebView2Controller2* c2 = nullptr;
        if (SUCCEEDED(controller_->QueryInterface(IID_ICoreWebView2Controller2, (void**)&c2)) && c2) {
            c2->put_DefaultBackgroundColor(bg);
            c2->Release();
        }
        ICoreWebView2Settings* st = nullptr;
        if (SUCCEEDED(webview_->get_Settings(&st)) && st) {
            st->put_AreDefaultContextMenusEnabled(FALSE);
            st->put_IsStatusBarEnabled(FALSE);
            st->put_IsZoomControlEnabled(FALSE);
            ICoreWebView2Settings2* st2 = nullptr;
            if (SUCCEEDED(st->QueryInterface(IID_ICoreWebView2Settings2, (void**)&st2)) && st2) {
                LPWSTR ua = nullptr;
                if (SUCCEEDED(st2->get_UserAgent(&ua)) && ua) {
                    ua_ = wtoU8(ua);
                    CoTaskMemFree(ua);
                }
                st2->Release();
            }
            st->Release();
        }
        {
            ICoreWebView2_13* w13 = nullptr;
            if (SUCCEEDED(webview_->QueryInterface(IID_ICoreWebView2_13, (void**)&w13)) && w13) {
                ICoreWebView2Profile* prof = nullptr;
                if (SUCCEEDED(w13->get_Profile(&prof)) && prof) {
                    ICoreWebView2Profile2* p2 = nullptr;
                    if (SUCCEEDED(prof->QueryInterface(IID_ICoreWebView2Profile2, (void**)&p2)) && p2) {
                        p2->put_PreferredColorScheme(COREWEBVIEW2_PREFERRED_COLOR_SCHEME_DARK);
                        p2->Release();
                    }
                    prof->Release();
                }
                w13->Release();
            }
        }
        RECT rc{0, titleH_, w_, h_};
        controller_->put_Bounds(rc);
        controller_->put_IsVisible(FALSE);
        EventRegistrationToken tok{};
        auto* nh = new NavHandler([this](HRESULT, ICoreWebView2NavigationCompletedEventArgs* args) {
            BOOL ok = FALSE;
            COREWEBVIEW2_WEB_ERROR_STATUS st = COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN;
            if (args) {
                args->get_IsSuccess(&ok);
                args->get_WebErrorStatus(&st);
            }
            wvLog("nav completed ok=" + std::to_string((int)ok) + " status=" + std::to_string((int)st));
            onNavCompleted(ok != FALSE);
        });
        webview_->add_NavigationCompleted(nh, &tok);
        nh->Release();
        auto* fh = new FailHandler([this](ICoreWebView2ProcessFailedEventArgs* args) {
            COREWEBVIEW2_PROCESS_FAILED_KIND k = COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED;
            if (args) args->get_ProcessFailedKind(&k);
            wvLog("process failed kind=" + std::to_string((int)k));
        });
        webview_->add_ProcessFailed(fh, &tok);
        fh->Release();
        webview_->Navigate(mode_ == Login ? kLoginUrl : kHomeUrl);
        navTick_ = GetTickCount64();
        SetTimer(hwnd_, 1, 500, nullptr);
        SetTimer(hwnd_, 2, 33, nullptr);
    }

    void onNavCompleted(bool ok) {
        if (finished_) return;
        if (ok) {
            loaded_ = true;
            loadFailed_ = false;
            if (controller_) controller_->put_IsVisible(TRUE);
            if (hwnd_) {
                KillTimer(hwnd_, 2);
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
        } else {
            loaded_ = false;
            loadFailed_ = true;
            if (controller_) controller_->put_IsVisible(FALSE);
            retryTick_ = GetTickCount64();
            if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
        }
    }

    void onTimer() {
        if (finished_ || !webview_ || extracting_) return;
        ULONGLONG now = GetTickCount64();
        if (loadFailed_ && now - retryTick_ > 1500) {
            loadFailed_ = false;
            webview_->Navigate(mode_ == Login ? kLoginUrl : kHomeUrl);
            if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
        }
        if (mode_ == Refresh) {
            if (now - navTick_ < 2500) return;
            if (now - navTick_ > 10000) {
                finish(false, L"Сессия не найдена");
                return;
            }
        }
        auto* h = new ScriptHandler([this](HRESULT hr, LPCWSTR json) { onScriptToken(hr, json); });
        webview_->ExecuteScript(
            L"(function(){try{return localStorage.getItem('userToken')||'';}catch(e){return '';}})()", h);
        h->Release();
    }

    void onScriptToken(HRESULT hr, LPCWSTR json) {
        if (finished_ || extracting_) return;
        std::string raw;
        if (SUCCEEDED(hr) && json) {
            JVal v;
            if (jsonParse(wtoU8(json), v) && v.type == JVal::Str) raw = v.str;
        }
        std::string tok;
        if (!raw.empty()) {
            if (raw[0] == '{') {
                JVal inner;
                if (jsonParse(raw, inner)) {
                    if (const JVal* val = inner.get("value")) tok = val->asStr();
                }
            } else {
                tok = raw;
            }
        }
        if (tok.empty()) {
            if (mode_ == Refresh && GetTickCount64() - navTick_ > 10000) finish(false, L"Сессия не найдена");
            return;
        }
        if (token_.empty()) {
            token_ = tok;
            tokenTick_ = GetTickCount64();
        }
        if (GetTickCount64() - tokenTick_ < 600) return;
        extracting_ = true;
        ICoreWebView2_2* w2 = nullptr;
        ICoreWebView2CookieManager* cm = nullptr;
        if (SUCCEEDED(webview_->QueryInterface(IID_ICoreWebView2_2, (void**)&w2)) && w2) {
            w2->get_CookieManager(&cm);
            w2->Release();
        }
        if (cm) {
            auto* h = new CookiesHandler([this](HRESULT hr2, ICoreWebView2CookieList* list) { onCookies(hr2, list); });
            cm->GetCookies(L"https://chat.deepseek.com/", h);
            h->Release();
            cm->Release();
        } else {
            finish(false, L"Не удалось получить куки");
        }
    }

    void onCookies(HRESULT hr, ICoreWebView2CookieList* list) {
        if (finished_) return;
        if (SUCCEEDED(hr) && list) {
            UINT32 count = 0;
            list->get_Count(&count);
            for (UINT32 i = 0; i < count; ++i) {
                ICoreWebView2Cookie* c = nullptr;
                if (SUCCEEDED(list->GetValueAtIndex(i, &c)) && c) {
                    LPWSTR name = nullptr, value = nullptr;
                    if (SUCCEEDED(c->get_Name(&name)) && name && SUCCEEDED(c->get_Value(&value)) && value)
                        cookies_[wtoU8(name)] = wtoU8(value);
                    if (name) CoTaskMemFree(name);
                    if (value) CoTaskMemFree(value);
                    c->Release();
                }
            }
        }
        finish(true, L"");
    }

    RECT closeRect() const {
        int cx = w_ - (int)lroundf(26.f * S_);
        int cy = titleH_ / 2;
        int r = (int)lroundf(14.f * S_);
        return RECT{cx - r, cy - r, cx + r, cy + r};
    }

    void paint() {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd_, &ps);
        Graphics g(hdc);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAlias);
        SolidBrush bg(gfx::color(0xFF0E0E12));
        g.FillRectangle(&bg, 0, 0, w_, h_);
        if (mode_ == Login) {
            float hy = titleH_ / 2.f;
            gfx::logo(g, 25.f * S_, hy, 23.f * S_, 1.f);
            gfx::drawText(g, L"MosClick", false, 12.5f * S_, true, false, 42.f * S_, hy - 12.5f * S_ * 0.70f,
                          0xFFF2F2F7);
            float mw = gfx::measure(g, L"MosClick", false, 12.5f * S_, true, false);
            gfx::drawText(g, L"by F1stAI", false, 10.f * S_, false, false, 42.f * S_ + mw + 7.f * S_,
                          hy - 10.f * S_ * 0.70f, 0xFF8E8E9A);
            float cx = (float)w_ - 26.f * S_, cy = hy;
            if (closeHover_) gfx::fillCircle(g, cx, cy, 12.f * S_, 0x2EFFFFFF);
            Pen pen(gfx::color(0xFFC8C8D0), 1.6f * S_);
            pen.SetStartCap(LineCapRound);
            pen.SetEndCap(LineCapRound);
            g.DrawLine(&pen, cx - 4.5f * S_, cy - 4.5f * S_, cx + 4.5f * S_, cy + 4.5f * S_);
            g.DrawLine(&pen, cx + 4.5f * S_, cy - 4.5f * S_, cx - 4.5f * S_, cy + 4.5f * S_);
            {
                const int segs = 36;
                PointF pts[segs + 1];
                float x0 = 10.f * S_, x1 = (float)w_ - 10.f * S_;
                for (int i = 0; i <= segs; ++i) {
                    float u = (float)i / (float)segs;
                    float px = x0 + (x1 - x0) * u;
                    float py = (float)titleH_ - 1.f + 1.2f * S_ * sinf(u * 6.2831853f * 1.7f + (float)GetTickCount64() * 0.0012f) *
                                                      sinf(3.14159265f * u);
                    pts[i] = PointF(px, py);
                }
                LinearGradientBrush br(PointF(x0, (float)titleH_), PointF(x1, (float)titleH_),
                                       gfx::color(0x00FFFFFF), gfx::color(0x00FFFFFF));
                Color cols[3] = {gfx::color(0x00FFFFFF), gfx::color(0x44FFFFFF), gfx::color(0x00FFFFFF)};
                REAL pos[3] = {0.f, 0.5f, 1.f};
                br.SetInterpolationColors(cols, pos, 3);
                Pen lp(&br, 1.1f * S_);
                lp.SetLineJoin(LineJoinRound);
                g.DrawLines(&lp, pts, segs + 1);
            }
            if (!loaded_) {
                float top = (float)titleH_;
                float cx2 = w_ / 2.f, cy2 = top + (h_ - top) / 2.f - 16.f * S_;
                float rr = 17.f * S_;
                gfx::fillCircle(g, cx2, cy2, rr + 14.f * S_, 0x14FFFFFF);
                gfx::strokeCircle(g, cx2, cy2, rr + 14.f * S_, 0x40FFFFFF, 1.1f * S_);
                Pen track(gfx::color(0x22FFFFFF), 2.6f * S_);
                g.DrawEllipse(&track, cx2 - rr, cy2 - rr, rr * 2, rr * 2);
                Pen arc(gfx::color(0xFFFFFFFF), 2.6f * S_);
                arc.SetStartCap(LineCapRound);
                arc.SetEndCap(LineCapRound);
                float ang = (float)fmod((double)GetTickCount64() * 0.32, 360.0);
                g.DrawArc(&arc, cx2 - rr, cy2 - rr, rr * 2, rr * 2, ang, 92.f);
                std::wstring msg = loadFailed_ ? L"Нет соединения с DeepSeek — пробуем снова…" : L"Загружаем DeepSeek…";
                float mpx = 12.f * S_;
                float mw2 = gfx::measure(g, msg, false, mpx, false, false);
                gfx::drawText(g, msg, false, mpx, false, false, cx2 - mw2 / 2.f, cy2 + rr + 16.f * S_, 0xFF9A9AA6);
                float barH = 2.f * S_;
                float barY = (float)titleH_ - barH;
                SolidBrush tr(gfx::color(0x14FFFFFF));
                g.FillRectangle(&tr, 0.f, barY, (float)w_, barH);
                float seg = 0.34f * (float)w_;
                float t = (float)fmod((double)GetTickCount64() * 0.00045, 1.0);
                float x0 = -seg + t * ((float)w_ + seg);
                LinearGradientBrush br(PointF(x0, barY), PointF(x0 + seg, barY), gfx::color(0x008FA6FF),
                                       gfx::color(0xFF8FA6FF));
                g.FillRectangle(&br, x0, barY, seg, barH);
            }
        }
        EndPaint(hwnd_, &ps);
    }

    LRESULT proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
        switch (msg) {
            case WM_ERASEBKGND:
                return 1;
            case WM_PAINT:
                paint();
                return 0;
            case WM_NCHITTEST: {
                if (mode_ != Login) return HTCLIENT;
                POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                ScreenToClient(h, &pt);
                if (pt.y >= 0 && pt.y < titleH_) {
                    RECT cr = closeRect();
                    if (pt.x >= cr.left && pt.x <= cr.right && pt.y >= cr.top && pt.y <= cr.bottom) return HTCLIENT;
                    return HTCAPTION;
                }
                return HTCLIENT;
            }
            case WM_MOUSEMOVE: {
                if (mode_ != Login) return 0;
                POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                RECT cr = closeRect();
                bool hv = pt.x >= cr.left && pt.x <= cr.right && pt.y >= cr.top && pt.y <= cr.bottom;
                if (hv != closeHover_) {
                    closeHover_ = hv;
                    InvalidateRect(h, nullptr, FALSE);
                }
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, h, 0};
                TrackMouseEvent(&tme);
                return 0;
            }
            case WM_MOUSELEAVE:
                if (closeHover_) {
                    closeHover_ = false;
                    InvalidateRect(h, nullptr, FALSE);
                }
                return 0;
            case WM_LBUTTONUP: {
                if (mode_ != Login) return 0;
                POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                RECT cr = closeRect();
                if (pt.x >= cr.left && pt.x <= cr.right && pt.y >= cr.top && pt.y <= cr.bottom)
                    finish(false, L"Вход отменён");
                return 0;
            }
            case WM_TIMER:
                if (wp == 1)
                    onTimer();
                else if (wp == 2 && !loaded_ && hwnd_)
                    InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            case kMsgFinish:
                completeFinish();
                return 0;
            case WM_CLOSE:
                finish(false, L"Вход отменён");
                return 0;
            default:
                break;
        }
        return DefWindowProcW(h, msg, wp, lp);
    }

    WebAuth* owner_ = nullptr;
    HINSTANCE inst_ = nullptr;
    Mode mode_ = Login;
    std::wstring profileDir_;
    HWND hwnd_ = nullptr;
    ICoreWebView2Environment* env_ = nullptr;
    ICoreWebView2Controller* controller_ = nullptr;
    ICoreWebView2* webview_ = nullptr;
    std::string token_;
    std::map<std::string, std::string> cookies_;
    std::string ua_;
    bool finished_ = false;
    bool completed_ = false;
    bool pendingOk_ = false;
    bool loaded_ = false;
    bool loadFailed_ = false;
    ULONGLONG retryTick_ = 0;
    std::wstring pendingErr_;
    bool extracting_ = false;
    ULONGLONG startTick_ = 0;
    ULONGLONG tokenTick_ = 0;
    ULONGLONG navTick_ = 0;
    float S_ = 1.f;
    int w_ = 0, h_ = 0, titleH_ = 0;
    bool closeHover_ = false;
};

// ------------------------------------------------------------------ WebAuth

WebAuth::WebAuth() = default;
WebAuth::~WebAuth() { cancel(); }

bool WebAuth::available() {
    static int cached = -1;
    if (cached >= 0) return cached == 1;
    HMODULE mod = loadLoader();
    bool ok = false;
    if (mod) {
        auto fn = (VersionFn)GetProcAddress(mod, "GetAvailableCoreWebView2BrowserVersionString");
        if (fn) {
            LPWSTR ver = nullptr;
            if (SUCCEEDED(fn(nullptr, &ver)) && ver) {
                ok = true;
                CoTaskMemFree(ver);
            }
        }
    }
    cached = ok ? 1 : 0;
    return ok;
}

void WebAuth::login(HINSTANCE inst, const std::wstring& profileDir, DoneFn done) {
    cancel();
    session_ = std::make_unique<AuthSession>(this, inst, AuthSession::Login, profileDir, std::move(done));
    if (!session_->start()) {
        WebAuthResult r;
        r.ok = false;
        r.error = session_->err_.empty() ? L"Не удалось открыть окно входа" : session_->err_;
        onSessionDone(session_.get(), r);
    }
}

void WebAuth::refresh(HINSTANCE inst, const std::wstring& profileDir, DoneFn done) {
    cancel();
    session_ = std::make_unique<AuthSession>(this, inst, AuthSession::Refresh, profileDir, std::move(done));
    if (!session_->start()) {
        WebAuthResult r;
        r.ok = false;
        r.error = session_->err_.empty() ? L"Не удалось обновить сессию" : session_->err_;
        onSessionDone(session_.get(), r);
    }
}

void WebAuth::cancel() {
    if (session_) {
        auto s = std::move(session_);
        s->abort();
        if (s->done_) {
            WebAuthResult r;
            r.ok = false;
            r.error = L"Отменено";
            s->done_(r);
        }
    }
}

bool WebAuth::active() const { return session_ != nullptr; }

void WebAuth::onSessionDone(AuthSession* s, const WebAuthResult& r) {
    auto keep = std::move(session_);
    if (keep && keep->done_) keep->done_(r);
    retired_ = std::move(keep);
}
