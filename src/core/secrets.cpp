#include "secrets.h"

#include <windows.h>
#include <wincrypt.h>

#include <map>

#include "fsutil.h"
#include "json.h"

namespace {

const char kEntropy[] = "MosClick.v1";

std::string jsonEsc(const std::string& s) {
    std::string o;
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') {
            o += '\\';
            o += (char)c;
        } else if (c == '\n') {
            o += "\\n";
        } else if (c == '\r') {
            o += "\\r";
        } else if (c == '\t') {
            o += "\\t";
        } else if (c >= 0x20) {
            o += (char)c;
        }
    }
    return o;
}

void ensureParentDir(const std::wstring& path) {
    size_t slash = path.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return;
    std::wstring dir = path.substr(0, slash);
    for (size_t i = 3; i <= dir.size(); ++i) {
        if (i == dir.size() || dir[i] == L'\\' || dir[i] == L'/')
            CreateDirectoryW(dir.substr(0, i).c_str(), nullptr);
    }
}

std::wstring keysDatPath() { return findDataFile(L"keys.dat"); }
std::wstring keysJsonPath() { return findDataFile(L"keys.json"); }

bool parseKeyObject(const std::string& json, std::map<std::string, std::string>& out) {
    JVal root;
    if (!jsonParse(json, root) || root.type != JVal::Obj) return false;
    for (const auto& kv : root.obj)
        if (kv.second.type == JVal::Str) out[kv.first] = kv.second.str;
    return true;
}

bool loadKeyMap(std::map<std::string, std::string>& out, bool& fromPlain) {
    out.clear();
    fromPlain = false;
    std::string text;
    if (readFileText(keysDatPath(), text)) {
        std::string trimmed;
        for (char c : text)
            if (c != '\r' && c != '\n' && c != ' ' && c != '\t') trimmed += c;
        std::string json;
        if (dpapiUnprotect(trimmed, json) && parseKeyObject(json, out)) return true;
        out.clear();
    }
    if (readFileText(keysJsonPath(), text) && parseKeyObject(text, out)) {
        fromPlain = true;
        return true;
    }
    out.clear();
    return false;
}

bool saveKeyMap(const std::map<std::string, std::string>& m) {
    std::string json = "{";
    bool first = true;
    for (const auto& kv : m) {
        if (!first) json += ",";
        first = false;
        json += "\"" + jsonEsc(kv.first) + "\":\"" + jsonEsc(kv.second) + "\"";
    }
    json += "}";
    std::string enc;
    if (!dpapiProtect(json, enc)) return false;
    std::wstring path = keysDatPath();
    ensureParentDir(path);
    if (!writeFileBytes(path, (const uint8_t*)enc.data(), enc.size())) return false;
    DeleteFileW(keysJsonPath().c_str());
    return true;
}

}  // namespace

std::string b64Encode(const std::string& in) {
    static const char* tbl = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((in.size() + 2) / 3) * 4);
    size_t i = 0;
    while (i + 2 < in.size()) {
        unsigned v = ((unsigned char)in[i] << 16) | ((unsigned char)in[i + 1] << 8) | (unsigned char)in[i + 2];
        out += tbl[(v >> 18) & 63];
        out += tbl[(v >> 12) & 63];
        out += tbl[(v >> 6) & 63];
        out += tbl[v & 63];
        i += 3;
    }
    if (i + 1 == in.size()) {
        unsigned v = (unsigned char)in[i] << 16;
        out += tbl[(v >> 18) & 63];
        out += tbl[(v >> 12) & 63];
        out += "==";
    } else if (i + 2 == in.size()) {
        unsigned v = ((unsigned char)in[i] << 16) | ((unsigned char)in[i + 1] << 8);
        out += tbl[(v >> 18) & 63];
        out += tbl[(v >> 12) & 63];
        out += tbl[(v >> 6) & 63];
        out += '=';
    }
    return out;
}

bool b64Decode(const std::string& in, std::string& out) {
    auto val = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    out.clear();
    int buf = 0, bits = 0;
    for (char c : in) {
        if (c == '=') break;
        int v = val(c);
        if (v < 0) continue;
        buf = (buf << 6) | v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out += (char)((buf >> bits) & 0xFF);
        }
    }
    return true;
}

bool dpapiProtect(const std::string& plain, std::string& outB64) {
    DATA_BLOB in{(DWORD)plain.size(), (BYTE*)plain.data()};
    DATA_BLOB entropy{(DWORD)(sizeof(kEntropy) - 1), (BYTE*)kEntropy};
    DATA_BLOB out{};
    if (!CryptProtectData(&in, L"MosClick", &entropy, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
        return false;
    std::string raw((const char*)out.pbData, out.cbData);
    LocalFree(out.pbData);
    outB64 = b64Encode(raw);
    return true;
}

bool dpapiUnprotect(const std::string& b64, std::string& out) {
    std::string raw;
    if (!b64Decode(b64, raw) || raw.empty()) return false;
    DATA_BLOB in{(DWORD)raw.size(), (BYTE*)raw.data()};
    DATA_BLOB entropy{(DWORD)(sizeof(kEntropy) - 1), (BYTE*)kEntropy};
    DATA_BLOB res{};
    if (!CryptUnprotectData(&in, nullptr, &entropy, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &res)) return false;
    out.assign((const char*)res.pbData, res.cbData);
    LocalFree(res.pbData);
    return true;
}

std::string getSecretKey(const std::string& name) {
    std::map<std::string, std::string> m;
    bool fromPlain = false;
    if (!loadKeyMap(m, fromPlain)) return "";
    auto it = m.find(name);
    if (it == m.end()) return "";
    if (fromPlain) saveKeyMap(m);
    return it->second;
}

bool setSecretKey(const std::string& name, const std::string& value) {
    std::map<std::string, std::string> m;
    bool fromPlain = false;
    loadKeyMap(m, fromPlain);
    if (value.empty())
        m.erase(name);
    else
        m[name] = value;
    return saveKeyMap(m);
}

std::string speechApiKey() {
    std::string k = getSecretKey("google_speech");
    if (!k.empty()) return k;
    // Built-in fallback: public Google Speech client key, obfuscated so it is not a
    // plain string in the binary. Override with: MosClick.exe --set-key google_speech <key>
    static const unsigned char enc[] = {0x1B, 0xEA, 0x96, 0x54, 0x2D, 0xBE, 0x52, 0x16, 0xD6, 0x82, 0x00, 0x10, 0x8B, 0x22, 0x6E, 0xD9, 0xD3, 0x64, 0x38, 0xAB, 0x54, 0x1E, 0xCA, 0xA0, 0x57, 0x02, 0x81, 0x58, 0x64, 0xAE, 0xA7, 0x41, 0x38, 0x9B, 0x7D, 0x02, 0xDC, 0x80, 0x47};
    std::string out;
    out.reserve(sizeof(enc));
    for (size_t i = 0; i < sizeof(enc); ++i) out += (char)(enc[i] ^ (unsigned char)(0x5A + i * 73));
    return out;
}
