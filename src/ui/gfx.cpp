#include "gfx.h"

#include <objbase.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <tuple>
#include <vector>

bool Canvas::resize(int w, int h) {
    if (w == w_ && h == h_ && gr_) return true;
    release();
    if (w <= 0 || h <= 0) return false;
    HDC screen = GetDC(nullptr);
    dc_ = CreateCompatibleDC(screen);
    ReleaseDC(nullptr, screen);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    hbm_ = CreateDIBSection(dc_, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!hbm_ || !bits) {
        release();
        return false;
    }
    bits_ = bits;
    old_ = SelectObject(dc_, hbm_);
    w_ = w;
    h_ = h;
    bmp_ = std::make_unique<Gdiplus::Bitmap>(w, h, w * 4, PixelFormat32bppPARGB, (BYTE*)bits_);
    gr_ = std::make_unique<Gdiplus::Graphics>(bmp_.get());
    gr_->SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    gr_->SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    gr_->SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);
    gr_->SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    return true;
}

void Canvas::release() {
    gr_.reset();
    bmp_.reset();
    if (dc_ && old_) SelectObject(dc_, old_);
    old_ = nullptr;
    if (hbm_) DeleteObject(hbm_);
    hbm_ = nullptr;
    if (dc_) DeleteDC(dc_);
    dc_ = nullptr;
    bits_ = nullptr;
    w_ = h_ = 0;
}

void Canvas::clear() {
    if (!gr_) return;
    gr_->Clear(Gdiplus::Color(0, 0, 0, 0));
}

void Canvas::present(HWND hwnd, int x, int y, BYTE alpha) {
    if (!dc_ || !hbm_) return;
    POINT src{0, 0};
    SIZE size{w_, h_};
    POINT dst{x, y};
    BLENDFUNCTION bf{};
    bf.BlendOp = AC_SRC_OVER;
    bf.BlendFlags = 0;
    bf.SourceConstantAlpha = alpha;
    bf.AlphaFormat = AC_SRC_ALPHA;
    UpdateLayeredWindow(hwnd, nullptr, &dst, &size, dc_, &src, 0, &bf, ULW_ALPHA);
}

bool Canvas::savePng(const std::wstring& path) {
    if (!bmp_ || w_ <= 0 || h_ <= 0) return false;
    UINT num = 0, size = 0;
    Gdiplus::GetImageEncodersSize(&num, &size);
    if (size == 0) return false;
    std::vector<uint8_t> buf(size);
    auto* info = (Gdiplus::ImageCodecInfo*)buf.data();
    Gdiplus::GetImageEncoders(num, size, info);
    for (UINT i = 0; i < num; ++i) {
        if (wcscmp(info[i].MimeType, L"image/png") == 0) {
            return bmp_->Save(path.c_str(), &info[i].Clsid, nullptr) == Gdiplus::Ok;
        }
    }
    return false;
}

namespace gfx {

Gdiplus::Color color(uint32_t c) {
    return Gdiplus::Color((BYTE)((c >> 24) & 0xFF), (BYTE)((c >> 16) & 0xFF), (BYTE)((c >> 8) & 0xFF),
                          (BYTE)(c & 0xFF));
}

namespace {

Gdiplus::FontFamily* uiFamily() {
    static Gdiplus::FontFamily* fam = new Gdiplus::FontFamily(L"Segoe UI");
    return fam;
}

Gdiplus::FontFamily* monoFamily() {
    static Gdiplus::FontFamily* cascade = new Gdiplus::FontFamily(L"Cascadia Mono");
    static Gdiplus::FontFamily* consolas = new Gdiplus::FontFamily(L"Consolas");
    if (cascade->GetLastStatus() == Gdiplus::Ok) return cascade;
    return consolas;
}

Gdiplus::StringFormat* fmtTypo() {
    static Gdiplus::StringFormat* f = [] {
        Gdiplus::StringFormat* p = Gdiplus::StringFormat::GenericTypographic()->Clone();
        p->SetFormatFlags(p->GetFormatFlags() | Gdiplus::StringFormatFlagsNoWrap |
                          Gdiplus::StringFormatFlagsMeasureTrailingSpaces);
        return p;
    }();
    return f;
}

}  // namespace

Gdiplus::Font* font(bool mono, float px, bool bold, bool italic) {
    // Intentionally leaked so cached fonts outlive GdiplusShutdown at process exit.
    using CacheMap = std::map<std::tuple<int, int, bool, bool>, Gdiplus::Font*>;
    static CacheMap& cache = *new CacheMap();
    int keyPx = (int)(px * 20.f + 0.5f);
    auto key = std::make_tuple(mono ? 1 : 0, keyPx, bold, italic);
    auto it = cache.find(key);
    if (it != cache.end()) return it->second;
    int style = Gdiplus::FontStyleRegular;
    if (bold && italic)
        style = Gdiplus::FontStyleBoldItalic;
    else if (bold)
        style = Gdiplus::FontStyleBold;
    else if (italic)
        style = Gdiplus::FontStyleItalic;
    Gdiplus::FontFamily* fam = mono ? monoFamily() : uiFamily();
    Gdiplus::Font* f = new Gdiplus::Font(fam, px, style, Gdiplus::UnitPixel);
    cache.emplace(key, f);
    return f;
}

float measure(Gdiplus::Graphics& g, const std::wstring& s, bool mono, float px, bool bold, bool italic) {
    if (s.empty()) return 0.f;
    Gdiplus::RectF r;
    g.MeasureString(s.c_str(), (INT)s.size(), font(mono, px, bold, italic), Gdiplus::PointF(0, 0), fmtTypo(), &r);
    return r.Width;
}

void drawText(Gdiplus::Graphics& g, const std::wstring& s, bool mono, float px, bool bold, bool italic,
              float x, float y, uint32_t argb) {
    if (s.empty()) return;
    Gdiplus::SolidBrush brush(color(argb));
    g.DrawString(s.c_str(), (INT)s.size(), font(mono, px, bold, italic), Gdiplus::PointF(x, y), fmtTypo(),
                 &brush);
}

void roundPath(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
    path.Reset();
    if (w <= 0 || h <= 0) return;
    r = std::max(0.f, std::min(r, std::min(w, h) / 2.f));
    if (r <= 0.01f) {
        path.AddRectangle(Gdiplus::RectF(x, y, w, h));
        return;
    }
    float d = r * 2.f;
    path.AddArc(x, y, d, d, 180.f, 90.f);
    path.AddArc(x + w - d, y, d, d, 270.f, 90.f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.f, 90.f);
    path.AddArc(x, y + h - d, d, d, 90.f, 90.f);
    path.CloseFigure();
}

void fillRound(Gdiplus::Graphics& g, float x, float y, float w, float h, float r, uint32_t argb) {
    Gdiplus::GraphicsPath p;
    roundPath(p, x, y, w, h, r);
    Gdiplus::SolidBrush b(color(argb));
    g.FillPath(&b, &p);
}

void strokeRound(Gdiplus::Graphics& g, float x, float y, float w, float h, float r, uint32_t argb, float width) {
    Gdiplus::GraphicsPath p;
    roundPath(p, x + width / 2, y + width / 2, w - width, h - width, std::max(0.f, r - width / 2));
    Gdiplus::Pen pen(color(argb), width);
    g.DrawPath(&pen, &p);
}

void fillCircle(Gdiplus::Graphics& g, float cx, float cy, float r, uint32_t argb) {
    Gdiplus::SolidBrush b(color(argb));
    g.FillEllipse(&b, cx - r, cy - r, r * 2, r * 2);
}

void strokeCircle(Gdiplus::Graphics& g, float cx, float cy, float r, uint32_t argb, float width) {
    Gdiplus::Pen pen(color(argb), width);
    g.DrawEllipse(&pen, cx - r, cy - r, r * 2, r * 2);
}

void softShadow(Gdiplus::Graphics& g, float x, float y, float w, float h, float r, float spread, float alpha) {
    const int layers = 10;
    for (int i = layers; i >= 1; --i) {
        float grow = spread * (float)i / layers;
        float a = alpha * (1.f - (float)(i - 1) / layers) * 0.35f;
        fillRound(g, x - grow, y - grow * 0.55f + grow * 0.3f, w + grow * 2, h + grow * 1.55f, r + grow,
                  ((uint32_t)(a * 255.f) << 24));
    }
}

namespace {

Gdiplus::Bitmap* logoTex() {
    static Gdiplus::Bitmap* tex = nullptr;
    static bool tried = false;
    if (!tried) {
        tried = true;
        HRSRC res = FindResourceW(nullptr, MAKEINTRESOURCEW(101), RT_RCDATA);
        if (res) {
            DWORD sz = SizeofResource(nullptr, res);
            HGLOBAL h = LoadResource(nullptr, res);
            void* p = h ? LockResource(h) : nullptr;
            if (p && sz > 0) {
                HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, sz);
                if (mem) {
                    void* dst = GlobalLock(mem);
                    if (dst) {
                        memcpy(dst, p, sz);
                        GlobalUnlock(mem);
                        IStream* st = nullptr;
                        if (SUCCEEDED(CreateStreamOnHGlobal(mem, TRUE, &st)) && st) {
                            auto* bmp = new Gdiplus::Bitmap(st, FALSE);
                            st->Release();
                            if (bmp->GetLastStatus() == Gdiplus::Ok)
                                tex = bmp;
                            else
                                delete bmp;
                        } else {
                            GlobalFree(mem);
                        }
                    } else {
                        GlobalFree(mem);
                    }
                }
            }
        }
    }
    return tex;
}

}  // namespace

void logo(Gdiplus::Graphics& g, float cx, float cy, float size, float alpha) {
    Gdiplus::Bitmap* bmp = logoTex();
    if (!bmp || size <= 0.f || alpha <= 0.001f) return;
    Gdiplus::InterpolationMode old = g.GetInterpolationMode();
    g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    Gdiplus::RectF dst(cx - size / 2.f, cy - size / 2.f, size, size);
    if (alpha >= 0.999f) {
        g.DrawImage(bmp, dst);
    } else {
        Gdiplus::ImageAttributes ia;
        Gdiplus::ColorMatrix cm = {};
        cm.m[0][0] = 1.f;
        cm.m[1][1] = 1.f;
        cm.m[2][2] = 1.f;
        cm.m[3][3] = alpha;
        cm.m[4][4] = 1.f;
        ia.SetColorMatrix(&cm);
        g.DrawImage(bmp, dst, 0.f, 0.f, (Gdiplus::REAL)bmp->GetWidth(), (Gdiplus::REAL)bmp->GetHeight(),
                    Gdiplus::UnitPixel, &ia);
    }
    g.SetInterpolationMode(old);
}

using namespace Gdiplus;

namespace {

float waveOffset(float x, float x0, float x1, float yEdge, float t, float amp, float phase, float mouseX,
                 float mouseY, float infl) {
    float span = std::max(1.f, x1 - x0);
    float u = std::clamp((x - x0) / span, 0.f, 1.f);
    float win = powf(std::max(0.f, sinf(3.14159265f * u)), 0.65f);
    float base = amp * (0.62f * sinf(u * 9.4f + t * 1.5f + phase) + 0.38f * sinf(u * 16.1f - t * 1.05f + phase * 1.7f));
    float out = base * win;
    if (infl > 0.001f) {
        float dx = x - mouseX;
        float g = expf(-(dx * dx) / (2.f * 38.f * 38.f));
        float d = std::clamp(mouseY - yEdge, -amp * 2.4f, amp * 2.4f);
        out += d * 0.62f * g * infl * win;
        out += base * 0.85f * g * infl * win;
    }
    return out;
}

float mouseInfluenceAt(float x, float y, float w, float h, float mouseX, float mouseY, float influence) {
    if (influence <= 0.f) return 0.f;
    float dx = std::max(0.f, std::max(x - mouseX, mouseX - (x + w)));
    float dy = std::max(0.f, std::max(y - mouseY, mouseY - (y + h)));
    float dist = sqrtf(dx * dx + dy * dy);
    float k = std::clamp(1.f - dist / 80.f, 0.f, 1.f);
    return k * k * (3.f - 2.f * k);
}

}  // namespace

void wavyPillPath(GraphicsPath& out, float x, float y, float w, float h, float t, float amp, float mouseX,
                  float mouseY, float mouseInfluence, float phase) {
    float r = h / 2.f;
    float cy = y + r;
    float xl = x + r, xr = x + w - r;
    float infl = mouseInfluenceAt(x, y, w, h, mouseX, mouseY, mouseInfluence);
    int steps = std::max(8, (int)ceilf((xr - xl) / 2.f));
    std::vector<PointF> pts;
    pts.reserve((size_t)steps * 2 + 28);
    for (int i = 0; i <= steps; ++i) {
        float px = xl + (xr - xl) * (float)i / (float)steps;
        pts.push_back(PointF(px, y + waveOffset(px, xl, xr, y, t, amp, phase, mouseX, mouseY, infl)));
    }
    for (int i = 1; i < 12; ++i) {
        float a = -1.5707963f + 3.14159265f * (float)i / 12.f;
        pts.push_back(PointF(xr + r * cosf(a), cy + r * sinf(a)));
    }
    for (int i = 0; i <= steps; ++i) {
        float px = xr - (xr - xl) * (float)i / (float)steps;
        pts.push_back(PointF(px, y + h + waveOffset(px, xl, xr, y + h, t, amp, phase + 2.1f, mouseX, mouseY, infl)));
    }
    for (int i = 1; i < 12; ++i) {
        float a = 1.5707963f + 3.14159265f * (float)i / 12.f;
        pts.push_back(PointF(xl + r * cosf(a), cy + r * sinf(a)));
    }
    out.Reset();
    out.StartFigure();
    out.AddLines(pts.data(), (INT)pts.size());
    out.CloseFigure();
}

void wavyPanelPath(GraphicsPath& out, float x, float y, float w, float h, float r, float t, float amp, float mouseX,
                   float mouseY, float mouseInfluence, float phase) {
    float xl = x + r, xr = x + w - r;
    float infl = mouseInfluenceAt(x, y, w, h, mouseX, mouseY, mouseInfluence);
    int steps = std::max(8, (int)ceilf((xr - xl) / 2.f));
    std::vector<PointF> pts;
    pts.reserve((size_t)steps * 2 + 40);
    for (int i = 0; i <= steps; ++i) {
        float px = xl + (xr - xl) * (float)i / (float)steps;
        pts.push_back(PointF(px, y + waveOffset(px, xl, xr, y, t, amp, phase, mouseX, mouseY, infl)));
    }
    for (int i = 1; i <= 8; ++i) {
        float a = -1.5707963f + 1.5707963f * (float)i / 8.f;
        pts.push_back(PointF(xr + r * cosf(a), y + r + r * sinf(a)));
    }
    pts.push_back(PointF(x + w, y + h - r));
    for (int i = 1; i <= 8; ++i) {
        float a = 1.5707963f * (float)i / 8.f;
        pts.push_back(PointF(xr + r * cosf(a), y + h - r + r * sinf(a)));
    }
    for (int i = 0; i <= steps; ++i) {
        float px = xr - (xr - xl) * (float)i / (float)steps;
        pts.push_back(PointF(px, y + h + waveOffset(px, xl, xr, y + h, t, amp, phase + 2.1f, mouseX, mouseY, infl)));
    }
    for (int i = 1; i <= 8; ++i) {
        float a = 1.5707963f + 1.5707963f * (float)i / 8.f;
        pts.push_back(PointF(xl + r * cosf(a), y + h - r + r * sinf(a)));
    }
    pts.push_back(PointF(x, y + r));
    for (int i = 1; i < 8; ++i) {
        float a = 3.14159265f + 1.5707963f * (float)i / 8.f;
        pts.push_back(PointF(xl + r * cosf(a), y + r + r * sinf(a)));
    }
    out.Reset();
    out.StartFigure();
    out.AddLines(pts.data(), (INT)pts.size());
    out.CloseFigure();
}

void glassFill(Graphics& g, GraphicsPath& path, float x, float y, float w, float h, uint32_t top, uint32_t bottom) {
    LinearGradientBrush br(PointF(x, y), PointF(x, y + h), color(top), color(bottom));
    br.SetWrapMode(WrapModeClamp);
    g.FillPath(&br, &path);
    LinearGradientBrush sheen(PointF(x, y), PointF(x, y + h), color(0x22FFFFFF), color(0x00FFFFFF));
    {
        Color cols[3] = {color(0x22FFFFFF), color(0x00FFFFFF), color(0x00FFFFFF)};
        REAL pos[3] = {0.f, 0.55f, 1.f};
        sheen.SetInterpolationColors(cols, pos, 3);
    }
    g.FillPath(&sheen, &path);
}

void glassRim(Graphics& g, GraphicsPath& path, float x, float y, float w, float h, int alphaTop, int alphaBottom,
              float width) {
    uint32_t c1 = ((uint32_t)std::clamp(alphaTop, 0, 255) << 24) | 0x00FFFFFF;
    uint32_t c2 = ((uint32_t)std::clamp(alphaBottom, 0, 255) << 24) | 0x00FFFFFF;
    LinearGradientBrush br(PointF(x, y), PointF(x + w, y + h), color(c1), color(c2));
    Pen pen(&br, width);
    pen.SetLineJoin(LineJoinRound);
    g.DrawPath(&pen, &path);
}

}  // namespace gfx
