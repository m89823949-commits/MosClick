#include "markdown.h"

#include <algorithm>

#include "latex.h"
#include "strutil.h"

namespace {

void pushRuns(std::vector<Run>& runs, const std::wstring& text) {
    size_t i = 0;
    std::wstring cur;
    auto flush = [&]() {
        if (!cur.empty()) {
            Run r;
            r.text = cur;
            runs.push_back(r);
            cur.clear();
        }
    };
    while (i < text.size()) {
        wchar_t c = text[i];
        if (c == L'[') {
            size_t rb = text.find(L']', i + 1);
            if (rb != std::wstring::npos && rb + 1 < text.size() && text[rb + 1] == L'(') {
                size_t rp = text.find(L')', rb + 2);
                if (rp != std::wstring::npos) {
                    cur += text.substr(i + 1, rb - i - 1);
                    i = rp + 1;
                    continue;
                }
            }
        }
        if ((c == L'*' || c == L'_' || c == L'`') && i + 1 < text.size()) {
            if (c == L'`') {
                size_t e = text.find(L'`', i + 1);
                if (e != std::wstring::npos) {
                    flush();
                    Run r;
                    r.code = true;
                    r.text = text.substr(i + 1, e - i - 1);
                    runs.push_back(r);
                    i = e + 1;
                    continue;
                }
            } else if (text[i + 1] == c) {
                size_t e = text.find(std::wstring(2, c), i + 2);
                if (e != std::wstring::npos) {
                    flush();
                    Run r;
                    r.bold = true;
                    r.text = text.substr(i + 2, e - i - 2);
                    runs.push_back(r);
                    i = e + 2;
                    continue;
                }
            } else {
                size_t e = text.find(c, i + 1);
                if (e != std::wstring::npos && e > i + 1) {
                    flush();
                    Run r;
                    r.italic = true;
                    r.text = text.substr(i + 1, e - i - 1);
                    runs.push_back(r);
                    i = e + 1;
                    continue;
                }
            }
        }
        cur += c;
        ++i;
    }
    flush();
}

// $$…$$, $…$, \(…\), \[…\] -> readable unicode text
std::wstring mathToText(const std::wstring& in) {
    std::wstring out;
    size_t i = 0;
    while (i < in.size()) {
        if (in[i] == L'$') {
            bool dbl = i + 1 < in.size() && in[i + 1] == L'$';
            size_t start = i + (dbl ? 2 : 1);
            size_t close = std::wstring::npos;
            for (size_t j = start; j < in.size(); ++j) {
                if (in[j] == L'$' && (!dbl || (j + 1 < in.size() && in[j + 1] == L'$'))) {
                    close = j;
                    break;
                }
                if (!dbl && in[j] == L'\n') break;
                if (dbl && j - start > 4000) break;
            }
            if (close != std::wstring::npos && close > start) {
                out += latexToText(in.substr(start, close - start));
                i = close + (dbl ? 2 : 1);
                continue;
            }
        }
        if (in[i] == L'\\' && i + 1 < in.size() && (in[i + 1] == L'(' || in[i + 1] == L'[')) {
            std::wstring closer = in[i + 1] == L'(' ? L"\\)" : L"\\]";
            size_t close = in.find(closer, i + 2);
            if (close != std::wstring::npos) {
                out += latexToText(in.substr(i + 2, close - i - 2));
                i = close + 2;
                continue;
            }
        }
        out += in[i++];
    }
    return out;
}

}  // namespace

std::vector<Block> markdownToBlocks(const std::wstring& md) {
    std::vector<Block> blocks;
    std::wstring text = md;
    text = replaceAllW(text, L"\r\n", L"\n");
    text = mathToText(text);
    std::vector<std::wstring> lines = splitChar(text, L'\n');
    std::vector<std::wstring> para;
    auto flushPara = [&]() {
        if (para.empty()) return;
        Block b;
        b.kind = Block::Paragraph;
        std::wstring joined;
        for (size_t i = 0; i < para.size(); ++i) {
            if (i) joined += L" ";
            joined += trimW(para[i]);
        }
        pushRuns(b.runs, joined);
        if (!b.runs.empty()) blocks.push_back(b);
        para.clear();
    };
    size_t i = 0;
    while (i < lines.size()) {
        std::wstring line = lines[i];
        std::wstring t = trimW(line);
        if (t.empty()) {
            flushPara();
            ++i;
            continue;
        }
        if (t.rfind(L"```", 0) == 0) {
            flushPara();
            Block b;
            b.kind = Block::Code;
            b.lang = trimW(t.substr(3));
            std::wstring code;
            ++i;
            while (i < lines.size() && trimW(lines[i]).rfind(L"```", 0) != 0) {
                code += lines[i];
                code += L"\n";
                ++i;
            }
            if (i < lines.size()) ++i;
            b.code = code;
            blocks.push_back(b);
            continue;
        }
        if (t[0] == L'#') {
            size_t lvl = 0;
            while (lvl < t.size() && t[lvl] == L'#') ++lvl;
            if (lvl <= 4 && lvl < t.size() && t[lvl] == L' ') {
                flushPara();
                Block b;
                b.kind = Block::Heading;
                b.level = (int)lvl;
                pushRuns(b.runs, trimW(t.substr(lvl + 1)));
                blocks.push_back(b);
                ++i;
                continue;
            }
        }
        if (t.size() >= 3) {
            bool hr = true;
            for (wchar_t ch : t) {
                if (ch != L'-' && ch != L'*' && ch != L'_' && ch != L' ') {
                    hr = false;
                    break;
                }
            }
            if (hr) {
                flushPara();
                ++i;
                continue;
            }
        }
        bool bullet = (t.rfind(L"- ", 0) == 0) || (t.rfind(L"* ", 0) == 0) || (t.rfind(L"• ", 0) == 0);
        bool ordered = false;
        size_t dot = t.find(L". ");
        if (!bullet && dot != std::wstring::npos && dot <= 3 && dot > 0) {
            bool digits = true;
            for (size_t k = 0; k < dot; ++k)
                if (t[k] < L'0' || t[k] > L'9') digits = false;
            ordered = digits;
        }
        if (bullet || ordered) {
            flushPara();
            Block b;
            b.kind = Block::List;
            b.ordered = ordered;
            while (i < lines.size()) {
                std::wstring raw = lines[i];
                std::wstring lt = trimW(raw);
                bool isB = (lt.rfind(L"- ", 0) == 0) || (lt.rfind(L"* ", 0) == 0) || (lt.rfind(L"• ", 0) == 0);
                size_t d2 = lt.find(L". ");
                bool isO = false;
                if (!isB && d2 != std::wstring::npos && d2 <= 3 && d2 > 0) {
                    isO = true;
                    for (size_t k = 0; k < d2; ++k)
                        if (lt[k] < L'0' || lt[k] > L'9') isO = false;
                }
                if (!isB && !isO) break;
                size_t lead = raw.find_first_not_of(L" \t");
                if (lead == std::wstring::npos) lead = 0;
                int depth = (int)std::min<size_t>(3, lead / 2);
                std::wstring item = isB ? lt.substr(2) : lt.substr(d2 + 2);
                std::vector<Run> runs;
                pushRuns(runs, trimW(item));
                b.items.emplace_back(depth, runs);
                if (isO) {
                    b.numbers.push_back(_wtoi(lt.c_str()));
                } else if (!b.numbers.empty()) {
                    b.numbers.clear();
                }
                ++i;
            }
            if (!b.items.empty()) blocks.push_back(b);
            continue;
        }
        if (t[0] == L'>') {
            flushPara();
            Block b;
            b.kind = Block::Quote;
            pushRuns(b.runs, trimW(t.substr(1)));
            blocks.push_back(b);
            ++i;
            continue;
        }
        para.push_back(line);
        ++i;
    }
    flushPara();
    return blocks;
}
