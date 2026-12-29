#include "layout_text.h"

#include <algorithm>
#include <cmath>

#include "theme.h"

namespace {

struct TextStyle {
    float px = 14.5f;
    bool bold = false;
    bool italic = false;
    bool mono = false;
    uint32_t color = theme::kText;
};

class Flow {
public:
    Flow(AnswerLayout& layout, const MeasureFn& measure) : L(layout), M(measure) {}

    float measureText(const std::wstring& s, uint8_t flags, float px, bool mono) const {
        if (s.empty()) return 0.f;
        bool bold = (flags & F_BOLD) != 0;
        bool italic = (flags & F_ITALIC) != 0;
        return M(s, mono, px, bold, italic);
    }

    // Flows runs starting at (originX, y) within maxW; returns y below the last line.
    float addRuns(const std::vector<Run>& runs, const TextStyle& ts, float originX, float maxW, float y) {
        float curX = originX;
        bool lineHas = false;
        float pendingSpace = 0.f;
        float lineH = ts.px * 1.42f;
        bool wroteAny = false;

        auto newLine = [&]() {
            y += lineH;
            curX = originX;
            lineHas = false;
            pendingSpace = 0.f;
        };

        auto placeWord = [&](const std::wstring& word, uint8_t flags, float px, bool mono, uint32_t color) {
            float w = measureText(word, flags, px, mono);
            L.texts.push_back(DrawTextOp{word, flags, mono, px, curX, y, w, color});
            if ((flags & F_CODE) != 0) {
                L.rects.push_back(DrawRectOp{curX - 2.5f, y + px * 0.14f, w + 5.f, px * 1.26f, 4.f,
                                             theme::kInlineCodeBg, 0, 0});
            }
        };

        for (const auto& run : runs) {
            if (run.text.empty()) continue;
            uint8_t flags = 0;
            bool bold = ts.bold || run.bold;
            bool italic = ts.italic || run.italic;
            bool mono = ts.mono;
            float px = ts.px;
            uint32_t color = ts.color;
            if (run.code && !ts.mono) {
                flags |= F_CODE;
                mono = true;
                px = std::max(10.2f, ts.px - 1.0f);
                color = theme::kInlineCodeText;
            } else if (run.code) {
                mono = true;
            }
            if (bold) flags |= F_BOLD;
            if (italic) flags |= F_ITALIC;
            if (run.strike) flags |= F_STRIKE;
            if (!run.link.empty()) {
                flags |= F_LINK;
                color = theme::kLink;
            }
            if ((flags & F_CODE) != 0) lineH = std::max(lineH, px * 1.42f);

            const std::wstring& text = run.text;
            size_t i = 0, n = text.size();
            while (i < n) {
                wchar_t c = text[i];
                if (c == L'\n') {
                    if (lineHas || wroteAny) newLine();
                    i++;
                    continue;
                }
                if (c == L' ' || c == L'\t') {
                    if (lineHas) pendingSpace = measureText(L" ", flags, px, mono);
                    i++;
                    continue;
                }
                size_t j = i;
                while (j < n && text[j] != L' ' && text[j] != L'\t' && text[j] != L'\n') j++;
                std::wstring word = text.substr(i, j - i);
                i = j;
                float ww = measureText(word, flags, px, mono);
                if (lineHas && curX + pendingSpace + ww > originX + maxW + 0.01f) {
                    newLine();
                }
                if (!lineHas) pendingSpace = 0.f;
                if (ww > maxW + 0.01f) {
                    // Hard-break an overlong word.
                    std::wstring chunk;
                    for (wchar_t wc : word) {
                        std::wstring probe = chunk;
                        probe.push_back(wc);
                        float tw = measureText(probe, flags, px, mono);
                        if (lineHas && curX + pendingSpace + tw > originX + maxW + 0.01f) {
                            if (!chunk.empty()) {
                                if (lineHas && pendingSpace > 0.f) curX += pendingSpace;
                                placeWord(chunk, flags, px, mono, color);
                                curX += measureText(chunk, flags, px, mono);
                                wroteAny = true;
                            }
                            chunk.clear();
                            newLine();
                        }
                        chunk.push_back(wc);
                    }
                    if (!chunk.empty()) {
                        if (lineHas && pendingSpace > 0.f) curX += pendingSpace;
                        placeWord(chunk, flags, px, mono, color);
                        curX += measureText(chunk, flags, px, mono);
                        lineHas = true;
                        wroteAny = true;
                        pendingSpace = 0.f;
                    }
                    continue;
                }
                if (lineHas && pendingSpace > 0.f) curX += pendingSpace;
                placeWord(word, flags, px, mono, color);
                curX += ww;
                lineHas = true;
                wroteAny = true;
                pendingSpace = 0.f;
            }
        }
        if (lineHas) y += lineH;
        return y;
    }

    AnswerLayout& L;
    const MeasureFn& M;
};

std::wstring runsJoined(const std::vector<Run>& runs) {
    std::wstring out;
    for (const auto& r : runs) out += r.text;
    return out;
}

float naturalWidth(const std::vector<Run>& runs, float px, bool bold, const MeasureFn& m) {
    float w = 0;
    for (const auto& r : runs) {
        bool b = bold || r.bold;
        bool mono = r.code;
        float rpx = r.code ? std::max(10.2f, px - 1.0f) : px;
        w += m(r.text, mono, rpx, b, r.italic);
    }
    return w;
}

void buildTable(AnswerLayout& L, const Block& b, float width, float& y, const MeasureFn& m) {
    const float px = 11.8f;
    Flow flow(L, m);  // flow uses L directly; local text style handled in addRuns
    size_t cols = b.header.size();
    for (const auto& row : b.rows) cols = std::max(cols, row.size());
    if (cols == 0) return;

    std::vector<float> nat(cols, 0.f);
    auto measureCells = [&](const std::vector<std::vector<Run>>& cells, bool bold) {
        for (size_t i = 0; i < cells.size() && i < cols; ++i)
            nat[i] = std::max(nat[i], naturalWidth(cells[i], px, bold, m));
    };
    measureCells(b.header, true);
    for (const auto& row : b.rows) measureCells(row, false);
    for (size_t i = 0; i < cols; ++i) nat[i] += 2.f;

    std::vector<float> colW(cols, 0.f);
    float totalNat = 0.f;
    for (size_t i = 0; i < cols; ++i) totalNat += nat[i] + 16.f;
    for (size_t i = 0; i < cols; ++i) colW[i] = std::max(32.f, (nat[i] + 16.f) * width / std::max(1.f, totalNat));
    float sum = 0.f;
    for (float w : colW) sum += w;
    if (sum > width) {
        float k = width / sum;
        for (auto& w : colW) w *= k;
    }

    float startY = y;
    struct RowRef {
        const std::vector<std::vector<Run>>* cells;
        bool header;
    };
    std::vector<RowRef> rows;
    if (!b.header.empty()) rows.push_back({&b.header, true});
    for (const auto& r : b.rows) rows.push_back({&r, false});

    float headerBottom = startY;
    std::vector<float> separators;
    for (size_t ri = 0; ri < rows.size(); ++ri) {
        float rowY = y;
        float maxBottom = y;
        float colX = 0.f;
        const auto& cells = *rows[ri].cells;
        for (size_t ci = 0; ci < cols; ++ci) {
            if (ci < cells.size()) {
                std::vector<Run> rr = cells[ci];
                if (rows[ri].header)
                    for (auto& r : rr) r.bold = true;
                TextStyle ts{px, rows[ri].header, false, false, rows[ri].header ? theme::kTextStrong : theme::kText};
                float bottom = flow.addRuns(rr, ts, colX + 7.f, colW[ci] - 14.f, rowY + 4.f);
                maxBottom = std::max(maxBottom, bottom);
            }
            colX += colW[ci];
        }
        y = maxBottom + 4.f;
        if (ri == 0 && rows[ri].header) headerBottom = y;
        separators.push_back(y);
    }
    float totalH = y - startY;
    if (totalH < 6.f) return;
    // Backgrounds (rects render behind text).
    L.rects.push_back(DrawRectOp{0, startY, width, totalH, 9.f, theme::kTableBg, theme::kCodeBorder, 1.f});
    if (rows.front().header)
        L.rects.push_back(DrawRectOp{0, startY, width, headerBottom - startY, 9.f, 0x12FFFFFF, 0, 0});
    for (size_t i = 0; i + 1 < separators.size(); ++i)
        L.rects.push_back(DrawRectOp{0, separators[i] - 0.5f, width, 1.f, 0.f, theme::kTableLine, 0, 0});
}

std::vector<std::wstring> wrapCodeLines(const std::wstring& code, const MeasureFn& m, float px, float maxW) {
    std::vector<std::wstring> out;
    for (const auto& srcLine : [&] {
             std::vector<std::wstring> v;
             std::wstring cur;
             for (wchar_t c : code) {
                 if (c == L'\n') {
                     v.push_back(cur);
                     cur.clear();
                 } else if (c != L'\r') {
                     cur.push_back(c);
                 }
             }
             v.push_back(cur);
             return v;
         }()) {
        if (m(srcLine, true, px, false, false) <= maxW) {
            out.push_back(srcLine);
            continue;
        }
        std::wstring cur;
        for (wchar_t c : srcLine) {
            std::wstring probe = cur;
            probe.push_back(c);
            if (m(probe, true, px, false, false) > maxW && !cur.empty()) {
                out.push_back(cur);
                cur.clear();
            }
            cur.push_back(c);
        }
        out.push_back(cur);
    }
    return out;
}

}  // namespace

AnswerLayout buildAnswerLayout(const std::vector<Block>& blocks, float width, const MeasureFn& measure) {
    AnswerLayout L;
    L.width = width;
    Flow flow(L, measure);
    const float bodyPx = 13.4f;
    float y = 0.f;
    bool first = true;

    for (const auto& b : blocks) {
        switch (b.kind) {
            case Block::Heading: {
                if (!first) y += 7.f;
                TextStyle ts;
                ts.px = b.level <= 2 ? 16.2f : 14.6f;
                ts.bold = true;
                ts.color = theme::kTextStrong;
                y = flow.addRuns(b.runs, ts, 0.f, width, y);
                y += 8.f;
                break;
            }
            case Block::Paragraph: {
                TextStyle ts;
                ts.px = bodyPx;
                ts.color = theme::kText;
                y = flow.addRuns(b.runs, ts, 0.f, width, y);
                y += 10.f;
                break;
            }
            case Block::Quote: {
                float startY = y;
                TextStyle ts;
                ts.px = bodyPx;
                ts.italic = true;
                ts.color = theme::kQuoteText;
                y = flow.addRuns(b.runs, ts, 13.f, width - 13.f, y);
                L.rects.push_back(DrawRectOp{1.f, startY + 2.f, 2.6f, std::max(5.f, y - startY - 4.f), 1.3f,
                                             theme::kAccent, 0, 0});
                y += 10.f;
                break;
            }
            case Block::List: {
                int counter = 0;
                for (size_t idx = 0; idx < b.items.size(); ++idx) {
                    const auto& item = b.items[idx];
                    int depth = item.first;
                    float indent = depth * 15.f;
                    float itemY = y;
                    TextStyle ts;
                    ts.px = bodyPx;
                    ts.color = theme::kText;
                    if (b.ordered) {
                        counter++;
                        int shown = idx < b.numbers.size() && b.numbers[idx] > 0 ? b.numbers[idx] : counter;
                        std::wstring num = std::to_wstring(shown) + L".";
                        float nw = measure(num, false, bodyPx, false, false);
                        L.texts.push_back(DrawTextOp{num, 0, false, bodyPx, indent + 1.5f, itemY, nw, theme::kAccent});
                        y = flow.addRuns(item.second, ts, indent + std::max(17.f, nw + 6.5f), width - indent - 23.f, itemY);
                    } else {
                        L.rects.push_back(DrawRectOp{indent + 3.f, itemY + bodyPx * 0.60f, 4.8f, 4.8f, 2.4f,
                                                     theme::argb(185, 255, 255, 255), 0, 0});
                        y = flow.addRuns(item.second, ts, indent + 15.f, width - indent - 15.f, itemY);
                    }
                    y += 4.5f;
                }
                y += 6.f;
                break;
            }
            case Block::Code: {
                const float cpx = 12.f;
                const float lineH = 18.5f;
                const float pad = 11.f;
                std::wstring code = b.code;
                while (!code.empty() && code.back() == L'\n') code.pop_back();
                auto lines = wrapCodeLines(code, measure, cpx, width - pad * 2.f);
                float labelH = b.lang.empty() ? 0.f : 14.f;
                float h = pad + labelH + (float)lines.size() * lineH + pad - 2.f;
                L.rects.push_back(DrawRectOp{0, y, width, h, 10.f, theme::kCodeBg, theme::kCodeBorder, 1.f});
                if (!b.lang.empty()) {
                    std::wstring label = b.lang;
                    for (auto& c : label)
                        if (c >= L'a' && c <= L'z') c = (wchar_t)(c - 32);
                    L.texts.push_back(DrawTextOp{label, 0, true, 10.f, pad, y + 6.f,
                                                 measure(label, true, 10.f, false, false), theme::kTextMuted});
                }
                float ly = y + pad + labelH - 2.f;
                for (const auto& line : lines) {
                    if (!line.empty())
                        L.texts.push_back(DrawTextOp{line, 0, true, cpx, pad, ly,
                                                     measure(line, true, cpx, false, false), theme::kCodeText});
                    ly += lineH;
                }
                y += h + 11.f;
                break;
            }
            case Block::Table: {
                buildTable(L, b, width, y, measure);
                y += 11.f;
                break;
            }
        }
        first = false;
    }
    L.height = std::max(0.f, y - 2.f);
    return L;
}

AnswerLayout buildPlainLayout(const std::wstring& text, float width, float px, uint32_t color,
                              const MeasureFn& measure) {
    AnswerLayout L;
    L.width = width;
    Flow flow(L, measure);
    std::vector<Run> runs;
    Run r;
    r.text = text;
    runs.push_back(r);
    TextStyle ts;
    ts.px = px;
    ts.color = color;
    L.height = flow.addRuns(runs, ts, 0.f, width, 0.f);
    return L;
}

