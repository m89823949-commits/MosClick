#include "recorder.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

static const int kRate = 16000;
static const int kChunkMs = 50;
static const int kChunkBytes = kRate / 1000 * kChunkMs * 2;
static const int kMaxSeconds = 26;  // a little slack over the 25 s limit

static double nowSeconds() {
    using namespace std::chrono;
    return (double)duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count() / 1000.0;
}

VoiceRecorder::~VoiceRecorder() {
    stop();
}

bool VoiceRecorder::start() {
    if (active_.load()) return true;
    if (th_.joinable()) th_.join();
    stop_ = false;
    pcm_.assign((size_t)kRate * 2 * kMaxSeconds, 0);
    pcmSize_ = 0;
    level_ = 0.f;
    WAVEFORMATEX fmt{};
    fmt.wFormatTag = WAVE_FORMAT_PCM;
    fmt.nChannels = 1;
    fmt.nSamplesPerSec = kRate;
    fmt.wBitsPerSample = 16;
    fmt.nBlockAlign = (WORD)(fmt.nChannels * fmt.wBitsPerSample / 8);
    fmt.nAvgBytesPerSec = fmt.nSamplesPerSec * fmt.nBlockAlign;
    if (waveInOpen(&hwi_, WAVE_MAPPER, &fmt, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
        hwi_ = nullptr;
        return false;
    }
    startedAt_ = nowSeconds();
    active_ = true;
    th_ = std::thread([this] { loop(); });
    return true;
}

void VoiceRecorder::loop() {
    const int kBufs = 6;
    std::vector<std::vector<uint8_t>> bufs(kBufs, std::vector<uint8_t>(kChunkBytes));
    std::vector<WAVEHDR> hdrs(kBufs);
    for (int i = 0; i < kBufs; ++i) {
        memset(&hdrs[i], 0, sizeof(WAVEHDR));
        hdrs[i].lpData = (LPSTR)bufs[i].data();
        hdrs[i].dwBufferLength = kChunkBytes;
        waveInPrepareHeader(hwi_, &hdrs[i], sizeof(WAVEHDR));
        waveInAddBuffer(hwi_, &hdrs[i], sizeof(WAVEHDR));
    }
    if (waveInStart(hwi_) != MMSYSERR_NOERROR) {
        for (int i = 0; i < kBufs; ++i) waveInUnprepareHeader(hwi_, &hdrs[i], sizeof(WAVEHDR));
        waveInClose(hwi_);
        hwi_ = nullptr;
        level_ = 0.f;
        active_ = false;
        return;
    }
    while (!stop_.load()) {
        bool any = false;
        for (int i = 0; i < kBufs; ++i) {
            if (!(hdrs[i].dwFlags & WHDR_DONE)) continue;
            any = true;
            size_t n = hdrs[i].dwBytesRecorded;
            size_t pos = pcmSize_.load();
            if (n > 0 && pos + n <= pcm_.size()) {
                memcpy(pcm_.data() + pos, bufs[i].data(), n);
                pcmSize_ = pos + n;
            }
            const int16_t* s = (const int16_t*)bufs[i].data();
            int cnt = (int)(n / 2);
            double acc = 0;
            for (int k = 0; k < cnt; ++k) acc += (double)s[k] * (double)s[k];
            float rms = cnt > 0 ? (float)std::sqrt(acc / cnt) / 32768.f : 0.f;
            level_ = std::min(1.f, rms * 7.f);
            waveInAddBuffer(hwi_, &hdrs[i], sizeof(WAVEHDR));
        }
        Sleep(any ? 2 : 6);
    }
    waveInStop(hwi_);
    waveInReset(hwi_);
    for (int i = 0; i < kBufs; ++i) {
        if ((hdrs[i].dwFlags & WHDR_DONE) && hdrs[i].dwBytesRecorded > 0) {
            size_t n = hdrs[i].dwBytesRecorded;
            size_t pos = pcmSize_.load();
            if (pos + n <= pcm_.size()) {
                memcpy(pcm_.data() + pos, bufs[i].data(), n);
                pcmSize_ = pos + n;
            }
        }
        waveInUnprepareHeader(hwi_, &hdrs[i], sizeof(WAVEHDR));
    }
    waveInClose(hwi_);
    hwi_ = nullptr;
    level_ = 0.f;
    active_ = false;
}

void VoiceRecorder::stop() {
    if (th_.joinable()) {
        stop_ = true;
        th_.join();
    }
}

double VoiceRecorder::seconds() const {
    if (!active_.load()) return 0.0;
    return std::max(0.0, nowSeconds() - startedAt_);
}

std::vector<uint8_t> VoiceRecorder::wav() const {
    return sliceWav(0);
}

std::vector<uint8_t> VoiceRecorder::sliceWav(size_t fromByte) const {
    size_t total = pcmSize_.load();
    if (total > pcm_.size()) total = pcm_.size();
    if (fromByte > total) fromByte = total;
    size_t n = total - fromByte;
    std::vector<uint8_t> out(44 + n);
    auto put32 = [&](size_t off, uint32_t v) { memcpy(out.data() + off, &v, 4); };
    auto put16 = [&](size_t off, uint16_t v) { memcpy(out.data() + off, &v, 2); };
    memcpy(out.data(), "RIFF", 4);
    put32(4, (uint32_t)(36 + n));
    memcpy(out.data() + 8, "WAVEfmt ", 8);
    put32(16, 16);
    put16(20, 1);  // PCM
    put16(22, 1);  // mono
    put32(24, kRate);
    put32(28, kRate * 2);
    put16(32, 2);
    put16(34, 16);
    memcpy(out.data() + 36, "data", 4);
    put32(40, (uint32_t)n);
    if (n) memcpy(out.data() + 44, pcm_.data() + fromByte, n);
    return out;
}
