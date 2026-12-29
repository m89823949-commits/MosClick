#include "plaintext.h"

#include <map>

#include "strutil.h"

std::wstring runsText(const std::vector<Run>& runs) {
    std::wstring out;
    for (const auto& r : runs) out += r.text;
    return out;
}

std::wstring renderPlain(const std::vector<Block>& blocks) {
    std::wstring out;
    auto add = [&](const std::wstring& piece) {
        if (trimW(piece).empty()) return;
        if (!out.empty()) out += L"\n\n";
        out += piece;
    };
    for (const auto& b : blocks) {
        switch (b.kind) {
            case Block::Heading: {
                std::wstring t = trimW(runsText(b.runs));
                if (!t.empty()) add(L"▍ " + t);
                break;
            }
            case Block::Paragraph:
            case Block::Quote: {
                std::wstring t = trimW(runsText(b.runs));
                if (b.kind == Block::Quote) {
                    std::wstring q;
                    auto lines = splitChar(t, L'\n');
                    for (size_t i = 0; i < lines.size(); ++i) {
                        if (i) q += L"\n";
                        q += L"│ " + lines[i];
                    }
                    add(q);
                } else {
                    add(t);
                }
                break;
            }
            case Block::List: {
                std::wstring piece;
                std::map<int, int> counters;
                for (const auto& it : b.items) {
                    std::wstring t = trimW(runsText(it.second));
                    if (t.empty()) continue;
                    std::wstring marker;
                    if (b.ordered) {
                        counters[it.first] += 1;
                        marker = std::to_wstring(counters[it.first]) + L".";
                    } else {
                        marker = L"•";
                    }
                    if (!piece.empty()) piece += L"\n";
                    for (int k = 0; k < it.first; ++k) piece += L"  ";
                    piece += marker + L" " + t;
                }
                add(piece);
                break;
            }
            case Block::Code: {
                std::wstring code = b.code;
                while (!code.empty() && code.back() == L'\n') code.pop_back();
                add(code);
                break;
            }
            case Block::Table: {
                auto cellText = [](const std::vector<Run>& cell) { return trimW(runsText(cell)); };
                std::vector<std::wstring> header;
                for (const auto& c : b.header) header.push_back(cellText(c));
                std::wstring piece;
                for (const auto& row : b.rows) {
                    std::vector<std::wstring> cells;
                    bool any = false;
                    for (const auto& c : row) {
                        cells.push_back(cellText(c));
                        if (!cells.back().empty()) any = true;
                    }
                    if (!any) continue;
                    std::wstring line;
                    if (cells.size() == 2 && !header.empty()) {
                        if (!cells[0].empty())
                            line = L"• " + cells[0] + (cells[1].empty() ? L"" : L" — " + cells[1]);
                        else if (!cells[1].empty())
                            line = L"• " + cells[1];
                    } else if (!header.empty() && header.size() >= 3) {
                        if (!cells[0].empty()) line = L"▫ " + cells[0];
                        for (size_t i = 1; i < cells.size(); ++i) {
                            if (cells[i].empty()) continue;
                            std::wstring name = i < header.size() ? header[i] : L"";
                            if (!line.empty()) line += L"\n";
                            line += L"   • " + (name.empty() ? cells[i] : name + L": " + cells[i]);
                        }
                    } else {
                        line = L"• ";
                        bool first = true;
                        for (const auto& c : cells) {
                            if (c.empty()) continue;
                            if (!first) line += L" — ";
                            line += c;
                            first = false;
                        }
                    }
                    if (!line.empty()) {
                        if (!piece.empty()) piece += L"\n";
                        piece += line;
                    }
                }
                add(piece);
                break;
            }
        }
    }
    return trimW(out);
}
