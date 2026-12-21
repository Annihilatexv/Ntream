#include <ntream/http.hpp>
#include <iostream>
int main(int argc, char** argv) {
    if (argc != 3 || !ntream::initializeHttp()) return 2;
    int failures = 0;
    auto check = [&](bool value, const char* name) {
        std::cout << (value ? "PASS " : "FAIL ") << name << '\n';
        if (!value) ++failures;
    };
    const std::string base = argv[1], ca = argv[2];
    check(!ntream::httpsGet("http://localhost/").ok(), "reject plaintext");
    check(!ntream::httpsGet(base).ok(), "reject untrusted certificate");
    auto good = ntream::httpsGet(base, ca);
    if (!good.ok()) std::cerr << good.status << " " << good.error << "\n";
    check(good.ok() && good.body == "Ntream fixture", "trusted HTTPS body");
    check(good.mediaKind=="html","safe response media classification");
    check(ntream::httpsGet(base+"json",ca).mediaKind=="json","JSON media classification");
    check(ntream::httpsGet(base+"other",ca).mediaKind=="other","unknown header value not exposed");
    auto large = ntream::httpsGet(base, ca, 4);
    check(!large.ok() && large.body.empty() && large.error == "Response exceeds limit", "body limit");
    auto missing = ntream::httpsGet(base + "missing", ca);
    check(!missing.ok() && missing.status == 404 && missing.body.empty(), "HTTP error");
    auto redirect = ntream::httpsGet(base + "redirect", ca);
    check(!redirect.ok() && redirect.status == 302, "do not follow redirects");
    check(!ntream::httpsGet(std::string("https://localhost/\0hidden", 25), ca).ok(), "reject embedded NUL");
    check(ntream::httpsGet(base + "redirect", ca, 1024, true).body == "Ntream fixture", "image follows HTTPS redirect");
    std::atomic<bool> cancel{true};
    const auto cancelled = ntream::httpsGet(base, ca, 1024, true, &cancel);
    check(!cancelled.ok() && cancelled.error == "Request cancelled", "cancelled image request");
    ntream::shutdownHttp();
    return failures ? 1 : 0;
}
