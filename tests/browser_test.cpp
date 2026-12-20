#include <ntream/share_link.hpp>
#include "../app/source/browser.hpp"
#include <cstring>
#include <iostream>
#include <string>

namespace {
WebExitReason reason = WebExitReason_LastUrl;
Result createResult = 0, showResult = 0, reasonResult = 0, urlResult = 0;
std::string returnedUrl = "https://pan.quark.cn/s/test123?pwd=abcd";
std::string callback, whitelist;
bool shown = false;
}
Result webNewsCreate(WebCommonConfig*, const char*) { shown = false; return createResult; }
Result webConfigSetEcClientCert(WebCommonConfig*, bool enabled) { whitelist = enabled ? "yes" : "no"; return 0; }
Result webConfigSetCallbackUrl(WebCommonConfig*, const char* text) { callback = text; return 0; }
Result webConfigSetFooter(WebCommonConfig*, bool) { return 0; }
Result webConfigSetPointer(WebCommonConfig*, bool) { return 0; }
Result webConfigSetLeftStickMode(WebCommonConfig*, WebLeftStickMode) { return 0; }
Result webConfigShow(WebCommonConfig*, WebCommonReply*) { shown = true; return showResult; }
Result webReplyGetExitReason(WebCommonReply*, WebExitReason* out) { *out = reason; return reasonResult; }
Result webReplyGetLastUrl(WebCommonReply*, char* buffer, std::size_t max, std::size_t* size) {
    std::strncpy(buffer, returnedUrl.c_str(), max - 1);
    *size = returnedUrl.size() + 1;
    return urlResult;
}
int main() {
    int checks = 0, failures = 0;
    auto check = [&](bool condition, const char* name) {
        ++checks;
        std::cout << (condition ? "PASS " : "FAIL ") << name << '\n';
        if (!condition) ++failures;
    };
    using namespace ntream;
    check(isBrowserUrl("https://www.gamer520.com/"), "allow actual website navigation");
    check(isBrowserUrl("https://www.switch618.com/game?q=test#download"), "allow HTTPS paths and query");
    for (const auto* bad : {"http://example.com/", "javascript:alert(1)", "file:///sdmc/test", "https://user:pass@example.com/",
            "https://example.com:443/", "https://-example.com/", "https://example..com/", "https://example.com\\@evil/",
            "https://example.com/\nheader"}) check(!isBrowserUrl(bad), "reject malformed or unsupported initial URL");
    check(!isBrowserUrl(std::string("https://example.com/\0hidden", 27)), "reject embedded NUL");
    const std::string valid = "https://pan.quark.cn/s/test123?pwd=abcd#fragment";
    check(quarkShareLink(valid) == valid, "retain complete share URL and code");
    check(!quarkShareLink("https://pan.quark.cn/s/test123/").empty(), "allow trailing slash");
    for (const auto* bad : {"https://pan.quark.cn.evil.example/s/abc", "https://pan.quark.cn@evil.example/s/abc",
            "https://pan.quark.cn/account/info", "https://pan.quark.cn/s/", "https://pan.quark.cn/s/../account",
            "https://pan.quark.cn/s/a%2Fb", "https://pan.baidu.com/s/test", "http://pan.quark.cn/s/test"})
        check(quarkShareLink(bad).empty(), "reject unrelated or invalid share URL");
    auto result = browseForShare("https://www.gamer520.com/");
    check(shown && result.result == 0 && result.shareUrl == returnedUrl, "successful callback returns share to application");
    check(callback == QuarkShareCallback && whitelist == "no", "configure Quark callback and HTTPS navigation");
    reason = WebExitReason_ExitButton;
    check(browseForShare("https://www.gamer520.com/").shareUrl.empty(), "closing browser is not capture success");
    reason = WebExitReason_BackButton;
    check(browseForShare("https://www.gamer520.com/").shareUrl.empty(), "back button is not capture success");
    reason = WebExitReason_ErrorDialog;
    check(browseForShare("https://www.gamer520.com/").shareUrl.empty(), "web error is not capture success");
    reason = WebExitReason_LastUrl;
    returnedUrl = "https://pan.quark.cn.evil.example/s/test";
    check(browseForShare("https://www.gamer520.com/").shareUrl.empty(), "validate applet result domain");
    createResult = 123;
    check(browseForShare("https://www.gamer520.com/").result == 123 && !shown, "configuration failure does not launch browser");
    createResult = 0; showResult = 456;
    check(browseForShare("https://www.gamer520.com/").result == 456, "retain applet launch error code");
    showResult = 0; reasonResult = 12;
    check(browseForShare("https://www.gamer520.com/").shareUrl.empty(), "reject missing return state");
    reasonResult = 0; urlResult = 13;
    check(browseForShare("https://www.gamer520.com/").shareUrl.empty(), "reject failed URL read");
    urlResult = 0;
    returnedUrl = "https://pan.quark.cn/s/" + std::string(5000, 'a');
    check(browseForShare("https://www.gamer520.com/").shareUrl.empty(), "reject truncated applet URL");
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
