#pragma once

#include <cstdint>

namespace theme {

constexpr uint32_t argb(uint8_t a, uint8_t r, uint8_t g, uint8_t b) {
    return ((uint32_t)a << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

// Monochrome palette: black surfaces, white ink.
constexpr uint32_t kText = 0xFFEBEBEE;
constexpr uint32_t kTextStrong = 0xFFFFFFFF;
constexpr uint32_t kTextDim = 0xFF9A9AA2;
constexpr uint32_t kTextMuted = 0xFF6C6C74;
constexpr uint32_t kAccent = 0xFFFFFFFF;
constexpr uint32_t kAccent2 = 0xFFC9C9CF;
constexpr uint32_t kLink = 0xFFF4F4F6;
constexpr uint32_t kCodeBg = 0xFF0B0B0E;
constexpr uint32_t kCodeBorder = 0x1FFFFFFF;
constexpr uint32_t kCodeText = 0xFFE6E6EA;
constexpr uint32_t kInlineCodeBg = 0xFF1E1E23;
constexpr uint32_t kInlineCodeText = 0xFFF6F6F8;
constexpr uint32_t kQuoteText = 0xFFB2B2B9;
constexpr uint32_t kError = 0xFFD8D8DE;
constexpr uint32_t kPanelBorder = 0x26FFFFFF;
constexpr uint32_t kTableBg = 0xFF101014;
constexpr uint32_t kTableLine = 0x18FFFFFF;

}  // namespace theme
