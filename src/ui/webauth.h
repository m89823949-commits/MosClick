#pragma once

#include <windows.h>

#include <functional>
#include <map>
#include <memory>
#include <string>

struct WebAuthResult {
    bool ok = false;
    std::string token;
    std::map<std::string, std::string> cookies;
    std::string userAgent;
    std::wstring error;
};

class AuthSession;

// Embedded WebView2 login / silent cookie refresh for chat.deepseek.com.
class WebAuth {
public:
    using DoneFn = std::function<void(const WebAuthResult&)>;

    WebAuth();
    ~WebAuth();

    static bool available();

    // Visible small window with the DeepSeek sign-in page; done() fires after login or when closed.
    void login(HINSTANCE inst, const std::wstring& profileDir, DoneFn done);

    // Off-screen WebView2 with the account's profile: reloads chat.deepseek.com and returns fresh cookies/token.
    void refresh(HINSTANCE inst, const std::wstring& profileDir, DoneFn done);

    void cancel();
    bool active() const;

private:
    friend class AuthSession;
    void onSessionDone(AuthSession* s, const WebAuthResult& r);
    std::unique_ptr<AuthSession> session_;
    std::unique_ptr<AuthSession> retired_;
};
