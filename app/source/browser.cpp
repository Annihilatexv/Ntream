#include "browser.hpp"
#include <ntream/share_link.hpp>
#include <array>
#include <cstdio>

BrowserResult browseForShare(const std::string& initialUrl) {
    BrowserResult result;
    if (!ntream::isBrowserUrl(initialUrl)) {
        result.message = "页面地址无效，仅支持普通 HTTPS 网站地址";
        return result;
    }
    WebCommonConfig config{};
    WebCommonReply reply{};
    Result rc = webPageCreate(&config, initialUrl.c_str());
    // Normal interactive web navigation may need third-party CAPTCHA frames and
    // redirects. This is the applet navigation setting, not TLS configuration.
    if (R_SUCCEEDED(rc)) rc = webConfigSetWhitelist(&config, "^https://.*$");
    if (R_SUCCEEDED(rc)) rc = webConfigSetCallbackUrl(&config, ntream::QuarkShareCallback);
    if (R_SUCCEEDED(rc)) rc = webConfigSetFooter(&config, true);
    if (R_SUCCEEDED(rc)) rc = webConfigSetPointer(&config, true);
    if (R_SUCCEEDED(rc)) rc = webConfigSetLeftStickMode(&config, WebLeftStickMode_Pointer);
    if (R_SUCCEEDED(rc)) rc = webConfigShow(&config, &reply);
    result.result = rc;
    if (R_FAILED(rc)) {
        char code[16];
        std::snprintf(code, sizeof(code), "%08X", static_cast<unsigned int>(rc));
        result.message = std::string("网页组件启动失败 0x") + code;
        return result;
    }
    WebExitReason reason{};
    rc = webReplyGetExitReason(&reply, &reason);
    if (R_FAILED(rc)) {
        result.result = rc;
        result.message = "无法读取网页组件返回状态，未获取链接";
        return result;
    }
    if (reason == WebExitReason_ErrorDialog) {
        result.message = "系统网页组件报告错误，未获取链接";
        return result;
    }
    if (reason != WebExitReason_LastUrl) {
        result.message = "已返回应用，本次没有捕获到夸克分享跳转";
        return result;
    }
    std::array<char, 4096> buffer{};
    std::size_t size = 0;
    rc = webReplyGetLastUrl(&reply, buffer.data(), buffer.size(), &size);
    if (R_FAILED(rc) || size > buffer.size()) {
        result.result = rc;
        result.message = "网页返回地址读取失败，未获取链接";
        return result;
    }
    result.shareUrl = ntream::quarkShareLink(buffer.data());
    result.message = result.shareUrl.empty() ? "返回地址不是有效的夸克分享链接" : "已获取夸克分享链接";
    return result;
}
