#pragma once

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <thread>
#include <vector>

// Microphone capture: 16 kHz mono 16-bit PCM, exposed as a ready WAV.
class VoiceRecorder {
public:
    ~VoiceRecorder();

    bool start();
    void stop();
    bool recording() const { return active_.load(); }
    float level() const { return level_.load(); }
    double seconds() const;
    std::vector<uint8_t> wav() const;
    std::vector<uint8_t> sliceWav(size_t fromByte) const;
    size_t pcmBytes() const { return pcmSize_.load(); }

private:
    void loop();

    HWAVEIN hwi_ = nullptr;
    std::thread th_;
    std::atomic<bool> active_{false};
    std::atomic<bool> stop_{false};
    std::atomic<float> level_{0.f};
    std::atomic<size_t> pcmSize_{0};
    std::vector<uint8_t> pcm_;
    double startedAt_ = 0.0;
};
