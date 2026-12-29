#include "capture.h"

#include <windowsx.h>

#include <algorithm>
#include <cstring>

#include "gfx.h"
#include "theme.h"

bool grabScreen(ScreenGrab& out) {
    out.vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    out.vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    out.w = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    out.h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (out.w <= 0 || out.h <= 0) return false;

    HDC screen = GetDC(nullptr);
    if (!screen) return false;
    HDC mem = CreateCompatibleDC(screen);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = out.w;
    bi.bmiHeader.biHeight = -out.h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP hbm = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    bool ok = false;
    if (hbm && bits) {
        HGDIOBJ old = SelectObject(mem, hbm);
        ok = BitBlt(mem, 0, 0, out.w, out.h, screen, out.vx, out.vy, SRCCOPY | CAPTUREBLT) != 0;
        SelectObject(mem, old);
        if (ok) {
            out.bgra.resize((size_t)out.w * out.h * 4);
            memcpy(out.bgra.data(), bits, out.bgra.size());
        }
    }
    if (hbm) DeleteObject(hbm);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    return ok;
}

bool cropBgra(const uint8_t* src, int srcW, int srcH, int x, int y, int w, int h, std::vector<uint8_t>& out) {
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    if (x + w > srcW) w = srcW - x;
    if (y + h > srcH) h = srcH - y;
    if (w <= 0 || h <= 0) return false;
    out.resize((size_t)w * h * 4);
    for (int row = 0; row < h; ++row) {
        memcpy(out.data() + (size_t)row * w * 4, src + ((size_t)(y + row) * srcW + x) * 4, (size_t)w * 4);
    }
    return true;
}

static int encoderClsid(const WCHAR* mime, CLSID* clsid) {
    UINT num = 0, size = 0;
    Gdiplus::GetImageEncodersSize(&num, &size);
    if (size == 0) return -1;
    std::vector<uint8_t> buf(size);
    auto* info = (Gdiplus::ImageCodecInfo*)buf.data();
    Gdiplus::GetImageEncoders(num, size, info);
    for (UINT i = 0; i < num; ++i) {
        if (wcscmp(info[i].MimeType, mime) == 0) {
            *clsid = info[i].Clsid;
            return (int)i;
        }
    }
    return -1;
}

bool encodePng(const uint8_t* bgra, int w, int h, std::vector<uint8_t>& out) {
    if (w <= 0 || h <= 0) return false;
    std::vector<uint8_t> copy((size_t)w * h * 4);
    // copy rows (stride is w*4)
    memcpy(copy.data(), bgra, copy.size());
    for (size_t i = 0; i + 3 < copy.size(); i += 4) copy[i + 3] = 255;
    Gdiplus::Bitmap bmp(w, h, w * 4, PixelFormat32bppRGB, copy.data());
    if (bmp.GetLastStatus() != Gdiplus::Ok) return false;
    CLSID clsid{};
    if (encoderClsid(L"image/png", &clsid) < 0) return false;
    IStream* stream = nullptr;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream))) return false;
    bool ok = bmp.Save(stream, &clsid, nullptr) == Gdiplus::Ok;
    if (ok) {
        STATSTG st{};
        if (SUCCEEDED(stream->Stat(&st, STATFLAG_NONAME))) {
            ULONG len = (ULONG)st.cbSize.QuadPart;
            HGLOBAL hg = nullptr;
            if (SUCCEEDED(GetHGlobalFromStream(stream, &hg))) {
                void* p = GlobalLock(hg);
                if (p) {
                    out.assign((const uint8_t*)p, (const uint8_t*)p + len);
                    GlobalUnlock(hg);
                }
            }
        } else {
            ok = false;
        }
    }
    stream->Release();
    return ok && !out.empty();
}

// ------------------------------------------------------------------ overlay

static const wchar_t* kOverlayClass = L"MosClickCaptureOverlay";

CaptureOverlay::~CaptureOverlay() { cleanup(); }

bool CaptureOverlay::start() {
    ScreenGrab grab;
    if (!grabScreen(grab)) return false;
    vx_ = grab.vx;
    vy_ = grab.vy;
    vw_ = grab.w;
    vh_ = grab.h;
    bright_ = std::move(grab.bgra);
    size_t n = bright_.size();
    dim_.resize(n);
    for (size_t i = 0; i + 3 < n; i += 4) {
        // BGRA: dim with a slight dark-blue tint
        dim_[i] = (uint8_t)std::min(255, (int)(bright_[i] * 0.42) + 4);
        dim_[i + 1] = (uint8_t)std::min(255, (int)(bright_[i + 1] * 0.42) + 3);
        dim_[i + 2] = (uint8_t)std::min(255, (int)(bright_[i + 2] * 0.44) + 6);
        dim_[i + 3] = 255;
    }
    comp_ = dim_;
    for (size_t i = 0; i + 3 < n; i += 4) comp_[i + 3] = 255;

    if (!createWindow()) return false;
    // Compose once + show.
    std::unique_ptr<Gdiplus::Bitmap> bmp;
    bmp = std::make_unique<Gdiplus::Bitmap>(vw_, vh_, vw_ * 4, PixelFormat32bppPARGB, comp_.data());
    bmp_ = std::move(bmp);
    gr_ = std::make_unique<Gdiplus::Graphics>(bmp_.get());
    gr_->SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    gr_->SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);
    compose();
    present();
    return true;
}

bool CaptureOverlay::createWindow() {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kOverlayClass;
    wc.hCursor = LoadCursorW(nullptr, IDC_CROSS);
    RegisterClassExW(&wc);
    hwnd_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kOverlayClass, L"mosclick-capture",
                            WS_POPUP, vx_, vy_, vw_, vh_, nullptr, nullptr, wc.hInstance, this);
    if (!hwnd_) return false;
    ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);
    SetFocus(hwnd_);
    return true;
}

void CaptureOverlay::compose() {
    if (!bmp_ || !gr_) return;
    memcpy(comp_.data(), dim_.data(), comp_.size());
    if (hasRect_) {
        // Copy bright region.
        RECT r = {std::min(start_.x, cur_.x), std::min(start_.y, cur_.y), std::max(start_.x, cur_.x),
                  std::max(start_.y, cur_.y)};
        int x0 = std::max(0L, r.left), y0 = std::max(0L, r.top);
        int x1 = std::min((long)vw_, r.right), y1 = std::min((long)vh_, r.bottom);
        for (int y = y0; y < y1; ++y) {
            memcpy(comp_.data() + ((size_t)y * vw_ + x0) * 4, bright_.data() + ((size_t)y * vw_ + x0) * 4,
                   (size_t)(x1 - x0) * 4);
        }
    }
    Gdiplus::Graphics& g = *gr_;
    if (hasRect_) {
        float x = (float)std::min(start_.x, cur_.x);
        float y = (float)std::min(start_.y, cur_.y);
        float w = (float)std::abs(cur_.x - start_.x);
        float h = (float)std::abs(cur_.y - start_.y);
        // halo + crisp accent border
        Gdiplus::Pen halo(gfx::color(theme::argb(70, 139, 124, 255)), 5.f);
        g.DrawRectangle(&halo, x - 1.5f, y - 1.5f, w + 3.f, h + 3.f);
        Gdiplus::Pen border(gfx::color(theme::kAccent), 2.f);
        g.DrawRectangle(&border, x, y, w, h);
        // corner handles
        const float hs = 5.f;
        for (int cx = 0; cx < 2; ++cx) {
            for (int cy = 0; cy < 2; ++cy) {
                float px = cx ? x + w : x, py = cy ? y + h : y;
                gfx::fillCircle(g, px, py, hs, 0xFFFFFFFF);
                gfx::strokeCircle(g, px, py, hs, theme::kAccent, 1.5f);
            }
        }
        // size label
        std::wstring label = std::to_wstring((int)w) + L" \u00D7 " + std::to_wstring((int)h);
        float tw = gfx::measure(g, label, false, 13.f, true, false);
        float lx = x + w / 2.f - tw / 2.f - 10.f;
        float ly = y + h + 10.f;
        if (ly + 28.f > vh_) ly = y - 34.f;
        if (lx < 6.f) lx = 6.f;
        gfx::fillRound(g, lx, ly, tw + 20.f, 26.f, 13.f, theme::argb(230, 18, 20, 30));
        gfx::drawText(g, label, false, 13.f, true, false, lx + 10.f, ly + 4.f, theme::kTextStrong);
    }
    g.Flush(Gdiplus::FlushIntentionSync);
}

void CaptureOverlay::present() {
    if (!hwnd_ || comp_.empty()) return;
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = vw_;
    bi.bmiHeader.biHeight = -vh_;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    ReleaseDC(nullptr, screen);
    void* bits = nullptr;
    HBITMAP hbm = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (hbm && bits) {
        memcpy(bits, comp_.data(), comp_.size());
        HGDIOBJ old = SelectObject(mem, hbm);
        POINT src{0, 0};
        SIZE size{vw_, vh_};
        POINT dst{vx_, vy_};
        BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        UpdateLayeredWindow(hwnd_, nullptr, &dst, &size, mem, &src, 0, &bf, ULW_ALPHA);
        SelectObject(mem, old);
    }
    if (hbm) DeleteObject(hbm);
    DeleteDC(mem);
}

void CaptureOverlay::finishSelection() {
    if (!hasRect_) return;
    int x = std::min(start_.x, cur_.x);
    int y = std::min(start_.y, cur_.y);
    int w = std::abs(cur_.x - start_.x);
    int h = std::abs(cur_.y - start_.y);
    std::vector<uint8_t> cropped;
    bool ok = w >= 6 && h >= 6 && cropBgra(bright_.data(), vw_, vh_, x, y, w, h, cropped);
    auto done = onDone;
    HWND hwnd = hwnd_;
    hwnd_ = nullptr;
    cleanup();
    if (hwnd) DestroyWindow(hwnd);
    if (ok && done) {
        done(std::move(cropped), w, h);
    } else if (onCancel) {
        onCancel();
    }
}

void CaptureOverlay::setDemoRect(int x1, int y1, int x2, int y2) {
    start_.x = x1;
    start_.y = y1;
    cur_.x = x2;
    cur_.y = y2;
    hasRect_ = true;
    compose();
    present();
}

void CaptureOverlay::abort() {
    HWND hwnd = hwnd_;
    hwnd_ = nullptr;
    cleanup();
    if (hwnd) DestroyWindow(hwnd);
}

void CaptureOverlay::cleanup() {
    gr_.reset();
    bmp_.reset();
    if (hbm_) DeleteObject(hbm_);
    if (dc_ && old_) SelectObject(dc_, old_);
    hbm_ = nullptr;
    old_ = nullptr;
    if (dc_) DeleteDC(dc_);
    dc_ = nullptr;
    bits_ = nullptr;
    dim_.clear();
    bright_.clear();
    comp_.clear();
}

LRESULT CALLBACK CaptureOverlay::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    CaptureOverlay* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = (CREATESTRUCTW*)lp;
        self = (CaptureOverlay*)cs->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)self);
        self->hwnd_ = hwnd;
    } else {
        self = (CaptureOverlay*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    }
    if (self) return self->proc(hwnd, msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CaptureOverlay::proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_NCCREATE:
            return TRUE;
        case WM_SETCURSOR:
            SetCursor(LoadCursorW(nullptr, IDC_CROSS));
            return TRUE;
        case WM_LBUTTONDOWN: {
            SetCapture(hwnd);
            selecting_ = true;
            hasRect_ = true;
            start_.x = cur_.x = GET_X_LPARAM(lp);
            start_.y = cur_.y = GET_Y_LPARAM(lp);
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (selecting_) {
                cur_.x = std::max(0, std::min(vw_ - 1, (int)GET_X_LPARAM(lp)));
                cur_.y = std::max(0, std::min(vh_ - 1, (int)GET_Y_LPARAM(lp)));
                compose();
                present();
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            if (!selecting_) return 0;
            selecting_ = false;
            ReleaseCapture();
            cur_.x = std::max(0, std::min(vw_ - 1, (int)GET_X_LPARAM(lp)));
            cur_.y = std::max(0, std::min(vh_ - 1, (int)GET_Y_LPARAM(lp)));
            if (std::abs(cur_.x - start_.x) < 6 || std::abs(cur_.y - start_.y) < 6) {
                HWND h = hwnd_;
                hwnd_ = nullptr;
                cleanup();
                DestroyWindow(h);
                if (onCancel) onCancel();
                return 0;
            }
            finishSelection();
            return 0;
        }
        case WM_RBUTTONDOWN:
        case WM_KEYDOWN: {
            if (msg == WM_KEYDOWN && wp != VK_ESCAPE) return 0;
            HWND h = hwnd_;
            hwnd_ = nullptr;
            cleanup();
            DestroyWindow(h);
            if (onCancel) onCancel();
            return 0;
        }
        case WM_DESTROY:
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
