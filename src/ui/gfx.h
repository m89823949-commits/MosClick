#pragma once

#include <windows.h>
#include <gdiplus.h>

#include <cstdint>
#include <memory>
#include <string>

// A 32-bit premultiplied DIB canvas that UpdateLayeredWindow can present directly.
class Canvas {
public:
    Canvas() = default;
    ~Canvas() { release(); }
    Canvas(const Canvas&) = delete;
    Canvas& operator=(const Canvas&) = delete;

    bool resize(int w, int h);
    int width() const { return w_; }
    int height() const { return h_; }
    bool valid() const { return gr_ != nullptr; }
    Gdiplus::Graphics& graphics() { return *gr_; }
    void clear();
    void present(HWND hwnd, int x, int y, BYTE alpha = 255);
    bool savePng(const std::wstring& path);

private:
    void release();
    HDC dc_ = nullptr;
    HBITMAP hbm_ = nullptr;
    void* bits_ = nullptr;
    HGDIOBJ old_ = nullptr;
    std::unique_ptr<Gdiplus::Bitmap> bmp_;
    std::unique_ptr<Gdiplus::Graphics> gr_;
    int w_ = 0, h_ = 0;
};

namespace gfx {

Gdiplus::Color color(uint32_t argb);
Gdiplus::Font* font(bool mono, float px, bool bold, bool italic);
float measure(Gdiplus::Graphics& g, const std::wstring& s, bool mono, float px, bool bold, bool italic);
void drawText(Gdiplus::Graphics& g, const std::wstring& s, bool mono, float px, bool bold, bool italic,
              float x, float y, uint32_t argb);

void roundPath(Gdiplus::GraphicsPath& out, float x, float y, float w, float h, float r);
void fillRound(Gdiplus::Graphics& g, float x, float y, float w, float h, float r, uint32_t argb);
void strokeRound(Gdiplus::Graphics& g, float x, float y, float w, float h, float r, uint32_t argb, float width);
void fillCircle(Gdiplus::Graphics& g, float cx, float cy, float r, uint32_t argb);
void strokeCircle(Gdiplus::Graphics& g, float cx, float cy, float r, uint32_t argb, float width);
void softShadow(Gdiplus::Graphics& g, float x, float y, float w, float h, float r, float spread, float alpha);
void logo(Gdiplus::Graphics& g, float cx, float cy, float size, float alpha = 1.f);

// Wavy glass silhouettes: capsule (pill) and rounded panel with animated top/bottom edges
// that bend toward the mouse cursor when it is nearby.
void wavyPillPath(Gdiplus::GraphicsPath& out, float x, float y, float w, float h, float t, float amp, float mouseX,
                  float mouseY, float mouseInfluence, float phase = 0.f);
void wavyPanelPath(Gdiplus::GraphicsPath& out, float x, float y, float w, float h, float r, float t, float amp,
                   float mouseX, float mouseY, float mouseInfluence, float phase = 0.f);
void glassFill(Gdiplus::Graphics& g, Gdiplus::GraphicsPath& path, float x, float y, float w, float h, uint32_t top,
               uint32_t bottom);
void glassRim(Gdiplus::Graphics& g, Gdiplus::GraphicsPath& path, float x, float y, float w, float h, int alphaTop,
              int alphaBottom, float width);

}  // namespace gfx
