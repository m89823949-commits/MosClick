#include "strutil.h"

#include <windows.h>

#include <algorithm>

std::wstring u8toW(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), out.data(), n);
    return out;
}

std::string wtoU8(const std::wstring& s) {
    if (s.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring utf8ToW(const std::string& s) { return u8toW(s); }

int utf8Length(const std::wstring& s) {
    return (int)wtoU8(s).size();
}

static bool isSpaceW(wchar_t c) {
    return c == L' ' || c == L'\t' || c == L'\n' || c == L'\r' || c == L'\f' || c == L'\v' ||
           c == 0x00A0 || c == 0x2028 || c == 0x2029 || c == 0x3000;
}

std::wstring trimW(const std::wstring& s) {
    size_t a = 0, b = s.size();
    while (a < b && isSpaceW(s[a])) ++a;
    while (b > a && isSpaceW(s[b - 1])) --b;
    return s.substr(a, b - a);
}

std::wstring lowerAscii(std::wstring s) {
    for (auto& c : s)
        if (c >= L'A' && c <= L'Z') c = (wchar_t)(c - L'A' + L'a');
    return s;
}

bool startsWith(const std::wstring& s, const std::wstring& prefix) {
    return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}

bool endsWith(const std::wstring& s, const std::wstring& suffix) {
    return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool equalsNoCase(const std::wstring& a, const std::wstring& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        wchar_t x = a[i], y = b[i];
        if (x >= L'A' && x <= L'Z') x += 32;
        if (y >= L'A' && y <= L'Z') y += 32;
        if (x != y) return false;
    }
    return true;
}

bool containsNoCase(const std::wstring& hay, const std::wstring& needle) {
    if (needle.empty()) return true;
    std::wstring h = lowerAscii(hay), n = lowerAscii(needle);
    return h.find(n) != std::wstring::npos;
}

std::wstring collapseSpaces(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size());
    bool pendingSpace = false;
    bool started = false;
    for (wchar_t c : s) {
        if (isSpaceW(c)) {
            pendingSpace = started;
        } else {
            if (pendingSpace) out.push_back(L' ');
            out.push_back(c);
            pendingSpace = false;
            started = true;
        }
    }
    return out;
}

std::vector<std::wstring> splitWs(const std::wstring& s) {
    std::vector<std::wstring> out;
    std::wstring cur;
    for (wchar_t c : s) {
        if (isSpaceW(c)) {
            if (!cur.empty()) {
                out.push_back(cur);
                cur.clear();
            }
        } else {
            cur.push_back(c);
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

std::vector<std::wstring> splitChar(const std::wstring& s, wchar_t sep) {
    std::vector<std::wstring> out;
    std::wstring cur;
    for (wchar_t c : s) {
        if (c == sep) {
            out.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    out.push_back(cur);
    return out;
}

std::string replaceAll(std::string s, const std::string& from, const std::string& to) {
    if (from.empty()) return s;
    size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::string::npos) {
        s.replace(pos, from.size(), to);
        pos += to.size();
    }
    return s;
}

std::wstring replaceAllW(std::wstring s, const std::wstring& from, const std::wstring& to) {
    if (from.empty()) return s;
    size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::wstring::npos) {
        s.replace(pos, from.size(), to);
        pos += to.size();
    }
    return s;
}

std::string formEncode(const std::wstring& s, const wchar_t* extraSafe) {
    static const char* hex = "0123456789ABCDEF";
    std::string utf8 = wtoU8(s);
    std::string out;
    out.reserve(utf8.size() * 2);
    for (unsigned char c : utf8) {
        bool safe = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                    c == '-' || c == '_' || c == '.' || c == '~';
        if (!safe && extraSafe) {
            for (const wchar_t* p = extraSafe; *p; ++p)
                if ((unsigned char)*p == c) {
                    safe = true;
                    break;
                }
        }
        if (safe) {
            out.push_back((char)c);
        } else if (c == ' ') {
            out.push_back('+');
        } else {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 15]);
        }
    }
    return out;
}

std::string base64urlNoPad(const uint8_t* data, size_t len) {
    static const char* tbl = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    out.reserve((len + 2) / 3 * 4);
    size_t i = 0;
    while (i + 2 < len) {
        uint32_t v = ((uint32_t)data[i] << 16) | ((uint32_t)data[i + 1] << 8) | data[i + 2];
        out.push_back(tbl[(v >> 18) & 63]);
        out.push_back(tbl[(v >> 12) & 63]);
        out.push_back(tbl[(v >> 6) & 63]);
        out.push_back(tbl[v & 63]);
        i += 3;
    }
    if (i + 1 == len) {
        uint32_t v = (uint32_t)data[i] << 16;
        out.push_back(tbl[(v >> 18) & 63]);
        out.push_back(tbl[(v >> 12) & 63]);
    } else if (i + 2 == len) {
        uint32_t v = ((uint32_t)data[i] << 16) | ((uint32_t)data[i + 1] << 8);
        out.push_back(tbl[(v >> 18) & 63]);
        out.push_back(tbl[(v >> 12) & 63]);
        out.push_back(tbl[(v >> 6) & 63]);
    }
    return out;
}

static void appendUtf8(std::wstring& out, uint32_t cp) {
    if (cp < 0x10000) {
        out.push_back((wchar_t)cp);
    } else {
        cp -= 0x10000;
        out.push_back((wchar_t)(0xD800 + (cp >> 10)));
        out.push_back((wchar_t)(0xDC00 + (cp & 0x3FF)));
    }
}

std::wstring decodeEntitiesW(const std::wstring& s) {
    if (s.find(L'&') == std::wstring::npos) return s;
    std::wstring out;
    out.reserve(s.size());
    size_t i = 0, n = s.size();
    while (i < n) {
        if (s[i] == L'&') {
            size_t semi = s.find(L';', i + 1);
            if (semi != std::wstring::npos && semi - i <= 12) {
                std::wstring ent = s.substr(i + 1, semi - i - 1);
                if (ent == L"amp") {
                    out.push_back(L'&');
                } else if (ent == L"lt") {
                    out.push_back(L'<');
                } else if (ent == L"gt") {
                    out.push_back(L'>');
                } else if (ent == L"quot") {
                    out.push_back(L'"');
                } else if (ent == L"apos") {
                    out.push_back(L'\'');
                } else if (ent == L"nbsp") {
                    out.push_back(0x00A0);
                } else if (!ent.empty() && ent[0] == L'#') {
                    wchar_t* endp = nullptr;
                    long cp = 0;
                    if (ent.size() > 1 && (ent[1] == L'x' || ent[1] == L'X'))
                        cp = wcstol(ent.c_str() + 2, &endp, 16);
                    else
                        cp = wcstol(ent.c_str() + 1, &endp, 10);
                    if (cp > 0 && cp <= 0x10FFFF) {
                        appendUtf8(out, (uint32_t)cp);
                    } else {
                        out.push_back(L'&');
                        out += ent;
                        out.push_back(L';');
                    }
                } else {
                    out.push_back(L'&');
                    out += ent;
                    out.push_back(L';');
                }
                i = semi + 1;
                continue;
            }
        }
        out.push_back(s[i]);
        ++i;
    }
    return out;
}

std::wstring htmlToWide(const std::string& utf8) { return decodeEntitiesW(u8toW(utf8)); }
