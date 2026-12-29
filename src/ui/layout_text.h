#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "../core/blocks.h"

enum : uint8_t { F_BOLD = 1, F_ITALIC = 2, F_CODE = 4, F_STRIKE = 8, F_LINK = 16 };

struct DrawTextOp {
    std::wstring text;
    uint8_t flags = 0;
    bool mono = false;
    float px = 14.f;
    float x = 0, y = 0, w = 0;
    uint32_t color = 0xFFFFFFFF;
};

struct DrawRectOp {
    float x = 0, y = 0, w = 0, h = 0, r = 0;
    uint32_t fill = 0;
    uint32_t stroke = 0;
    float strokeW = 0;
};

struct AnswerLayout {
    std::vector<DrawRectOp> rects;
    std::vector<DrawTextOp> texts;
    float height = 0;
    float width = 0;
};

using MeasureFn = std::function<float(const std::wstring&, bool mono, float px, bool bold, bool italic)>;

// Lays out answer blocks into absolute-positioned draw ops (DIP units).
AnswerLayout buildAnswerLayout(const std::vector<Block>& blocks, float width, const MeasureFn& measure);

// Simple wrapped plain text (used for error messages and the question header).
AnswerLayout buildPlainLayout(const std::wstring& text, float width, float px, uint32_t color,
                              const MeasureFn& measure);
