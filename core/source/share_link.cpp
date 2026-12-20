#include <ntream/share_link.hpp>
#include <algorithm>
#include <cctype>

namespace ntream {
bool isBrowserUrl(const std::string& url) {
    if (url.size() <= 8 || url.size() > 2048 || url.compare(0, 8, "https://") != 0) return false;
    for (unsigned char c : url)
        if (c <= 32 || c == 127 || c == '\\') return false;
    const auto end = url.find_first_of("/?#", 8);
    const auto host = url.substr(8, end == std::string::npos ? end : end - 8);
    if (host.empty() || host.size() > 253 || host.front() == '.' || host.back() == '.') return false;
    std::size_t label = 0;
    for (std::size_t i = 0; i < host.size(); ++i) {
        const auto c = static_cast<unsigned char>(host[i]);
        if (c == '.') {
            if (!label || host[i - 1] == '-') return false;
            label = 0;
        } else {
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '-')) return false;
            if ((!label && c == '-') || ++label > 63) return false;
        }
    }
    return host.back() != '-';
}
std::string quarkShareLink(const std::string& url) {
    if (!isBrowserUrl(url)) return {};
    const std::string prefix = QuarkShareCallback;
    if (url.compare(0, prefix.size(), prefix) != 0) return {};
    const auto end = url.find_first_of("?#", prefix.size());
    auto id = url.substr(prefix.size(), end == std::string::npos ? end : end - prefix.size());
    if (!id.empty() && id.back() == '/') id.pop_back();
    if (id.empty() || id.size() > 128) return {};
    for (unsigned char c : id)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '-' || c == '_')) return {};
    return url;
}
}
