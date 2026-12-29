#pragma once

#include <windows.h>
#include <gdiplus.h>

#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "../core/deepseek.h"
#include "../core/updater.h"
#include "../core/recorder.h"
#include "../core/http.h"
#include "capture.h"
#include "gfx.h"
#include "layout_text.h"
#include "onboarding.h"
#include "webauth.h"

struct ResultPayload {
    bool error = false;
    std::vector<Block> blocks;
    std::wstring errorText;
    int authAccount = -1;
    bool allLimited = false;
};

struct SttPayload {
    std::wstring text;
    std::wstring error;
};

struct UpdatePayload {
    int kind = 0;  // 1 = check result, 2 = download + extract result
    bool ok = false;
    UpdateInfo info;
    std::wstring err;
};

enum class Phase { Idle, Thinking, Done, Error };

struct AppOptions {
    std::wstring autoMode;      // "", "ask", "photo", "region", "onboarding", "login"
    std::wstring autoArg;       // question / image path / "x,y,w,h"
    std::wstring autoQuestion;
    std::wstring shotPath;
    std::wstring accountsFile;  // --accounts-file: override data/accounts.json
    bool showVersion = false;
    bool checkUpdate = false;
    bool testUpdate = false;
};

struct App {
    // ---- window
    HINSTANCE hInst = nullptr;
    HWND hwnd = nullptr;
    UINT dpi = 96;
    float S = 1.f;
    int winX = 0, winY = 0, winW = 0, winH = 0;
    float logicalH = 88.f;
    Canvas canvas;

    // ---- clocks / animation
    LARGE_INTEGER freq{}, lastTime{};
    double now = 0, dt = 0;
    double appear = 1.0;
    double expand = 0.0;
    double reveal = 0.0;
    double scroll = 0.0, scrollTarget = 0.0;
    double thinking = 0.0;
    double inputScroll = 0.0;
    double panelH = 0.0;
    bool streaming = false;
    std::wstring pendingPartial;
    bool hasPendingPartial = false;
    double lastPartialApply = 0.0;
    bool userScrolled = false;
    int partialFrames = 0;
    double lastPartialShot = 0.0;
    double toastUntil = -1.0;
    std::wstring toastText;
    bool dirty = true;
    bool lastBlink = true;

    // ---- hover / press
    enum Hit { HNone = 0, HSend, HCam, HMic, HChip, HChipX, HNew, HCopy, HCollapse, HInput, HWhale, HExpand, HExpandClose, HToast };
    int hover = HNone, pressed = HNone;
    int cursorType = 0;  // 0 arrow, 1 hand, 2 ibeam
    double hv[15] = {};
    double pv[15] = {};
    bool tracking = false;

    // ---- state
    std::wstring input;
    size_t caret = 0, selAnchor = 0;
    Phase status = Phase::Idle;
    bool panelOpen = false;
    std::wstring question;
    std::vector<Block> blocks;
    std::wstring answerPlain;
    std::wstring errorText;
    int contextTurns = 0;
    bool hasPhoto = false;
    std::vector<uint8_t> photoBytes;
    std::unique_ptr<Gdiplus::Bitmap> thumbBmp;
    std::vector<uint8_t> thumbPixels;
    int thumbW = 0, thumbH = 0;

    // ---- voice
    VoiceRecorder recorder;
    bool recording = false;
    bool recognizing = false;
    double recogStart = 0.0;
    bool rcHeld = false;
    bool rcRecording = false;
    double recStart = 0.0;
    float recLevel = 0.f;
    float recSmooth = 0.f;
    std::vector<float> recBars;
    double recBarTime = 0.0;

    // ---- cached layout (logical units)
    bool layoutValid = false;
    AnswerLayout answerLayout;
    float answerHeight = 0.f;
    float maxScroll = 0.f;
    float panelTargetH = 0.f;
    float viewH = 0.f;
    float contentOffsetX = 0.f;
    std::unique_ptr<Gdiplus::Bitmap> contentCache;
    int cacheW = 0, cacheH = 0;
    bool cacheValid = false;
    double lastSlowRender = -1.0;
    double waveTime = 0.0;
    float mouseLX = -9999.f, mouseLY = -9999.f;
    bool mouseTrack = false;
    bool scrollDrag = false;
    double scrollDragStartY = 0.0, scrollDragStartVal = 0.0;

    // ---- logical geometry constants
    static constexpr float kPillX = 14.f, kPillY = 12.f, kPillW = 330.f, kPillH = 42.f;
    static constexpr float kPanelX = 14.f, kPanelW = 330.f, kGap = 6.f, kShadowBottom = 18.f;
    static constexpr float kWindowW = 358.f;
    static constexpr float kHeaderH = 42.f;
    static constexpr float kFooterH = 34.f;
    static constexpr float kPadX = 15.f;
    static constexpr float kViewMax = 360.f;
    static constexpr float kPanelR = 22.f;
    static constexpr float kContentW = kPanelW - 2.f * kPadX - 8.f;
    float panelY() const { return kPillY + kPillH + kGap; }

    struct Rect {
        float x = 0, y = 0, w = 0, h = 0;
        bool contains(float px, float py) const { return px >= x && px <= x + w && py >= y && py <= y + h; }
    };
    Rect rSend, rCam, rMic, rChip, rChipX, rInput, rPill, rWhale, rPanel, rView, rScroll, rNew, rCopy, rCollapse, rExpand, rExpandClose, rToast;

    // ---- networking
    std::shared_ptr<DeepSeekAi> deepSeek;
    WebAuth webAuth;
    std::unique_ptr<OnboardingWindow> onboarding;
    bool authRetrySuppressed = false;
    bool pendingRetryPhoto = false;
    std::wstring pendingRetryQuestion;
    std::vector<uint8_t> pendingRetryImage;
    double lastSessionRefresh = 0.0;
    bool sessionRefreshInFlight = false;
    unsigned generation = 0;
    std::thread worker;
    unsigned sttGen = 0;
    std::thread sttWorker;

    // ---- update / autostart
    int updateState = 0;  // 0 idle, 1 checking, 2 downloading, 3 ready, 4 installing
    UpdateInfo updateInfo;
    bool updateUserAsked = false;
    double updateNextCheck = 0.0;
    bool toastIsUpdate = false;
    std::thread updateWorker;

    // ---- capture
    std::unique_ptr<CaptureOverlay> overlay;
    bool capturePending = false;

    // ---- auto test
    AppOptions opt;
    int autoStage = 0;
    double autoTime = 0;
    int dx1 = 0, dy1 = 0, dx2 = 0, dy2 = 0, dragStep = 0;

    // ---- methods
    bool create(HINSTANCE inst, const AppOptions& options);
    int run();
    LRESULT proc(HWND h, UINT msg, WPARAM wp, LPARAM lp);
    static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp);

    void tick();
    void render();
    void paintPill(Gdiplus::Graphics& g);
    void paintPanel(Gdiplus::Graphics& g, float panelHLogic);
    void paintCollapsedBar(Gdiplus::Graphics& g);
    bool collapsedBarVisible() const;
    void expandPanel();
    void buildHitRects();
    void updateGeometry();
    void updateHover(int cx, int cy);
    void recomputeLayout();
    void ensureContentCache();
    void updatePanelTarget();
    MeasureFn measurer();

    void sendQuery();
    void startTextSend(const std::wstring& q, bool isRetry = false);
    void startPhotoSend(const std::vector<uint8_t>& img, const std::wstring& q, bool isRetry = false);
    void startRecognition(const std::vector<uint8_t>& wav);
    void applyRecognized(const std::wstring& text);
    void startVoice();
    void stopVoiceAndSend();
    void cancelVoice();
    void onResult(ResultPayload* r);
    void applyPartial(const std::wstring& md);
    void setPhoto(std::vector<uint8_t>&& bgra, int w, int h);
    void clearPhoto();
    void newChat();
    void loadAccounts();
    void openOnboarding(bool firstRun);
    void startAddAccountFromTray();
    void refreshAccountAndRetry(int idx);
    void maybePeriodicRefresh();
    bool profileExists(int idx) const;
    void copyAnswer();
    void showToast(const std::wstring& text, double dur = 1.5, bool isUpdate = false);
    void maybeAutoUpdate();
    void startUpdateCheck(bool userAsked);
    void startUpdateDownload();
    void onUpdatePayload(UpdatePayload* p);
    void installUpdateAndExit(bool restart);
    void maybeApplyUpdateOnExit();
    void toggleAutostart();

    void beginCapture();
    void startCaptureOverlay();
    void captureCancelled();

    void showWindow(bool focus);
    void hideWindow();
    void toggleWindow();
    void moveWindowTo(int x, int y);

    bool sendEnabled() const;
    void onMouseDown(int cx, int cy);
    void onMouseUp(int cx, int cy);
    void onMouseMove(int cx, int cy);
    void onWheel(int delta);
    void placeCaretFromX(float logicalX);
    void onClick(int hit);
    void onChar(wchar_t c);
    void onKeyDown(WPARAM vk);
    void insertText(const std::wstring& t);
    void deleteSelection();
    bool hasSelection() const { return caret != selAnchor; }
    void selectionRange(size_t& a, size_t& b) const;
    void runAuto();
    void saveOwnScreenshot();
};

extern const UINT kMsgResult;
extern const UINT kMsgStt;
