#pragma once
#include <switch.h>
#include <string>

struct BrowserResult {
    Result result = 0;
    std::string message;
    std::string shareUrl;
};
// The Web applet owns its browsing/verification session. No cookies or DOM are
// exported. Quark share navigation triggers a callback before loading the share.
BrowserResult browseForShare(const std::string& initialUrl);
