#include "app.h"

#include <windowsx.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../core/autostart.h"
#include "../core/fsutil.h"
#include "../core/plaintext.h"
#include "../core/json.h"
#include "../core/markdown.h"
#include "../core/stt.h"
#include "../core/strutil.h"
#include "capture.h"
#include "gfx.h"
#include "theme.h"

const UINT kMsgResult = WM_APP + 1;
static const UINT kMsgTray = WM_APP + 2;
static const UINT kMsgCaptureDone = WM_APP + 3;
static const UINT kMsgCaptureCancel = WM_APP + 4;
static const UINT kMsgPartial = WM_APP + 5;
const UINT kMsgStt = WM_APP + 6;
static const UINT kMsgUpdate = WM_APP + 7;
static const UINT kMsgShow = WM_APP + 10;
static const UINT kTimerFrame = 1;
static const UINT kTimerCapture = 2;
static const wchar_t* kClassName = L"MosClickWindow";

static App* g_app = nullptr;

// ------------------------------------------------------------------ clipboard

static void setClipboard(HWND hwnd, const std::wstring& s) {
    if (!OpenClipboard(hwnd)) return;
    EmptyClipboard();
    size_t bytes = (s.size() + 1) * sizeof(wchar_t);
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (h) {
        void* p = GlobalLock(h);
        if (p) {
            memcpy(p, s.c_str(), bytes);
            GlobalUnlock(h);
            if (!SetClipboardData(CF_UNICODETEXT, h)) GlobalFree(h);
        } else {
            GlobalFree(h);
        }
    }
    CloseClipboard();
}

static bool getClipboard(HWND hwnd, std::wstring& out) {
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT)) return false;
    if (!OpenClipboard(hwnd)) return false;
    bool ok = false;
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    if (h) {
        const wchar_t* p = (const wchar_t*)GlobalLock(h);
        if (p) {
            out = p;
            GlobalUnlock(h);
            ok = true;
        }
    }
    CloseClipboard();
    return ok;
}

// ------------------------------------------------------------------ tray

static void trayAdd(HWND hwnd, HINSTANCE inst) {
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd;
    nid.uID = 1;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = kMsgTray;
    nid.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    if (!nid.hIcon) nid.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wcsncpy(nid.szTip, L"MosClick — Ctrl+Alt+Space", 127);
    Shell_NotifyIconW(NIM_ADD, &nid);
}

static void trayRemove(HWND hwnd) {
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd;
    nid.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &nid);
}

static void trayPopup(App* app, HWND hwnd) {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, 1, L"Показать / скрыть");
    AppendMenuW(m, MF_STRING, 2, L"Новый чат");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, 4, L"Аккаунты…");
    AppendMenuW(m, MF_STRING, 5, L"Добавить аккаунт…");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    bool autostartOn = isAutostartEnabled();
    AppendMenuW(m, MF_STRING | (autostartOn ? MF_CHECKED : 0), 8, L"Автозапуск с Windows");
    AppendMenuW(m, MF_STRING, 6, L"Проверить обновления");
    if (app->updateState == 3) {
        std::wstring lbl = L"Перезапустить и обновить до " +
                           (app->updateInfo.tag.empty() ? app->updateInfo.version : app->updateInfo.tag);
        AppendMenuW(m, MF_STRING, 7, lbl.c_str());
    } else if (app->updateState == 2) {
        AppendMenuW(m, MF_STRING | MF_GRAYED, 7, L"Обновление скачивается…");
    } else if (app->updateState == 4) {
        AppendMenuW(m, MF_STRING | MF_GRAYED, 7, L"Обновление устанавливается…");
    }
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, 3, L"Выход");
    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd);
    int cmd = TrackPopupMenu(m, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | TPM_LEFTALIGN, pt.x, pt.y, 0, hwnd, nullptr);
    PostMessageW(hwnd, WM_NULL, 0, 0);
    DestroyMenu(m);
    if (cmd == 1) {
        app->toggleWindow();
    } else if (cmd == 2) {
        app->newChat();
        app->showWindow(true);
    } else if (cmd == 4) {
        app->openOnboarding(false);
    } else if (cmd == 5) {
        app->startAddAccountFromTray();
    } else if (cmd == 6) {
        app->startUpdateCheck(true);
    } else if (cmd == 7) {
        app->installUpdateAndExit(true);
    } else if (cmd == 8) {
        app->toggleAutostart();
    } else if (cmd == 3) {
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
    }
}

// ------------------------------------------------------------------ helpers

static bool isHighSurrogate(wchar_t c) { return c >= 0xD800 && c <= 0xDBFF; }
static bool isLowSurrogate(wchar_t c) { return c >= 0xDC00 && c <= 0xDFFF; }

static bool loadImageToBgra(const std::wstring& path, std::vector<uint8_t>& bgra, int& outW, int& outH) {
    std::vector<uint8_t> fileBytes;
    if (!readFileBytes(path, fileBytes)) return false;
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, fileBytes.size());
    if (!mem) return false;
    void* p = GlobalLock(mem);
    if (!p) {
        GlobalFree(mem);
        return false;
    }
    memcpy(p, fileBytes.data(), fileBytes.size());
    GlobalUnlock(mem);
    IStream* stream = nullptr;
    if (FAILED(CreateStreamOnHGlobal(mem, TRUE, &stream))) {
        GlobalFree(mem);
        return false;
    }
    Gdiplus::Bitmap src(stream, FALSE);
    bool ok = false;
    if (src.GetLastStatus() == Gdiplus::Ok) {
        int w = (int)src.GetWidth(), h = (int)src.GetHeight();
        if (w > 0 && h > 0) {
            Gdiplus::Rect r(0, 0, w, h);
            Gdiplus::BitmapData bd{};
            if (src.LockBits(&r, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &bd) == Gdiplus::Ok) {
                bgra.resize((size_t)w * h * 4);
                for (int y = 0; y < h; ++y) {
                    const uint8_t* row = (const uint8_t*)bd.Scan0 + (size_t)y * bd.Stride;
                    auto* dst = bgra.data() + (size_t)y * w * 4;
                    for (int x = 0; x < w; ++x) {
                        dst[x * 4 + 0] = row[x * 4 + 0];
                        dst[x * 4 + 1] = row[x * 4 + 1];
                        dst[x * 4 + 2] = row[x * 4 + 2];
                        dst[x * 4 + 3] = row[x * 4 + 3];
                    }
                }
                src.UnlockBits(&bd);
                outW = w;
                outH = h;
                ok = true;
            }
        }
    }
    stream->Release();
    return ok;
}

// ------------------------------------------------------------------ config

bool App::create(HINSTANCE inst, const AppOptions& options) {
    hInst = inst;
    opt = options;
    g_app = this;
    dpi = GetDpiForSystem();
    S = (float)dpi / 96.f;

    deepSeek = std::make_shared<DeepSeekAi>();
    loadAccounts();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hCursor = nullptr;
    wc.lpszClassName = kClassName;
    RegisterClassExW(&wc);

    RECT work;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    winW = (int)lroundf(kWindowW * S);
    logicalH = kPillY + kPillH + kShadowBottom;
    winH = (int)lroundf(logicalH * S);
    winX = work.left + ((work.right - work.left) - winW) / 2;
    winY = work.top + (int)lroundf(4.f * S);

    hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kClassName, L"MosClick", WS_POPUP, winX,
                           winY, winW, winH, nullptr, nullptr, inst, this);
    if (!hwnd) return false;

    trayAdd(hwnd, inst);
    RegisterHotKey(hwnd, 1, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK_SPACE);

    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&lastTime);
    now = 0;
    appear = 1.0;
    buildHitRects();
    if (opt.autoMode.empty()) {
        ensureAutostartRegistered();
        updateNextCheck = 4.0;
    }

    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    SetTimer(hwnd, kTimerFrame, 15, nullptr);
    dirty = true;
    render();
    if (deepSeek->accountCount() == 0 && opt.autoMode != L"login") {
        hideWindow();
        openOnboarding(true);
    }
    return true;
}

int App::run() {
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (worker.joinable()) worker.detach();
    if (sttWorker.joinable()) sttWorker.detach();
    if (updateWorker.joinable()) updateWorker.detach();
    return (int)msg.wParam;
}

bool App::collapsedBarVisible() const {
    return !panelOpen && (status == Phase::Done || status == Phase::Error) && panelH <= 0.01;
}

void App::updateGeometry() {
    S = (float)dpi / 96.f;
    winW = (int)lroundf(kWindowW * S);
    float ph = (float)panelH;
    float extra = 0.f;
    if (ph <= 0.01f) {
        if (collapsedBarVisible()) extra += 34.f;
        if (toastUntil > now && !toastText.empty()) extra += 34.f;
    }
    logicalH = kPillY + kPillH + (ph > 0.01f ? kGap + ph : 0.f) + kShadowBottom + extra;
    winH = (int)lroundf(logicalH * S);
}

void App::updateHover(int cx, int cy) {
    float x = (float)cx / S, y = (float)cy / S;
    buildHitRects();
    int h = HNone;
    if (rWhale.contains(x, y)) h = HWhale;
    if (rInput.contains(x, y)) h = HInput;
    if (rExpand.contains(x, y)) h = HExpand;
    if (rExpandClose.contains(x, y)) h = HExpandClose;
    if (rSend.contains(x, y)) h = status == Phase::Thinking ? HNone : HSend;
    if (rCam.contains(x, y)) h = HCam;
    if (rMic.contains(x, y)) h = HMic;
    if (hasPhoto) {
        if (rChipX.contains(x, y))
            h = HChipX;
        else if (rChip.contains(x, y))
            h = HChip;
    }
    if (expand > 0.5f && panelOpen) {
        if (rCollapse.contains(x, y))
            h = HCollapse;
        else if (rCopy.contains(x, y))
            h = HCopy;
        else if (rNew.contains(x, y))
            h = HNew;
    }
    if (rToast.w > 0 && rToast.contains(x, y) && toastIsUpdate && updateState == 3) h = HToast;
    if (h != hover) {
        hover = h;
        dirty = true;
    }
    int ct = 0;
    if (h == HInput)
        ct = 2;
    else if (h != HNone)
        ct = 1;
    if (ct != cursorType) {
        cursorType = ct;
        SetCursor(LoadCursorW(nullptr, ct == 2 ? IDC_IBEAM : ct == 1 ? IDC_HAND : IDC_ARROW));
    }
}

// ------------------------------------------------------------------ layout

void App::recomputeLayout() {
    layoutValid = true;
    cacheValid = false;
    contentOffsetX = 0.f;
    float w = kContentW;
    if (status == Phase::Done) {
        answerLayout = buildAnswerLayout(blocks, w, measurer());
    } else if (status == Phase::Error) {
        contentOffsetX = 22.f;
        answerLayout = buildPlainLayout(errorText, w - contentOffsetX, 12.8f, theme::kError, measurer());
    } else {
        answerLayout = AnswerLayout{};
    }
    answerHeight = answerLayout.height;
}

void App::updatePanelTarget() {
    if (!layoutValid) recomputeLayout();
    float vh = 0.f;
    if (status == Phase::Thinking)
        vh = 46.f;
    else if (status == Phase::Error)
        vh = std::min(answerHeight + 4.f, 190.f);
    else if (status == Phase::Done)
        vh = std::min(answerHeight, kViewMax);
    viewH = vh;
    panelTargetH = kHeaderH + 10.f + vh + kFooterH;
    maxScroll = std::max(0.f, answerHeight - vh);
    if (scrollTarget > maxScroll) scrollTarget = maxScroll;
    if (scroll > maxScroll) scroll = maxScroll;
}

void App::buildHitRects() {
    rPill = {kPillX, kPillY, kPillW, kPillH};
    float right = kPillX + kPillW;
    float cy = kPillY + kPillH / 2.f;
    rWhale = {kPillX + 4.f, cy - 16.f, 32.f, 32.f};
    float sendCx = right - 8.f - 15.5f;
    rSend = {sendCx - 18.f, cy - 18.f, 36.f, 36.f};
    float camCx = sendCx - 15.5f - 3.f - 14.f;
    rCam = {camCx - 16.f, cy - 16.f, 32.f, 32.f};
    float micCx = camCx - 14.f - 3.f - 14.f;
    rMic = {micCx - 16.f, cy - 16.f, 32.f, 32.f};
    float chipCx = micCx - 14.f - 3.f - 14.f;
    rChip = {chipCx - 14.f, cy - 14.f, 28.f, 28.f};
    rChipX = {chipCx + 12.f - 9.f, cy - 12.f - 9.f, 18.f, 18.f};
    float inputRight = (hasPhoto ? chipCx - 14.f : micCx - 14.f) - 6.f;
    rInput = {kPillX + 40.f, kPillY, inputRight - (kPillX + 40.f), kPillH};

    float ph = (float)panelH;
    rPanel = {kPanelX, panelY(), kPanelW, ph};
    rNew = rCopy = rCollapse = rView = rScroll = rExpand = rExpandClose = Rect{};
    if (collapsedBarVisible()) {
        rExpand = {kPanelX, kPillY + kPillH + 6.f, kPanelW, 30.f};
        rExpandClose = {kPanelX + kPanelW - 30.f, kPillY + kPillH + 6.f, 30.f, 30.f};
    }
    rToast = Rect{};
    if (ph <= 0.6f && toastUntil > now && !toastText.empty()) {
        float ty = kPillY + kPillH + 6.f + (collapsedBarVisible() ? 34.f : 0.f);
        rToast = {kPanelX, ty, kPanelW, 30.f};
    }
    if (panelTargetH > 1.f) {
        float hbCy = panelY() + kHeaderH / 2.f;
        float bx = kPanelX + kPanelW - 10.f - 13.f;
        rCopy = {bx - 14.f, hbCy - 14.f, 28.f, 28.f};
        bx -= 31.f;
        rNew = {bx - 14.f, hbCy - 14.f, 28.f, 28.f};
        rCollapse = {kPanelX + kPanelW / 2.f - 28.f, panelY() + panelTargetH - 28.f, 56.f, 22.f};
        float vTop = panelY() + kHeaderH + 10.f;
        rView = {kPanelX + kPadX, vTop, kContentW, viewH};
        rScroll = {kPanelX + kPanelW - 10.f, vTop, 7.f, viewH};
    }
}

// ------------------------------------------------------------------ timers / animation

void App::tick() {
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    dt = (double)(c.QuadPart - lastTime.QuadPart) / (double)freq.QuadPart;
    lastTime = c;
    if (dt > 0.12) dt = 0.12;
    if (dt < 0) dt = 0;
    now += dt;
    {
        POINT mp;
        if (GetCursorPos(&mp)) {
            ScreenToClient(hwnd, &mp);
            mouseLX = (float)mp.x / S;
            mouseLY = (float)mp.y / S;
            mouseTrack = true;
        }
    }

    bool anim = false;
    if (appear > 0.0) {
        appear = std::max(0.0, appear - dt / 0.20);
        anim = true;
    }
    double expTarget = panelOpen ? 1.0 : 0.0;
    if (std::fabs(expand - expTarget) > 0.0005) {
        double step = dt / 0.24;
        if (std::fabs(expTarget - expand) <= step)
            expand = expTarget;
        else
            expand += (expTarget > expand ? step : -step);
        anim = true;
    }
    {
        double targetH = panelOpen ? (double)panelTargetH : 0.0;
        if (std::fabs(panelH - targetH) > 0.05) {
            panelH += (targetH - panelH) * (1.0 - std::exp(-dt * 20.0));
            if (std::fabs(panelH - targetH) < 0.4) panelH = targetH;
            anim = true;
        } else if (panelH != targetH) {
            panelH = targetH;
            anim = true;
        }
    }
    double revTarget = (status == Phase::Done) ? 1.0 : 1.0;
    if (status == Phase::Done && reveal < 1.0) {
        reveal = std::min(1.0, reveal + dt / 0.42);
        anim = true;
    } else if (reveal != revTarget && status != Phase::Done) {
        reveal = 1.0;
        anim = true;
    }
    if (std::fabs(scroll - scrollTarget) > 0.03) {
        scroll += (scrollTarget - scroll) * (1.0 - std::exp(-dt * 17.0));
        anim = true;
    } else if (scroll != scrollTarget) {
        scroll = scrollTarget;
        anim = true;
    }
    bool hoverChanging = false;
    for (int i = 0; i < 14; ++i) {
        double target = (hover == i) ? 1.0 : 0.0;
        double ptarget = (pressed == i && hover == i) ? 1.0 : 0.0;
        double k = 1.0 - std::exp(-dt * 16.0);
        if (std::fabs(hv[i] - target) > 0.001) {
            hv[i] += (target - hv[i]) * k;
            if (std::fabs(hv[i] - target) < 0.004) hv[i] = target;
            anim = true;
            hoverChanging = true;
        }
        if (std::fabs(pv[i] - ptarget) > 0.001) {
            pv[i] += (ptarget - pv[i]) * k;
            if (std::fabs(pv[i] - ptarget) < 0.004) pv[i] = ptarget;
            anim = true;
            hoverChanging = true;
        }
    }
    waveTime += dt;
    if (IsWindowVisible(hwnd) || appear > 0.0) anim = true;
    if (status == Phase::Thinking) {
        thinking += dt;
        anim = true;
    }
    if (toastUntil > 0 && now < toastUntil) anim = true;
    if (toastUntil > 0 && now >= toastUntil) {
        toastUntil = -1;
        dirty = true;
    }
    bool blink = GetForegroundWindow() == hwnd && std::fmod(now, 1.06) < 0.62;
    if (blink != lastBlink) {
        lastBlink = blink;
        dirty = true;
    }
    {
        bool rcDown = (GetAsyncKeyState(VK_RCONTROL) & 0x8000) != 0;
        if (rcDown && !rcHeld && !recording && !recognizing && status != Phase::Thinking) {
            startVoice();
            rcRecording = recording;
        } else if (!rcDown && rcHeld && rcRecording) {
            rcRecording = false;
            if (recording) stopVoiceAndSend();
        }
        rcHeld = rcDown;
    }
    if (recognizing) anim = true;
    if (recording) {
        float lv = recorder.level();
        float k = 1.f - std::exp(-dt * (lv > recSmooth ? 26.f : 7.f));
        recSmooth += (lv - recSmooth) * k;
        recLevel = recSmooth;
        anim = true;
        if (now - recBarTime > 0.055) {
            recBarTime = now;
            recBars.push_back(std::max(0.04f, recSmooth));
            if (recBars.size() > 48) recBars.erase(recBars.begin());
        }
        if (now - recStart >= 25.0) stopVoiceAndSend();
    }
    if (hasPendingPartial && now - lastPartialApply > 0.012) {
        lastPartialApply = now;
        hasPendingPartial = false;
        applyPartial(pendingPartial);
    }
    maybePeriodicRefresh();
    maybeAutoUpdate();
    runAuto();
    if (anim || dirty) {
        bool fast = dirty || appear > 0.0 || std::fabs(expand - expTarget) > 0.0005 || recording ||
                    streaming || hasPendingPartial || recognizing ||
                    status == Phase::Thinking || (status == Phase::Done && reveal < 1.0) ||
                    std::fabs(scroll - scrollTarget) > 0.03 || scrollDrag || pressed != HNone ||
                    hoverChanging;
        if (!fast && now - lastSlowRender < 0.031) return;
        dirty = false;
        lastSlowRender = now;
        render();
    }
}

// ------------------------------------------------------------------ sending

void App::showToast(const std::wstring& text, double dur, bool isUpdate) {
    toastText = text;
    toastUntil = now + dur;
    toastIsUpdate = isUpdate;
    dirty = true;
}

void App::maybeAutoUpdate() {
    if (!opt.autoMode.empty()) return;
    if (updateState != 0) return;
    if (now < updateNextCheck) return;
    updateNextCheck = now + 3.0 * 3600.0;
    startUpdateCheck(false);
}

void App::startUpdateCheck(bool userAsked) {
    if (!opt.autoMode.empty()) return;
    if (updateState == 1 || updateState == 2 || updateState == 4) return;
    if (updateWorker.joinable()) updateWorker.join();
    updateState = 1;
    updateUserAsked = userAsked;
    if (userAsked) showToast(L"Проверяю обновления…", 2.0);
    HWND h = hwnd;
    updateWorker = std::thread([h]() {
        auto* p = new UpdatePayload();
        p->kind = 1;
        std::wstring err;
        p->ok = checkForUpdate(p->info, err);
        p->err = err;
        if (!PostMessageW(h, kMsgUpdate, 0, (LPARAM)p)) delete p;
    });
}

void App::startUpdateDownload() {
    if (updateWorker.joinable()) updateWorker.join();
    updateState = 2;
    HWND h = hwnd;
    std::wstring url = updateInfo.url;
    long long sz = updateInfo.size;
    std::wstring root = updateRootDir();
    updateWorker = std::thread([h, url, sz, root]() {
        auto* p = new UpdatePayload();
        p->kind = 2;
        std::wstring err;
        std::wstring zip = root + L"\\MosClick-win64.zip";
        std::wstring pkg = root + L"\\pkg";
        if (downloadUpdate(url, zip, sz, err) && extractUpdate(zip, pkg, err)) {
            p->ok = true;
        } else {
            p->ok = false;
            p->err = err;
        }
        if (!PostMessageW(h, kMsgUpdate, 0, (LPARAM)p)) delete p;
    });
}

void App::onUpdatePayload(UpdatePayload* p) {
    if (!p) return;
    bool asked = updateUserAsked;
    updateUserAsked = false;
    if (p->kind == 1) {
        if (!p->ok) {
            updateState = 0;
            if (asked) showToast(L"Не удалось проверить обновления", 2.5);
            return;
        }
        if (!p->info.available) {
            updateState = 0;
            if (asked) showToast(L"У тебя последняя версия", 2.2);
            return;
        }
        updateInfo = p->info;
        showToast(L"Вышло обновление " + updateInfo.tag + L" — скачиваю…", 3.0);
        startUpdateDownload();
    } else if (p->kind == 2) {
        if (p->ok) {
            updateState = 3;
            showToast(L"Обновление " + updateInfo.tag + L" готово — нажми, чтобы перезапустить", 20.0, true);
            dirty = true;
        } else {
            updateState = 0;
            showToast(L"Не удалось скачать обновление", 3.0);
            updateNextCheck = now + 3600.0;
        }
    }
}

void App::installUpdateAndExit(bool restart) {
    if (updateState != 3) return;
    std::wstring err;
    std::wstring root = updateRootDir();
    if (!launchUpdateInstaller(root, root + L"\\pkg", exeDir(), GetCurrentProcessId(), restart, err)) {
        showToast(L"Не удалось установить обновление", 3.0);
        return;
    }
    updateState = 4;
    PostMessageW(hwnd, WM_CLOSE, 0, 0);
}

void App::maybeApplyUpdateOnExit() {
    if (updateState != 3 || !opt.autoMode.empty()) return;
    std::wstring err;
    std::wstring root = updateRootDir();
    if (launchUpdateInstaller(root, root + L"\\pkg", exeDir(), GetCurrentProcessId(), false, err)) updateState = 4;
}

void App::toggleAutostart() {
    bool cur = isAutostartEnabled();
    bool ok = setAutostart(!cur);
    if (!ok)
        showToast(L"Не удалось изменить автозапуск", 2.5);
    else
        showToast(!cur ? L"Автозапуск включён" : L"Автозапуск выключен", 2.0);
}

// ------------------------------------------------------------------ accounts

void App::loadAccounts() {
    std::wstring path = opt.accountsFile.empty() ? findAccountsFile() : opt.accountsFile;
    std::wstring err;
    deepSeek->loadAccounts(path, err, opt.accountsFile.empty());
}

bool App::profileExists(int idx) const {
    if (!deepSeek || idx < 0 || idx >= deepSeek->accountCount()) return false;
    std::wstring dir = deepSeek->profileDir(idx);
    if (dir.empty()) return false;
    DWORD a = GetFileAttributesW(dir.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

void App::openOnboarding(bool firstRun) {
    if (!onboarding) onboarding = std::make_unique<OnboardingWindow>();
    int ax = winX + (int)lroundf(kPillX * S);
    int ay = winY + (int)lroundf((kPillY + kPillH + kGap) * S);
    onboarding->open(hInst, deepSeek.get(), &webAuth, firstRun,
                     [this]() {
                         showWindow(true);
                     },
                     [this]() {
                         if (deepSeek->accountCount() == 0) PostMessageW(hwnd, WM_CLOSE, 0, 0);
                     },
                     ax, ay);
}

void App::startAddAccountFromTray() {
    if (!onboarding) onboarding = std::make_unique<OnboardingWindow>();
    int ax = winX + (int)lroundf(kPillX * S);
    int ay = winY + (int)lroundf((kPillY + kPillH + kGap) * S);
    onboarding->open(hInst, deepSeek.get(), &webAuth, false,
                     [this]() { showWindow(true); },
                     [this]() {
                         if (deepSeek->accountCount() == 0) PostMessageW(hwnd, WM_CLOSE, 0, 0);
                     },
                     ax, ay);
    onboarding->startAddAccount();
}

void App::refreshAccountAndRetry(int idx) {
    if (!deepSeek || idx < 0 || idx >= deepSeek->accountCount()) return;
    auto fail = [this, idx]() {
        if (deepSeek && idx >= 0 && idx < deepSeek->accountCount()) deepSeek->markNeedsLogin(idx, true);
        status = Phase::Error;
        errorText = L"Нужно снова войти в аккаунт DeepSeek — открой «Аккаунты…» в трее.";
        blocks.clear();
        answerPlain.clear();
        reveal = 1.0;
        layoutValid = false;
        recomputeLayout();
        updatePanelTarget();
        dirty = true;
        openOnboarding(false);
    };
    if (!WebAuth::available() || !profileExists(idx)) {
        fail();
        return;
    }
    status = Phase::Thinking;
    streaming = false;
    blocks.clear();
    answerPlain.clear();
    errorText.clear();
    layoutValid = false;
    recomputeLayout();
    updatePanelTarget();
    dirty = true;
    webAuth.refresh(hInst, deepSeek->profileDir(idx), [this, idx, fail](const WebAuthResult& res) {
        if (!deepSeek) return;
        if (res.ok && !res.token.empty()) {
            deepSeek->updateAccount(idx, res.token, res.cookies, res.userAgent, "");
            if (pendingRetryPhoto)
                startPhotoSend(pendingRetryImage, pendingRetryQuestion, true);
            else
                startTextSend(pendingRetryQuestion, true);
            return;
        }
        fail();
    });
}

void App::maybePeriodicRefresh() {
    if (!deepSeek || webAuth.active()) return;
    if (status == Phase::Thinking || recording || recognizing) return;
    if (now - lastSessionRefresh < 900.0) return;
    lastSessionRefresh = now;
    int n = deepSeek->accountCount();
    if (n == 0) return;
    int idx = deepSeek->activeIndex();
    if (idx < 0 || idx >= n) return;
    if (deepSeek->account(idx).needsLogin) return;
    if (!profileExists(idx)) return;
    webAuth.refresh(hInst, deepSeek->profileDir(idx), [this, idx](const WebAuthResult& res) {
        if (!deepSeek || idx < 0 || idx >= deepSeek->accountCount()) return;
        if (res.ok && !res.token.empty())
            deepSeek->updateAccount(idx, res.token, res.cookies, res.userAgent, "");
    });
}

void App::startTextSend(const std::wstring& q, bool isRetry) {
    if (worker.joinable()) worker.join();
    generation++;
    question = q;
    errorText.clear();
    blocks.clear();
    answerPlain.clear();
    layoutValid = false;
    status = Phase::Thinking;
    panelOpen = true;
    input.clear();
    caret = selAnchor = 0;
    inputScroll = 0;
    reveal = 0.0;
    scroll = scrollTarget = 0;
    thinking = 0;
    userScrolled = false;
    hasPendingPartial = false;
    streaming = false;
    clearPhoto();
    recomputeLayout();
    updatePanelTarget();
    dirty = true;

    if (!isRetry) {
        authRetrySuppressed = false;
        pendingRetryPhoto = false;
        pendingRetryQuestion = q;
        pendingRetryImage.clear();
    }
    if (!deepSeek || deepSeek->accountCount() == 0) {
        ResultPayload rp;
        rp.error = true;
        rp.errorText = L"Нет аккаунтов DeepSeek — добавь аккаунт в трее";
        onResult(new ResultPayload(rp));
        return;
    }
    HWND h = hwnd;
    auto ai = deepSeek;
    worker = std::thread([ai, qq = q, h]() {
        auto partial = [h](const std::wstring& full) {
            auto* p = new std::wstring(full);
            if (!PostMessageW(h, kMsgPartial, 0, (LPARAM)p)) delete p;
        };
        auto* r = new ResultPayload();
        std::wstring err;
        r->blocks = ai->askRichStream(qq, partial, err, &r->authAccount, &r->allLimited);
        if (!err.empty()) {
            r->error = true;
            r->errorText = err;
            r->blocks.clear();
        }
        PostMessageW(h, kMsgResult, 0, (LPARAM)r);
    });
}

void App::startPhotoSend(const std::vector<uint8_t>& img, const std::wstring& q, bool isRetry) {
    if (worker.joinable()) worker.join();
    generation++;
    std::wstring qq = trimW(q);
    if (qq.empty()) qq = DeepSeekAi::defaultPhotoQuestion();
    question = qq;
    errorText.clear();
    blocks.clear();
    answerPlain.clear();
    layoutValid = false;
    status = Phase::Thinking;
    panelOpen = true;
    contextTurns = 0;
    input.clear();
    caret = selAnchor = 0;
    inputScroll = 0;
    reveal = 0.0;
    scroll = scrollTarget = 0;
    thinking = 0;
    userScrolled = false;
    hasPendingPartial = false;
    streaming = false;
    clearPhoto();
    recomputeLayout();
    updatePanelTarget();
    dirty = true;

    if (!isRetry) {
        authRetrySuppressed = false;
        pendingRetryPhoto = true;
        pendingRetryQuestion = qq;
        pendingRetryImage = img;
    }
    if (!deepSeek || deepSeek->accountCount() == 0) {
        ResultPayload rp;
        rp.error = true;
        rp.errorText = L"Нет аккаунтов DeepSeek — добавь аккаунт в трее";
        onResult(new ResultPayload(rp));
        return;
    }
    HWND h = hwnd;
    auto ai = deepSeek;
    worker = std::thread([ai, img, qq, h]() {
        auto partial = [h](const std::wstring& full) {
            auto* p = new std::wstring(full);
            if (!PostMessageW(h, kMsgPartial, 0, (LPARAM)p)) delete p;
        };
        auto* r = new ResultPayload();
        std::wstring err;
        r->blocks = ai->askPhotoRichStream(img, qq, partial, err, &r->authAccount, &r->allLimited);
        if (!err.empty()) {
            r->error = true;
            r->errorText = err;
            r->blocks.clear();
        }
        PostMessageW(h, kMsgResult, 0, (LPARAM)r);
    });
}

bool App::sendEnabled() const {
    return status != Phase::Thinking && !recognizing && (recording || !trimW(input).empty() || hasPhoto);
}

void App::sendQuery() {
    if (status == Phase::Thinking || recognizing) return;
    std::wstring q = trimW(collapseSpaces(input));
    if (q.empty() && !hasPhoto) return;
    if (hasPhoto && !photoBytes.empty()) {
        std::vector<uint8_t> img = photoBytes;
        startPhotoSend(img, q);
    } else {
        startTextSend(q);
    }
}

void App::applyPartial(const std::wstring& md) {
    if (status == Phase::Error) return;
    status = Phase::Done;
    streaming = true;
    blocks = markdownToBlocks(md);
    answerPlain = renderPlain(blocks);
    layoutValid = false;
    reveal = 1.0;
    recomputeLayout();
    updatePanelTarget();
    if (!userScrolled && maxScroll > 0.5f) scrollTarget = maxScroll;
    buildHitRects();
    dirty = true;
    if (!opt.shotPath.empty() && opt.autoMode == L"ask" && partialFrames < 3 && now - lastPartialShot > 0.35) {
        lastPartialShot = now;
        partialFrames++;
        ScreenGrab g;
        if (grabScreen(g)) {
            std::vector<uint8_t> png;
            if (encodePng(g.bgra.data(), g.w, g.h, png))
                writeFileBytes(opt.shotPath + L".p" + std::to_wstring(partialFrames) + L".png", png.data(), png.size());
        }
    }
}

void App::onResult(ResultPayload* raw) {
    std::unique_ptr<ResultPayload> r(raw);
    layoutValid = false;
    streaming = false;
    if (r->error) {
        if (r->authAccount >= 0 && !authRetrySuppressed) {
            authRetrySuppressed = true;
            refreshAccountAndRetry(r->authAccount);
            return;
        }
        authRetrySuppressed = false;
        status = Phase::Error;
        errorText = r->errorText;
        blocks.clear();
        answerPlain.clear();
        reveal = 1.0;
    } else {
        authRetrySuppressed = false;
        status = Phase::Done;
        blocks = std::move(r->blocks);
        answerPlain = renderPlain(blocks);
        errorText.clear();
        reveal = 1.0;
        contextTurns = (deepSeek && deepSeek->hasThread()) ? contextTurns + 1 : 1;
    }
    recomputeLayout();
    updatePanelTarget();
    if (!userScrolled && maxScroll > 0.5f) scrollTarget = maxScroll;
    buildHitRects();
    dirty = true;
}


// ------------------------------------------------------------------ voice

void App::startVoice() {
    if (status == Phase::Thinking || recording || recognizing) return;
    recBars.clear();
    recSmooth = 0.f;
    recLevel = 0.f;
    if (!recorder.start()) {
        showToast(L"Микрофон недоступен");
        return;
    }
    recording = true;
    recStart = now;
    recBarTime = now;
    dirty = true;
}

void App::stopVoiceAndSend() {
    if (!recording) return;
    recording = false;
    rcRecording = false;
    recorder.stop();
    std::vector<uint8_t> wav = recorder.wav();
    recBars.clear();
    recSmooth = 0.f;
    recLevel = 0.f;
    dirty = true;
    if (wav.size() <= 44) {
        showToast(L"Тишина — ничего не записалось");
        return;
    }
    startRecognition(wav);
}

void App::cancelVoice() {
    if (!recording) return;
    recording = false;
    rcRecording = false;
    recorder.stop();
    recBars.clear();
    recSmooth = 0.f;
    recLevel = 0.f;
    showToast(L"Запись отменена");
    dirty = true;
}

void App::startRecognition(const std::vector<uint8_t>& wav) {
    if (sttWorker.joinable()) sttWorker.join();
    sttGen++;
    unsigned gen = sttGen;
    recognizing = true;
    recogStart = now;
    dirty = true;
    HWND h = hwnd;
    sttWorker = std::thread([wav, h, gen]() {
        auto* p = new SttPayload();
        std::wstring text;
        googleRecognizeWav(wav, text, p->error);
        p->text = text;
        if (!PostMessageW(h, kMsgStt, (WPARAM)gen, (LPARAM)p)) delete p;
    });
}

void App::applyRecognized(const std::wstring& text) {
    std::wstring t = trimW(text);
    if (t.empty()) return;
    std::wstring ins = t;
    if (caret > 0 && input[caret - 1] != L' ' && input[caret - 1] != L'\t') ins = L" " + ins;
    insertText(ins);
    inputScroll = 0;
    dirty = true;
}

// ------------------------------------------------------------------ photo / chat

void App::setPhoto(std::vector<uint8_t>&& bgra, int w, int h) {
    if (w <= 0 || h <= 0) return;
    photoBytes.clear();
    if (!encodePng(bgra.data(), w, h, photoBytes)) photoBytes.clear();
    hasPhoto = true;
    thumbW = w;
    thumbH = h;
    thumbPixels = std::move(bgra);
    thumbBmp.reset(new Gdiplus::Bitmap(w, h, w * 4, PixelFormat32bppRGB, thumbPixels.data()));
    dirty = true;
}

void App::clearPhoto() {
    hasPhoto = false;
    photoBytes.clear();
    thumbBmp.reset();
    thumbPixels.clear();
    thumbW = thumbH = 0;
}

void App::newChat() {
    if (status == Phase::Thinking) return;
    if (deepSeek) deepSeek->resetThread();
    status = Phase::Idle;
    blocks.clear();
    answerPlain.clear();
    errorText.clear();
    question.clear();
    panelOpen = false;
    layoutValid = false;
    contextTurns = 0;
    scroll = scrollTarget = 0;
    reveal = 1.0;
    updatePanelTarget();
    dirty = true;
}

void App::expandPanel() {
    if (status != Phase::Done && status != Phase::Error) return;
    panelOpen = true;
    updatePanelTarget();
    dirty = true;
}

void App::copyAnswer() {
    std::wstring text = answerPlain;
    if (text.empty()) text = errorText;
    if (text.empty()) return;
    setClipboard(hwnd, text);
    showToast(L"Скопировано");
}

// ------------------------------------------------------------------ window show/hide

void App::showWindow(bool focus) {
    ShowWindow(hwnd, SW_SHOW);
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    if (focus) SetForegroundWindow(hwnd);
    appear = 1.0;
    dirty = true;
}

void App::hideWindow() {
    ShowWindow(hwnd, SW_HIDE);
}

void App::toggleWindow() {
    if (IsWindowVisible(hwnd) && GetForegroundWindow() == hwnd) {
        hideWindow();
    } else {
        showWindow(true);
    }
}

void App::moveWindowTo(int x, int y) {
    int vl = GetSystemMetrics(SM_XVIRTUALSCREEN), vt = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int vr = vl + GetSystemMetrics(SM_CXVIRTUALSCREEN), vb = vt + GetSystemMetrics(SM_CYVIRTUALSCREEN);
    x = std::max(vl - winW + 90, std::min(vr - 90, x));
    y = std::max(vt - 20, std::min(vb - 70, y));
    winX = x;
    winY = y;
    dirty = true;
}

// ------------------------------------------------------------------ capture

void App::beginCapture() {
    if (status == Phase::Thinking) return;
    capturePending = true;
    ShowWindow(hwnd, SW_HIDE);
    SetTimer(hwnd, kTimerCapture, 140, nullptr);
}

void App::startCaptureOverlay() {
    auto ov = std::make_unique<CaptureOverlay>();
    ov->onDone = [this](std::vector<uint8_t>&& bgra, int w, int h) {
        setPhoto(std::move(bgra), w, h);
        showWindow(true);
        PostMessageW(hwnd, kMsgCaptureDone, 0, 0);
    };
    ov->onCancel = [this]() {
        showWindow(true);
        PostMessageW(hwnd, kMsgCaptureCancel, 0, 0);
    };
    overlay = std::move(ov);
    if (!overlay->start()) {
        overlay.reset();
        captureCancelled();
    }
}

void App::captureCancelled() {
    showWindow(true);
    dirty = true;
}

// ------------------------------------------------------------------ interaction

void App::placeCaretFromX(float logicalX) {
    float rel = logicalX - rInput.x + (float)inputScroll;
    size_t best = 0;
    float bestDist = 1e9f;
    std::wstring prefix;
    for (size_t i = 0; i <= input.size(); ++i) {
        if (i > 0) prefix.push_back(input[i - 1]);
        float w = gfx::measure(canvas.graphics(), prefix, false, 15.f * S, false, false) / S;
        float d = std::fabs(w - rel);
        if (d < bestDist) {
            bestDist = d;
            best = i;
        }
    }
    caret = best;
    selAnchor = best;
    dirty = true;
}

void App::onMouseDown(int cx, int cy) {
    SetForegroundWindow(hwnd);
    updateHover(cx, cy);
    float lx = (float)cx / S, ly = (float)cy / S;
    if (panelOpen && maxScroll > 0.5f && rScroll.contains(lx, ly)) {
        scrollDrag = true;
        userScrolled = true;
        scrollDragStartY = ly;
        scrollDragStartVal = scrollTarget;
        SetCapture(hwnd);
        return;
    }
    if (hover == HInput) {
        placeCaretFromX(lx);
    }
    if (hover != HNone) {
        pressed = hover;
        SetCapture(hwnd);
    }
}

void App::onMouseUp(int cx, int cy) {
    ReleaseCapture();
    if (scrollDrag) {
        scrollDrag = false;
        dirty = true;
        return;
    }
    int hit = pressed;
    pressed = HNone;
    dirty = true;
    if (hit != HNone && hit != HInput) {
        updateHover(cx, cy);
        if (hover == hit) onClick(hit);
    }
}

void App::onMouseMove(int cx, int cy) {
    if (scrollDrag) {
        float ly = (float)cy / S;
        float trackH = std::max(1.f, viewH);
        float thumbH = std::max(18.f, trackH * (viewH / std::max(1.f, answerHeight)));
        float travel = std::max(1.f, trackH - thumbH);
        double v = scrollDragStartVal + (double)(ly - (float)scrollDragStartY) * (double)maxScroll / travel;
        scrollTarget = std::max(0.0, std::min((double)maxScroll, v));
        dirty = true;
        return;
    }
    updateHover(cx, cy);
}

void App::onWheel(int delta) {
    if (maxScroll <= 0.f) return;
    userScrolled = true;
    scrollTarget -= (float)delta / 120.f * 48.f;
    scrollTarget = std::max(0.0, std::min((double)maxScroll, scrollTarget));
    dirty = true;
}

void App::onClick(int hit) {
    switch (hit) {
        case HSend:
            if (recording)
                stopVoiceAndSend();
            else
                sendQuery();
            break;
        case HCam: beginCapture(); break;
        case HMic:
            if (recording)
                stopVoiceAndSend();
            else if (!recognizing)
                startVoice();
            break;
        case HChipX: clearPhoto(); buildHitRects(); dirty = true; break;
        case HWhale: openOnboarding(false); break;
        case HExpand: expandPanel(); break;
        case HExpandClose: newChat(); break;
        case HNew: newChat(); break;
        case HCopy: copyAnswer(); break;
        case HCollapse:
            panelOpen = false;
            updatePanelTarget();
            dirty = true;
            break;
        case HToast:
            if (updateState == 3) installUpdateAndExit(true);
            break;
        default: break;
    }
}

void App::selectionRange(size_t& a, size_t& b) const {
    a = std::min(caret, selAnchor);
    b = std::max(caret, selAnchor);
    if (b > input.size()) b = input.size();
    if (a > b) a = b;
}

void App::deleteSelection() {
    if (!hasSelection()) return;
    size_t a, b;
    selectionRange(a, b);
    input.erase(a, b - a);
    caret = selAnchor = a;
    dirty = true;
}

void App::insertText(const std::wstring& t) {
    if (t.empty()) return;
    if (hasSelection()) deleteSelection();
    const size_t kMaxInput = 4000;
    std::wstring add = t;
    if (input.size() + add.size() > kMaxInput) {
        if (input.size() >= kMaxInput) {
            showToast(L"Слишком длинный текст", 1.8);
            return;
        }
        add.resize(kMaxInput - input.size());
    }
    input.insert(caret, add);
    caret += add.size();
    selAnchor = caret;
    dirty = true;
}

void App::onChar(wchar_t c) {
    if (c < 32) return;
    if (c == 127) {
        if (hasSelection()) {
            deleteSelection();
        } else if (caret > 0) {
            size_t n = (caret >= 2 && isLowSurrogate(input[caret - 1]) && isHighSurrogate(input[caret - 2])) ? 2 : 1;
            input.erase(caret - n, n);
            caret -= n;
            selAnchor = caret;
            dirty = true;
        }
        return;
    }
    insertText(std::wstring(1, c));
}

void App::onKeyDown(WPARAM vk) {
    bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    auto moveCaret = [&](size_t pos) {
        caret = std::min(pos, input.size());
        if (!shift) selAnchor = caret;
        dirty = true;
    };
    switch (vk) {
        case VK_RETURN:
            if (recording)
                stopVoiceAndSend();
            else
                sendQuery();
            break;
        case VK_ESCAPE:
            if (recording) {
                cancelVoice();
                break;
            }
            if (status == Phase::Done || status == Phase::Error) {
                if (panelOpen) {
                    panelOpen = false;
                    updatePanelTarget();
                    dirty = true;
                } else {
                    hideWindow();
                }
            } else {
                hideWindow();
            }
            break;
        case VK_BACK: {
            if (hasSelection()) {
                deleteSelection();
                break;
            }
            if (caret > 0) {
                size_t n = (caret >= 2 && isLowSurrogate(input[caret - 1]) && isHighSurrogate(input[caret - 2])) ? 2 : 1;
                input.erase(caret - n, n);
                caret -= n;
                selAnchor = caret;
                dirty = true;
            }
            break;
        }
        case VK_DELETE: {
            if (hasSelection()) {
                deleteSelection();
                break;
            }
            if (caret < input.size()) {
                size_t n = (caret + 1 < input.size() && isHighSurrogate(input[caret]) && isLowSurrogate(input[caret + 1]))
                               ? 2
                               : 1;
                input.erase(caret, n);
                dirty = true;
            }
            break;
        }
        case VK_LEFT: {
            if (!shift && hasSelection()) {
                size_t a, b;
                selectionRange(a, b);
                moveCaret(a);
                break;
            }
            if (ctrl) {
                size_t p = caret;
                while (p > 0 && input[p - 1] == L' ') p--;
                while (p > 0 && input[p - 1] != L' ') p--;
                moveCaret(p);
            } else if (caret > 0) {
                size_t n = (caret >= 2 && isLowSurrogate(input[caret - 1]) && isHighSurrogate(input[caret - 2])) ? 2 : 1;
                moveCaret(caret - n);
            }
            break;
        }
        case VK_RIGHT: {
            if (!shift && hasSelection()) {
                size_t a, b;
                selectionRange(a, b);
                moveCaret(b);
                break;
            }
            if (ctrl) {
                size_t p = caret;
                while (p < input.size() && input[p] == L' ') p++;
                while (p < input.size() && input[p] != L' ') p++;
                moveCaret(p);
            } else if (caret < input.size()) {
                size_t n = (caret + 1 < input.size() && isHighSurrogate(input[caret]) && isLowSurrogate(input[caret + 1]))
                               ? 2
                               : 1;
                moveCaret(caret + n);
            }
            break;
        }
        case VK_HOME:
            moveCaret(0);
            break;
        case VK_END:
            moveCaret(input.size());
            break;
        default:
            if (ctrl) {
                if (vk == 'A') {
                    selAnchor = 0;
                    caret = input.size();
                    dirty = true;
                } else if (vk == 'C') {
                    if (hasSelection()) {
                        size_t a, b;
                        selectionRange(a, b);
                        setClipboard(hwnd, input.substr(a, b - a));
                        showToast(L"Скопировано");
                    } else if (!answerPlain.empty()) {
                        copyAnswer();
                    }
                } else if (vk == 'X') {
                    if (hasSelection()) {
                        size_t a, b;
                        selectionRange(a, b);
                        setClipboard(hwnd, input.substr(a, b - a));
                        deleteSelection();
                    }
                } else if (vk == 'V') {
                    std::wstring clip;
                    if (getClipboard(hwnd, clip)) {
                        std::wstring clean;
                        for (wchar_t c : clip) {
                            if (c == L'\r') continue;
                            if (c == L'\n' || c == L'\t') c = L' ';
                            if (c >= 32) clean.push_back(c);
                        }
                        insertText(clean);
                    }
                }
            }
            break;
    }
}

// ------------------------------------------------------------------ auto test hooks

static void autoLog(const AppOptions& opt, const std::wstring& line) {
    if (opt.shotPath.empty()) return;
    std::wstring path = opt.shotPath + L".log";
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"ab") == 0 && f) {
        std::string u = wtoU8(line); u.push_back((char)10);
        fwrite(u.data(), 1, u.size(), f);
        fclose(f);
    }
}

static void sendUnicode(const std::wstring& text) {
    for (wchar_t c : text) {
        INPUT in[2]{};
        in[0].type = INPUT_KEYBOARD;
        in[0].ki.wScan = c;
        in[0].ki.dwFlags = KEYEVENTF_UNICODE;
        in[1] = in[0];
        in[1].ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
        SendInput(2, in, sizeof(INPUT));
    }
}

static void sendKey(WORD vk) {
    INPUT in[2]{};
    in[0].type = INPUT_KEYBOARD;
    in[0].ki.wVk = vk;
    in[1] = in[0];
    in[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, in, sizeof(INPUT));
}

static void sendWheel(int delta) {
    INPUT in{};
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = MOUSEEVENTF_WHEEL;
    in.mi.mouseData = (DWORD)delta;
    SendInput(1, &in, sizeof(INPUT));
}

static void sendMouse(DWORD flags, int x, int y) {
    INPUT in{};
    in.type = INPUT_MOUSE;
    int sw = std::max(1, GetSystemMetrics(SM_CXSCREEN) - 1);
    int sh = std::max(1, GetSystemMetrics(SM_CYSCREEN) - 1);
    in.mi.dx = (LONG)((long long)x * 65535 / sw);
    in.mi.dy = (LONG)((long long)y * 65535 / sh);
    in.mi.dwFlags = flags | MOUSEEVENTF_ABSOLUTE;
    SendInput(1, &in, sizeof(INPUT));
}


void App::saveOwnScreenshot() {
    if (opt.shotPath.empty()) return;
    ScreenGrab g;
    if (!grabScreen(g)) return;
    std::vector<uint8_t> png;
    if (encodePng(g.bgra.data(), g.w, g.h, png)) writeFileBytes(opt.shotPath, png.data(), png.size());
}

void App::runAuto() {
    if (opt.autoMode.empty() || autoStage >= 99) return;
    if (opt.autoMode == L"onboarding" || opt.autoMode == L"accounts" || opt.autoMode == L"added") {
        if (autoStage == 0) {
            autoStage = 1;
            autoTime = now;
            if (opt.autoMode != L"onboarding") hideWindow();
            openOnboarding(opt.autoMode == L"onboarding");
            if (opt.autoMode == L"added" && onboarding) onboarding->showAddedState();
        } else if (autoStage == 1 && now - autoTime > 1.0) {
            if (onboarding) onboarding->bringToFront();
            autoStage = 2;
            autoTime = now;
        } else if (autoStage == 2 && now - autoTime > 0.45) {
            bool grabbed = false;
            if (onboarding && !opt.shotPath.empty()) {
                onboarding->bringToFront();
                grabbed = onboarding->saveShot(opt.shotPath);
            }
            if (!grabbed) saveOwnScreenshot();
            autoStage = 99;
            PostQuitMessage(0);
        }
        return;
    }
    if (opt.autoMode == L"chat2") {
        if (autoStage == 0) {
            autoStage = 1;
            autoTime = now;
        } else if (autoStage == 1 && now - autoTime > 0.5) {
            input = opt.autoArg;
            caret = selAnchor = input.size();
            sendQuery();
            autoStage = 2;
            autoTime = now;
        } else if (autoStage == 2 && now - autoTime > 1.0 &&
                   (status == Phase::Error || (status == Phase::Done && !streaming))) {
            input = opt.autoQuestion;
            caret = selAnchor = input.size();
            sendQuery();
            autoStage = 3;
            autoTime = now;
        } else if (autoStage == 3 && now - autoTime > 1.2 &&
                   (status == Phase::Error || (status == Phase::Done && !streaming))) {
            saveOwnScreenshot();
            autoStage = 99;
            PostQuitMessage(0);
        }
        return;
    }
    if (opt.autoMode == L"collapse") {
        if (autoStage == 0) {
            autoStage = 1;
            autoTime = now;
        } else if (autoStage == 1 && now - autoTime > 0.5) {
            input = opt.autoArg;
            caret = selAnchor = input.size();
            sendQuery();
            autoStage = 2;
            autoTime = now;
        } else if (autoStage == 2 && now - autoTime > 1.0 &&
                   (status == Phase::Error || (status == Phase::Done && !streaming))) {
            int sx = winX + (int)lroundf((rCollapse.x + rCollapse.w / 2.f) * S);
            int sy = winY + (int)lroundf((rCollapse.y + rCollapse.h / 2.f) * S);
            sendMouse(MOUSEEVENTF_MOVE, sx, sy);
            sendMouse(MOUSEEVENTF_LEFTDOWN, sx, sy);
            sendMouse(MOUSEEVENTF_LEFTUP, sx, sy);
            autoStage = 3;
            autoTime = now;
        } else if (autoStage == 3 && now - autoTime > 1.1) {
            ScreenGrab g;
            if (grabScreen(g)) {
                std::vector<uint8_t> png;
                if (encodePng(g.bgra.data(), g.w, g.h, png))
                    writeFileBytes(opt.shotPath + L".collapsed.png", png.data(), png.size());
            }
            int sx = winX + (int)lroundf((kPanelX + kPanelW / 2.f) * S);
            int sy = winY + (int)lroundf((kPillY + kPillH + 6.f + 15.f) * S);
            sendMouse(MOUSEEVENTF_MOVE, sx, sy);
            sendMouse(MOUSEEVENTF_LEFTDOWN, sx, sy);
            sendMouse(MOUSEEVENTF_LEFTUP, sx, sy);
            autoStage = 4;
            autoTime = now;
        } else if (autoStage == 4 && now - autoTime > 1.2) {
            saveOwnScreenshot();
            int sx = winX + (int)lroundf((rCollapse.x + rCollapse.w / 2.f) * S);
            int sy = winY + (int)lroundf((rCollapse.y + rCollapse.h / 2.f) * S);
            sendMouse(MOUSEEVENTF_MOVE, sx, sy);
            sendMouse(MOUSEEVENTF_LEFTDOWN, sx, sy);
            sendMouse(MOUSEEVENTF_LEFTUP, sx, sy);
            autoStage = 5;
            autoTime = now;
        } else if (autoStage == 5 && now - autoTime > 1.1) {
            int sx = winX + (int)lroundf((rExpandClose.x + rExpandClose.w / 2.f) * S);
            int sy = winY + (int)lroundf((rExpandClose.y + rExpandClose.h / 2.f) * S);
            sendMouse(MOUSEEVENTF_MOVE, sx, sy);
            sendMouse(MOUSEEVENTF_LEFTDOWN, sx, sy);
            sendMouse(MOUSEEVENTF_LEFTUP, sx, sy);
            autoStage = 6;
            autoTime = now;
        } else if (autoStage == 6 && now - autoTime > 1.0) {
            ScreenGrab g;
            if (grabScreen(g)) {
                std::vector<uint8_t> png;
                if (encodePng(g.bgra.data(), g.w, g.h, png))
                    writeFileBytes(opt.shotPath + L".dismissed.png", png.data(), png.size());
            }
            autoStage = 99;
            PostQuitMessage(0);
        }
        return;
    }
    if (opt.autoMode == L"whale") {
        if (autoStage == 0) {
            autoStage = 1;
            autoTime = now;
        } else if (autoStage == 1 && now - autoTime > 0.6) {
            int sx = winX + (int)lroundf((kPillX + 20.f) * S);
            int sy = winY + (int)lroundf((kPillY + kPillH / 2.f) * S);
            sendMouse(MOUSEEVENTF_MOVE, sx, sy);
            sendMouse(MOUSEEVENTF_LEFTDOWN, sx, sy);
            sendMouse(MOUSEEVENTF_LEFTUP, sx, sy);
            autoStage = 2;
            autoTime = now;
        } else if (autoStage == 2 && now - autoTime > 1.4) {
            saveOwnScreenshot();
            autoStage = 99;
            PostQuitMessage(0);
        }
        return;
    }
    if (opt.autoMode == L"onblogin") {
        if (autoStage == 0) {
            autoStage = 1;
            autoTime = now;
            hideWindow();
            openOnboarding(true);
        } else if (autoStage == 1 && now - autoTime > 0.6) {
            if (onboarding) onboarding->startAddAccount();
            autoStage = 2;
            autoTime = now;
        } else if (autoStage == 2 && now - autoTime > 9.0) {
            if (onboarding) onboarding->bringToFront();
            autoStage = 3;
            autoTime = now;
        } else if (autoStage == 3 && now - autoTime > 0.45) {
            saveOwnScreenshot();
            autoStage = 99;
            PostQuitMessage(0);
        }
        return;
    }
    if (opt.autoMode == L"refresh") {
        if (autoStage == 0) {
            autoStage = 1;
            autoTime = now;
            hideWindow();
            std::wstring dir = deepSeek->profileDirForId("acc-test-login");
            if (deepSeek->accountCount() > 0) dir = deepSeek->profileDir(deepSeek->activeIndex());
            webAuth.refresh(hInst, dir, [this](const WebAuthResult& r) {
                autoLog(opt, std::wstring(L"refresh ok=") + (r.ok ? L"1" : L"0") + L" token=" +
                                 std::to_wstring(r.token.size()) + L" cookies=" + std::to_wstring(r.cookies.size()) +
                                 L" err=" + r.error);
                autoStage = 2;
                autoTime = now;
            });
        } else if (autoStage == 2 && now - autoTime > 0.3) {
            autoStage = 99;
            PostQuitMessage(0);
        } else if (autoStage == 1 && now - autoTime > 15.0) {
            autoLog(opt, L"refresh timeout");
            autoStage = 99;
            PostQuitMessage(0);
        }
        return;
    }
    if (opt.autoMode == L"login") {
        if (autoStage == 0) {
            autoStage = 1;
            autoTime = now;
            hideWindow();
            std::wstring dir = deepSeek->profileDirForId("acc-test-login");
            webAuth.login(hInst, dir, [](const WebAuthResult&) {});
        } else if (autoStage == 1 && now - autoTime > 0.9 && autoStage == 1) {
            ScreenGrab g;
            if (grabScreen(g)) {
                std::vector<uint8_t> png;
                if (encodePng(g.bgra.data(), g.w, g.h, png))
                    writeFileBytes(opt.shotPath + L".loading.png", png.data(), png.size());
            }
            autoStage = 2;
            autoTime = now;
        } else if (autoStage == 2 && now - autoTime > 6.5) {
            saveOwnScreenshot();
            webAuth.cancel();
            autoStage = 99;
            PostQuitMessage(0);
        }
        return;
    }
    if (autoStage == 0) {
        autoStage = 1;
        autoTime = now;
    }
    if (autoStage == 1 && now - autoTime > 0.45) {
        if (opt.autoMode == L"ask" || opt.autoMode == L"scroll") {
            input = opt.autoArg;
            caret = selAnchor = input.size();
            inputScroll = 0;
            sendQuery();
            autoStage = 2;
        } else if (opt.autoMode == L"type") {
            sendUnicode(opt.autoArg);
            autoStage = 12;
            autoTime = now;
        } else if (opt.autoMode == L"photo") {
            std::vector<uint8_t> bgra;
            int w = 0, h = 0;
            if (loadImageToBgra(opt.autoArg, bgra, w, h)) setPhoto(std::move(bgra), w, h);
            input = opt.autoQuestion;
            caret = selAnchor = input.size();
            sendQuery();
            autoStage = 2;
        } else if (opt.autoMode == L"region") {
            ShowWindow(hwnd, SW_HIDE);
            autoStage = 11;
            autoTime = now;
        }
    }
    if (opt.autoMode == L"wav" && autoStage == 1 && now - autoTime > 0.4) {
        std::vector<uint8_t> wav;
        if (readFileBytes(opt.autoArg, wav)) startRecognition(wav);
        autoStage = 30;
    }
    if (autoStage == 30 && !recognizing) {
        autoStage = 3;
        autoTime = now;
    }
    if (opt.autoMode == L"mic" && autoStage == 1 && now - autoTime > 0.4) {
        startVoice();
        autoStage = 40;
        autoTime = now;
    }
    if (autoStage == 40 && now - autoTime > 1.8) {
        {
            ScreenGrab g;
            if (grabScreen(g)) {
                std::vector<uint8_t> png;
                if (encodePng(g.bgra.data(), g.w, g.h, png))
                    writeFileBytes(opt.shotPath + L".rec.png", png.data(), png.size());
            }
        }
        stopVoiceAndSend();
        autoStage = 30;
        autoTime = now;
    }
    if (autoStage == 12 && now - autoTime > 0.15) {
        sendKey(VK_RETURN);
        autoStage = 2;
    }
    if (autoStage == 11 && now - autoTime > 0.2) {
        ScreenGrab g;
        if (grabScreen(g)) {
            int x = 0, y = 0, w = 0, h = 0;
            swscanf(opt.autoArg.c_str(), L"%d,%d,%d,%d", &x, &y, &w, &h);
            std::vector<uint8_t> crop;
            if (cropBgra(g.bgra.data(), g.w, g.h, x - g.vx, y - g.vy, w, h, crop)) {
                setPhoto(std::move(crop), w, h);
            }
        }
        ShowWindow(hwnd, SW_SHOW);
        SetForegroundWindow(hwnd);
        input = opt.autoQuestion;
        caret = selAnchor = input.size();
        sendQuery();
        autoStage = 2;
    }
    if ((opt.autoMode == L"overlay" || opt.autoMode == L"drag") && autoStage == 1 && now - autoTime > 0.45) {
        autoLog(opt, L"hiding window");
        ShowWindow(hwnd, SW_HIDE);
        autoStage = 20;
        autoTime = now;
    }
    if (autoStage == 20 && now - autoTime > 0.16) {
        autoLog(opt, L"starting overlay");
        startCaptureOverlay();
        autoLog(opt, overlay ? L"overlay created" : L"overlay failed");
        if (opt.autoMode == L"drag") swscanf(opt.autoArg.c_str(), L"%d,%d,%d,%d", &dx1, &dy1, &dx2, &dy2);
        autoStage = 21;
        autoTime = now;
    }
    if (autoStage == 21 && now - autoTime > 0.55) {
        autoLog(opt, L"stage 21 reached");
        if (opt.autoMode == L"overlay") {
            if (overlay) overlay->setDemoRect(300, 300, 900, 700);
            autoStage = 22;
            autoTime = now;
        } else {
            sendMouse(MOUSEEVENTF_MOVE, dx1, dy1);
            sendMouse(MOUSEEVENTF_LEFTDOWN, dx1, dy1);
            dragStep = 0;
            autoStage = 22;
            autoTime = now;
        }
    }
    if (autoStage == 22 && opt.autoMode == L"overlay" && now - autoTime > 0.3) {
        autoLog(opt, L"stage 22 screenshot");
        ScreenGrab g;
        if (grabScreen(g)) {
            std::vector<uint8_t> png;
            if (encodePng(g.bgra.data(), g.w, g.h, png))
                writeFileBytes(opt.shotPath + L".overlay.png", png.data(), png.size());
        }
        if (overlay) overlay->abort();
        overlay.reset();
        showWindow(true);
        autoStage = 99;
        PostQuitMessage(0);
    }
    if (autoStage == 22 && opt.autoMode == L"drag" && now - autoTime > 0.02) {
        if (dragStep < 14) {
            float t = (float)(dragStep + 1) / 14.f;
            sendMouse(MOUSEEVENTF_MOVE, (int)(dx1 + (dx2 - dx1) * t), (int)(dy1 + (dy2 - dy1) * t));
            dragStep++;
            autoTime = now;
        } else {
            sendMouse(MOUSEEVENTF_LEFTUP, dx2, dy2);
            autoStage = 23;
            autoTime = now;
        }
    }
    if (autoStage == 23 && hasPhoto) {
        input = opt.autoQuestion;
        caret = selAnchor = input.size();
        sendQuery();
        autoStage = 2;
    }
    if (opt.autoMode == L"scroll" && autoStage == 2 && (status == Phase::Done || status == Phase::Error)) {
        sendWheel(-120);
        sendWheel(-120);
        sendWheel(-120);
        autoStage = 4;
        autoTime = now;
    }
    if (autoStage == 4 && now - autoTime > 0.7) {
        autoStage = 3;
        autoTime = now;
    }
    if (autoStage == 2 && (status == Phase::Error || (status == Phase::Done && now - lastPartialApply > 0.8))) {
        autoStage = 3;
        autoTime = now;
    }
    if (autoStage == 3 && now - autoTime > 1.1) {
        saveOwnScreenshot();
        autoStage = 99;
        if (!opt.shotPath.empty()) PostQuitMessage(0);
    }
}

// ------------------------------------------------------------------ window proc

LRESULT CALLBACK App::WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    App* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = (CREATESTRUCTW*)lp;
        self = (App*)cs->lpCreateParams;
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)self);
        if (self) self->hwnd = h;
    } else {
        self = (App*)GetWindowLongPtrW(h, GWLP_USERDATA);
    }
    if (self) return self->proc(h, msg, wp, lp);
    return DefWindowProcW(h, msg, wp, lp);
}

LRESULT App::proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_NCCREATE:
            return TRUE;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            BeginPaint(h, &ps);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_TIMER:
            if (wp == kTimerFrame) {
                tick();
            } else if (wp == kTimerCapture) {
                KillTimer(h, kTimerCapture);
                capturePending = false;
                startCaptureOverlay();
            }
            return 0;
        case WM_MOUSEACTIVATE:
            return MA_ACTIVATE;
        case WM_MOUSEMOVE: {
            if (!tracking) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, h, 0};
                TrackMouseEvent(&tme);
                tracking = true;
            }
            onMouseMove(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            return 0;
        }
        case WM_MOUSELEAVE:
            tracking = false;
            hover = HNone;
            cursorType = 0;
            dirty = true;
            return 0;
        case WM_LBUTTONDOWN:
            onMouseDown(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            return 0;
        case WM_LBUTTONUP:
            onMouseUp(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            return 0;
        case WM_MOUSEWHEEL:
            onWheel(GET_WHEEL_DELTA_WPARAM(wp));
            return 0;
        case WM_CHAR:
            onChar((wchar_t)wp);
            return 0;
        case WM_KEYDOWN:
            onKeyDown(wp);
            return 0;
        case WM_SETCURSOR: {
            int ct = cursorType;
            SetCursor(LoadCursorW(nullptr, ct == 2 ? IDC_IBEAM : ct == 1 ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }
        case WM_HOTKEY:
            if (wp == 1) toggleWindow();
            return 0;
        case WM_COMMAND:
            switch (LOWORD(wp)) {
                case 1: toggleWindow(); break;
                case 2: newChat(); showWindow(true); break;
                case 3: PostMessageW(h, WM_CLOSE, 0, 0); break;
                case 4: openOnboarding(false); break;
                case 5: startAddAccountFromTray(); break;
                default: break;
            }
            return 0;
        case kMsgTray:
            if (lp == WM_LBUTTONUP || lp == WM_LBUTTONDBLCLK) toggleWindow();
            if (lp == WM_RBUTTONUP) trayPopup(this, h);
            return 0;
        case kMsgResult:
            onResult((ResultPayload*)lp);
            return 0;
        case kMsgPartial: {
            std::unique_ptr<std::wstring> text((std::wstring*)lp);
            if (text) {
                pendingPartial = *text;
                hasPendingPartial = true;
            }
            return 0;
        }
        case kMsgStt: {
            std::unique_ptr<SttPayload> p((SttPayload*)lp);
            if ((unsigned)wp != sttGen) return 0;
            recognizing = false;
            dirty = true;
            if (!p) return 0;
            if (!p->error.empty()) {
                showToast(p->error);
            } else {
                applyRecognized(p->text);
                showWindow(true);
            }
            return 0;
        }
        case kMsgUpdate: {
            std::unique_ptr<UpdatePayload> p((UpdatePayload*)lp);
            if (p) onUpdatePayload(p.get());
            return 0;
        }
        case kMsgShow:
            showWindow(true);
            return 0;
        case WM_DPICHANGED: {
            dpi = HIWORD(wp);
            S = (float)dpi / 96.f;
            RECT* pr = (RECT*)lp;
            if (pr) {
                winX = pr->left;
                winY = pr->top;
            }
            updateGeometry();
            SetWindowPos(h, nullptr, winX, winY, winW, winH, SWP_NOZORDER | SWP_NOACTIVATE);
            buildHitRects();
            dirty = true;
            return 0;
        }
        case kMsgCaptureDone:
            overlay.reset();
            hover = HNone;
            dirty = true;
            return 0;
        case kMsgCaptureCancel:
            overlay.reset();
            hover = HNone;
            dirty = true;
            return 0;
        case WM_CLOSE:
            maybeApplyUpdateOnExit();
            DestroyWindow(h);
            return 0;
        case WM_DESTROY:
            if (updateWorker.joinable()) updateWorker.detach();
            KillTimer(h, kTimerFrame);
            UnregisterHotKey(h, 1);
            trayRemove(h);
            recorder.stop();
            webAuth.cancel();
            if (onboarding) onboarding->close();
            PostQuitMessage(0);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(h, msg, wp, lp);
}
