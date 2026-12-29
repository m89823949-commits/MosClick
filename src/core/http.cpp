#include "http.h"

#include "fsutil.h"
#include "strutil.h"

#ifndef WINHTTP_OPTION_DECOMPRESSION
#define WINHTTP_OPTION_DECOMPRESSION 118
#endif
#ifndef WINHTTP_DECOMPRESSION_FLAG_GZIP
#define WINHTTP_DECOMPRESSION_FLAG_DEFLATE 0x1
#define WINHTTP_DECOMPRESSION_FLAG_GZIP 0x2
#define WINHTTP_DECOMPRESSION_FLAG_ALL 0x3
#endif
#ifndef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#endif

static const wchar_t* kUserAgent =
    L"Mozilla/5.0 (Linux; Android 10; K) AppleWebKit/537.36 (KHTML, like Gecko) "
    L"Chrome/138.0.0.0 Mobile Safari/537.36";

static const wchar_t* kBaseHeaders =
    L"Accept: text/html,application/xhtml+xml,application/xml;q=0.9,image/avif,image/webp,*/*;q=0.8\r\n"
    L"Accept-Language: ru-RU,ru;q=0.9,en-US;q=0.8,en;q=0.7\r\n"
    L"Upgrade-Insecure-Requests: 1\r\n"
    L"sec-ch-ua: \"Not)A;Brand\";v=\"8\", \"Chromium\";v=\"138\", \"Google Chrome\";v=\"138\"\r\n"
    L"sec-ch-ua-mobile: ?1\r\n"
    L"sec-ch-ua-platform: \"Android\"\r\n"
    L"sec-ch-ua-platform-version: \"9.0.0\"\r\n"
    L"sec-ch-ua-model: \"KSA-LX9\"\r\n"
    L"sec-ch-ua-full-version: \"138.0.7204.179\"\r\n"
    L"sec-ch-ua-full-version-list: \"Not)A;Brand\";v=\"8.0.0.0\", \"Chromium\";v=\"138.0.7204.179\", "
    L"\"Google Chrome\";v=\"138.0.7204.179\"\r\n"
    L"sec-ch-ua-arch: \"\"\r\n"
    L"sec-ch-ua-bitness: \"\"\r\n"
    L"sec-ch-ua-form-factors: \"Mobile\"\r\n"
    L"sec-ch-ua-wow64: ?0\r\n"
    L"sec-ch-prefers-color-scheme: light\r\n"
    L"downlink: 1.5\r\n"
    L"rtt: 150\r\n";

HttpClient::HttpClient(const std::wstring& userAgent) {
    std::wstring ua = userAgent.empty() ? std::wstring(kUserAgent) : userAgent;
    session_ = WinHttpOpen(ua.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                           WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session_)
        session_ = WinHttpOpen(ua.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                               WINHTTP_NO_PROXY_BYPASS, 0);
    if (session_) WinHttpSetTimeouts(session_, 8000, 8000, 15000, 35000);
}

HttpClient::~HttpClient() {
    if (session_) WinHttpCloseHandle(session_);
}

std::wstring HttpClient::unavailableText() const { return serviceName + L" недоступен"; }

std::wstring HttpClient::lastErrorText(const wchar_t* what) {
    DWORD code = GetLastError();
    wchar_t* buf = nullptr;
    DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                 FORMAT_MESSAGE_IGNORE_INSERTS,
                             nullptr, code, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
                             (LPWSTR)&buf, 0, nullptr);
    std::wstring detail;
    if (n && buf) {
        detail.assign(buf, n);
        while (!detail.empty() && (detail.back() == L'\r' || detail.back() == L'\n' || detail.back() == L' '))
            detail.pop_back();
        LocalFree(buf);
    }
    std::wstring out = std::wstring(what) + L" (код " + std::to_wstring(code) + L")";
    if (!detail.empty()) out += L": " + detail;
    return out;
}

std::string HttpClient::cookieHeader() const {
    std::string out;
    for (const auto& kv : cookies) {
        if (kv.first.empty() || kv.second.empty()) continue;
        if (!out.empty()) out += "; ";
        out += kv.first;
        out += '=';
        out += kv.second;
    }
    return out;
}

void HttpClient::applySetCookies(HINTERNET req) {
    DWORD idx = 0;
    for (;;) {
        DWORD size = 0;
        WinHttpQueryHeaders(req, WINHTTP_QUERY_SET_COOKIE, WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &size,
                            &idx);
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || size == 0) break;
        std::wstring buf(size / sizeof(wchar_t) + 1, L'\0');
        if (!WinHttpQueryHeaders(req, WINHTTP_QUERY_SET_COOKIE, WINHTTP_HEADER_NAME_BY_INDEX, buf.data(),
                                 &size, &idx))
            break;
        std::wstring raw = buf.c_str();
        std::wstring pair = raw.substr(0, raw.find(L';'));
        size_t eq = pair.find(L'=');
        if (eq == std::wstring::npos) continue;
        std::wstring name = trimW(pair.substr(0, eq));
        std::wstring value = pair.substr(eq + 1);
        if (name.empty()) continue;
        std::wstring lower = lowerAscii(raw);
        std::string na = wtoU8(name);
        if (lower.find(L"max-age=0") != std::wstring::npos || lower.find(L"max-age=-") != std::wstring::npos) {
            cookies.erase(na);
        } else {
            cookies[na] = wtoU8(value);
        }
    }
}

HttpResult HttpClient::request(const std::wstring& method, const std::wstring& url,
                               const std::vector<std::pair<std::wstring, std::wstring>>& headers,
                               const std::string* body,
                               const std::function<void(const char*, size_t)>& onChunk) {
    HttpResult res;
    if (!session_) {
        res.error = unavailableText() + L": не удалось инициализировать WinHTTP";
        return res;
    }
    // Split URL.
    bool https = true;
    size_t p = url.find(L"://");
    if (p == std::wstring::npos) {
        res.error = L"некорректный URL";
        return res;
    }
    https = (url.compare(0, p, L"https") == 0);
    size_t hostStart = p + 3;
    size_t slash = url.find(L'/', hostStart);
    std::wstring host = url.substr(hostStart, slash == std::wstring::npos ? std::wstring::npos : slash - hostStart);
    std::wstring path = slash == std::wstring::npos ? L"/" : url.substr(slash);
    unsigned short port = https ? INTERNET_DEFAULT_HTTPS_PORT : INTERNET_DEFAULT_HTTP_PORT;
    size_t colon = host.find(L':');
    if (colon != std::wstring::npos) {
        port = (unsigned short)_wtoi(host.c_str() + colon + 1);
        host = host.substr(0, colon);
    }

    HINTERNET conn = WinHttpConnect(session_, host.c_str(), port, 0);
    if (!conn) {
        res.error = lastErrorText(unavailableText().c_str());
        return res;
    }
    DWORD flags = WINHTTP_FLAG_REFRESH | (https ? WINHTTP_FLAG_SECURE : 0);
    std::wstring m = method;
    HINTERNET req = WinHttpOpenRequest(conn, m.c_str(), path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                       WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!req) {
        res.error = lastErrorText(unavailableText().c_str());
        WinHttpCloseHandle(conn);
        return res;
    }

    DWORD decompress = WINHTTP_DECOMPRESSION_FLAG_ALL;
    bool canDecompress =
        WinHttpSetOption(req, WINHTTP_OPTION_DECOMPRESSION, &decompress, sizeof(decompress)) != FALSE;

    DWORD redirectPolicy = noRedirect ? WINHTTP_OPTION_REDIRECT_POLICY_NEVER : WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(req, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));

    std::wstring allHeaders;
    if (rawHeaders) {
        // caller passes every header explicitly
    } else if (liteHeaders) {
        allHeaders =
            L"Accept: text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8\r\n"
            L"Accept-Language: ru-RU,ru;q=0.9\r\n"
            L"Upgrade-Insecure-Requests: 1\r\n";
    } else {
        allHeaders = kBaseHeaders;
    }
    if (canDecompress) allHeaders += L"Accept-Encoding: gzip, deflate\r\n";
    std::string cookie = cookieHeader();
    if (!cookie.empty()) allHeaders += L"Cookie: " + u8toW(cookie) + L"\r\n";
    for (const auto& h : headers) allHeaders += h.first + L": " + h.second + L"\r\n";

    BOOL sent = WinHttpSendRequest(req, allHeaders.c_str(), (DWORD)allHeaders.size(),
                                   body ? (LPVOID)body->data() : WINHTTP_NO_REQUEST_DATA,
                                   body ? (DWORD)body->size() : 0, body ? (DWORD)body->size() : 0, 0);
    bool failed = !sent || !WinHttpReceiveResponse(req, nullptr);
    if (failed) {
        res.error = lastErrorText(unavailableText().c_str());
        WinHttpCloseHandle(req);
        WinHttpCloseHandle(conn);
        return res;
    }

    DWORD status = 0;
    DWORD statusSize = sizeof(status);
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                        &status, &statusSize, WINHTTP_NO_HEADER_INDEX);
    res.status = (int)status;
    {
        DWORD locSize = 0;
        WinHttpQueryHeaders(req, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &locSize,
                            WINHTTP_NO_HEADER_INDEX);
        if (GetLastError() == ERROR_INSUFFICIENT_BUFFER && locSize > 0) {
            std::wstring loc(locSize / sizeof(wchar_t) + 1, L'\0');
            if (WinHttpQueryHeaders(req, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, loc.data(), &locSize,
                                    WINHTTP_NO_HEADER_INDEX)) {
                size_t z = loc.find(L'\0');
                if (z != std::wstring::npos) loc.resize(z);
                res.location = loc;
            }
        }
    }
    {
        DWORD urlSize = 0;
        WinHttpQueryOption(req, WINHTTP_OPTION_URL, nullptr, &urlSize);
        if (urlSize > 0) {
            std::wstring u(urlSize / sizeof(wchar_t) + 1, L'\0');
            if (WinHttpQueryOption(req, WINHTTP_OPTION_URL, u.data(), &urlSize)) {
                size_t z = u.find(L'\0');
                if (z != std::wstring::npos) u.resize(z);
                res.finalUrl = u;
            }
        }
    }

    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(req, &avail)) {
            res.error = lastErrorText(unavailableText().c_str());
            break;
        }
        if (avail == 0) break;
        std::string chunk(avail, '\0');
        DWORD read = 0;
        if (!WinHttpReadData(req, chunk.data(), avail, &read)) {
            res.error = lastErrorText(unavailableText().c_str());
            break;
        }
        if (read == 0) break;
        res.body.append(chunk.data(), read);
        if (onChunk) onChunk(chunk.data(), read);
    }
    applySetCookies(req);
    WinHttpCloseHandle(req);
    WinHttpCloseHandle(conn);
    return res;
}
