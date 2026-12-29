#include "deepseek.h"

#include "secrets.h"

#include <bcrypt.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "fsutil.h"
#include "markdown.h"
#include "strutil.h"

namespace {

const wchar_t* kBaseUrl = L"https://chat.deepseek.com";
const wchar_t* kDefaultUa =
    L"Mozilla/5.0 (Linux; Android 10; K) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/138.0.0.0 "
    L"Mobile Safari/537.36";
const size_t kMaxPhotoBytes = 10 * 1024 * 1024;

// ------------------------------------------------------------------ small helpers

std::string jsonEsc(const std::string& s) {
    std::string o;
    for (unsigned char c : s) {
        switch (c) {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\t': o += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    snprintf(buf, sizeof(buf), "\\u%04x", c);
                    o += buf;
                } else {
                    o += (char)c;
                }
        }
    }
    return o;
}

std::string jsonEscW(const std::wstring& w) { return jsonEsc(wtoU8(w)); }

std::string base64Std(const std::string& data) {
    static const char* tab = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((data.size() + 2) / 3 * 4);
    const uint8_t* d = (const uint8_t*)data.data();
    size_t i = 0;
    for (; i + 2 < data.size(); i += 3) {
        uint32_t v = ((uint32_t)d[i] << 16) | ((uint32_t)d[i + 1] << 8) | d[i + 2];
        out += tab[(v >> 18) & 63];
        out += tab[(v >> 12) & 63];
        out += tab[(v >> 6) & 63];
        out += tab[v & 63];
    }
    if (i + 1 == data.size()) {
        uint32_t v = (uint32_t)d[i] << 16;
        out += tab[(v >> 18) & 63];
        out += tab[(v >> 12) & 63];
        out += "==";
    } else if (i + 2 == data.size()) {
        uint32_t v = ((uint32_t)d[i] << 16) | ((uint32_t)d[i + 1] << 8);
        out += tab[(v >> 18) & 63];
        out += tab[(v >> 12) & 63];
        out += tab[(v >> 6) & 63];
        out += '=';
    }
    return out;
}

std::string randomHex(int bytes) {
    std::vector<uint8_t> buf((size_t)bytes);
    if (BCryptGenRandom(nullptr, buf.data(), (ULONG)bytes, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
        for (int i = 0; i < bytes; ++i) buf[i] = (uint8_t)(rand() & 0xFF);
    }
    static const char* hex = "0123456789abcdef";
    std::string out;
    for (uint8_t b : buf) {
        out += hex[b >> 4];
        out += hex[b & 15];
    }
    return out;
}

std::wstring sniffMime(const std::vector<uint8_t>& d) {
    auto starts = [&](size_t off, const char* sig, size_t n) {
        if (d.size() < off + n) return false;
        for (size_t i = 0; i < n; ++i)
            if ((char)d[off + i] != sig[i]) return false;
        return true;
    };
    if (starts(0, "\x89PNG\r\n\x1a\n", 8)) return L"image/png";
    if (starts(0, "\xff\xd8\xff", 3)) return L"image/jpeg";
    if (starts(0, "GIF87a", 6) || starts(0, "GIF89a", 6)) return L"image/gif";
    if (d.size() >= 12 && starts(0, "RIFF", 4) && starts(8, "WEBP", 4)) return L"image/webp";
    return L"";
}

// ------------------------------------------------------------------ DeepSeekHashV1 (SHA3-256 variant)

const uint64_t kKeccakRC[24] = {
    0x0000000000000001ULL, 0x0000000000008082ULL, 0x800000000000808aULL, 0x8000000080008000ULL,
    0x000000000000808bULL, 0x0000000080000001ULL, 0x8000000080008081ULL, 0x8000000000008009ULL,
    0x000000000000008aULL, 0x0000000000000088ULL, 0x0000000080008009ULL, 0x000000008000000aULL,
    0x000000008000808bULL, 0x800000000000008bULL, 0x8000000000008089ULL, 0x8000000000008003ULL,
    0x8000000000008002ULL, 0x8000000000000080ULL, 0x000000000000800aULL, 0x800000008000000aULL,
    0x8000000080008081ULL, 0x8000000000008080ULL, 0x0000000080000001ULL, 0x8000000080008008ULL};

inline uint64_t rotl64(uint64_t x, int n) { return (x << n) | (x >> (64 - n)); }

// Port of f1stbot/lib/deepseek_pow.c (decompiled w2c_original_hash_v1): 23 rounds, RC[1..23].
void keccakF1600(uint64_t A[25]) {
    uint64_t v5,v6,v7,v8,v9,v10,v11,v12,v13,v14,v15,v16=0,v17,v18,v19,v20;
    uint64_t v21,v22,v23,v24,v25,v26,v27,v28,v29,v30,v31,v32,v33,v34,v35;
    uint64_t v36,v37,v38,v39,v40,v41,v42,v43,v44,v45,v46,v47,v48,v49,v50;
    uint64_t v51,v52,v53,v54,v55,v56,v57,v58,v59,v60,v61,v62,v63,v64,v65;
    uint64_t v66,v67,v68,v69,v70,v71,v72,v73,v74,v75,v76,v77,v78,v79,v80;
    uint64_t v81,v82,v83,v84,v85,v86,v87,v88,v89,v90,v91,v92,v94,v98,v99,v100,v101;

    v5  = A[24]; v74 = A[19]; v78 = A[14]; v86 = A[9];
    v6  = A[4];  v7  = A[23]; v64 = A[18]; v76 = A[13]; v84 = A[8];
    v8  = A[3];  v9  = A[22]; v85 = A[17]; v10 = A[12]; v83 = A[7];
    v66 = A[2];  v11 = A[21]; v88 = A[16]; v12 = A[11]; v87 = A[6];
    v82 = A[0];  v13 = A[1];  v81 = A[20]; v14 = A[15]; v15 = A[10];
    v80 = A[5];

    do {
        v68 = v10;
        v94 = v16;
        v17 = v15 ^ v81 ^ v80 ^ v14 ^ v82;
        v71 = v66 ^ v9 ^ v85 ^ v83 ^ v10;
        v18 = v8 ^ v84 ^ v76 ^ v64 ^ v7;
        v19 = v17 ^ rotl64(v71, 1);
        v20 = v18 ^ rotl64(v17, 1);
        v91 = v5 ^ v20;
        v101 = v87 ^ v19;
        v89 = v11 ^ v19;
        v21 = v87 ^ v11 ^ v12 ^ v88;
        v22 = v6 ^ v78 ^ v5 ^ v74 ^ v86;
        v79 = v20 ^ v78;
        v61 = v20 ^ v6;
        v75 = v20 ^ v74;
        v23 = v19 ^ v12;
        v24 = v13 ^ v21;
        v25 = v19 ^ v13;
        v26 = v24 ^ rotl64(v18, 1);
        v27 = v22 ^ rotl64(v24, 1);
        v28 = v71 ^ rotl64(v22, 1);
        v29 = rotl64(v26 ^ v9, 61);
        v30 = rotl64(v86 ^ v20, 20);
        v100 = v28 ^ v84;
        v72 = v26 ^ v83;
        v31 = rotl64(v28 ^ v8, 28);
        v32 = rotl64(v88 ^ v19, 45);
        v86 = v29 ^ (v30 & ~v31);
        v33 = rotl64(v27 ^ v15, 3);
        v84 = v32 ^ (v31 & ~v29);
        v83 = v33 ^ (v29 & ~v32);
        v87 = v30 ^ (v32 & ~v33);
        v34 = v28 ^ v7;
        v77 = v28 ^ v76;
        v35 = v64 ^ v28;
        v36 = v26 ^ v66;
        v37 = v26 ^ v85;
        v67 = v68 ^ v26;
        v69 = v27 ^ v14;
        v38 = rotl64(v23, 10);
        v39 = rotl64(v34, 56);
        v65 = rotl64(v37, 15);
        v40 = rotl64(v61, 27);
        v85 = v38 ^ (v39 & ~v65);
        v41 = rotl64(v27 ^ v80, 36);
        v62 = v75;
        v88 = v41 ^ (v65 & ~v38);
        v90 = rotl64(v89, 2);
        v42 = rotl64(v36, 62);
        v80 = v31 ^ (v33 & ~v30);
        v73 = rotl64(v72, 6);
        v98 = v82 ^ v27;
        v74 = v39 ^ (v41 & ~v40);
        v99 = v40 ^ (v38 & ~v41);
        v43 = v40 & ~v39;
        v44 = rotl64(v27 ^ v81, 18);
        v45 = rotl64(v25, 1);
        v70 = rotl64(v69, 41);
        v46 = v79;
        v47 = rotl64(v62, 8);
        v78 = v44 ^ (v73 & ~v45);
        v48 = rotl64(v77, 25);
        v49 = v47 & ~v48;
        v76 = v47 ^ (v45 & ~v44);
        v50 = rotl64(v100, 55);
        v63 = v44 & ~v47;
        v51 = rotl64(v46, 39);
        v52 = v50 & ~v42;
        v11 = v50 ^ (v70 & ~v51);
        v53 = v42 & ~v90;
        v81 = v42 ^ (v51 & ~v50);
        v54 = v45 ^ (v48 & ~v73);
        v92 = rotl64(v91, 14);
        v55 = rotl64(v67, 43);
        v56 = rotl64(v35, 21);
        v66 = v55 ^ (v92 & ~v56);
        v57 = rotl64(v101, 44);
        v58 = v55 & ~v57;
        v59 = v55;
        v60 = v53;
        v12 = v73 ^ v49;
        v8  = v56 ^ (v98 & ~v92);
        v64 = v65 ^ v43;
        v5  = v90 ^ v52;
        v7  = v70 ^ v60;
        v13 = v57 ^ (v56 & ~v59);
        v15 = v54;
        v82 = v98 ^ kKeccakRC[v94/8 + 1] ^ v58;
        v14 = v99;
        v9  = v51 ^ (v90 & ~v70);
        v6  = v92 ^ (v57 & ~v98);
        v10 = v48 ^ v63;
        v16 = v94 + 8;
    } while (v94 != 176);

    A[20] = v81; A[15] = v99; A[10] = v54; A[5]  = v80;
    A[21] = v11; A[16] = v88; A[11] = v12; A[6]  = v87;
    A[1]  = v13; A[22] = v9;  A[17] = v85; A[12] = v10;
    A[7]  = v83; A[2]  = v66; A[23] = v7;  A[18] = v64;
    A[13] = v76; A[8]  = v84; A[3]  = v8;  A[24] = v5;
    A[19] = v74; A[14] = v78; A[9]  = v86; A[4]  = v6;
    A[0]  = v82;
}

struct Sha3Ctx {
    uint64_t state[25];
    uint8_t buffer[136];
    uint32_t buffered;
};

void sha3Init(Sha3Ctx& ctx) { memset(&ctx, 0, sizeof(ctx)); }

void absorbBlock(Sha3Ctx& ctx, const uint8_t* block) {
    uint64_t in[17];
    memcpy(in, block, 136);
    for (int i = 0; i < 17; ++i) ctx.state[i] ^= in[i];
    keccakF1600(ctx.state);
}

void sha3Update(Sha3Ctx& ctx, const uint8_t* data, uint32_t len) {
    if (ctx.buffered) {
        uint32_t take = 136 - ctx.buffered;
        if (take > len) take = len;
        memcpy(ctx.buffer + ctx.buffered, data, take);
        ctx.buffered += take;
        data += take;
        len -= take;
        if (ctx.buffered == 136) {
            absorbBlock(ctx, ctx.buffer);
            ctx.buffered = 0;
        }
    }
    while (len >= 136) {
        absorbBlock(ctx, data);
        data += 136;
        len -= 136;
    }
    if (len) {
        memcpy(ctx.buffer, data, len);
        ctx.buffered = len;
    }
}

void sha3FinalCopy(Sha3Ctx ctx, uint8_t digest[32]) {
    uint8_t block[136];
    memset(block, 0, 136);
    memcpy(block, ctx.buffer, ctx.buffered);
    block[ctx.buffered] ^= 0x06;
    block[135] ^= 0x80;
    absorbBlock(ctx, block);
    memcpy(digest, ctx.state, 32);
}

bool hexToBytes(const std::string& hex, uint8_t* out, size_t n) {
    if (hex.size() != n * 2) return false;
    auto hv = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (size_t i = 0; i < n; ++i) {
        int a = hv(hex[i * 2]), b = hv(hex[i * 2 + 1]);
        if (a < 0 || b < 0) return false;
        out[i] = (uint8_t)((a << 4) | b);
    }
    return true;
}

// DeepSeekHashV1: find nonce in [0, difficulty) with hash(prefix + decimal(nonce)) == target.
bool solvePow(const std::string& targetHex, const std::string& prefix, double difficulty, uint64_t& nonceOut) {
    if (!(difficulty > 0.0) || difficulty != std::ceil(difficulty) || difficulty >= 9.007199254740991e15)
        return false;
    uint8_t target[32];
    if (!hexToBytes(targetHex, target, 32)) return false;
    uint64_t maxAttempts = (uint64_t)difficulty;
    if (maxAttempts == 0) return false;
    Sha3Ctx base;
    sha3Init(base);
    sha3Update(base, (const uint8_t*)prefix.data(), (uint32_t)prefix.size());
    for (uint64_t nonce = 0; nonce < maxAttempts; ++nonce) {
        char digits[24];
        int n = 0;
        uint64_t v = nonce;
        if (v == 0) {
            digits[n++] = '0';
        } else {
            while (v) {
                digits[n++] = (char)('0' + (v % 10));
                v /= 10;
            }
            std::reverse(digits, digits + n);
        }
        Sha3Ctx ctx = base;
        sha3Update(ctx, (const uint8_t*)digits, (uint32_t)n);
        uint8_t digest[32];
        sha3FinalCopy(ctx, digest);
        if (memcmp(digest, target, 32) == 0) {
            nonceOut = nonce;
            return true;
        }
    }
    return false;
}

std::wstring dirOf(const std::wstring& path) {
    size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"" : path.substr(0, slash);
}

void ensureDir(const std::wstring& dir) {
    if (dir.empty()) return;
    for (size_t i = 3; i <= dir.size(); ++i) {
        if (i == dir.size() || dir[i] == L'\\' || dir[i] == L'/')
            CreateDirectoryW(dir.substr(0, i).c_str(), nullptr);
    }
}

}  // namespace

std::string deepSeekSha3Hex(const std::string& data) {
    Sha3Ctx ctx;
    sha3Init(ctx);
    sha3Update(ctx, (const uint8_t*)data.data(), (uint32_t)data.size());
    uint8_t out[32];
    sha3FinalCopy(ctx, out);
    static const char* hex = "0123456789abcdef";
    std::string s;
    for (int j = 0; j < 32; ++j) {
        s += hex[out[j] >> 4];
        s += hex[out[j] & 15];
    }
    return s;
}

bool deepSeekSolvePow(const std::string& targetHex, const std::string& prefix, double difficulty, uint64_t& nonce) {
    return solvePow(targetHex, prefix, difficulty, nonce);
}

// ------------------------------------------------------------------ accounts

bool DeepSeekAi::loadSession(const std::wstring& path, std::wstring& err) {
    std::lock_guard<std::recursive_mutex> lk(mu_);
    err.clear();
    std::string text;
    if (!readFileText(path, text)) {
        err = L"не могу прочитать сессию DeepSeek: " + path +
              L". Положи data\\deepseek-session.json в папку data рядом с программой.";
        return false;
    }
    JVal raw;
    if (!jsonParse(text, raw) || raw.type != JVal::Obj) {
        err = L"битый JSON сессии DeepSeek: " + path;
        return false;
    }
    std::string token;
    if (const JVal* t = raw.get("token")) token = t->asStr();
    if (token.empty()) {
        const JVal* local = raw.get("local_storage");
        if (local && local->type == JVal::Obj) {
            const JVal* ut = local->get("userToken");
            if (ut && ut->type == JVal::Str) {
                if (!ut->str.empty() && ut->str[0] == '{') {
                    JVal inner;
                    if (jsonParse(ut->str, inner)) {
                        if (const JVal* v = inner.get("value")) token = v->asStr();
                    }
                } else {
                    token = ut->str;
                }
            }
        }
    }
    if (token.empty()) {
        err = L"в сессии DeepSeek нет userToken — войди в chat.deepseek.com в Chrome и обнови сессию";
        return false;
    }
    std::map<std::string, std::string> cookies;
    if (const JVal* c = raw.get("cookies")) {
        if (c->type == JVal::Obj) {
            for (const auto& kv : c->obj)
                if (kv.second.type == JVal::Str) cookies[kv.first] = kv.second.str;
        } else if (c->type == JVal::Arr) {
            for (const auto& item : c->arr) {
                if (item.type != JVal::Obj) continue;
                const JVal* name = item.get("name");
                const JVal* value = item.get("value");
                if (name && value && !name->asStr().empty()) cookies[name->asStr()] = value->asStr();
            }
        }
    }
    std::string ua = wtoU8(kDefaultUa);
    if (const JVal* u = raw.get("user_agent")) {
        std::string s = u->asStr();
        if (!s.empty()) ua = s;
    }
    std::string hif;
    if (const JVal* h = raw.get("hif_leim")) hif = h->asStr();

    DeepSeekAccount acc;
    acc.id = "acc-1";
    acc.label = "Аккаунт 1";
    acc.token = token;
    acc.cookies = cookies;
    acc.userAgent = ua;
    acc.hifLeim = hif;
    accounts_.clear();
    accounts_.push_back(std::move(acc));
    active_ = 0;
    cur_ = -1;
    return true;
}

bool DeepSeekAi::loadAccounts(const std::wstring& path, std::wstring& err, bool importLegacy) {
    std::lock_guard<std::recursive_mutex> lk(mu_);
    err.clear();
    storePath_ = path;
    dataDir_ = dirOf(path);
    auto loadFrom = [&](const std::wstring& file, std::wstring& perr) -> bool {
        accounts_.clear();
        active_ = 0;
        cur_ = -1;
        std::string text;
        if (!readFileText(file, text)) {
            perr = L"файл аккаунтов не найден";
            return false;
        }
        JVal root;
        if (!jsonParse(text, root) || root.type != JVal::Obj) {
            perr = L"битый JSON аккаунтов DeepSeek: " + file;
            return false;
        }
        if (!root.get("accounts")) {
            perr = L"файл аккаунтов DeepSeek без списка accounts: " + file;
            return false;
        }
        long long act = 0;
        if (const JVal* a = root.get("active")) a->asInt(act);
        bool migrated = false;
        if (const JVal* arr = root.get("accounts")) {
            if (arr->type == JVal::Arr) {
                for (const auto& item : arr->arr) {
                    if (item.type != JVal::Obj) continue;
                    DeepSeekAccount acc;
                    if (const JVal* v = item.get("id")) acc.id = v->asStr();
                    if (const JVal* v = item.get("label")) acc.label = v->asStr();
                    bool encrypted = false;
                    if (const JVal* e = item.get("enc")) encrypted = (e->asStr() == "dpapi");
                    if (encrypted) {
                        std::string tmp;
                        if (const JVal* v = item.get("token_enc"))
                            if (dpapiUnprotect(v->asStr(), tmp)) acc.token = tmp;
                        if (const JVal* v = item.get("cookies_enc")) {
                            if (dpapiUnprotect(v->asStr(), tmp)) {
                                JVal cj;
                                if (jsonParse(tmp, cj) && cj.type == JVal::Obj)
                                    for (const auto& kv : cj.obj)
                                        if (kv.second.type == JVal::Str) acc.cookies[kv.first] = kv.second.str;
                            }
                        }
                        if (const JVal* v = item.get("hif_leim_enc"))
                            if (dpapiUnprotect(v->asStr(), tmp)) acc.hifLeim = tmp;
                    } else {
                        if (const JVal* v = item.get("token")) acc.token = v->asStr();
                        if (const JVal* v = item.get("hif_leim")) acc.hifLeim = v->asStr();
                        if (!acc.token.empty()) migrated = true;
                    }
                    if (const JVal* v = item.get("user_agent")) acc.userAgent = v->asStr();
                    if (const JVal* v = item.get("chat_session_id")) acc.chatSessionId = v->asStr();
                    if (const JVal* v = item.get("has_parent"))
                        acc.hasParent = (v->type == JVal::Bool ? v->b : false);
                    if (const JVal* v = item.get("parent_message_id")) {
                        long long pm = 0;
                        if (v->asInt(pm)) acc.parentMessageId = pm;
                    }
                    if (const JVal* v = item.get("needs_login"))
                        acc.needsLogin = (v->type == JVal::Bool ? v->b : false);
                    if (!encrypted) {
                        if (const JVal* c = item.get("cookies")) {
                            if (c->type == JVal::Obj)
                                for (const auto& kv : c->obj)
                                    if (kv.second.type == JVal::Str) acc.cookies[kv.first] = kv.second.str;
                        }
                    }
                    if (acc.id.empty()) acc.id = "acc-" + std::to_string(accounts_.size() + 1);
                    if (acc.label.empty()) acc.label = "Аккаунт " + std::to_string(accounts_.size() + 1);
                    if (acc.userAgent.empty()) acc.userAgent = wtoU8(kDefaultUa);
                    accounts_.push_back(std::move(acc));
                }
            }
        }
        active_ = (int)std::max<long long>(0, std::min<long long>(act, (long long)accounts_.size() - 1));
        if (migrated) saveAccounts();
        return true;
    };

    std::wstring mainErr;
    if (loadFrom(path, mainErr)) return true;
    // Main file is missing or corrupt: try the last known-good backup.
    std::wstring bakErr;
    if (loadFrom(path + L".bak", bakErr)) {
        DeleteFileW(path.c_str());
        saveAccounts();
        return true;
    }
    // Legacy single-session file becomes the first account.
    accounts_.clear();
    active_ = 0;
    cur_ = -1;
    std::wstring legacy = importLegacy ? findDeepSeekFile() : std::wstring();
    if (!legacy.empty() && legacy != path) {
        std::wstring lerr;
        if (loadSession(legacy, lerr)) {
            accounts_[0].id = "acc-1";
            accounts_[0].label = "Аккаунт 1";
            active_ = 0;
            saveAccounts();
            return true;
        }
    }
    if (mainErr.find(L"не найден") == std::wstring::npos) err = mainErr;
    return true;
}

bool DeepSeekAi::saveAccounts() const {
    std::lock_guard<std::recursive_mutex> lk(mu_);
    if (storePath_.empty()) return false;
    ensureDir(dirOf(storePath_));
    std::string out = "{\"active\":" + std::to_string(active_) + ",\"accounts\":[";
    for (size_t i = 0; i < accounts_.size(); ++i) {
        const auto& a = accounts_[i];
        if (i) out += ",";
        std::string tokEnc, ckEnc, hifEnc;
        bool encOk = dpapiProtect(a.token, tokEnc);
        if (encOk && !a.cookies.empty()) {
            std::string cj = "{";
            bool f = true;
            for (const auto& kv : a.cookies) {
                if (kv.first.empty() || kv.second.empty()) continue;
                if (!f) cj += ",";
                f = false;
                cj += "\"" + jsonEsc(kv.first) + "\":\"" + jsonEsc(kv.second) + "\"";
            }
            cj += "}";
            encOk = dpapiProtect(cj, ckEnc);
        }
        if (encOk && !a.hifLeim.empty()) encOk = dpapiProtect(a.hifLeim, hifEnc);
        out += "{\"id\":\"" + jsonEsc(a.id) + "\",\"label\":\"" + jsonEsc(a.label) + "\",";
        if (encOk) {
            out += "\"enc\":\"dpapi\",\"token_enc\":\"" + tokEnc + "\",\"cookies_enc\":\"" + ckEnc +
                   "\",\"hif_leim_enc\":\"" + hifEnc + "\",";
        } else {
            out += "\"token\":\"" + jsonEsc(a.token) + "\",\"cookies\":{";
            bool first = true;
            for (const auto& kv : a.cookies) {
                if (kv.first.empty() || kv.second.empty()) continue;
                if (!first) out += ",";
                first = false;
                out += "\"" + jsonEsc(kv.first) + "\":\"" + jsonEsc(kv.second) + "\"";
            }
            out += "},\"hif_leim\":\"" + jsonEsc(a.hifLeim) + "\",";
        }
        out += "\"user_agent\":\"" + jsonEsc(a.userAgent) +
               "\",\"chat_session_id\":\"" + jsonEsc(a.chatSessionId) + "\",\"has_parent\":";
        out += a.hasParent ? "true" : "false";
        out += ",\"parent_message_id\":" + std::to_string(a.parentMessageId);
        out += ",\"needs_login\":";
        out += a.needsLogin ? "true" : "false";
        out += "}";
    }
    out += "]}";
    // Atomic replace: write to .tmp, keep previous file as .bak, then swap.
    std::wstring tmp = storePath_ + L".tmp";
    if (!writeFileBytes(tmp, (const uint8_t*)out.data(), out.size())) return false;
    if (GetFileAttributesW(storePath_.c_str()) != INVALID_FILE_ATTRIBUTES) {
        CopyFileW(storePath_.c_str(), (storePath_ + L".bak").c_str(), FALSE);
    }
    if (MoveFileExW(tmp.c_str(), storePath_.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
    DeleteFileW(tmp.c_str());
    return writeFileBytes(storePath_, (const uint8_t*)out.data(), out.size());
}

void DeepSeekAi::setActive(int i) {
    std::lock_guard<std::recursive_mutex> lk(mu_);
    if (i < 0 || i >= (int)accounts_.size() || i == active_) return;
    active_ = i;
    saveAccounts();
}

int DeepSeekAi::addAccount(const std::string& token, const std::map<std::string, std::string>& cookies,
                           const std::string& userAgent, const std::string& hifLeim, const std::string& label) {
    std::lock_guard<std::recursive_mutex> lk(mu_);
    int maxN = 0;
    for (const auto& a : accounts_) {
        if (a.id.rfind("acc-", 0) == 0) {
            int n = atoi(a.id.c_str() + 4);
            if (n > maxN) maxN = n;
        }
    }
    DeepSeekAccount acc;
    acc.id = "acc-" + std::to_string(maxN + 1);
    acc.label = label.empty() ? ("Аккаунт " + std::to_string(accounts_.size() + 1)) : label;
    acc.token = token;
    acc.cookies = cookies;
    acc.userAgent = userAgent.empty() ? wtoU8(kDefaultUa) : userAgent;
    acc.hifLeim = hifLeim;
    accounts_.push_back(std::move(acc));
    if (accounts_.size() == 1) active_ = 0;
    saveAccounts();
    return (int)accounts_.size() - 1;
}

void DeepSeekAi::removeAccount(int i) {
    std::lock_guard<std::recursive_mutex> lk(mu_);
    if (i < 0 || i >= (int)accounts_.size()) return;
    accounts_.erase(accounts_.begin() + i);
    if (active_ >= (int)accounts_.size()) active_ = std::max(0, (int)accounts_.size() - 1);
    if (cur_ >= (int)accounts_.size()) cur_ = -1;
    saveAccounts();
}

void DeepSeekAi::updateAccount(int i, const std::string& token, const std::map<std::string, std::string>& cookies,
                               const std::string& userAgent, const std::string& hifLeim) {
    std::lock_guard<std::recursive_mutex> lk(mu_);
    if (i < 0 || i >= (int)accounts_.size()) return;
    auto& acc = accounts_[(size_t)i];
    if (!token.empty()) acc.token = token;
    if (!cookies.empty()) acc.cookies = cookies;
    if (!userAgent.empty()) acc.userAgent = userAgent;
    if (!hifLeim.empty()) acc.hifLeim = hifLeim;
    acc.needsLogin = false;
    acc.limitedUntil = 0;
    saveAccounts();
}

void DeepSeekAi::markNeedsLogin(int i, bool v) {
    std::lock_guard<std::recursive_mutex> lk(mu_);
    if (i < 0 || i >= (int)accounts_.size()) return;
    if (accounts_[(size_t)i].needsLogin == v) return;
    accounts_[(size_t)i].needsLogin = v;
    saveAccounts();
}

std::string DeepSeekAi::nextAccountId() const {
    std::lock_guard<std::recursive_mutex> lk(mu_);
    int maxN = 0;
    for (const auto& a : accounts_) {
        if (a.id.rfind("acc-", 0) == 0) {
            int n = atoi(a.id.c_str() + 4);
            if (n > maxN) maxN = n;
        }
    }
    return "acc-" + std::to_string(maxN + 1);
}

std::wstring DeepSeekAi::profileDirForId(const std::string& id) const {
    std::lock_guard<std::recursive_mutex> lk(mu_);
    std::wstring base = envVar(L"LOCALAPPDATA");
    if (base.empty()) base = dataDir_.empty() ? L"data" : dataDir_;
    return base + L"\\MosClick\\wv2\\" + u8toW(id);
}

std::wstring DeepSeekAi::profileDir(int i) const {
    std::lock_guard<std::recursive_mutex> lk(mu_);
    if (i < 0 || i >= (int)accounts_.size()) return L"";
    return profileDirForId(accounts_[(size_t)i].id);
}

void DeepSeekAi::resetThread() {
    std::lock_guard<std::recursive_mutex> lk(mu_);
    for (auto& a : accounts_) {
        a.chatSessionId.clear();
        a.hasParent = false;
        a.parentMessageId = 0;
    }
    saveAccounts();
}

void DeepSeekAi::resetCurrentSession() {
    std::lock_guard<std::recursive_mutex> lk(mu_);
    if (cur_ < 0 || cur_ >= (int)accounts_.size()) return;
    auto& a = accounts_[(size_t)cur_];
    a.chatSessionId.clear();
    a.hasParent = false;
    a.parentMessageId = 0;
    saveAccounts();
}

int DeepSeekAi::findAccountIndex(const std::string& id) const {
    for (size_t i = 0; i < accounts_.size(); ++i)
        if (accounts_[i].id == id) return (int)i;
    return -1;
}

bool DeepSeekAi::hasThread() const {
    std::lock_guard<std::recursive_mutex> lk(mu_);
    return active_ >= 0 && active_ < (int)accounts_.size() && !accounts_[(size_t)active_].chatSessionId.empty();
}

void DeepSeekAi::useAccount(int idx) {
    std::lock_guard<std::recursive_mutex> lk(mu_);
    if (idx < 0 || idx >= (int)accounts_.size()) return;
    cur_ = idx;
    const auto& acc = accounts_[(size_t)idx];
    std::string ua = acc.userAgent.empty() ? wtoU8(kDefaultUa) : acc.userAgent;
    if (!http_ || httpUa_ != ua) {
        http_ = std::make_unique<HttpClient>(u8toW(ua));
        http_->rawHeaders = true;
        http_->serviceName = L"DeepSeek";
        httpUa_ = ua;
    }
    http_->cookies = acc.cookies;
}

void DeepSeekAi::saveCurrentCookies() {
    std::lock_guard<std::recursive_mutex> lk(mu_);
    if (cur_ < 0 || cur_ >= (int)accounts_.size() || !http_) return;
    auto& acc = accounts_[(size_t)cur_];
    if (acc.cookies != http_->cookies) {
        acc.cookies = http_->cookies;
        saveAccounts();
    }
}

bool DeepSeekAi::send(const std::wstring& method, const std::wstring& path,
                      const std::vector<std::pair<std::wstring, std::wstring>>& headers, const std::string* body,
                      const std::function<void(const char*, size_t)>& onChunk, HttpResult& res) {
    std::string token;
    std::string hif;
    {
        std::lock_guard<std::recursive_mutex> lk(mu_);
        if (!http_ || cur_ < 0 || cur_ >= (int)accounts_.size()) {
            res.error = L"сессия DeepSeek не загружена";
            return false;
        }
        token = accounts_[(size_t)cur_].token;
        hif = accounts_[(size_t)cur_].hifLeim;
    }
    std::vector<std::pair<std::wstring, std::wstring>> all = {
        {L"Accept", L"*/*"},
        {L"Accept-Language", L"ru-RU,ru;q=0.9,en-US;q=0.8,en;q=0.7"},
        {L"Origin", L"https://chat.deepseek.com"},
        {L"Referer", L"https://chat.deepseek.com/"},
        {L"Authorization", L"Bearer " + u8toW(token)},
        {L"x-client-platform", L"web"},
        {L"x-client-version", L"2.0.0"},
        {L"x-app-version", L"2.0.0"},
        {L"x-client-locale", L"ru_RU"},
        {L"x-client-bundle-id", L"com.deepseek.chat"},
        {L"x-client-timezone-offset", L"7200"},
    };
    if (!hif.empty()) all.emplace_back(L"x-hif-leim", u8toW(hif));
    for (const auto& h : headers) all.push_back(h);
    res = http_->request(method, std::wstring(kBaseUrl) + path, all, body, onChunk);
    saveCurrentCookies();
    return res.ok();
}

std::wstring DeepSeekAi::errorFromPayload(int status, const std::string& raw) {
    lastAuth_ = false;
    lastLimit_ = false;
    lastStaleSession_ = false;
    std::string lower = raw;
    for (auto& c : lower)
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    if (status == 429) {
        lastLimit_ = true;
        return L"DeepSeek: слишком много запросов — подожди немного";
    }
    if (status == 202 || status == 401 || status == 403 || lower.find("x-amzn-waf") != std::string::npos) {
        lastAuth_ = true;
        return L"DeepSeek: сессия истекла или просит проверку — войди в chat.deepseek.com заново";
    }
    JVal data;
    if (jsonParse(raw, data) && data.type == JVal::Obj) {
        long long code = 0, bizCode = 0;
        bool hasCode = false, hasBiz = false;
        if (const JVal* c = data.get("code")) hasCode = c->asInt(code) && code != 0;
        std::string msg;
        const JVal* inner = data.get("data");
        if (inner && inner->type == JVal::Obj) {
            if (const JVal* bc = inner->get("biz_code")) hasBiz = bc->asInt(bizCode) && bizCode != 0;
            if (const JVal* bm = inner->get("biz_msg")) msg = bm->asStr();
        }
        if (msg.empty()) {
            if (const JVal* m = data.get("msg")) msg = m->asStr();
        }
        std::string msgLower = msg;
        for (auto& c : msgLower)
            if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if ((hasCode && code == 40003) || (hasBiz && bizCode == 40003) ||
            msg.find("Authorization") != std::string::npos || msgLower.find("signed out") != std::string::npos ||
            msgLower.find("unauthorized") != std::string::npos || msgLower.find("not logged") != std::string::npos ||
            msgLower.find("token expired") != std::string::npos || msgLower.find("invalid token") != std::string::npos) {
            lastAuth_ = true;
            return L"DeepSeek: сессия истекла — войди в chat.deepseek.com заново";
        }
        if ((hasBiz && bizCode == 9) || msgLower.find("invalid ref file id") != std::string::npos)
            return L"DeepSeek: фото ещё не готово — попробуй ещё раз";
        if (msgLower.find("too many requests") != std::string::npos || msgLower.find("rate limit") != std::string::npos ||
            msgLower.find("quota") != std::string::npos || msgLower.find("limit exceeded") != std::string::npos ||
            msgLower.find("server is busy") != std::string::npos || msgLower.find("busy") != std::string::npos ||
            msgLower.find("лимит") != std::string::npos || msgLower.find("перегружен") != std::string::npos) {
            lastLimit_ = true;
            return L"DeepSeek: лимит запросов — попробуй позже";
        }
        bool stale = (hasBiz && bizCode == 26) || (hasCode && code == 26) ||
                     msgLower.find("invalid message id") != std::string::npos ||
                     msgLower.find("invalid chat session") != std::string::npos ||
                     msgLower.find("chat session not found") != std::string::npos ||
                     msgLower.find("chat_session not found") != std::string::npos ||
                     msgLower.find("session not found") != std::string::npos ||
                     msgLower.find("message not found") != std::string::npos ||
                     msgLower.find("invalid parent") != std::string::npos;
        if (stale) {
            lastStaleSession_ = true;
            return L"DeepSeek: диалог устарел — начинаю новый чат";
        }
        if (hasBiz || hasCode) {
            long long c = hasBiz ? bizCode : code;
            return L"DeepSeek ошибка " + std::to_wstring(c) + L": " + (msg.empty() ? L"неизвестно" : u8toW(msg));
        }
    }
    return L"DeepSeek вернул HTTP " + std::to_wstring(status);
}

bool DeepSeekAi::parseEnvelope(const std::wstring& path, const HttpResult& res, JVal& biz, std::wstring& err) {
    biz = JVal{};
    if (res.status != 200) {
        err = errorFromPayload(res.status, res.body);
        return false;
    }
    JVal root;
    if (!jsonParse(res.body, root)) {
        err = L"DeepSeek вернул не JSON (" + path + L")";
        return false;
    }
    if (root.type != JVal::Obj) {
        err = L"DeepSeek вернул неожиданный ответ (" + path + L")";
        return false;
    }
    long long code = 0;
    if (const JVal* c = root.get("code")) {
        if (c->asInt(code) && code != 0) {
            err = errorFromPayload(res.status, res.body);
            return false;
        }
    }
    const JVal* inner = root.get("data");
    if (inner && inner->type == JVal::Obj) {
        long long bizCode = 0;
        if (const JVal* bc = inner->get("biz_code")) {
            if (bc->asInt(bizCode) && bizCode != 0) {
                err = errorFromPayload(res.status, res.body);
                return false;
            }
        }
        if (const JVal* bd = inner->get("biz_data")) {
            if (bd->type == JVal::Obj) biz = *bd;
        }
    }
    return true;
}

bool DeepSeekAi::powHeader(const std::wstring& targetPath, std::wstring& out, std::wstring& err) {
    std::string body = "{\"target_path\":\"" + jsonEscW(targetPath) + "\"}";
    HttpResult res;
    if (!send(L"POST", L"/api/v0/chat/create_pow_challenge", {{L"Content-Type", L"application/json"}}, &body, {},
              res)) {
        err = res.error;
        return false;
    }
    JVal biz;
    if (!parseEnvelope(L"/api/v0/chat/create_pow_challenge", res, biz, err)) return false;
    const JVal* ch = biz.get("challenge");
    if (!ch || ch->type != JVal::Obj) {
        err = L"DeepSeek не выдал PoW-задачу";
        return false;
    }
    auto strOf = [&](const char* key) -> std::string {
        const JVal* v = ch->get(key);
        return v ? v->asStr() : "";
    };
    std::string algorithm = strOf("algorithm");
    if (algorithm != "DeepSeekHashV1") {
        err = L"DeepSeek выдал неизвестный PoW-алгоритм";
        return false;
    }
    std::string challenge = strOf("challenge");
    std::string salt = strOf("salt");
    std::string signature = strOf("signature");
    std::string target = strOf("target_path");
    long long expireAt = 0;
    if (const JVal* e = ch->get("expire_at")) e->asInt(expireAt);
    double difficulty = 0;
    if (const JVal* d = ch->get("difficulty")) d->asDouble(difficulty);
    std::string prefix = salt + "_" + std::to_string(expireAt) + "_";
    uint64_t nonce = 0;
    if (!solvePow(challenge, prefix, difficulty, nonce)) {
        err = L"DeepSeek PoW не решён (challenge истёк?)";
        return false;
    }
    std::string payload = "{\"algorithm\":\"" + jsonEsc(algorithm) + "\",\"challenge\":\"" + jsonEsc(challenge) +
                          "\",\"salt\":\"" + jsonEsc(salt) + "\",\"answer\":" + std::to_string(nonce) +
                          ",\"signature\":\"" + jsonEsc(signature) + "\",\"target_path\":\"" + jsonEsc(target) +
                          "\"}";
    out = u8toW(base64Std(payload));
    return true;
}

bool DeepSeekAi::ensureChatSession(std::wstring& err) {
    {
        std::lock_guard<std::recursive_mutex> lk(mu_);
        if (cur_ < 0 || cur_ >= (int)accounts_.size()) {
            err = L"сессия DeepSeek не загружена";
            return false;
        }
        if (!accounts_[(size_t)cur_].chatSessionId.empty()) return true;
    }
    std::string body = "{}";
    HttpResult res;
    if (!send(L"POST", L"/api/v0/chat_session/create", {{L"Content-Type", L"application/json"}}, &body, {}, res)) {
        err = res.error;
        return false;
    }
    JVal biz;
    if (!parseEnvelope(L"/api/v0/chat_session/create", res, biz, err)) return false;
    const JVal* session = biz.get("chat_session");
    std::string id;
    if (session && session->type == JVal::Obj) {
        if (const JVal* v = session->get("id")) id = v->asStr();
    }
    if (id.empty()) {
        err = L"DeepSeek не создал чат-сессию";
        return false;
    }
    std::lock_guard<std::recursive_mutex> lk(mu_);
    if (cur_ < 0 || cur_ >= (int)accounts_.size()) {
        err = L"сессия DeepSeek не загружена";
        return false;
    }
    auto& acc = accounts_[(size_t)cur_];
    acc.chatSessionId = id;
    acc.hasParent = false;
    acc.parentMessageId = 0;
    saveAccounts();
    return true;
}

bool DeepSeekAi::streamCompletion(const std::wstring& prompt, const std::vector<std::string>& refFileIds,
                                  const DeltaFn& onDelta, std::wstring& out, std::wstring& err) {
    lastStaleSession_ = false;
    for (int attempt = 0; attempt < 2; ++attempt) {
        if (!ensureChatSession(err)) return false;
        std::wstring pow;
        if (!powHeader(L"/api/v0/chat/completion", pow, err)) return false;
        std::string sid;
        bool hasParent = false;
        long long parentId = 0;
        {
            std::lock_guard<std::recursive_mutex> lk(mu_);
            if (cur_ < 0 || cur_ >= (int)accounts_.size()) {
                err = L"сессия DeepSeek не загружена";
                return false;
            }
            const auto& acc = accounts_[(size_t)cur_];
            sid = acc.chatSessionId;
            hasParent = acc.hasParent;
            parentId = acc.parentMessageId;
        }

        std::string body = "{\"chat_session_id\":\"" + jsonEsc(sid) + "\",\"parent_message_id\":";
        body += hasParent ? std::to_string(parentId) : "null";
        body += ",\"model_type\":\"default\",\"prompt\":\"" + jsonEscW(prompt) + "\",\"ref_file_ids\":[";
        for (size_t i = 0; i < refFileIds.size(); ++i) {
            if (i) body += ",";
            body += "\"" + jsonEsc(refFileIds[i]) + "\"";
        }
        body += "],\"thinking_enabled\":false,\"search_enabled\":false,\"preempt\":false}";

        std::string accText;
        std::string sseErr;
        std::string buf;
        size_t scan = 0;
        bool sawData = false;
        int currentType = 0;  // 0 none, 1 RESPONSE, 2 THINK
        long long responseMessageId = -1;
        bool gotResponseId = false;

        auto processLine = [&](std::string line) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.rfind("data: ", 0) != 0) return;
            sawData = true;
            std::string payload = line.substr(6);
            if (payload == "[DONE]") return;
            JVal ev;
            if (!jsonParse(payload, ev) || ev.type != JVal::Obj) return;
            if (ev.get("code") && !ev.get("p") && !ev.get("v")) {
                sseErr = payload;
                return;
            }
            if (const JVal* rid = ev.get("response_message_id")) {
                long long v = 0;
                if (rid->asInt(v)) {
                    responseMessageId = v;
                    gotResponseId = true;
                }
            }
            const JVal* value = ev.get("v");
            std::string path = ev.get("p") ? ev.get("p")->asStr() : "";
            bool appended = false;
            if (value && value->type == JVal::Obj && value->get("response")) {
                const JVal* resp = value->get("response");
                if (resp && resp->type == JVal::Obj) {
                    if (const JVal* mid = resp->get("message_id")) {
                        long long v = 0;
                        if (mid->asInt(v)) {
                            responseMessageId = v;
                            gotResponseId = true;
                        }
                    }
                    if (const JVal* frags = resp->get("fragments")) {
                        if (frags->type == JVal::Arr) {
                            for (const auto& f : frags->arr) {
                                if (f.type != JVal::Obj) continue;
                                std::string ftype = f.get("type") ? f.get("type")->asStr() : "";
                                if (ftype == "RESPONSE") {
                                    currentType = 1;
                                    if (const JVal* content = f.get("content")) {
                                        std::string s = content->asStr();
                                        if (!s.empty()) {
                                            accText += s;
                                            appended = true;
                                        }
                                    }
                                } else if (ftype == "THINK") {
                                    currentType = 2;
                                }
                            }
                        }
                    }
                }
            } else if (path == "response/fragments" && value && value->type == JVal::Arr) {
                for (const auto& f : value->arr) {
                    if (f.type != JVal::Obj) continue;
                    std::string ftype = f.get("type") ? f.get("type")->asStr() : "";
                    if (ftype == "RESPONSE") {
                        currentType = 1;
                        std::string s = f.get("content") ? f.get("content")->asStr() : "";
                        if (!s.empty() && accText.empty()) {
                            accText += s;
                            appended = true;
                        }
                    }
                }
            } else if (path == "response/status" && value && value->type == JVal::Str && value->str == "FINISHED") {
                // done
            } else if (value && value->type == JVal::Str && currentType == 1 &&
                       (path.empty() || path == "response/fragments/-1/content")) {
                if (!value->str.empty()) {
                    accText += value->str;
                    appended = true;
                }
            }
            if (appended && onDelta) onDelta(u8toW(accText));
        };

        auto feed = [&](const char* data, size_t n) {
            buf.append(data, n);
            size_t nl;
            while ((nl = buf.find('\n', scan)) != std::string::npos) {
                processLine(buf.substr(scan, nl - scan));
                scan = nl + 1;
            }
        };

        HttpResult res;
        std::vector<std::pair<std::wstring, std::wstring>> headers = {
            {L"Content-Type", L"application/json"},
            {L"x-ds-pow-response", pow},
        };
        send(L"POST", L"/api/v0/chat/completion", headers, &body, feed, res);
        if (scan < buf.size()) processLine(buf.substr(scan));
        if (!res.ok()) {
            err = res.error;
            return false;
        }
        if (res.status != 200 || (!sawData && !res.body.empty() && res.body[0] == '{')) {
            lastStaleSession_ = false;
            err = errorFromPayload(res.status, res.body);
            if (lastStaleSession_ && attempt == 0 && accText.empty()) {
                resetCurrentSession();
                err.clear();
                continue;
            }
            return false;
        }
        if (!sseErr.empty() && accText.empty()) {
            lastStaleSession_ = false;
            err = errorFromPayload(200, sseErr);
            if (lastStaleSession_ && attempt == 0) {
                resetCurrentSession();
                err.clear();
                continue;
            }
            if (err.empty()) err = L"DeepSeek вернул ошибку";
            return false;
        }
        if (gotResponseId) {
            std::lock_guard<std::recursive_mutex> lk(mu_);
            if (cur_ >= 0 && cur_ < (int)accounts_.size()) {
                accounts_[(size_t)cur_].parentMessageId = responseMessageId;
                accounts_[(size_t)cur_].hasParent = true;
                saveAccounts();
            }
        }
        size_t a = accText.find_first_not_of(" \t\r\n");
        size_t b = accText.find_last_not_of(" \t\r\n");
        std::string text = (a == std::string::npos) ? "" : accText.substr(a, b - a + 1);
        if (text.empty()) {
            err = L"DeepSeek вернул пустой ответ";
            return false;
        }
        out = u8toW(text);
        return true;
    }
    return false;
}

// ------------------------------------------------------------------ photo

bool DeepSeekAi::uploadImage(const std::vector<uint8_t>& image, const std::wstring& mime, std::string& fileId,
                             std::wstring& err) {
    std::string ext = "jpg";
    if (mime == L"image/png")
        ext = "png";
    else if (mime == L"image/gif")
        ext = "gif";
    else if (mime == L"image/webp")
        ext = "webp";
    std::string boundary = "----WebKitFormBoundary" + randomHex(12);
    std::string body;
    body.reserve(image.size() + 512);
    body += "--" + boundary + "\r\n";
    body += "Content-Disposition: form-data; name=\"file\"; filename=\"image." + ext + "\"\r\n";
    body += "Content-Type: " + wtoU8(mime) + "\r\n\r\n";
    body.append((const char*)image.data(), image.size());
    body += "\r\n--" + boundary + "--\r\n";

    std::wstring pow;
    if (!powHeader(L"/api/v0/file/upload_file", pow, err)) return false;
    std::vector<std::pair<std::wstring, std::wstring>> headers = {
        {L"Content-Type", L"multipart/form-data; boundary=" + u8toW(boundary)},
        {L"x-ds-pow-response", pow},
        {L"x-file-size", std::to_wstring(image.size())},
        {L"x-model-type", L"vision"},
        {L"x-thinking-enabled", L"0"},
    };
    HttpResult res;
    if (!send(L"POST", L"/api/v0/file/upload_file", headers, &body, {}, res)) {
        err = res.error;
        return false;
    }
    JVal biz;
    if (!parseEnvelope(L"/api/v0/file/upload_file", res, biz, err)) return false;
    std::string id;
    if (const JVal* v = biz.get("id")) id = v->asStr();
    if (id.empty()) {
        if (const JVal* v = biz.get("file_id")) id = v->asStr();
    }
    if (id.empty()) {
        err = L"DeepSeek не вернул file_id после загрузки фото";
        return false;
    }
    if (id.rfind("file-", 0) != 0) id = "file-" + id;
    if (!waitFileReady(id, err)) return false;
    fileId = id;
    return true;
}

bool DeepSeekAi::waitFileReady(const std::string& fileId, std::wstring& err) {
    ULONGLONG deadline = GetTickCount64() + 60000;
    std::string lastStatus;
    while (GetTickCount64() < deadline) {
        std::wstring path = L"/api/v0/file/fetch_files?file_ids=" + u8toW(formEncode(u8toW(fileId)));
        HttpResult res;
        if (!send(L"GET", path, {}, nullptr, {}, res)) {
            err = res.error;
            return false;
        }
        JVal biz;
        if (!parseEnvelope(L"/api/v0/file/fetch_files", res, biz, err)) return false;
        const JVal* item = nullptr;
        auto consider = [&](const JVal& it) {
            if (it.type != JVal::Obj) return;
            std::string id = it.get("id") ? it.get("id")->asStr() : "";
            if (id.empty() && it.get("file_id")) id = it.get("file_id")->asStr();
            if (id == fileId) {
                item = &it;
            } else if (!item) {
                item = &it;
            }
        };
        if (biz.type == JVal::Arr) {
            for (const auto& it : biz.arr) {
                consider(it);
                if (item && item->get("id") && item->get("id")->asStr() == fileId) break;
            }
        } else if (biz.type == JVal::Obj) {
            if (const JVal* files = biz.get("files")) {
                if (files->type == JVal::Arr) {
                    for (const auto& it : files->arr) consider(it);
                }
            } else {
                item = &biz;
            }
        }
        lastStatus = item && item->get("status") ? item->get("status")->asStr() : "";
        static const char* ready[] = {"SUCCESS", "READY",    "DONE", "COMPLETED",
                                      "FINISHED", "OK",      "AVAILABLE", "SUCCEEDED"};
        for (const char* r : ready)
            if (lastStatus == r) return true;
        static const char* failed[] = {"FAILED", "ERROR", "REJECTED", "DELETED", "CANCELLED", "CONTENT_EMPTY"};
        for (const char* f : failed) {
            if (lastStatus == f) {
                err = L"DeepSeek не смог обработать фото (статус " + u8toW(lastStatus) + L")";
                return false;
            }
        }
        if (lastStatus.size() >= 6 && lastStatus.compare(lastStatus.size() - 6, 6, "_EMPTY") == 0) {
            err = L"DeepSeek не смог обработать фото (статус " + u8toW(lastStatus) + L")";
            return false;
        }
        Sleep(800);
    }
    err = L"DeepSeek не успел обработать фото (статус " +
          (lastStatus.empty() ? std::wstring(L"?") : u8toW(lastStatus)) + L")";
    return false;
}

bool DeepSeekAi::askPhotoForCurrent(const std::vector<uint8_t>& image, const std::wstring& question,
                                    const DeltaFn& onDelta, std::wstring& out, std::wstring& err) {
    std::wstring mime = sniffMime(image);
    std::string fileId;
    if (!uploadImage(image, mime, fileId, err)) return false;
    std::wstring answer;
    if (!streamCompletion(question, {fileId}, onDelta, answer, err)) return false;
    out = answer;
    return true;
}

// ------------------------------------------------------------------ public

std::vector<Block> DeepSeekAi::askRichStream(const std::wstring& question, const DeltaFn& onDelta,
                                             std::wstring& err, int* authAccount, bool* allLimited) {
    err.clear();
    if (authAccount) *authAccount = -1;
    if (allLimited) *allLimited = false;
    std::wstring q = collapseSpaces(question);
    if (q.empty()) {
        err = L"пустой вопрос";
        return {};
    }
    {
        std::lock_guard<std::recursive_mutex> lk(mu_);
        if (accounts_.empty()) {
            err = L"Нет аккаунтов DeepSeek";
            return {};
        }
    }
    ULONGLONG now = GetTickCount64();
    bool sawLimit = false, sawAuth = false;
    int firstAuth = -1;
    for (int attempt = 0; attempt < 64; ++attempt) {
        int idx = -1;
        std::string acctId;
        {
            std::lock_guard<std::recursive_mutex> lk(mu_);
            int n = (int)accounts_.size();
            if (n == 0 || attempt >= n) break;
            idx = (active_ + attempt) % n;
            auto& acc = accounts_[(size_t)idx];
            if (acc.needsLogin) {
                sawAuth = true;
                if (firstAuth < 0) firstAuth = idx;
                continue;
            }
            if (acc.limitedUntil > now) {
                sawLimit = true;
                continue;
            }
            acctId = acc.id;
            useAccount(idx);
        }
        lastAuth_ = lastLimit_ = false;
        lastStaleSession_ = false;
        err.clear();
        std::wstring answer;
        if (streamCompletion(q, {}, onDelta, answer, err)) {
            std::lock_guard<std::recursive_mutex> lk(mu_);
            int i = findAccountIndex(acctId);
            if (i >= 0) {
                accounts_[(size_t)i].limitedUntil = 0;
                if (active_ != i) {
                    active_ = i;
                    saveAccounts();
                }
            }
            return markdownToBlocks(answer);
        }
        if (lastAuth_) {
            std::lock_guard<std::recursive_mutex> lk(mu_);
            int i = findAccountIndex(acctId);
            if (i >= 0) {
                accounts_[(size_t)i].needsLogin = true;
                saveAccounts();
            }
            sawAuth = true;
            if (firstAuth < 0) firstAuth = idx;
            continue;
        }
        if (lastLimit_) {
            std::lock_guard<std::recursive_mutex> lk(mu_);
            int i = findAccountIndex(acctId);
            if (i >= 0) accounts_[(size_t)i].limitedUntil = GetTickCount64() + 10 * 60 * 1000;
            sawLimit = true;
            continue;
        }
        return {};
    }
    if (sawAuth && authAccount) *authAccount = firstAuth;
    if (sawLimit && allLimited) *allLimited = true;
    if (sawLimit)
        err = L"Лимиты на всех аккаунтах DeepSeek закончились — попробуй позже";
    else if (sawAuth)
        err = L"Нужно снова войти в аккаунт DeepSeek";
    else
        err = L"Нет доступных аккаунтов DeepSeek";
    return {};
}

std::vector<Block> DeepSeekAi::askPhotoRichStream(const std::vector<uint8_t>& image, const std::wstring& question,
                                                  const DeltaFn& onDelta, std::wstring& err, int* authAccount,
                                                  bool* allLimited) {
    err.clear();
    if (authAccount) *authAccount = -1;
    if (allLimited) *allLimited = false;
    std::wstring q = collapseSpaces(question);
    if (q.empty()) q = defaultPhotoQuestion();
    if (image.empty()) {
        err = L"пустое изображение";
        return {};
    }
    if (image.size() > kMaxPhotoBytes) {
        err = L"фото больше 10 МБ";
        return {};
    }
    if (sniffMime(image).empty()) {
        err = L"неподдерживаемый формат изображения (нужен PNG, JPEG, GIF или WebP)";
        return {};
    }
    {
        std::lock_guard<std::recursive_mutex> lk(mu_);
        if (accounts_.empty()) {
            err = L"Нет аккаунтов DeepSeek";
            return {};
        }
    }
    ULONGLONG now = GetTickCount64();
    bool sawLimit = false, sawAuth = false;
    int firstAuth = -1;
    for (int attempt = 0; attempt < 64; ++attempt) {
        int idx = -1;
        std::string acctId;
        {
            std::lock_guard<std::recursive_mutex> lk(mu_);
            int n = (int)accounts_.size();
            if (n == 0 || attempt >= n) break;
            idx = (active_ + attempt) % n;
            auto& acc = accounts_[(size_t)idx];
            if (acc.needsLogin) {
                sawAuth = true;
                if (firstAuth < 0) firstAuth = idx;
                continue;
            }
            if (acc.limitedUntil > now) {
                sawLimit = true;
                continue;
            }
            acctId = acc.id;
            useAccount(idx);
        }
        lastAuth_ = lastLimit_ = false;
        lastStaleSession_ = false;
        err.clear();
        std::wstring answer;
        if (askPhotoForCurrent(image, q, onDelta, answer, err)) {
            std::lock_guard<std::recursive_mutex> lk(mu_);
            int i = findAccountIndex(acctId);
            if (i >= 0) {
                accounts_[(size_t)i].limitedUntil = 0;
                if (active_ != i) {
                    active_ = i;
                    saveAccounts();
                }
            }
            return markdownToBlocks(answer);
        }
        if (lastAuth_) {
            std::lock_guard<std::recursive_mutex> lk(mu_);
            int i = findAccountIndex(acctId);
            if (i >= 0) {
                accounts_[(size_t)i].needsLogin = true;
                saveAccounts();
            }
            sawAuth = true;
            if (firstAuth < 0) firstAuth = idx;
            continue;
        }
        if (lastLimit_) {
            std::lock_guard<std::recursive_mutex> lk(mu_);
            int i = findAccountIndex(acctId);
            if (i >= 0) accounts_[(size_t)i].limitedUntil = GetTickCount64() + 10 * 60 * 1000;
            sawLimit = true;
            continue;
        }
        return {};
    }
    if (sawAuth && authAccount) *authAccount = firstAuth;
    if (sawLimit && allLimited) *allLimited = true;
    if (sawLimit)
        err = L"Лимиты на всех аккаунтах DeepSeek закончились — попробуй позже";
    else if (sawAuth)
        err = L"Нужно снова войти в аккаунт DeepSeek";
    else
        err = L"Нет доступных аккаунтов DeepSeek";
    return {};
}
