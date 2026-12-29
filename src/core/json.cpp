#include "json.h"

#include <cstdlib>
#include <cstring>
#include <cerrno>

const JVal* JVal::get(const std::string& key) const {
    if (type != Obj) return nullptr;
    for (const auto& kv : obj)
        if (kv.first == key) return &kv.second;
    return nullptr;
}

bool JVal::asInt(long long& out) const {
    if (type == Num) {
        out = hasInt ? inum : (long long)num;
        return true;
    }
    if (type == Str && !str.empty()) {
        char* endp = nullptr;
        long long v = strtoll(str.c_str(), &endp, 10);
        if (endp && *endp == 0) {
            out = v;
            return true;
        }
    }
    return false;
}

bool JVal::asDouble(double& out) const {
    if (type == Num) {
        out = num;
        return true;
    }
    if (type == Str && !str.empty()) {
        char* endp = nullptr;
        double v = strtod(str.c_str(), &endp);
        if (endp && *endp == 0) {
            out = v;
            return true;
        }
    }
    return false;
}

namespace {

struct Parser {
    const std::string& s;
    size_t i = 0;

    void ws() {
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i;
    }

    static void putUtf8(std::string& out, unsigned cp) {
        if (cp < 0x80) {
            out.push_back((char)cp);
        } else if (cp < 0x800) {
            out.push_back((char)(0xC0 | (cp >> 6)));
            out.push_back((char)(0x80 | (cp & 0x3F)));
        } else if (cp < 0x10000) {
            out.push_back((char)(0xE0 | (cp >> 12)));
            out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back((char)(0x80 | (cp & 0x3F)));
        } else {
            out.push_back((char)(0xF0 | (cp >> 18)));
            out.push_back((char)(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back((char)(0x80 | (cp & 0x3F)));
        }
    }

    bool hex4(unsigned& out) {
        if (i + 4 > s.size()) return false;
        unsigned v = 0;
        for (int k = 0; k < 4; ++k) {
            char c = s[i + k];
            v <<= 4;
            if (c >= '0' && c <= '9')
                v |= (unsigned)(c - '0');
            else if (c >= 'a' && c <= 'f')
                v |= (unsigned)(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F')
                v |= (unsigned)(c - 'A' + 10);
            else
                return false;
        }
        i += 4;
        out = v;
        return true;
    }

    bool str(std::string& out) {
        if (i >= s.size() || s[i] != '"') return false;
        ++i;
        while (i < s.size()) {
            char c = s[i++];
            if (c == '"') return true;
            if (c == '\\') {
                if (i >= s.size()) return false;
                char e = s[i++];
                switch (e) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        unsigned cp = 0;
                        if (!hex4(cp)) return false;
                        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < s.size() && s[i] == '\\' &&
                            s[i + 1] == 'u') {
                            i += 2;
                            unsigned lo = 0;
                            if (!hex4(lo)) return false;
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        }
                        putUtf8(out, cp);
                        break;
                    }
                    default: out.push_back(e); break;
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    }

    bool value(JVal& out, int depth) {
        if (depth > 200) return false;
        ws();
        if (i >= s.size()) return false;
        char c = s[i];
        if (c == '{') {
            ++i;
            out.type = JVal::Obj;
            ws();
            if (i < s.size() && s[i] == '}') {
                ++i;
                return true;
            }
            while (true) {
                ws();
                std::string key;
                if (!str(key)) return false;
                ws();
                if (i >= s.size() || s[i] != ':') return false;
                ++i;
                JVal v;
                if (!value(v, depth + 1)) return false;
                out.obj.emplace_back(std::move(key), std::move(v));
                ws();
                if (i < s.size() && s[i] == ',') {
                    ++i;
                    continue;
                }
                if (i < s.size() && s[i] == '}') {
                    ++i;
                    return true;
                }
                return false;
            }
        }
        if (c == '[') {
            ++i;
            out.type = JVal::Arr;
            ws();
            if (i < s.size() && s[i] == ']') {
                ++i;
                return true;
            }
            while (true) {
                JVal v;
                if (!value(v, depth + 1)) return false;
                out.arr.push_back(std::move(v));
                ws();
                if (i < s.size() && s[i] == ',') {
                    ++i;
                    continue;
                }
                if (i < s.size() && s[i] == ']') {
                    ++i;
                    return true;
                }
                return false;
            }
        }
        if (c == '"') {
            out.type = JVal::Str;
            return str(out.str);
        }
        if (s.compare(i, 4, "true") == 0) {
            i += 4;
            out.type = JVal::Bool;
            out.b = true;
            return true;
        }
        if (s.compare(i, 5, "false") == 0) {
            i += 5;
            out.type = JVal::Bool;
            out.b = false;
            return true;
        }
        if (s.compare(i, 4, "null") == 0) {
            i += 4;
            out.type = JVal::Null;
            return true;
        }
        {
            const size_t start = i;
            char* endp = nullptr;
            double v = strtod(s.c_str() + i, &endp);
            if (endp == s.c_str() + i) return false;
            i = (size_t)(endp - s.c_str());
            out.type = JVal::Num;
            out.num = v;
            const std::string tok = s.substr(start, i - start);
            if (tok.find_first_of(".eE") == std::string::npos && tok.size() <= 19) {
                errno = 0;
                char* iend = nullptr;
                long long iv = strtoll(tok.c_str(), &iend, 10);
                if (iend && *iend == 0 && errno != ERANGE) {
                    out.inum = iv;
                    out.hasInt = true;
                }
            }
            return true;
        }
    }
};

}  // namespace

bool jsonParse(const std::string& text, JVal& out) {
    Parser p{text};
    out = JVal();
    if (!p.value(out, 0)) return false;
    p.ws();
    return true;
}
