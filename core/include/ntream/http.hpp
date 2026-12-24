#pragma once
#include <cstddef>
#include <atomic>
#include <string>

namespace ntream {
struct HttpResponse {
    long status = 0;
    std::string body;
    // Deliberately excludes response headers, URLs and credentials.
    std::string error;
    // Fixed classification only, never an untrusted response header value.
    std::string mediaKind = "unknown";
    bool ok() const { return error.empty() && status >= 200 && status < 300; }
};
// Call after platform sockets are initialized, before starting workers.
bool initializeHttp();
void shutdownHttp();
// HTTPS only. Redirects are rejected to avoid forwarding account credentials.
// An empty caFile uses the TLS backend default trust (system SSL on Switch),
// with narrowly scoped bundled roots for public hosts whose current chain is
// not present in older Switch trust stores. A custom PEM trust store is
// optional, e.g. for local TLS tests. Certificate and hostname verification
// stay enabled.
HttpResponse httpsGet(const std::string& url, const std::string& caFile = {},
                      std::size_t limit = 1024 * 1024, bool followImageRedirects = false,
                      const std::atomic<bool>* cancel = nullptr);
// Returns a bundled PEM path only for exact, public HTTPS hosts known to need
// a current root on Switch. Other URLs return an empty string.
std::string bundledCaFileForUrl(const std::string& url);
}
