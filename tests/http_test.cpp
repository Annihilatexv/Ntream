#include <ntream/http.hpp>
#include <ntream/download.hpp>
#include <fstream>
#include <sys/stat.h>
#include <iterator>
#include <iostream>
int main(int argc, char** argv) {
    if (argc != 4 || !ntream::initializeHttp()) return 2;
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
    const std::string dir=argv[3];
    ntream::DownloadProgress transfer;
    auto exists=[&](const std::string& name){struct stat s{};return stat((dir+"/"+name).c_str(),&s)==0;};
    check(!ntream::validDownloadName("../escape") && !ntream::validDownloadName("x.ntream.part") &&
          !ntream::validDownloadName("bad/name") && ntream::validDownloadName("sample.bin"),"safe filename");
    check(!ntream::validDownloadUrl("https://user:password@localhost/") &&
          !ntream::validDownloadUrl("http://localhost/"),"reject invalid download URLs");
    check(ntream::downloadHttps(base,dir,"sample.bin",transfer,ca).ok(),"stream HTTPS download");
    std::ifstream downloaded(dir+"/sample.bin",std::ios::binary);
    const std::string contents((std::istreambuf_iterator<char>(downloaded)),{});
    check(contents=="Ntream fixture" && transfer.received.load()==contents.size() &&
          !exists("sample.bin.ntream.part"),"complete file and byte progress");
    check(!ntream::downloadHttps(base,dir,"sample.bin",transfer,ca).ok(),"never overwrite file");
    check(!ntream::downloadHttps(base+"redirect",dir,"redirect.bin",transfer,ca).ok() &&
          !exists("redirect.bin") && !exists("redirect.bin.ntream.part"),"no download redirect");
    check(!ntream::downloadHttps(base+"missing",dir,"missing.bin",transfer,ca).ok() &&
          !exists("missing.bin") && !exists("missing.bin.ntream.part"),"HTTP error cleanup");
    check(!ntream::downloadHttps(base,dir,"limited.bin",transfer,ca,4).ok() &&
          !exists("limited.bin") && !exists("limited.bin.ntream.part"),"download byte cap");
    check(!ntream::downloadHttps(base,dir,"untrusted.bin",transfer).ok() &&
          !exists("untrusted.bin"),"download TLS verification");
    transfer.cancel.store(true);
    check(!ntream::downloadHttps(base,dir,"cancelled.bin",transfer,ca).ok() &&
          !exists("cancelled.bin") && !exists("cancelled.bin.ntream.part"),"download cancellation");
    ntream::shutdownHttp();
    return failures ? 1 : 0;
}
