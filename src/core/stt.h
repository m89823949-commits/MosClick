#pragma once

#include <cstdint>
#include <string>
#include <vector>

// Recognizes Russian speech from a 16-bit PCM WAV via Google's free speech API.
bool googleRecognizeWav(const std::vector<uint8_t>& wav, std::wstring& text, std::wstring& err);
