#pragma once

#include <windows.h>

#include <functional>
#include <string>
#include <vector>

#include "../core/deepseek.h"
#include "gfx.h"
#include "webauth.h"

// First-run welcome flow (Welcome -> Added) and the compact accounts popup
// anchored under the pill (Accounts). Rendered as a wavy glass card on a
// per-pixel-alpha layered window.
class OnboardingWindow {
public:
    using DoneFn = std::function<void()>;
    using CancelFn = std::function<void()>;

    OnboardingWindow();
    ~OnboardingWindow();

    // firstRun: no accounts yet -> centered welcome flow. Otherwise a small popup
    // anchored at (anchorX, anchorY) in screen pixels (INT_MIN -> centered).
    bool open(HINSTANCE inst, DeepSeekAi* ds, WebAuth* auth, bool firstRun, DoneFn onDone, CancelFn onCancel,
              int anchorX = INT_MIN, int anchorY = INT_MIN);
    void close();
    bool saveShot(const std::wstring& path) { return canvas.savePng(path); }
    void startAddAccount();
    void showAddedState();
    void bringToFront();

    struct Rect {
        float x = 0, y = 0, w = 0, h = 0;
        bool has(float px, float py) const { return px >= x && py >= y && px <= x + w && py <= y + h; }
    };
    struct Hit {
        int id;
        Rect r;
    };

private:
    enum State { Welcome, Added, Accounts };
    static constexpr float kMargin = 26.f;

    static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT proc(HWND h, UINT msg, WPARAM wp, LPARAM lp);
    void layout();
    void render();
    void drawButton(Gdiplus::Graphics& g, const Rect& r, const std::wstring& label, int id, bool primary, float px,
                    float alpha);
    void onMouseMove(int x, int y);
    void onLButtonDown(int x, int y);
    void onLButtonUp(int x, int y);
    void onClick(int id);
    void onLoginDone(const std::string& id, const WebAuthResult& r);
    void handleClose();
    void relogin(int idx);
    int hitAt(float lx, float ly) const;
    void tick();

    HWND hwnd_ = nullptr;
    HINSTANCE inst_ = nullptr;
    DeepSeekAi* ds_ = nullptr;
    WebAuth* auth_ = nullptr;
    DoneFn onDone_;
    CancelFn onCancel_;
    State state_ = Welcome;
    bool popupMode_ = false;
    int anchorX_ = INT_MIN, anchorY_ = INT_MIN;
    int lastAdded_ = -1;
    int reloginIdx_ = -1;
    bool loggingIn_ = false;
    std::wstring notice_;
    bool noticeGreen_ = false;
    double noticeUntil_ = -1.0;
    std::vector<Hit> hits_;
    int hover_ = -1;
    int pressed_ = -1;
    double hv_[512] = {};
    double pv_[512] = {};
    float S_ = 1.f;
    int w_ = 0;
    int h_ = 0;
    int winX_ = 0, winY_ = 0;
    float cardW_ = 380.f, cardH_ = 410.f;
    float titleH_ = 44.f;
    double now_ = 0;
    double intro_ = 0.0;
    double checkT_ = 0.0;
    float mouseX_ = -9999.f, mouseY_ = -9999.f;
    bool mouseTrack_ = false;
    bool dirty_ = true;
    Canvas canvas;
    LARGE_INTEGER freq_{};
    LARGE_INTEGER last_{};
    bool tracking_ = false;
};
