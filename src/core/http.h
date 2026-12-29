#pragma once

#include <windows.h>
#include <winhttp.h>

#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

struct HttpResult {
    int status = 0;
    std::string body;
    std::wstring error;
    std::wstring finalUrl;
    std::wstring location;
    bool ok() const { return error.empty(); }
};

class HttpClient {
public:
    explicit HttpClient(const std::wstring& userAgent = L"");
    ~HttpClient();

    std::map<std::string, std::string> cookies;

    std::wstring serviceName = L"Google";
    bool liteHeaders = false;  // anonymous requests pass only with the minimal header set
    bool rawHeaders = false;   // caller supplies every header itself (no Google base set)
    bool noRedirect = false;   // return the 3xx response as-is (Location stays in HttpResult::location)

    HttpResult request(const std::wstring& method, const std::wstring& url,
                       const std::vector<std::pair<std::wstring, std::wstring>>& headers = {},
                       const std::string* body = nullptr,
                       const std::function<void(const char*, size_t)>& onChunk = {});
    std::string cookieHeader() const;

private:
    HINTERNET session_ = nullptr;
    void applySetCookies(HINTERNET req);
    std::wstring unavailableText() const;
    static std::wstring lastErrorText(const wchar_t* what);
};
