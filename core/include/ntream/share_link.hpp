#pragma once
#include <string>

namespace ntream {
// Initial navigation uses HTTPS, an ordinary DNS host and no URL credentials.
bool isBrowserUrl(const std::string& url);
// Only a complete Quark /s/<share-id> URL is accepted as a captured share.
// Query/fragment are retained because they may contain the extraction code.
std::string quarkShareLink(const std::string& url);
// Allowlisted HTTPS share URL only. Preserve query and fragment, never follow redirects.
std::string cloudShareProvider(const std::string& url);
// Decode only a recognized public QR generator's URL; no network request.
// Return a validated share URL or empty. Does not establish access rights.
std::string shareFromQrServiceUrl(const std::string& imageUrl);
constexpr const char* QuarkShareCallback = "https://pan.quark.cn/s/";
}
