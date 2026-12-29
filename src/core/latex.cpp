#include "latex.h"

#include <cwctype>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "strutil.h"

namespace {

const std::unordered_map<wchar_t, wchar_t>& supMap() {
    static const std::unordered_map<wchar_t, wchar_t> m = {
        {L'0', 0x2070}, {L'1', 0x00B9}, {L'2', 0x00B2}, {L'3', 0x00B3}, {L'4', 0x2074},
        {L'5', 0x2075}, {L'6', 0x2076}, {L'7', 0x2077}, {L'8', 0x2078}, {L'9', 0x2079},
        {L'+', 0x207A}, {L'-', 0x207B}, {L'\u2212', 0x207B}, {L'=', 0x207C}, {L'(', 0x207D},
        {L')', 0x207E}, {L'a', 0x1D43}, {L'b', 0x1D47}, {L'c', 0x1D9C}, {L'd', 0x1D48},
        {L'e', 0x1D49}, {L'f', 0x1DA0}, {L'g', 0x1D4D}, {L'h', 0x02B0}, {L'i', 0x2071},
        {L'j', 0x02B2}, {L'k', 0x1D4F}, {L'l', 0x02E1}, {L'm', 0x1D50}, {L'n', 0x207F},
        {L'o', 0x1D52}, {L'p', 0x1D56}, {L'r', 0x02B3}, {L's', 0x02E2}, {L't', 0x1D57},
        {L'u', 0x1D58}, {L'v', 0x1D5B}, {L'w', 0x02B7}, {L'x', 0x02E3}, {L'y', 0x02B8},
        {L'z', 0x1DBB},
    };
    return m;
}

const std::unordered_map<wchar_t, wchar_t>& subMap() {
    static const std::unordered_map<wchar_t, wchar_t> m = {
        {L'0', 0x2080}, {L'1', 0x2081}, {L'2', 0x2082}, {L'3', 0x2083}, {L'4', 0x2084},
        {L'5', 0x2085}, {L'6', 0x2086}, {L'7', 0x2087}, {L'8', 0x2088}, {L'9', 0x2089},
        {L'+', 0x208A}, {L'-', 0x208B}, {L'\u2212', 0x208B}, {L'=', 0x208C}, {L'(', 0x208D},
        {L')', 0x208E}, {L'a', 0x2090}, {L'e', 0x2091}, {L'h', 0x2095}, {L'i', 0x1D62},
        {L'j', 0x2C7C}, {L'k', 0x2096}, {L'l', 0x2097}, {L'm', 0x2098}, {L'n', 0x2099},
        {L'o', 0x2092}, {L'p', 0x209A}, {L'r', 0x1D63}, {L's', 0x209B}, {L't', 0x209C},
        {L'u', 0x1D64}, {L'v', 0x1D65}, {L'x', 0x2093},
    };
    return m;
}

const std::unordered_map<std::wstring, std::wstring>& symbols() {
    static const std::unordered_map<std::wstring, std::wstring> m = {
        {L"pi", L"π"}, {L"alpha", L"α"}, {L"beta", L"β"}, {L"gamma", L"γ"}, {L"delta", L"δ"},
        {L"Delta", L"Δ"}, {L"epsilon", L"ε"}, {L"varepsilon", L"ε"}, {L"zeta", L"ζ"}, {L"eta", L"η"},
        {L"theta", L"θ"}, {L"Theta", L"Θ"}, {L"iota", L"ι"}, {L"kappa", L"κ"}, {L"lambda", L"λ"},
        {L"Lambda", L"Λ"}, {L"mu", L"μ"}, {L"nu", L"ν"}, {L"xi", L"ξ"}, {L"rho", L"ρ"},
        {L"sigma", L"σ"}, {L"Sigma", L"Σ"}, {L"tau", L"τ"}, {L"upsilon", L"υ"}, {L"phi", L"φ"},
        {L"varphi", L"φ"}, {L"Phi", L"Φ"}, {L"chi", L"χ"}, {L"psi", L"ψ"}, {L"omega", L"ω"},
        {L"Omega", L"Ω"}, {L"infty", L"∞"}, {L"approx", L"≈"}, {L"neq", L"≠"}, {L"ne", L"≠"},
        {L"le", L"≤"}, {L"leq", L"≤"}, {L"ge", L"≥"}, {L"geq", L"≥"}, {L"ll", L"≪"},
        {L"gg", L"≫"}, {L"times", L"×"}, {L"cdot", L"·"}, {L"pm", L"±"}, {L"mp", L"∓"},
        {L"div", L"÷"}, {L"to", L"→"}, {L"rightarrow", L"→"}, {L"leftarrow", L"←"},
        {L"Rightarrow", L"⇒"}, {L"Leftarrow", L"⇐"}, {L"leftrightarrow", L"↔"}, {L"circ", L"°"},
        {L"implies", L"⇒"}, {L"impliedby", L"⇐"}, {L"iff", L"⇔"}, {L"Leftrightarrow", L"⇔"},
        {L"therefore", L"∴"}, {L"because", L"∵"}, {L"emptyset", L"∅"}, {L"varnothing", L"∅"},
        {L"Longleftrightarrow", L"⇔"}, {L"longrightarrow", L"⟶"}, {L"longleftarrow", L"⟵"},
        {L"gets", L"←"}, {L"mapsto", L"↦"}, {L"uparrow", L"↑"}, {L"downarrow", L"↓"},
        {L"Rightarrow", L"⇒"}, {L"subseteq", L"⊆"}, {L"supseteq", L"⊇"}, {L"cong", L"≅"},
        {L"simeq", L"≃"}, {L"nexists", L"∄"}, {L"oint", L"∮"}, {L"hbar", L"ℏ"}, {L"ell", L"ℓ"},
        {L"bullet", L"•"}, {L"oplus", L"⊕"}, {L"otimes", L"⊗"}, {L"vdots", L"⋮"}, {L"ddots", L"⋱"},
        {L"lfloor", L"⌊"}, {L"rfloor", L"⌋"}, {L"lceil", L"⌈"}, {L"rceil", L"⌉"},
        {L"langle", L"⟨"}, {L"rangle", L"⟩"}, {L"mid", L"|"}, {L"vert", L"|"}, {L"Vert", L"‖"},
        {L"degree", L"°"}, {L"sum", L"∑"}, {L"prod", L"∏"}, {L"int", L"∫"}, {L"partial", L"∂"},
        {L"nabla", L"∇"}, {L"in", L"∈"}, {L"notin", L"∉"}, {L"subset", L"⊂"}, {L"supset", L"⊃"},
        {L"cup", L"∪"}, {L"cap", L"∩"}, {L"forall", L"∀"}, {L"exists", L"∃"}, {L"angle", L"∠"},
        {L"perp", L"⊥"}, {L"parallel", L"∥"}, {L"triangle", L"△"}, {L"sim", L"∼"}, {L"equiv", L"≡"},
        {L"propto", L"∝"}, {L"ldots", L"…"}, {L"dots", L"…"}, {L"cdots", L"⋯"}, {L"prime", L"′"},
        {L"deg", L"°"}, {L"sin", L"sin"}, {L"cos", L"cos"}, {L"tan", L"tan"}, {L"cot", L"cot"},
        {L"log", L"log"}, {L"ln", L"ln"}, {L"lim", L"lim"}, {L"max", L"max"}, {L"min", L"min"},
        {L"exp", L"exp"}, {L"gcd", L"gcd"}, {L"space", L" "}, {L"quad", L" "}, {L"qquad", L" "},
    };
    return m;
}

const std::unordered_set<std::wstring>& wordSymbols() {
    static const std::unordered_set<std::wstring> s = {L"sin", L"cos", L"tan", L"cot", L"log",
                                                       L"ln",  L"lim", L"max", L"min", L"exp",
                                                       L"gcd"};
    return s;
}

const std::unordered_set<std::wstring>& spacedSymbols() {
    static const std::unordered_set<std::wstring> s = {
        L"≈", L"≠", L"≤", L"≥", L"≪", L"≫", L"×", L"·", L"±", L"∓", L"÷", L"→",
        L"←", L"⇒", L"⇐", L"↔", L"∈", L"∉", L"⊂", L"⊃", L"∪", L"∩", L"∼", L"≡", L"∝"};
    return s;
}

const std::unordered_set<std::wstring>& textCommands() {
    static const std::unordered_set<std::wstring> s = {L"text", L"mbox", L"textbf",
                                                        L"textit", L"textrm", L"textsf"};
    return s;
}

const std::unordered_set<std::wstring>& wrapCommands() {
    static const std::unordered_set<std::wstring> s = {
        L"mathrm", L"mathbf", L"mathit", L"mathsf", L"mathtt", L"operatorname", L"boldsymbol",
        L"overline", L"bar", L"underline", L"widehat", L"hat", L"tilde", L"widetilde", L"vec",
        L"dot", L"ddot", L"mathcal", L"mathbb", L"mathfrak", L"boxed", L"cancel", L"text", L"emph"};
    return s;
}

const std::unordered_set<std::wstring>& dropCommands() {
    static const std::unordered_set<std::wstring> s = {L"hphantom", L"phantom", L"vphantom"};
    return s;
}

const std::unordered_set<std::wstring>& spaceCommands() {
    static const std::unordered_set<std::wstring> s = {L"quad", L"qquad", L"space", L"enspace",
                                                        L"thinspace"};
    return s;
}

const std::unordered_set<std::wstring>& ignoreCommands() {
    static const std::unordered_set<std::wstring> s = {
        L"left", L"right", L"middle", L"big", L"Big", L"bigg", L"Bigg", L"bigl", L"bigr", L"Bigl", L"Bigr",
        L"displaystyle", L"textstyle", L"scriptstyle", L"limits", L"nolimits", L"mathstrut", L"strut",
        L"!", L",", L";", L":", L" "};
    return s;
}

std::pair<std::wstring, size_t> readGroup(const std::wstring& text, size_t index) {
    int depth = 0;
    size_t start = index + 1;
    size_t pos = index;
    while (pos < text.size()) {
        wchar_t c = text[pos];
        if (c == L'{') {
            depth++;
        } else if (c == L'}') {
            depth--;
            if (depth == 0) return {text.substr(start, pos - start), pos + 1};
        }
        pos++;
    }
    return {text.substr(start), text.size()};
}

std::pair<std::wstring, size_t> readArg(const std::wstring& text, size_t index) {
    while (index < text.size() && text[index] == L' ') index++;
    if (index >= text.size()) return {L"", index};
    if (text[index] == L'{') return readGroup(text, index);
    if (text[index] == L'\\') {
        size_t end = index + 1;
        if (end < text.size() && iswalpha(text[end])) {
            while (end < text.size() && iswalpha(text[end])) end++;
        } else if (end < text.size()) {
            end++;
        }
        return {text.substr(index, end - index), end};
    }
    return {text.substr(index, 1), index + 1};
}

bool allIn(const std::wstring& text, const std::unordered_map<wchar_t, wchar_t>& m) {
    for (wchar_t c : text)
        if (m.find(c) == m.end()) return false;
    return true;
}

std::wstring mapChars(const std::wstring& text, const std::unordered_map<wchar_t, wchar_t>& m) {
    std::wstring out;
    for (wchar_t c : text) out.push_back(m.at(c));
    return out;
}

std::wstring sup(const std::wstring& raw) {
    std::wstring text = trimW(raw);
    if (text.empty()) return L"";
    if (text == L"°" || text == L"′" || text == L"″") return text;
    if (allIn(text, supMap())) return mapChars(text, supMap());
    if (text.size() > 1) return L"^(" + text + L")";
    return L"^" + text;
}

std::wstring sub(const std::wstring& raw) {
    std::wstring text = trimW(raw);
    if (text.empty()) return L"";
    if (allIn(text, subMap())) return mapChars(text, subMap());
    if (text.size() > 1) return L"_(" + text + L")";
    return L"_" + text;
}

bool isWordChar(wchar_t c) {
    if (c == L'_' || c == L'.' || c == 0x2032 || c == 0x00B0) return true;
    if (c == L'°' || c == L'′') return true;
    return iswalnum(c) != 0;
}

bool fullMatchWordChars(const std::wstring& s) {
    if (s.empty()) return false;
    for (wchar_t c : s)
        if (!isWordChar(c)) return false;
    return true;
}

std::wstring formatFrac(const std::wstring& numRaw, const std::wstring& denRaw) {
    std::wstring num = trimW(numRaw), den = trimW(denRaw);
    if (num.empty() || den.empty()) return num + L"/" + den;
    bool hasSign = false;
    for (wchar_t c : num)
        if (c == L'+' || c == L'-' || c == 0x2212) hasSign = true;
    if (hasSign && !(startsWith(num, L"(") && endsWith(num, L")"))) num = L"(" + num + L")";
    if (!fullMatchWordChars(den)) den = L"(" + den + L")";
    return num + L"/" + den;
}

std::wstring formatSqrt(const std::wstring& raw) {
    std::wstring arg = trimW(raw);
    if (arg.empty()) return L"√";
    if (fullMatchWordChars(arg)) return L"√" + arg;
    return L"√(" + arg + L")";
}

std::wstring convert(const std::wstring& text);

void processCommand(const std::wstring& name, const std::wstring& text, size_t after, size_t end,
                    size_t& index, std::wstring& out) {
    const size_t length = text.size();
    if (name == L"begin" || name == L"end") {
        auto r = readArg(text, after);
        index = r.second;
        return;
    }
    if (name == L"\\") {
        out += L"\n";
        index = after;
        return;
    }
    if (name == L"frac" || name == L"dfrac" || name == L"tfrac") {
        auto [num, pos] = readArg(text, after);
        auto [den, pos2] = readArg(text, pos);
        out += formatFrac(convert(num), convert(den));
        index = pos2;
        return;
    }
    if (name == L"sqrt") {
        std::wstring root;
        size_t pos = after;
        if (pos < length && text[pos] == L'[') {
            size_t close = text.find(L']', pos);
            if (close != std::wstring::npos) {
                root = convert(text.substr(pos + 1, close - pos - 1));
                pos = close + 1;
            }
        }
        auto [arg, pos2] = readArg(text, pos);
        std::wstring converted = convert(arg);
        if (!root.empty())
            out += sup(root) + L"√(" + converted + L")";
        else
            out += formatSqrt(converted);
        index = pos2;
        return;
    }
    if (textCommands().count(name)) {
        auto [arg, pos] = readArg(text, after);
        out += arg;
        index = pos;
        return;
    }
    if (wrapCommands().count(name)) {
        auto [arg, pos] = readArg(text, after);
        std::wstring converted = convert(arg);
        if (name == L"vec")
            converted += L"\u20d7";
        else if (name == L"hat" || name == L"widehat")
            converted += L"\u0302";
        else if (name == L"tilde")
            converted += L"\u0303";
        out += converted;
        index = pos;
        return;
    }
    if (dropCommands().count(name)) {
        auto r = readArg(text, after);
        index = r.second;
        return;
    }
    if (spaceCommands().count(name)) {
        out += L" ";
        index = after;
        return;
    }
    if (ignoreCommands().count(name)) {
        index = after;
        return;
    }
    auto it = symbols().find(name);
    if (it != symbols().end()) {
        const std::wstring& symbol = it->second;
        out += symbol;
        bool spaced = after > end && after < length && text[after] != L'.' && text[after] != L',' &&
                      text[after] != L';' && text[after] != L':' && text[after] != L'!' &&
                      text[after] != L'?' && text[after] != L')' && text[after] != L']' &&
                      text[after] != L'}';
        if (spaced && (wordSymbols().count(name) || spacedSymbols().count(symbol))) out += L" ";
        index = after;
        return;
    }
    index = after;
}

std::wstring convert(const std::wstring& text) {
    std::wstring out;
    size_t index = 0;
    const size_t length = text.size();
    while (index < length) {
        wchar_t c = text[index];
        if (c == L'\\') {
            size_t end = index + 1;
            if (end < length && iswalpha(text[end])) {
                while (end < length && iswalpha(text[end])) end++;
                std::wstring name = text.substr(index + 1, end - index - 1);
                if (end < length && text[end] == L'*') end++;
                size_t after = end;
                while (after < length && text[after] == L' ') after++;
                size_t startOut = out.size();
                processCommand(name, text, after, end, index, out);
                (void)startOut;
                continue;
            }
            if (end < length) {
                wchar_t esc = text[end];
                if (esc == L',' || esc == L';' || esc == L':' || esc == L'!' || esc == L' ')
                    out += L" ";
                else if (esc == L'{' || esc == L'}' || esc == L'%' || esc == L'$' || esc == L'#' ||
                         esc == L'&' || esc == L'_')
                    out += esc;
                else if (esc == L'\\')
                    out += L"\n";
                else
                    out += esc;
                index = end + 1;
                continue;
            }
            index++;
            continue;
        }
        if (c == L'^') {
            auto [arg, pos] = readArg(text, index + 1);
            out += sup(convert(arg));
            index = pos;
            continue;
        }
        if (c == L'_') {
            auto [arg, pos] = readArg(text, index + 1);
            out += sub(convert(arg));
            index = pos;
            continue;
        }
        if (c == L'{' || c == L'}') {
            index++;
            continue;
        }
        if (c == L'&') {
            out += L" ";
            index++;
            continue;
        }
        if (c == L'~') {
            out += L" ";
            index++;
            continue;
        }
        out += c;
        index++;
    }
    return out;
}

}  // namespace

std::wstring latexToText(const std::wstring& latex) {
    if (latex.empty()) return L"";
    std::wstring text = convert(latex);
    // collapse 2+ spaces/tabs and strip a space before punctuation
    std::wstring squashed;
    squashed.reserve(text.size());
    for (wchar_t c : text) {
        if ((c == L' ' || c == L'\t') && !squashed.empty() &&
            (squashed.back() == L' ' || squashed.back() == L'\t'))
            continue;
        squashed.push_back(c);
    }
    std::wstring out;
    for (size_t i = 0; i < squashed.size(); ++i) {
        wchar_t c = squashed[i];
        if (c == L' ' && i + 1 < squashed.size()) {
            wchar_t n = squashed[i + 1];
            if (n == L'.' || n == L',' || n == L';' || n == L':' || n == L'!' || n == L'?') continue;
        }
        out.push_back(c);
    }
    return trimW(out);
}
