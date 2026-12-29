#pragma once

#include <windows.h>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "blocks.h"
#include "http.h"
#include "json.h"

std::string deepSeekSha3Hex(const std::string& data);
bool deepSeekSolvePow(const std::string& targetHex, const std::string& prefix, double difficulty, uint64_t& nonce);

struct DeepSeekAccount {
    std::string id;
    std::string label;
    std::string token;
    std::map<std::string, std::string> cookies;
    std::string userAgent;
    std::string hifLeim;
    std::string chatSessionId;
    bool hasParent = false;
    long long parentMessageId = 0;
    bool needsLogin = false;
    ULONGLONG limitedUntil = 0;  // in-memory cooldown after a rate-limit answer
};

// DeepSeek chat (chat.deepseek.com) over plain HTTP: signed-in sessions
// (Bearer userToken + cookies), DeepSeekHashV1 proof-of-work and automatic
// rotation between several accounts when one runs out of limits.
class DeepSeekAi {
public:
    using DeltaFn = std::function<void(const std::wstring&)>;

    DeepSeekAi() = default;

    // Multi-account store (data/accounts.json). Falls back to the legacy single session file.
    bool loadAccounts(const std::wstring& path, std::wstring& err, bool importLegacy = true);
    bool saveAccounts() const;
    int accountCount() const {
        std::lock_guard<std::recursive_mutex> lk(mu_);
        return (int)accounts_.size();
    }
    int activeIndex() const {
        std::lock_guard<std::recursive_mutex> lk(mu_);
        return active_;
    }
    const DeepSeekAccount& account(int i) const {
        std::lock_guard<std::recursive_mutex> lk(mu_);
        return accounts_[(size_t)i];
    }
    void setActive(int i);
    int addAccount(const std::string& token, const std::map<std::string, std::string>& cookies,
                   const std::string& userAgent, const std::string& hifLeim, const std::string& label);
    void removeAccount(int i);
    void updateAccount(int i, const std::string& token, const std::map<std::string, std::string>& cookies,
                       const std::string& userAgent, const std::string& hifLeim);
    void markNeedsLogin(int i, bool v);
    std::wstring profileDir(int i) const;
    std::string nextAccountId() const;
    std::wstring profileDirForId(const std::string& id) const;

    // Single-session loader for the CLI harness.
    bool loadSession(const std::wstring& path, std::wstring& err);
    bool hasSession() const {
        std::lock_guard<std::recursive_mutex> lk(mu_);
        return !accounts_.empty();
    }

    void resetThread();
    bool hasThread() const;

    std::vector<Block> askRichStream(const std::wstring& question, const DeltaFn& onDelta, std::wstring& err,
                                     int* authAccount = nullptr, bool* allLimited = nullptr);
    std::vector<Block> askPhotoRichStream(const std::vector<uint8_t>& image, const std::wstring& question,
                                          const DeltaFn& onDelta, std::wstring& err, int* authAccount = nullptr,
                                          bool* allLimited = nullptr);

    static const wchar_t* defaultPhotoQuestion() { return L"Что на этом фото? Опиши подробно."; }

private:
    bool send(const std::wstring& method, const std::wstring& path,
              const std::vector<std::pair<std::wstring, std::wstring>>& headers, const std::string* body,
              const std::function<void(const char*, size_t)>& onChunk, HttpResult& res);
    bool parseEnvelope(const std::wstring& path, const HttpResult& res, JVal& biz, std::wstring& err);
    std::wstring errorFromPayload(int status, const std::string& raw);
    bool powHeader(const std::wstring& targetPath, std::wstring& out, std::wstring& err);
    bool ensureChatSession(std::wstring& err);
    bool streamCompletion(const std::wstring& prompt, const std::vector<std::string>& refFileIds,
                          const DeltaFn& onDelta, std::wstring& out, std::wstring& err);
    bool uploadImage(const std::vector<uint8_t>& image, const std::wstring& mime, std::string& fileId,
                     std::wstring& err);
    bool waitFileReady(const std::string& fileId, std::wstring& err);
    bool askPhotoForCurrent(const std::vector<uint8_t>& image, const std::wstring& question, const DeltaFn& onDelta,
                            std::wstring& out, std::wstring& err);
    void useAccount(int idx);
    void saveCurrentCookies();
    void resetCurrentSession();
    int findAccountIndex(const std::string& id) const;

    mutable std::recursive_mutex mu_;
    std::vector<DeepSeekAccount> accounts_;
    int active_ = 0;
    int cur_ = -1;
    std::wstring storePath_;
    std::wstring dataDir_;
    std::unique_ptr<HttpClient> http_;
    std::string httpUa_;
    bool lastAuth_ = false;
    bool lastLimit_ = false;
    bool lastStaleSession_ = false;
};
