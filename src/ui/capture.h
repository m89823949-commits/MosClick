#pragma once

#include <windows.h>
#include <gdiplus.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

struct ScreenGrab {
    int vx = 0, vy = 0, w = 0, h = 0;
    std::vector<uint8_t> bgra;  // w*h*4, BGRA
};

bool grabScreen(ScreenGrab& out);
bool cropBgra(const uint8_t* src, int srcW, int srcH, int x, int y, int w, int h, std::vector<uint8_t>& out);
bool encodePng(const uint8_t* bgra, int w, int h, std::vector<uint8_t>& out);

// Fullscreen selection overlay: shows a dimmed screenshot and lets the user drag a rectangle.
class CaptureOverlay {
public:
    std::function<void(std::vector<uint8_t>&& bgra, int w, int h)> onDone;
    std::function<void()> onCancel;

    bool start();
    void abort();
    void setDemoRect(int x1, int y1, int x2, int y2);
    ~CaptureOverlay();

private:
    bool createWindow();
    void compose();
    void present();
    void finishSelection();
    void cleanup();

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

    HWND hwnd_ = nullptr;
    int vx_ = 0, vy_ = 0, vw_ = 0, vh_ = 0;
    std::vector<uint8_t> dim_;   // dimmed base
    std::vector<uint8_t> bright_;
    std::vector<uint8_t> comp_;
    HDC dc_ = nullptr;
    HBITMAP hbm_ = nullptr;
    void* bits_ = nullptr;
    HGDIOBJ old_ = nullptr;
    std::unique_ptr<Gdiplus::Bitmap> bmp_;
    std::unique_ptr<Gdiplus::Graphics> gr_;

    bool selecting_ = false;
    bool hasRect_ = false;
    POINT start_{}, cur_{};
};
