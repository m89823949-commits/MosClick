#include <algorithm>
#include <cmath>
#include <vector>

#include "app.h"
#include "../core/strutil.h"
#include "gfx.h"
#include "theme.h"

using namespace Gdiplus;

namespace {

void strokePolyline(Graphics& g, const PointF* pts, int n, uint32_t col, float width) {
    Pen pen(gfx::color(col), width);
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    pen.SetLineJoin(LineJoinRound);
    g.DrawLines(&pen, pts, n);
}

void drawArrowUp(Graphics& g, float cx, float cy, float s, uint32_t col) {
    Pen pen(gfx::color(col), 2.3f * s);
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    pen.SetLineJoin(LineJoinRound);
    PointF stem[2] = {PointF(cx, cy + 5.6f * s), PointF(cx, cy - 5.4f * s)};
    g.DrawLines(&pen, stem, 2);
    PointF head[3] = {PointF(cx - 5.2f * s, cy - 0.2f * s), PointF(cx, cy - 5.6f * s),
                      PointF(cx + 5.2f * s, cy - 0.2f * s)};
    g.DrawLines(&pen, head, 3);
}

void drawCamera(Graphics& g, float cx, float cy, float s, uint32_t col) {
    Pen pen(gfx::color(col), 1.7f * s);
    pen.SetLineJoin(LineJoinRound);
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    GraphicsPath body;
    gfx::roundPath(body, cx - 7.6f * s, cy - 4.6f * s, 15.2f * s, 10.6f * s, 3.f * s);
    g.DrawPath(&pen, &body);
    PointF bump[4] = {PointF(cx - 3.4f * s, cy - 4.6f * s), PointF(cx - 2.2f * s, cy - 6.9f * s),
                      PointF(cx + 2.2f * s, cy - 6.9f * s), PointF(cx + 3.4f * s, cy - 4.6f * s)};
    g.DrawLines(&pen, bump, 4);
    g.DrawEllipse(&pen, cx - 2.9f * s, cy - 2.2f * s, 5.8f * s, 5.8f * s);
}

void drawMic(Graphics& g, float cx, float cy, float s, uint32_t col) {
    Pen pen(gfx::color(col), 1.7f * s);
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    pen.SetLineJoin(LineJoinRound);
    GraphicsPath cap;
    gfx::roundPath(cap, cx - 2.9f * s, cy - 7.6f * s, 5.8f * s, 10.6f * s, 2.9f * s);
    g.DrawPath(&pen, &cap);
    RectF arc(cx - 5.9f * s, cy - 3.6f * s, 11.8f * s, 11.8f * s);
    g.DrawArc(&pen, arc, 0.f, 180.f);
    PointF stem[2] = {PointF(cx, cy + 5.6f * s), PointF(cx, cy + 8.1f * s)};
    g.DrawLines(&pen, stem, 2);
    PointF foot[2] = {PointF(cx - 3.4f * s, cy + 8.1f * s), PointF(cx + 3.4f * s, cy + 8.1f * s)};
    g.DrawLines(&pen, foot, 2);
}

void drawStopSquare(Graphics& g, float cx, float cy, float s, uint32_t col) {
    gfx::fillRound(g, cx - 3.6f * s, cy - 3.6f * s, 7.2f * s, 7.2f * s, 1.8f * s, col);
}

void drawChevronUp(Graphics& g, float cx, float cy, float s, uint32_t col) {
    PointF pts[3] = {PointF(cx - 5.f * s, cy + 2.4f * s), PointF(cx, cy - 2.6f * s),
                     PointF(cx + 5.f * s, cy + 2.4f * s)};
    strokePolyline(g, pts, 3, col, 1.8f * s);
}

void drawCopy(Graphics& g, float cx, float cy, float s, uint32_t col) {
    Pen pen(gfx::color(col), 1.6f * s);
    pen.SetLineJoin(LineJoinRound);
    GraphicsPath back, front;
    gfx::roundPath(back, cx - 6.f * s, cy - 5.4f * s, 8.2f * s, 10.f * s, 2.2f * s);
    gfx::roundPath(front, cx - 2.2f * s, cy - 2.6f * s, 8.4f * s, 9.6f * s, 2.2f * s);
    g.DrawPath(&pen, &back);
    SolidBrush mask(gfx::color(theme::argb(255, 0x0A, 0x0A, 0x0D)));
    g.FillPath(&mask, &front);
    g.DrawPath(&pen, &front);
}

void drawPlus(Graphics& g, float cx, float cy, float s, uint32_t col) {
    Pen pen(gfx::color(col), 1.8f * s);
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    PointF v[2] = {PointF(cx, cy - 5.4f * s), PointF(cx, cy + 5.4f * s)};
    PointF h[2] = {PointF(cx - 5.4f * s, cy), PointF(cx + 5.4f * s, cy)};
    g.DrawLines(&pen, v, 2);
    g.DrawLines(&pen, h, 2);
}

void drawCross(Graphics& g, float cx, float cy, float s, uint32_t col, float w) {
    PointF a[2] = {PointF(cx - 3.2f * s, cy - 3.2f * s), PointF(cx + 3.2f * s, cy + 3.2f * s)};
    PointF b[2] = {PointF(cx + 3.2f * s, cy - 3.2f * s), PointF(cx - 3.2f * s, cy + 3.2f * s)};
    strokePolyline(g, a, 2, col, w);
    strokePolyline(g, b, 2, col, w);
}

void drawWavyHairline(Graphics& g, float x, float y, float w, float amp, float t, float phase, int alpha,
                      float width) {
    const int segs = 48;
    std::vector<PointF> pts;
    pts.reserve(segs + 1);
    for (int i = 0; i <= segs; ++i) {
        float u = (float)i / (float)segs;
        float px = x + w * u;
        float py = y + amp * sinf(u * 6.2831853f * 1.7f + t * 1.3f + phase) * sinf(3.14159265f * u);
        pts.push_back(PointF(px, py));
    }
    LinearGradientBrush br(PointF(x, y), PointF(x + w, y), gfx::color(0x00FFFFFF), gfx::color(0x00FFFFFF));
    Color cols[3] = {gfx::color(0x00FFFFFF), gfx::color(((uint32_t)alpha << 24) | 0xFFFFFF), gfx::color(0x00FFFFFF)};
    REAL pos[3] = {0.f, 0.5f, 1.f};
    br.SetInterpolationColors(cols, pos, 3);
    Pen pen(&br, width);
    pen.SetLineJoin(LineJoinRound);
    g.DrawLines(&pen, pts.data(), segs + 1);
}

// A filled water wave: sine + two harmonics so the surface feels organic.
void drawWave(Graphics& g, float x0, float x1, float bottomY, float baseY, float amp, float waveLen,
              float phase, uint32_t color, int crestAlpha) {
    const float k2pi = 6.2831853f;
    float step = 3.f;
    int n = (int)std::ceil((x1 - x0) / step) + 1;
    std::vector<PointF> pts;
    pts.reserve((size_t)n + 2);
    auto yAt = [&](float x) {
        float k = (x - x0) / waveLen * k2pi;
        return baseY + amp * sinf(k + phase) + amp * 0.42f * sinf(k * 1.9f - phase * 1.3f) +
               amp * 0.18f * sinf(k * 3.1f + phase * 0.7f);
    };
    for (int i = 0; i < n; ++i) {
        float x = x0 + i * step;
        pts.push_back(PointF(x, yAt(x)));
    }
    {
        std::vector<PointF> poly = pts;
        poly.push_back(PointF(x1, bottomY));
        poly.push_back(PointF(x0, bottomY));
        GraphicsPath p;
        p.AddLines(poly.data(), (INT)poly.size());
        p.CloseFigure();
        SolidBrush b(gfx::color(color));
        g.FillPath(&b, &p);
    }
    if (crestAlpha > 0) {
        Pen pen(gfx::color(theme::argb((uint8_t)crestAlpha, 255, 255, 255)), 1.f);
        pen.SetStartCap(LineCapRound);
        pen.SetEndCap(LineCapRound);
        g.DrawLines(&pen, pts.data(), (INT)pts.size());
    }
}

void drawOps(Graphics& g, const AnswerLayout& L, float ox, float oy, float S) {
    for (const auto& r : L.rects) {
        if (r.fill) gfx::fillRound(g, ox + r.x * S, oy + r.y * S, r.w * S, r.h * S, r.r * S, r.fill);
        if (r.stroke)
            gfx::strokeRound(g, ox + r.x * S, oy + r.y * S, r.w * S, r.h * S, r.r * S, r.stroke, r.strokeW * S);
    }
    for (const auto& t : L.texts) {
        float x = ox + t.x * S, y = oy + t.y * S, px = t.px * S;
        gfx::drawText(g, t.text, t.mono, px, (t.flags & F_BOLD) != 0, (t.flags & F_ITALIC) != 0, x, y, t.color);
        if (t.flags & F_LINK) {
            Pen pen(gfx::color(theme::argb(150, 255, 255, 255)), 1.f * S);
            g.DrawLine(&pen, x, y + px * 1.28f, x + t.w * S, y + px * 1.28f);
        }
        if (t.flags & F_STRIKE) {
            Pen pen(gfx::color(t.color), 1.f * S);
            g.DrawLine(&pen, x, y + px * 0.68f, x + t.w * S, y + px * 0.68f);
        }
    }
}

std::wstring ellipsize(Graphics& g, const std::wstring& s, bool mono, float px, bool bold, bool italic,
                       float maxW, float S) {
    if (gfx::measure(g, s, mono, px * S, bold, italic) / S <= maxW) return s;
    std::wstring ell = L"…";
    size_t lo = 0, hi = s.size();
    while (lo < hi) {
        size_t mid = (lo + hi + 1) / 2;
        std::wstring cand = s.substr(0, mid) + ell;
        if (gfx::measure(g, cand, mono, px * S, bold, italic) / S <= maxW)
            lo = mid;
        else
            hi = mid - 1;
    }
    return s.substr(0, lo) + ell;
}

float easeOutCubic(double p) {
    double q = 1.0 - p;
    return (float)(1.0 - q * q * q);
}

}  // namespace

// ------------------------------------------------------------------ measurer

MeasureFn App::measurer() {
    return [this](const std::wstring& s, bool mono, float px, bool bold, bool italic) -> float {
        if (!canvas.valid()) canvas.resize(winW, winH);
        return gfx::measure(canvas.graphics(), s, mono, px * S, bold, italic) / S;
    };
}

// ------------------------------------------------------------------ answer cache

void App::ensureContentCache() {
    if (cacheValid) return;
    cacheValid = true;
    cacheW = cacheH = 0;
    contentCache.reset();
    if (status != Phase::Done && status != Phase::Error) return;
    float wl = (status == Phase::Error) ? (kContentW - contentOffsetX) : kContentW;
    int w = (int)ceilf(wl * S);
    int h = (int)ceilf(answerHeight * S) + 2;
    if (w <= 0 || h <= 0) return;
    contentCache = std::make_unique<Bitmap>(w, h, PixelFormat32bppPARGB);
    if (contentCache->GetLastStatus() != Ok) {
        contentCache.reset();
        return;
    }
    Graphics g(contentCache.get());
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    g.SetTextRenderingHint(TextRenderingHintAntiAlias);
    g.Clear(Color(0, 0, 0, 0));
    drawOps(g, answerLayout, 0, 0, S);
    cacheW = w;
    cacheH = h;
}

// ------------------------------------------------------------------ pill

void App::paintPill(Graphics& g) {
    auto P = [this](float v) { return v * S; };
    float px0 = P(kPillX), py0 = P(kPillY), pw = P(kPillW), ph = P(kPillH), rad = ph / 2.f;
    float cy = py0 + ph / 2.f;

    bool busy = status == Phase::Thinking;

    // ---- wavy glass silhouette
    float amp = P(busy ? 2.7f : 2.1f);
    float wt = (float)waveTime;
    float mInf = mouseTrack ? 1.f : 0.f;
    GraphicsPath pillPath;
    gfx::wavyPillPath(pillPath, px0, py0, pw, ph, wt, amp, P(mouseLX), P(mouseLY), mInf, 0.f);
    gfx::softShadow(g, px0 - P(2), py0 - P(2), pw + P(4), ph + P(4), rad, P(11), 0.62f);
    gfx::glassFill(g, pillPath, px0, py0, pw, ph, theme::argb(244, 0x1E, 0x1E, 0x24),
                   theme::argb(246, 0x08, 0x08, 0x0A));
    gfx::glassRim(g, pillPath, px0, py0, pw, ph, 205, 34, P(1.25f));
    if (busy) {
        float sweep = (float)(0.5 + 0.5 * sin(thinking * 2.6));
        gfx::glassRim(g, pillPath, px0, py0, pw, ph, (int)(90 + 120 * sweep), (int)(40 + 60 * sweep), P(1.7f));
    }

    // ---- water waves inside the pill silhouette
    {
        GraphicsState ws = g.Save();
        g.SetClip(&pillPath);
        float speed = busy ? 1.75f : 1.f;
        float ampK = busy ? 1.45f : 1.f;
        float t = (float)waveTime * speed;
        float bottom = py0 + ph + P(4);
        drawWave(g, px0 - P(6), px0 + pw + P(6), bottom, py0 + ph * 0.58f, ph * 0.17f * ampK, P(176), t * 0.85f,
                 theme::argb((int)(busy ? 16 : 11), 255, 255, 255), busy ? 44 : 26);
        drawWave(g, px0 - P(6), px0 + pw + P(6), bottom, py0 + ph * 0.70f, ph * 0.14f * ampK, P(140),
                 -t * 1.25f + 1.7f, theme::argb((int)(busy ? 13 : 9), 255, 255, 255), 0);
        drawWave(g, px0 - P(6), px0 + pw + P(6), bottom, py0 + ph * 0.82f, ph * 0.11f * ampK, P(112),
                 t * 1.65f + 3.1f, theme::argb((int)(busy ? 12 : 9), 255, 255, 255), 0);
        g.Restore(ws);
    }

    // ---- MosClick whale logo
    float gx = px0 + P(20);
    if (recording) {
        float pulse = (float)(0.5 + 0.5 * sin(now * 7.0));
        gfx::fillCircle(g, gx, cy, P(5.2f) + P(2.2f) * pulse, theme::argb((int)(40 + 40 * pulse), 255, 74, 74));
        gfx::fillCircle(g, gx, cy, P(3.6f), theme::argb(255, 255, 74, 74));
    } else {
        if (busy) {
            float pulse = (float)(0.5 + 0.5 * sin(thinking * 3.4));
            gfx::fillCircle(g, gx, cy, P(11) + P(4) * pulse, theme::argb((int)(26 + 30 * pulse), 0x8F, 0xA6, 0xFF));
        }
        double hw = hv[HWhale];
        if (busy) {
            Pen ring(gfx::color(theme::argb(235, 255, 255, 255)), P(1.5));
            ring.SetStartCap(LineCapRound);
            ring.SetEndCap(LineCapRound);
            float rr = P(15.5f);
            float a0 = (float)fmod(thinking * 220.0, 360.0);
            g.DrawArc(&ring, gx - rr, cy - rr, rr * 2, rr * 2, a0, 84.f);
            g.DrawArc(&ring, gx - rr, cy - rr, rr * 2, rr * 2, a0 + 180.f, 84.f);
        }
        gfx::logo(g, gx, cy, P(27.f) * (1.f + 0.05f * (float)hw), 1.f);
        float dx = gx + P(9.5f), dy = cy + P(9.5f);
        gfx::fillCircle(g, dx, dy, P(3.6f), theme::argb(255, 0x0B, 0x0B, 0x0E));
        gfx::fillCircle(g, dx, dy, P(2.4f),
                        busy ? theme::argb(255, 0xFF, 0xB8, 0x4D) : theme::argb(255, 0x8F, 0xA6, 0xFF));
    }
    {
        float lx = px0 + P(36.5f);
        LinearGradientBrush dv(PointF(lx, cy - P(9)), PointF(lx, cy + P(9)), gfx::color(0x00FFFFFF),
                               gfx::color(0x00FFFFFF));
        Color cols[3] = {gfx::color(0x00FFFFFF), gfx::color(0x38FFFFFF), gfx::color(0x00FFFFFF)};
        REAL pos[3] = {0.f, 0.5f, 1.f};
        dv.SetInterpolationColors(cols, pos, 3);
        Pen dp(&dv, P(1.f));
        g.DrawLine(&dp, lx, cy - P(9), lx, cy + P(9));
    }

    if (recording) {
        // ---- live waveform of the microphone
        float secs = (float)(now - recStart);
        float timerW = P(34);
        float x0 = P(rInput.x);
        float availW = P(rInput.w) - timerW;
        const float step = P(5.2f), barW = P(3.f);
        int nBars = std::max(1, (int)floorf((availW - P(2)) / step));
        GraphicsState rs = g.Save();
        g.SetClip(RectF(x0 - P(2), py0 + P(4), P(rInput.w) + P(6), ph - P(8)));
        for (int i = 0; i < nBars; ++i) {
            float lvl = 0.05f;
            size_t idx = recBars.size() >= (size_t)(nBars - i) ? recBars.size() - (size_t)(nBars - i) : 0;
            if (!recBars.empty() && recBars.size() >= (size_t)(nBars - i)) lvl = recBars[idx];
            float age = (float)(nBars - i) / (float)nBars;
            float h = P(3.f) + lvl * P(24.f) * (1.f - 0.35f * age);
            float bx = x0 + P(2) + i * step;
            int alpha = (int)(120 + 130 * std::min(1.f, lvl * 1.2f));
            gfx::fillRound(g, bx, cy - h / 2.f, barW, h, P(1.5f), theme::argb(alpha, 255, 255, 255));
        }
        g.Restore(rs);
        // timer: elapsed / 0:25
        wchar_t buf[32];
        swprintf(buf, 32, L"0:%02d", std::min(59, (int)secs));
        float tpx = P(12.f);
        float tw = gfx::measure(g, buf, false, tpx, false, false);
        bool late = secs > 20.f;
        uint32_t tcol = late ? theme::argb(255, 255, 110, 110) : theme::argb(220, 0xA8, 0xA8, 0xB2);
        gfx::drawText(g, buf, false, tpx, false, false, x0 + P(rInput.w) - tw - P(4), cy - tpx * 0.68f, tcol);
    } else {
    // ---- input text
    const float textPx = 13.f;
    float textPxS = P(textPx);
    float avail = P(rInput.w) - P(4);
    float totalW = gfx::measure(g, input, false, textPxS, false, false);
    size_t prefixLen = std::min(caret, input.size());
    float caretW = gfx::measure(g, input.substr(0, prefixLen), false, textPxS, false, false);
    float scrollPx = P((float)inputScroll);
    if (caretW - scrollPx > avail - P(5)) scrollPx = caretW - avail + P(5);
    if (caretW - scrollPx < 0) scrollPx = caretW;
    scrollPx = std::max(0.f, std::min(scrollPx, std::max(0.f, totalW - avail)));
    inputScroll = scrollPx / S;
    {
        GraphicsState st = g.Save();
        g.SetClip(RectF(P(rInput.x) - P(4), py0 + P(4), P(rInput.w) + P(10), ph - P(8)));
        float tx = P(rInput.x) - scrollPx;
        float ty = cy - textPxS * 0.68f;
        if (input.empty()) {
            gfx::drawText(g, recognizing ? L"Распознаю речь…" : L"Ask Click…", false, textPxS, false, false, tx, ty,
                          theme::argb(255, 0x7C, 0x7C, 0x85));
        } else {
            if (hasSelection()) {
                size_t a, b;
                selectionRange(a, b);
                float x1 = gfx::measure(g, input.substr(0, a), false, textPxS, false, false);
                float x2 = gfx::measure(g, input.substr(0, b), false, textPxS, false, false);
                gfx::fillRound(g, tx + x1, cy - P(10.5f), x2 - x1, P(21), P(4), theme::argb(84, 255, 255, 255));
            }
            gfx::drawText(g, input, false, textPxS, false, false, tx, ty, theme::kText);
        }
        if (!busy && GetForegroundWindow() == hwnd && fmod(now, 1.06) < 0.62) {
            float cx0 = P(rInput.x) + caretW - scrollPx;
            gfx::fillRound(g, cx0, cy - P(10.f), P(2.f), P(20), P(1.f), 0xFFFFFFFF);
        }
        g.Restore(st);
    }
    }

    // ---- microphone button
    {
        float mcx = (rMic.x + rMic.w / 2.f) * S, mcy = (rMic.y + rMic.h / 2.f) * S;
        double hvv = hv[HMic];
        if (recording) {
            gfx::fillCircle(g, mcx, mcy, P(13.5f), theme::argb(46, 255, 74, 74));
            gfx::strokeCircle(g, mcx, mcy, P(13.5f), theme::argb(150, 255, 96, 96), P(1.2f));
            drawStopSquare(g, mcx, mcy, P(0.95f), theme::argb(255, 255, 96, 96));
        } else if (recognizing) {
            float a0 = (float)fmod(now * 250.0, 360.0);
            Pen pen(gfx::color(theme::argb(235, 255, 255, 255)), P(1.7f));
            pen.SetStartCap(LineCapRound);
            pen.SetEndCap(LineCapRound);
            float ar = P(6.2f);
            g.DrawArc(&pen, mcx - ar, mcy - ar, ar * 2, ar * 2, a0, 96.f);
            g.DrawArc(&pen, mcx - ar, mcy - ar, ar * 2, ar * 2, a0 + 180.f, 96.f);
        } else {
            gfx::fillCircle(g, mcx, mcy, P(13.5f), theme::argb((int)(18 + 30 * hvv), 255, 255, 255));
            gfx::strokeCircle(g, mcx, mcy, P(13.5f), theme::argb((int)(52 + 80 * hvv), 255, 255, 255), P(1.f));
            drawMic(g, mcx, mcy, P(0.86f), theme::argb((int)(200 + 55 * hvv), 255, 255, 255));
        }
    }

    // ---- camera button
    {
        float ccx = (rCam.x + rCam.w / 2.f) * S, ccy = (rCam.y + rCam.h / 2.f) * S;
        double hvv = hv[HCam];
        gfx::fillCircle(g, ccx, ccy, P(13.5f), theme::argb((int)(18 + 30 * hvv), 255, 255, 255));
        gfx::strokeCircle(g, ccx, ccy, P(13.5f), theme::argb((int)(52 + 80 * hvv), 255, 255, 255), P(1.f));
        drawCamera(g, ccx, ccy, P(0.86f), theme::argb((int)(200 + 55 * hvv), 255, 255, 255));
    }

    // ---- photo chip
    if (hasPhoto && thumbBmp) {
        float chipX = rChip.x * S, chipY = rChip.y * S, cs = rChip.w * S;
        GraphicsPath clip;
        gfx::roundPath(clip, chipX, chipY, cs, cs, P(8));
        GraphicsState st = g.Save();
        g.SetClip(&clip);
        g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
        float side = (float)std::min(thumbW, thumbH);
        float sx = (thumbW - side) / 2.f, sy = (thumbH - side) / 2.f;
        g.DrawImage(thumbBmp.get(), RectF(chipX, chipY, cs, cs), sx, sy, side, side, UnitPixel);
        g.Restore(st);
        gfx::strokeRound(g, chipX, chipY, cs, cs, P(8), theme::argb(90, 255, 255, 255), P(1.1f));
        float bx = (rChipX.x + rChipX.w / 2.f) * S, by = (rChipX.y + rChipX.h / 2.f) * S;
        double hb = std::max(hv[HChip], hv[HChipX]);
        gfx::fillCircle(g, bx, by, P(7.2f), theme::argb(255, 0x0B, 0x0B, 0x0D));
        gfx::strokeCircle(g, bx, by, P(6.8f), theme::argb((int)(110 + 130 * hb), 255, 255, 255), P(1.1f));
        drawCross(g, bx, by, P(0.78f), 0xFFFFFFFF, P(1.5f));
    }

    // ---- send button
    {
        float scx = (rSend.x + rSend.w / 2.f) * S, scy = (rSend.y + rSend.h / 2.f) * S;
        float rr = P(15.5f);
        bool en = sendEnabled();
        double hvv = hv[HSend];
        double pvv = pv[HSend];
        float scale = 1.f - 0.06f * (float)pvv + 0.03f * (float)hvv;
        float r2 = rr * scale;
        if (en && hvv > 0.01)
            gfx::fillCircle(g, scx, scy, r2 + P(4.5f * (float)hvv), theme::argb((int)(38 * hvv), 255, 255, 255));
        if (busy) {
            gfx::fillCircle(g, scx, scy, r2, theme::argb(255, 0x1B, 0x1B, 0x1F));
            float a0 = (float)fmod(thinking * 250.0, 360.0);
            Pen pen(gfx::color(0xFFFFFFFF), P(1.9f));
            pen.SetStartCap(LineCapRound);
            pen.SetEndCap(LineCapRound);
            float ar = P(6.8f);
            g.DrawArc(&pen, scx - ar, scy - ar, ar * 2, ar * 2, a0, 96.f);
            g.DrawArc(&pen, scx - ar, scy - ar, ar * 2, ar * 2, a0 + 180.f, 96.f);
        } else if (en) {
            uint8_t tone = (uint8_t)(255 - 14 * hvv);
            gfx::fillCircle(g, scx, scy, r2, theme::argb(255, tone, tone, tone));
            gfx::strokeCircle(g, scx, scy, r2, theme::argb(90, 255, 255, 255), P(1.2f));
            drawArrowUp(g, scx, scy, P(0.88f), theme::argb(255, 0x0A, 0x0A, 0x0C));
        } else {
            gfx::fillCircle(g, scx, scy, r2, theme::argb(255, 0x1E, 0x1E, 0x22));
            gfx::strokeCircle(g, scx, scy, r2, theme::argb(60, 255, 255, 255), P(1.1f));
            drawArrowUp(g, scx, scy, P(0.88f), theme::argb(130, 255, 255, 255));
        }
    }
}

// ------------------------------------------------------------------ panel

void App::paintPanel(Graphics& g, float panelHLogic) {
    auto P = [this](float v) { return v * S; };
    float px0 = P(kPanelX), py0 = P(panelY()), pw = P(kPanelW), ph = P(panelHLogic), rad = P(kPanelR);
    if (ph <= 1.f) return;

    float amp = P(2.4f);
    float wt = (float)waveTime;
    float mInf = mouseTrack ? 1.f : 0.f;
    GraphicsPath panelPath;
    gfx::wavyPanelPath(panelPath, px0, py0, pw, ph, rad, wt, amp, P(mouseLX), P(mouseLY), mInf, 1.3f);
    gfx::softShadow(g, px0 - P(2), py0 - P(2), pw + P(4), ph + P(4), rad, P(13), 0.58f);
    gfx::glassFill(g, panelPath, px0, py0, pw, ph, theme::argb(246, 0x1A, 0x1A, 0x20),
                   theme::argb(248, 0x07, 0x07, 0x09));
    gfx::glassRim(g, panelPath, px0, py0, pw, ph, 195, 34, P(1.25f));

    GraphicsState outer = g.Save();
    g.SetClip(&panelPath);

    // ---- header
    float headerCy = py0 + P(kHeaderH / 2.f);
    {
        float hx = px0 + P(kPadX + 8.f);
        gfx::logo(g, hx, headerCy, P(24.f), 1.f);
    }
    float qPx = P(13.3f);
    float qx = px0 + P(kPadX + 24.f), qy = headerCy - P(13.3f) * 0.68f;
    std::wstring qText = L"Chat MosClick";
    gfx::drawText(g, qText, false, qPx, true, false, qx, qy, theme::kText);
    auto hbtn = [&](const Rect& r, double h, double pr, int kind) {
        float cx = (r.x + r.w / 2) * S, cy = (r.y + r.h / 2) * S;
        float rr = P(13);
        gfx::fillCircle(g, cx, cy, rr, theme::argb((int)(16 + 34 * h * (1.0 - 0.4 * pr)), 255, 255, 255));
        gfx::strokeCircle(g, cx, cy, rr, theme::argb((int)(44 + 80 * h), 255, 255, 255), P(1.f));
        uint32_t col = theme::argb((int)(180 + 75 * h), 255, 255, 255);
        if (kind == 0)
            drawPlus(g, cx, cy, P(0.86f), col);
        else
            drawCopy(g, cx, cy, P(0.82f), col);
    };
    hbtn(rNew, hv[HNew], pv[HNew], 0);
    hbtn(rCopy, hv[HCopy], pv[HCopy], 1);

    drawWavyHairline(g, px0 + P(kPadX - 2), py0 + P(kHeaderH), pw - P(2 * (kPadX - 2)), P(1.1f), wt, 0.f, 30,
                     P(1.1f));

    // ---- content
    float viewTopL = panelY() + kHeaderH + 10.f;
    float viewHL = panelTargetH - kHeaderH - 10.f - kFooterH;
    float contentXL = kPanelX + kPadX;
    float viewTop = P(viewTopL);
    float viewH = P(viewHL);

    GraphicsState cst = g.Save();
    g.SetClip(RectF(P(contentXL - 2), viewTop, P(kContentW + 8), viewH));
    if (status == Phase::Thinking) {
        float cx = px0 + pw / 2.f, cy = viewTop + P(16);
        for (int i = 0; i < 3; ++i) {
            double phase = thinking * 5.2 - i * 0.7;
            double p = 0.5 + 0.5 * sin(phase);
            float r = P(2.3f + 1.3f * (float)p);
            gfx::fillCircle(g, cx + P((i - 1) * 12.5f), cy, r, theme::argb((int)(80 + 175 * p), 255, 255, 255));
        }
        std::wstring label = L"DeepSeek думает…";
        float lpx = P(10.5f);
        float lw = gfx::measure(g, label, false, lpx, false, false);
        gfx::drawText(g, label, false, lpx, false, false, cx - lw / 2.f, viewTop + P(30), theme::kTextMuted);
    } else if (status == Phase::Error) {
        float ix = P(contentXL + 7), iy = viewTop + P(11);
        gfx::strokeCircle(g, ix, iy, P(7.2f), theme::argb(230, 255, 255, 255), P(1.4f));
        std::wstring bang = L"!";
        float bw = gfx::measure(g, bang, false, P(10.5f), true, false);
        gfx::drawText(g, bang, false, P(10.5f), true, false, ix - bw / 2.f, iy - P(7.4f), 0xFFFFFFFF);
        ensureContentCache();
        if (contentCache) {
            g.SetInterpolationMode(InterpolationModeNearestNeighbor);
            g.DrawImage(contentCache.get(), RectF(P(contentXL + contentOffsetX), viewTop - P((float)scroll),
                                                  (float)cacheW, (float)cacheH));
        }
    } else if (status == Phase::Done) {
        ensureContentCache();
        if (contentCache) {
            g.SetInterpolationMode(InterpolationModeNearestNeighbor);
            float destY = viewTop - P((float)scroll);
            if (reveal < 1.0) {
                float rev = easeOutCubic(reveal);
                g.SetClip(RectF(P(contentXL - 2), viewTop - 2, P(kContentW + 8), std::max(1.f, viewH * rev + P(6))),
                          CombineModeIntersect);
            }
            g.DrawImage(contentCache.get(), RectF(P(contentXL), destY, (float)cacheW, (float)cacheH));
        }
    }
    g.Restore(cst);

    // soft fades at the edges of the scrollable answer
    if (viewH > 4.f) {
        float fadeH = P(15);
        float fx = P(contentXL - 2), fw = P(kContentW + 8);
        auto fadeEdge = [&](float y0, bool top) {
            if (y0 < viewTop - 0.5f || y0 + fadeH > viewTop + viewH + 0.5f) return;
            GraphicsState fs = g.Save();
            g.SetClip(RectF(fx, y0, fw, fadeH), CombineModeIntersect);
            uint32_t solid = theme::argb(250, 0x07, 0x07, 0x09), clear = theme::argb(0, 0x07, 0x07, 0x09);
            LinearGradientBrush br(PointF(0, y0), PointF(0, y0 + fadeH), gfx::color(top ? solid : clear),
                                   gfx::color(top ? clear : solid));
            g.FillRectangle(&br, fx, y0, fw, fadeH);
            g.Restore(fs);
        };
        if (scroll > 0.5f) fadeEdge(viewTop, true);
        if ((maxScroll > 0.5f && scroll < maxScroll - 0.5f) || streaming) fadeEdge(viewTop + viewH - fadeH, false);
    }

    // scrollbar
    if (maxScroll > 0.5f && viewH > 1.f) {
        float trackX = px0 + pw - P(9), trackW = P(4), trackY = viewTop, trackH = viewH;
        gfx::fillRound(g, trackX, trackY, trackW, trackH, P(2), theme::argb(14, 255, 255, 255));
        float thumbH = std::max(P(22), trackH * (viewH / std::max(1.f, P(answerHeight))));
        float thumbY = trackY + (trackH - thumbH) * (maxScroll > 0 ? (float)(scroll / maxScroll) : 0.f);
        int thumbA = scrollDrag ? 150 : (hv[HCollapse] > 0.5 ? 108 : 64);
        gfx::fillRound(g, trackX, thumbY, trackW, thumbH, P(2), theme::argb(thumbA, 255, 255, 255));
    }

    // ---- footer: collapse control at the bottom of the answer
    {
        float footTop = py0 + ph - P(kFooterH);
        drawWavyHairline(g, px0 + P(kPadX + 10), footTop, pw - P(2 * (kPadX + 10)), P(1.0f), wt, 2.2f, 22, P(1.1f));
        float cx = (rCollapse.x + rCollapse.w / 2.f) * S, cy = (rCollapse.y + rCollapse.h / 2.f) * S;
        float h = (float)hv[HCollapse], pr = (float)pv[HCollapse];
        float bw = P(rCollapse.w), bh = P(rCollapse.h);
        float bx = cx - bw / 2.f, by = cy - bh / 2.f;
        gfx::fillRound(g, bx, by, bw, bh, bh / 2.f, theme::argb((int)(26 + 30 * h), 255, 255, 255));
        gfx::strokeRound(g, bx, by, bw, bh, bh / 2.f, theme::argb((int)(74 + 90 * h), 255, 255, 255), P(1.1f));
        drawChevronUp(g, cx, cy + P(0.4f), P(0.74f) * (1.f - 0.08f * pr),
                      theme::argb((int)(185 + 70 * h), 255, 255, 255));
    }

    // toast
    if (toastUntil > now && !toastText.empty()) {
        float tw = gfx::measure(g, toastText, false, P(11.f), false, false);
        float bw = tw + P(20), bh = P(24);
        float bx = px0 + pw / 2.f - bw / 2.f;
        float by = py0 + ph - P(kFooterH) - bh - P(2);
        gfx::fillRound(g, bx, by, bw, bh, bh / 2.f, theme::argb(242, 0x1C, 0x1C, 0x20));
        gfx::strokeRound(g, bx, by, bw, bh, bh / 2.f, theme::argb(40, 255, 255, 255), P(1));
        gfx::drawText(g, toastText, false, P(11.f), false, false, bx + P(10), by + P(4.4f), 0xFFFFFFFF);
    }

    g.Restore(outer);
}

void App::paintCollapsedBar(Graphics& g) {
    auto P = [this](float v) { return v * S; };
    float x = P(kPanelX), y = P(kPillY + kPillH + 6.f), w = P(kPanelW), h = P(30.f);
    float rad = h / 2.f;
    float hvE = (float)hv[HExpand], pvE = (float)pv[HExpand];
    float hvX = (float)hv[HExpandClose];
    GraphicsPath barPath;
    gfx::wavyPillPath(barPath, x, y, w, h, (float)waveTime, P(1.7f), P(mouseLX), P(mouseLY),
                      mouseTrack ? 1.f : 0.f, 2.4f);
    gfx::softShadow(g, x - P(2), y - P(2), w + P(4), h + P(4), rad, P(8), 0.45f);
    gfx::glassFill(g, barPath, x, y, w, h, theme::argb(244, 0x1C, 0x1C, 0x22), theme::argb(246, 0x08, 0x08, 0x0A));
    gfx::glassRim(g, barPath, x, y, w, h, (int)(185 + 40 * hvE), 34, P(1.15f));
    float cy = y + h / 2.f;
    gfx::logo(g, x + P(17.f), cy, P(19.f), 1.f);
    std::wstring label = L"Ответ DeepSeek";
    if (!answerPlain.empty()) {
        size_t nl = answerPlain.find_first_of(L"\r\n");
        std::wstring first = answerPlain.substr(0, nl == std::wstring::npos ? answerPlain.size() : nl);
        if (!first.empty()) label = first;
    }
    float maxW = w - P(17.f + 14.f + 22.f + 30.f + 14.f);
    std::wstring shown = ellipsize(g, label, false, 12.f, false, false, maxW / S, S);
    gfx::drawText(g, shown, false, P(12.f), false, false, x + P(31.f), cy - P(12.f) * 0.68f,
                  theme::argb((int)(200 + 40 * hvE), 0xEB, 0xEB, 0xEE));
    // chevron down (expand)
    float ccx = x + w - P(44.f);
    PointF pts[3] = {PointF(ccx - P(4.6f), cy - P(2.2f)), PointF(ccx, cy + P(2.4f)),
                     PointF(ccx + P(4.6f), cy - P(2.2f))};
    Pen pen(gfx::color(theme::argb((int)(170 + 85 * hvE), 255, 255, 255)), P(1.7f));
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    pen.SetLineJoin(LineJoinRound);
    g.DrawLines(&pen, pts, 3);
    // small cross (dismiss the answer completely)
    float xcx = x + w - P(17.f);
    if (hvX > 0.01f) gfx::fillCircle(g, xcx, cy, P(10.f), theme::argb((int)(34 * hvX), 255, 255, 255));
    uint32_t xcol = theme::argb((int)(150 + 100 * hvX), 255, 255, 255);
    Pen xp(gfx::color(xcol), P(1.5f));
    xp.SetStartCap(LineCapRound);
    xp.SetEndCap(LineCapRound);
    g.DrawLine(&xp, xcx - P(3.6f), cy - P(3.6f), xcx + P(3.6f), cy + P(3.6f));
    g.DrawLine(&xp, xcx + P(3.6f), cy - P(3.6f), xcx - P(3.6f), cy + P(3.6f));
}

static void drawToastPill(Graphics& g, float cx, float y, const std::wstring& text, float S) {
    auto P = [S](float v) { return v * S; };
    float tw = gfx::measure(g, text, false, P(11.f), false, false);
    float bw = tw + P(20), bh = P(24);
    float bx = cx - bw / 2.f;
    gfx::fillRound(g, bx, y, bw, bh, bh / 2.f, theme::argb(242, 0x1C, 0x1C, 0x20));
    gfx::strokeRound(g, bx, y, bw, bh, bh / 2.f, theme::argb(40, 255, 255, 255), P(1));
    gfx::drawText(g, text, false, P(11.f), false, false, bx + P(10), y + P(4.4f), 0xFFFFFFFF);
}

// ------------------------------------------------------------------ frame

void App::render() {
    float prevS = S;
    updateGeometry();
    if (S != prevS) cacheValid = false;
    if (winW <= 0 || winH <= 0) return;
    if (!canvas.resize(winW, winH)) return;
    canvas.clear();
    Graphics& g = canvas.graphics();
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    g.SetTextRenderingHint(TextRenderingHintAntiAlias);
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);

    buildHitRects();
    g.SetInterpolationMode(InterpolationModeNearestNeighbor);
    float ph = (float)panelH;
    if (ph > 0.6f && panelTargetH > 0.6f) {
        paintPanel(g, ph);
    }
    paintPill(g);
    bool bar = ph <= 0.6f && collapsedBarVisible();
    if (bar) paintCollapsedBar(g);
    if (ph <= 0.6f && toastUntil > now && !toastText.empty()) {
        float ty = (kPillY + kPillH + 6.f) + (bar ? 34.f : 0.f);
        drawToastPill(g, (kPanelX + kPanelW / 2.f) * S, ty * S, toastText, S);
    }

    int destY = winY - (int)lroundf((float)appear * 12.f * S);
    BYTE alpha = (BYTE)std::max(0, std::min(255, (int)lroundf(255.f * (1.f - (float)appear))));
    if (alpha < 4) alpha = 4;
    canvas.present(hwnd, winX, destY, alpha);
}
