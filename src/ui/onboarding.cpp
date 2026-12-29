#include "onboarding.h"

#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {

const wchar_t* kClass = L"MosClickOnboarding";

const uint32_t kText = 0xFFF2F2F7;
const uint32_t kMuted = 0xFF9A9AA6;
const uint32_t kDim = 0xFF6E6E7A;
const uint32_t kAccent = 0xFF8FA6FF;
const uint32_t kGreen = 0xFF34C759;
const uint32_t kAmber = 0xFFFFB84D;

std::wstring widen(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    if (n <= 0) return L"";
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), w.data(), n);
    return w;
}

uint32_t lerpColor(uint32_t a, uint32_t b, float t) {
    t = std::clamp(t, 0.f, 1.f);
    auto ch = [&](int sh) {
        float ca = (float)((a >> sh) & 0xFF);
        float cb = (float)((b >> sh) & 0xFF);
        return (uint32_t)lroundf(ca + (cb - ca) * t);
    };
    return (ch(24) << 24) | (ch(16) << 16) | (ch(8) << 8) | ch(0);
}

uint32_t fade(uint32_t c, float a) {
    a = std::clamp(a, 0.f, 1.f);
    uint32_t al = (uint32_t)lroundf((float)((c >> 24) & 0xFF) * a);
    return (al << 24) | (c & 0x00FFFFFF);
}

float easeOutCubic(float t) {
    t = std::clamp(t, 0.f, 1.f);
    float u = 1.f - t;
    return 1.f - u * u * u;
}

void drawCentered(Gdiplus::Graphics& g, const std::wstring& s, float px, bool bold, float cx, float cy,
                  uint32_t argb) {
    float w = gfx::measure(g, s, false, px, bold, false);
    gfx::drawText(g, s, false, px, bold, false, cx - w / 2.f, cy - px * 0.70f, argb);
}

void drawCheck(Gdiplus::Graphics& g, float cx, float cy, float s, uint32_t argb, float width, float t) {
    t = std::clamp(t, 0.f, 1.f);
    if (t <= 0.001f) return;
    Gdiplus::PointF p0(cx - 0.38f * s, cy + 0.02f * s);
    Gdiplus::PointF p1(cx - 0.10f * s, cy + 0.30f * s);
    Gdiplus::PointF p2(cx + 0.40f * s, cy - 0.28f * s);
    float l1 = std::hypot(p1.X - p0.X, p1.Y - p0.Y);
    float l2 = std::hypot(p2.X - p1.X, p2.Y - p1.Y);
    float d = t * (l1 + l2);
    Gdiplus::Pen pen(gfx::color(argb), width);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    if (d <= l1) {
        float k = l1 > 0.f ? d / l1 : 1.f;
        Gdiplus::PointF mid(p0.X + (p1.X - p0.X) * k, p0.Y + (p1.Y - p0.Y) * k);
        g.DrawLine(&pen, p0, mid);
    } else {
        float k = l2 > 0.f ? (d - l1) / l2 : 1.f;
        Gdiplus::PointF mid(p1.X + (p2.X - p1.X) * k, p1.Y + (p2.Y - p1.Y) * k);
        Gdiplus::PointF pts[3] = {p0, p1, mid};
        g.DrawLines(&pen, pts, 3);
    }
}

void drawCross(Gdiplus::Graphics& g, float cx, float cy, float s, uint32_t argb, float width) {
    Gdiplus::Pen pen(gfx::color(argb), width);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    g.DrawLine(&pen, cx - s, cy - s, cx + s, cy + s);
    g.DrawLine(&pen, cx + s, cy - s, cx - s, cy + s);
}

OnboardingWindow::Rect delRect(float W, float rowY) {
    float cx = W - 14.f - 20.f;
    return {cx - 11.f, rowY + 23.f - 11.f, 22.f, 22.f};
}

OnboardingWindow::Rect loginRect(float W, float rowY) {
    float cx = W - 14.f - 20.f;
    return {cx - 11.f - 6.f - 56.f, rowY + 23.f - 12.f, 56.f, 24.f};
}

}  // namespace

OnboardingWindow::OnboardingWindow() = default;

OnboardingWindow::~OnboardingWindow() { close(); }

bool OnboardingWindow::open(HINSTANCE inst, DeepSeekAi* ds, WebAuth* auth, bool firstRun, DoneFn onDone,
                            CancelFn onCancel, int anchorX, int anchorY) {
    bool wantPopup = !firstRun;
    if (hwnd_ && popupMode_ != wantPopup) close();
    if (hwnd_) {
        state_ = firstRun ? Welcome : Accounts;
        onDone_ = std::move(onDone);
        onCancel_ = std::move(onCancel);
        anchorX_ = anchorX;
        anchorY_ = anchorY;
        notice_.clear();
        noticeUntil_ = -1.0;
        intro_ = 0.0;
        checkT_ = 0.0;
        layout();
        bringToFront();
        return true;
    }
    inst_ = inst;
    ds_ = ds;
    auth_ = auth;
    onDone_ = std::move(onDone);
    onCancel_ = std::move(onCancel);
    popupMode_ = wantPopup;
    state_ = firstRun ? Welcome : Accounts;
    anchorX_ = anchorX;
    anchorY_ = anchorY;
    notice_.clear();
    noticeGreen_ = false;
    noticeUntil_ = -1.0;
    lastAdded_ = -1;
    reloginIdx_ = -1;
    loggingIn_ = false;
    hover_ = pressed_ = -1;
    tracking_ = false;
    intro_ = 0.0;
    checkT_ = 0.0;
    dirty_ = true;
    std::memset(hv_, 0, sizeof(hv_));
    std::memset(pv_, 0, sizeof(pv_));

    static bool registered = false;
    if (!registered) {
        registered = true;
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = WndProc;
        wc.hInstance = inst_;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClass;
        RegisterClassExW(&wc);
    }
    S_ = (float)GetDpiForSystem() / 96.f;
    layout();
    DWORD ex = WS_EX_LAYERED | WS_EX_TOPMOST | (popupMode_ ? WS_EX_TOOLWINDOW : WS_EX_APPWINDOW);
    hwnd_ = CreateWindowExW(ex, kClass, L"MosClick", WS_POPUP, winX_, winY_, w_, h_, nullptr, nullptr, inst_, this);
    if (!hwnd_) return false;
    QueryPerformanceFrequency(&freq_);
    QueryPerformanceCounter(&last_);
    now_ = (double)last_.QuadPart / (double)freq_.QuadPart;
    SetTimer(hwnd_, 1, 30, nullptr);
    ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);
    render();
    return true;
}

void OnboardingWindow::close() {
    if (loggingIn_ && auth_) {
        auth_->cancel();
        loggingIn_ = false;
    }
    if (hwnd_) {
        HWND h = hwnd_;
        hwnd_ = nullptr;
        KillTimer(h, 1);
        DestroyWindow(h);
    }
    hover_ = pressed_ = -1;
    tracking_ = false;
}

void OnboardingWindow::bringToFront() {
    if (!hwnd_) return;
    ShowWindow(hwnd_, SW_SHOW);
    SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    SetForegroundWindow(hwnd_);
    render();
}

void OnboardingWindow::showAddedState() {
    if (!ds_ || ds_->accountCount() == 0) return;
    state_ = Added;
    lastAdded_ = ds_->accountCount() - 1;
    intro_ = 0.0;
    checkT_ = 0.0;
    layout();
}

void OnboardingWindow::layout() {
    float W = popupMode_ ? 330.f : 380.f;
    float H = 410.f;
    hits_.clear();
    auto add = [&](int id, float x, float y, float w, float h) { hits_.push_back({id, {x, y, w, h}}); };
    if (state_ == Welcome) {
        H = 410.f;
        add(1, W - 42.f, 6.f, 36.f, 36.f);
        add(2, (W - 240.f) / 2.f, 294.f, 240.f, 44.f);
    } else if (state_ == Added) {
        H = 392.f;
        add(1, W - 42.f, 6.f, 36.f, 36.f);
        add(2, (W - 240.f) / 2.f, 254.f, 240.f, 44.f);
        add(3, (W - 240.f) / 2.f, 308.f, 240.f, 40.f);
    } else {
        int n = ds_ ? ds_->accountCount() : 0;
        const float rowsTop = 58.f, rowH = 46.f, gap = 6.f;
        add(1, W - 40.f, 4.f, 36.f, 36.f);
        for (int i = 0; i < n; ++i) {
            float y = rowsTop + i * (rowH + gap);
            add(100 + i, 14.f, y, W - 28.f, rowH);
            Rect lr = loginRect(W, y);
            add(300 + i, lr.x, lr.y, lr.w, lr.h);
            if (n > 1) {
                Rect dr = delRect(W, y);
                add(200 + i, dr.x, dr.y, dr.w, dr.h);
            }
        }
        float rowsBottom = rowsTop + n * (rowH + gap) - (n > 0 ? gap : 0.f);
        float by = rowsBottom + (notice_.empty() ? 12.f : 28.f);
        add(4, 14.f, by, W - 28.f - 8.f - 86.f, 36.f);
        add(5, W - 14.f - 86.f, by, 86.f, 36.f);
        H = by + 36.f + 14.f;
    }
    cardW_ = W;
    cardH_ = H;
    w_ = (int)lroundf((W + 2.f * kMargin) * S_);
    h_ = (int)lroundf((H + 2.f * kMargin) * S_);
    if (popupMode_ && anchorX_ != INT_MIN && anchorY_ != INT_MIN) {
        winX_ = anchorX_ - (int)lroundf(kMargin * S_);
        winY_ = anchorY_ - (int)lroundf(kMargin * S_);
    } else {
        RECT work;
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        winX_ = work.left + ((work.right - work.left) - w_) / 2;
        winY_ = work.top + ((work.bottom - work.top) - h_) / 2;
    }
    if (hwnd_) {
        SetWindowPos(hwnd_, nullptr, winX_, winY_, w_, h_, SWP_NOZORDER | SWP_NOACTIVATE);
        render();
    }
}

void OnboardingWindow::drawButton(Gdiplus::Graphics& g, const Rect& r, const std::wstring& label, int id,
                                  bool primary, float px, float alpha) {
    float hv = (float)hv_[id];
    float pv = (float)pv_[id];
    float sc = 1.f - 0.03f * pv;
    float w = r.w * sc, h = r.h * sc;
    float x = r.x + (r.w - w) / 2.f, y = r.y + (r.h - h) / 2.f;
    float rad = h / 2.f;
    if (primary) {
        uint32_t c = lerpColor(0xFFFFFFFF, 0xFFE4E4EC, hv);
        c = lerpColor(c, 0xFFCFCFDA, pv);
        gfx::fillRound(g, x, y, w, h, rad, fade(c, alpha));
        gfx::strokeRound(g, x, y, w, h, rad, fade(0x66FFFFFF, alpha), 1.1f);
        drawCentered(g, label, px, true, x + w / 2.f, y + h / 2.f, fade(0xFF0B0B0E, alpha));
    } else {
        uint32_t c = lerpColor(0x26FFFFFF, 0x3DFFFFFF, hv);
        c = lerpColor(c, 0x1AFFFFFF, pv);
        gfx::fillRound(g, x, y, w, h, rad, fade(c, alpha));
        gfx::strokeRound(g, x, y, w, h, rad, fade(lerpColor(0x59FFFFFF, 0x99FFFFFF, hv), alpha), 1.1f);
        drawCentered(g, label, px, false, x + w / 2.f, y + h / 2.f, fade(0xFFF2F2F7, alpha));
    }
}

void OnboardingWindow::render() {
    if (!hwnd_) return;
    if (w_ <= 0 || h_ <= 0) return;
    if (!canvas.resize(w_, h_)) return;
    canvas.clear();
    Gdiplus::Graphics& g = canvas.graphics();
    g.ResetTransform();
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);
    g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    g.ScaleTransform(S_, S_);
    g.TranslateTransform(kMargin, kMargin);
    const float W = cardW_;

    float wt = (float)now_;
    float mInf = mouseTrack_ ? 1.f : 0.f;
    Gdiplus::GraphicsPath cardPath;
    gfx::wavyPanelPath(cardPath, 0.f, 0.f, W, cardH_, 26.f, wt, 2.4f, mouseX_, mouseY_, mInf, 0.6f);
    gfx::softShadow(g, -2.f, -2.f, W + 4.f, cardH_ + 4.f, 26.f, 14.f, 0.55f);
    gfx::glassFill(g, cardPath, 0.f, 0.f, W, cardH_, 0xF61C1C22, 0xF808080A);
    gfx::glassRim(g, cardPath, 0.f, 0.f, W, cardH_, 195, 34, 1.25f);

    Gdiplus::GraphicsState cs = g.Save();
    g.SetClip(&cardPath);

    float a = easeOutCubic((float)intro_);
    float dy = (1.f - a) * 10.f;

    if (!popupMode_) {
        // Title bar.
        gfx::logo(g, 25.f, 22.f, 23.f, 1.f);
        gfx::drawText(g, L"MosClick", false, 12.5f, true, false, 42.f, 22.f - 12.5f * 0.70f, 0xFFF2F2F7);
        float mw = gfx::measure(g, L"MosClick", false, 12.5f, true, false);
        gfx::drawText(g, L"by F1stAI", false, 10.f, false, false, 42.f + mw + 7.f, 22.f - 10.f * 0.70f, 0xFF8E8E9A);
        float hvC = (float)hv_[1];
        float cx = W - 28.f, cy = 22.f;
        if (hvC > 0.01f) gfx::fillCircle(g, cx, cy, 14.f, lerpColor(0x00FFFFFF, 0x2EFFFFFF, hvC));
        drawCross(g, cx, cy, 4.8f, lerpColor(kMuted, 0xFFFFFFFF, hvC), 1.6f);
    } else {
        float hvC = (float)hv_[1];
        float cx = W - 22.f, cy = 22.f;
        if (hvC > 0.01f) gfx::fillCircle(g, cx, cy, 13.f, lerpColor(0x00FFFFFF, 0x2EFFFFFF, hvC));
        drawCross(g, cx, cy, 4.4f, lerpColor(kMuted, 0xFFFFFFFF, hvC), 1.5f);
    }

    g.TranslateTransform(0.f, dy);

    if (state_ == Welcome) {
        float cx = W / 2.f;
        gfx::fillCircle(g, cx, 118.f, 70.f, fade(0x0C8FA6FF, a));
        gfx::fillCircle(g, cx, 118.f, 52.f, fade(0x1A8FA6FF, a));
        gfx::logo(g, cx, 118.f, 92.f, a);
        drawCentered(g, L"MosClick", 24.f, true, cx, 176.f, fade(kText, a));
        drawCentered(g, L"by F1stAI", 11.f, false, cx, 204.f, fade(0xFF8E8E9A, a));
        drawCentered(g, L"Личный ИИ в пилюле на рабочем столе", 12.f, false, cx, 240.f, fade(kMuted, a));
        drawCentered(g, L"Войди в аккаунт DeepSeek, чтобы начать", 12.f, false, cx, 260.f, fade(kMuted, a));
        drawButton(g, {(W - 240.f) / 2.f, 294.f, 240.f, 44.f}, L"Создать аккаунт", 2, true, 13.5f, a);
        drawCentered(g, L"Откроется страница DeepSeek — вход или регистрация", 10.5f, false, cx, 360.f,
                     fade(kDim, a));
        if (!notice_.empty()) drawCentered(g, notice_, 11.f, false, cx, 386.f, fade(kAmber, a));
    } else if (state_ == Added) {
        float cx = W / 2.f;
        gfx::fillCircle(g, cx, 112.f, 30.f, fade(0x33FFFFFF, a));
        gfx::fillCircle(g, cx, 112.f, 26.f, fade(kGreen, a));
        drawCheck(g, cx, 112.f, 23.f, fade(0xFFFFFFFF, a), 3.f, (float)checkT_);
        drawCentered(g, L"Аккаунт добавлен", 20.f, true, cx, 162.f, fade(kText, a));
        std::wstring label = L"Аккаунт";
        if (ds_ && lastAdded_ >= 0 && lastAdded_ < ds_->accountCount()) label = widen(ds_->account(lastAdded_).label);
        if (label.empty()) label = L"Аккаунт";
        drawCentered(g, label + L" · DeepSeek", 12.5f, false, cx, 194.f, fade(kMuted, a));
        int cnt = ds_ ? ds_->accountCount() : 0;
        drawCentered(g, L"Аккаунтов: " + std::to_wstring(cnt), 11.f, false, cx, 216.f, fade(kDim, a));
        drawButton(g, {(W - 240.f) / 2.f, 254.f, 240.f, 44.f}, L"Продолжить", 2, true, 13.5f, a);
        drawButton(g, {(W - 240.f) / 2.f, 308.f, 240.f, 40.f}, L"Добавить ещё аккаунт", 3, false, 12.5f, a);
        if (!notice_.empty()) drawCentered(g, notice_, 11.f, false, cx, 366.f, fade(kAmber, a));
    } else {
        int n = ds_ ? ds_->accountCount() : 0;
        int active = ds_ ? ds_->activeIndex() : 0;
        gfx::drawText(g, L"Аккаунты", false, 14.f, true, false, 16.f, 14.f, fade(kText, a));
        {
            std::wstring badge = std::to_wstring(n);
            float tw = gfx::measure(g, badge, false, 9.4f, false, false);
            float bw = tw + 12.f;
            float bx = 16.f + gfx::measure(g, L"Аккаунты", false, 14.f, true, false) + 8.f;
            gfx::fillRound(g, bx, 15.f, bw, 16.f, 8.f, fade(0x2EFFFFFF, a));
            gfx::drawText(g, badge, false, 9.4f, false, false, bx + 6.f, 16.6f, fade(0xFFD8D8E0, a));
        }
        gfx::drawText(g, L"При лимитах переключение само", false, 10.5f, false, false, 16.f, 36.f, fade(kMuted, a));
        const float rowsTop = 58.f, rowH = 46.f, gap = 6.f;
        for (int i = 0; i < n; ++i) {
            float y = rowsTop + i * (rowH + gap);
            float x = 14.f, w = W - 28.f;
            float hv = (float)hv_[100 + i];
            bool isActive = i == active;
            const auto& acc = ds_->account(i);
            gfx::fillRound(g, x, y, w, rowH, 12.f, fade(lerpColor(0x1FFFFFFF, 0x33FFFFFF, hv), a));
            gfx::strokeRound(g, x, y, w, rowH, 12.f,
                             fade(isActive ? 0x778FA6FF : lerpColor(0x4DFFFFFF, 0x80FFFFFF, hv), a), 1.1f);
            float rcx = x + 22.f, rcy = y + rowH / 2.f;
            if (isActive) {
                gfx::fillCircle(g, rcx, rcy, 8.f, fade(kText, a));
                drawCheck(g, rcx, rcy, 11.f, fade(0xFF0B0B0E, a), 1.9f, 1.f);
            } else if (acc.needsLogin) {
                gfx::strokeCircle(g, rcx, rcy, 8.f, fade(kAmber, a), 1.5f);
                gfx::fillCircle(g, rcx, rcy, 3.f, fade(kAmber, a));
            } else {
                gfx::strokeCircle(g, rcx, rcy, 8.f, fade(0x80FFFFFF, a), 1.5f);
            }
            std::wstring label = widen(acc.label);
            if (label.empty()) label = L"Аккаунт " + std::to_wstring(i + 1);
            gfx::drawText(g, label, false, 12.5f, true, false, x + 40.f, y + 7.f, fade(kText, a));
            std::wstring status = isActive ? L"активный" : (acc.needsLogin ? L"нужен вход" : L"готов");
            uint32_t stCol = acc.needsLogin && !isActive ? kAmber : kMuted;
            gfx::drawText(g, status, false, 10.5f, false, false, x + 40.f, y + 24.f, fade(stCol, a));
            {
                Rect lr = loginRect(W, y);
                float lhv = (float)hv_[300 + i];
                if (acc.needsLogin) {
                    gfx::fillRound(g, lr.x, lr.y, lr.w, lr.h, lr.h / 2.f, fade(lerpColor(kAmber, 0xFFFFC978, lhv), a));
                    drawCentered(g, L"Войти", 10.5f, true, lr.x + lr.w / 2.f, lr.y + lr.h / 2.f, fade(0xFF1A1200, a));
                } else {
                    gfx::fillRound(g, lr.x, lr.y, lr.w, lr.h, lr.h / 2.f,
                                   fade(lerpColor(0x26FFFFFF, 0x40FFFFFF, lhv), a));
                    gfx::strokeRound(g, lr.x, lr.y, lr.w, lr.h, lr.h / 2.f,
                                     fade(lerpColor(0x59FFFFFF, 0x99FFFFFF, lhv), a), 1.f);
                    drawCentered(g, L"Войти", 10.5f, false, lr.x + lr.w / 2.f, lr.y + lr.h / 2.f,
                                 fade(0xFFE8E8EE, a));
                }
            }
            if (n > 1) {
                Rect dr = delRect(W, y);
                float dhv = (float)hv_[200 + i];
                float dcx = dr.x + dr.w / 2.f, dcy = dr.y + dr.h / 2.f;
                if (dhv > 0.01f) gfx::fillCircle(g, dcx, dcy, 11.f, fade(lerpColor(0x00FFFFFF, 0x2EFFFFFF, dhv), a));
                drawCross(g, dcx, dcy, 3.8f, fade(lerpColor(kMuted, 0xFFFFFFFF, dhv), a), 1.4f);
            }
        }
        float rowsBottom = rowsTop + n * (rowH + gap) - (n > 0 ? gap : 0.f);
        if (!notice_.empty()) {
            drawCentered(g, notice_, 10.5f, false, W / 2.f, rowsBottom + 16.f,
                         fade(noticeGreen_ ? kGreen : kAmber, a));
        }
        float by = rowsBottom + (notice_.empty() ? 12.f : 28.f);
        drawButton(g, {14.f, by, W - 28.f - 8.f - 86.f, 36.f}, L"Добавить аккаунт", 4, true, 12.5f, a);
        drawButton(g, {W - 14.f - 86.f, by, 86.f, 36.f}, L"Готово", 5, false, 12.5f, a);
    }

    g.Restore(cs);
    canvas.present(hwnd_, winX_, winY_, 255);
}

int OnboardingWindow::hitAt(float lx, float ly) const {
    for (int i = (int)hits_.size() - 1; i >= 0; --i) {
        if (hits_[(size_t)i].r.has(lx, ly)) return hits_[(size_t)i].id;
    }
    return -1;
}

void OnboardingWindow::onMouseMove(int x, int y) {
    float lx = (float)x / S_ - kMargin, ly = (float)y / S_ - kMargin;
    int h = hitAt(lx, ly);
    if (h != hover_) {
        hover_ = h;
        dirty_ = true;
    }
    if (!tracking_) {
        TRACKMOUSEEVENT tme{};
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_LEAVE;
        tme.hwndTrack = hwnd_;
        TrackMouseEvent(&tme);
        tracking_ = true;
    }
    SetCursor(LoadCursorW(nullptr, h != -1 ? IDC_HAND : IDC_ARROW));
}

void OnboardingWindow::onLButtonDown(int x, int y) {
    float lx = (float)x / S_ - kMargin, ly = (float)y / S_ - kMargin;
    int h = hitAt(lx, ly);
    if (h != -1) {
        pressed_ = h;
        SetCapture(hwnd_);
        dirty_ = true;
    }
}

void OnboardingWindow::onLButtonUp(int x, int y) {
    if (pressed_ == -1) return;
    ReleaseCapture();
    float lx = (float)x / S_ - kMargin, ly = (float)y / S_ - kMargin;
    int h = hitAt(lx, ly);
    int p = pressed_;
    pressed_ = -1;
    if (h == p) onClick(p);
    dirty_ = true;
}

void OnboardingWindow::onClick(int id) {
    if (id == 1) {
        handleClose();
        return;
    }
    if (state_ == Welcome) {
        if (id == 2) startAddAccount();
    } else if (state_ == Added) {
        if (id == 2) {
            DoneFn cb = onDone_;
            close();
            if (cb) cb();
        } else if (id == 3) {
            startAddAccount();
        }
    } else {
        if (id == 4) {
            startAddAccount();
        } else if (id == 5) {
            DoneFn cb = onDone_;
            close();
            if (cb) cb();
        } else if (id >= 300 && id < 400) {
            relogin(id - 300);
        } else if (id >= 200 && id < 300) {
            int i = id - 200;
            if (ds_ && i >= 0 && i < ds_->accountCount() && ds_->accountCount() > 1) {
                ds_->removeAccount(i);
                layout();
            }
        } else if (id >= 100 && id < 200) {
            int i = id - 100;
            if (ds_ && i >= 0 && i < ds_->accountCount()) {
                ds_->setActive(i);
                dirty_ = true;
            }
        }
    }
}

void OnboardingWindow::startAddAccount() {
    if (!ds_ || !auth_ || loggingIn_) return;
    if (!WebAuth::available()) {
        notice_ = L"WebView2 не установлен — вход недоступен.";
        noticeGreen_ = false;
        noticeUntil_ = -1.0;
        dirty_ = true;
        return;
    }
    auth_->cancel();
    loggingIn_ = true;
    notice_.clear();
    noticeUntil_ = -1.0;
    reloginIdx_ = -1;
    std::string id = ds_->nextAccountId();
    std::wstring dir = ds_->profileDirForId(id);
    auth_->login(inst_, dir, [this, id](const WebAuthResult& r) { onLoginDone(id, r); });
    dirty_ = true;
}

void OnboardingWindow::relogin(int idx) {
    if (!ds_ || !auth_ || loggingIn_ || idx < 0 || idx >= ds_->accountCount()) return;
    if (!WebAuth::available()) {
        notice_ = L"WebView2 не установлен — вход недоступен.";
        noticeGreen_ = false;
        noticeUntil_ = -1.0;
        dirty_ = true;
        return;
    }
    auth_->cancel();
    loggingIn_ = true;
    notice_.clear();
    noticeUntil_ = -1.0;
    reloginIdx_ = idx;
    std::string id = ds_->account(idx).id;
    auth_->login(inst_, ds_->profileDir(idx), [this, id](const WebAuthResult& r) { onLoginDone(id, r); });
    dirty_ = true;
}

void OnboardingWindow::onLoginDone(const std::string& id, const WebAuthResult& r) {
    (void)id;
    loggingIn_ = false;
    if (!ds_) return;
    if (!r.ok || r.token.empty()) {
        if (popupMode_) {
            notice_ = L"Вход не завершён";
            noticeGreen_ = false;
            noticeUntil_ = now_ + 2.5;
        } else if (state_ == Welcome || state_ == Added) {
            notice_ = r.error.empty() ? L"Вход не завершён. Попробуй ещё раз." : r.error;
            noticeGreen_ = false;
            noticeUntil_ = -1.0;
        }
        reloginIdx_ = -1;
        dirty_ = true;
        return;
    }
    if (reloginIdx_ >= 0 && reloginIdx_ < ds_->accountCount()) {
        int idx = reloginIdx_;
        ds_->updateAccount(idx, r.token, r.cookies, r.userAgent, "");
        ds_->markNeedsLogin(idx, false);
        reloginIdx_ = -1;
        if (popupMode_) {
            state_ = Accounts;
            notice_ = L"Аккаунт обновлён";
            noticeGreen_ = true;
            noticeUntil_ = now_ + 2.5;
            intro_ = 0.0;
        } else {
            state_ = Accounts;
            notice_.clear();
        }
    } else {
        std::string label = "Аккаунт " + std::to_string(ds_->accountCount() + 1);
        int idx = ds_->addAccount(r.token, r.cookies, r.userAgent, "", label);
        lastAdded_ = idx;
        if (popupMode_) {
            state_ = Accounts;
            notice_ = L"Аккаунт " + std::to_wstring(idx + 1) + L" добавлен";
            noticeGreen_ = true;
            noticeUntil_ = now_ + 2.5;
            intro_ = 0.0;
        } else {
            state_ = Added;
            notice_.clear();
            intro_ = 0.0;
            checkT_ = 0.0;
        }
    }
    if (hwnd_) layout();
}

void OnboardingWindow::handleClose() {
    if (loggingIn_ && auth_) {
        auth_->cancel();
        loggingIn_ = false;
    }
    CancelFn cb = onCancel_;
    close();
    if (cb) cb();
}

void OnboardingWindow::tick() {
    QueryPerformanceCounter(&last_);
    double t = (double)last_.QuadPart / (double)freq_.QuadPart;
    double dt = std::clamp(t - now_, 0.0, 0.1);
    now_ = t;
    if (hwnd_) {
        POINT mp;
        if (GetCursorPos(&mp)) {
            ScreenToClient(hwnd_, &mp);
            mouseX_ = (float)mp.x / S_ - kMargin;
            mouseY_ = (float)mp.y / S_ - kMargin;
            mouseTrack_ = true;
        }
    }
    bool anim = false;
    if (intro_ < 1.0) {
        intro_ = std::min(1.0, intro_ + dt / 0.32);
        anim = true;
    }
    if (state_ == Added && intro_ > 0.25 && checkT_ < 1.0) {
        checkT_ = std::min(1.0, checkT_ + dt / 0.42);
        anim = true;
    }
    if (noticeUntil_ > 0 && now_ >= noticeUntil_) {
        noticeUntil_ = -1.0;
        notice_.clear();
        anim = true;
    }
    for (int id = 1; id < 400; ++id) {
        double target = (hover_ == id) ? 1.0 : 0.0;
        if (std::fabs(hv_[id] - target) > 0.002) {
            hv_[id] += (target - hv_[id]) * std::min(1.0, dt * 16.0);
            anim = true;
        } else {
            hv_[id] = target;
        }
        double pt = (pressed_ == id) ? 1.0 : 0.0;
        if (std::fabs(pv_[id] - pt) > 0.002) {
            pv_[id] += (pt - pv_[id]) * std::min(1.0, dt * 28.0);
            anim = true;
        } else {
            pv_[id] = pt;
        }
    }
    if (anim || dirty_) {
        dirty_ = false;
        render();
    }
}

LRESULT CALLBACK OnboardingWindow::WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    OnboardingWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = (CREATESTRUCTW*)lp;
        self = (OnboardingWindow*)cs->lpCreateParams;
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)self);
        if (self) self->hwnd_ = h;
    } else {
        self = (OnboardingWindow*)GetWindowLongPtrW(h, GWLP_USERDATA);
    }
    if (self) return self->proc(h, msg, wp, lp);
    return DefWindowProcW(h, msg, wp, lp);
}

LRESULT OnboardingWindow::proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            BeginPaint(h, &ps);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_TIMER:
            tick();
            return 0;
        case WM_ACTIVATE:
            if (popupMode_ && LOWORD(wp) == WA_INACTIVE && !loggingIn_) {
                close();
                return 0;
            }
            break;
        case WM_MOUSEMOVE:
            onMouseMove(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            return 0;
        case WM_MOUSELEAVE:
            tracking_ = false;
            if (hover_ != -1) {
                hover_ = -1;
                dirty_ = true;
            }
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT && hover_ != -1) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
            break;
        case WM_LBUTTONDOWN:
            onLButtonDown(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            return 0;
        case WM_LBUTTONUP:
            onLButtonUp(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            return 0;
        case WM_NCHITTEST: {
            POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ScreenToClient(h, &pt);
            float lx = (float)pt.x / S_ - kMargin, ly = (float)pt.y / S_ - kMargin;
            if (lx < -4.f || ly < -4.f || lx > cardW_ + 4.f || ly > cardH_ + 4.f) return HTTRANSPARENT;
            if (popupMode_) return HTCLIENT;
            if (ly >= 0.f && ly < titleH_ && hitAt(lx, ly) != 1) return HTCAPTION;
            return HTCLIENT;
        }
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) {
                handleClose();
                return 0;
            }
            break;
        case WM_CLOSE:
            handleClose();
            return 0;
        case WM_NCDESTROY:
            SetWindowLongPtrW(h, GWLP_USERDATA, 0);
            hwnd_ = nullptr;
            return 0;
        default:
            break;
    }
    return DefWindowProcW(h, msg, wp, lp);
}
