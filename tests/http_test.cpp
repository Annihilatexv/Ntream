#include "../app/source/filename_layout.hpp"
#include "../app/source/nro_install.hpp"
#include <thread>
#include <chrono>
#include "../app/source/download_format.hpp"
#include <ntream/http.hpp>
#include <ntream/download.hpp>
#include <fstream>
#include <sys/stat.h>
#include <iterator>
#include <iostream>
#include <cerrno>
static bool forceSegments = false;
extern "C" int __real_ftruncate(int, off_t);
extern "C" int __wrap_ftruncate(int fd, off_t size) {
    if (forceSegments && size > 0) { errno = ENOTSUP; return -1; }
    return __real_ftruncate(fd, size);
}
static_assert(ntream::downloadSpace(100,20,true)==180);
static_assert(ntream::downloadSpace(100,20,false)==80);
static_assert(ntream::downloadSpace(100,100,true)==100);
static_assert(ntream::downloadSpace(100,101,false)==0);
static_assert(ntream::remainingSpace(300,ntream::downloadSpace(100,0,true))==100);
static_assert(ntream::remainingSpace(50,80)==0);
static_assert(ntream::downloadLanes(5,0,1)==3);
static_assert(ntream::downloadLanes(2,0,4)==2);
static_assert(ntream::downloadLanes(2,1,3)==1);
static_assert(ntream::downloadLanes(2,2,2)==0);
static_assert(ntream::downloadLanes(5,4,1)==1);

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
    check(ntream::formatDownloadBytes(2*1024*1024+256*1024)=="2.3 MiB", "one decimal transfer speed");
    check(ntream::formatDownloadBytes(1024ULL*1024*1024)=="1.0 GiB", "GiB boundary");
    check(ntream::formatDownloadEta(59)=="00:59" && ntream::formatDownloadEta(3599)=="59:59" &&
          ntream::formatDownloadEta(3661)=="01:01:01", "download ETA formatting");
    const auto columns=[](std::string_view value) {
        int width=0;
        for (unsigned char ch : value) if ((ch&0xc0)!=0x80) ++width;
        return width;
    };
    check(ntream::shortenFilename("短.nro",6,columns)=="短.nro", "short filename unchanged");
    check(ntream::shortenFilename("下载测试文件第十二个版本.nro",10,columns)=="下载测试文….nro",
          "middle ellipsis keeps UTF-8 prefix and file extension");
    check(ntream::filenameScrollOffset(90,1200)==0 && ntream::filenameScrollOffset(90,2200)==45 &&
          ntream::filenameScrollOffset(90,3300)==90 && ntream::filenameScrollOffset(90,4400)==0,
          "filename scroll pauses at each end");
    std::tm today{};
    today.tm_year=126; today.tm_mon=11; today.tm_mday=24; today.tm_yday=357;
    auto finished=today;
    finished.tm_hour=9; finished.tm_min=5;
    check(ntream::formatDownloadDate(finished,today)=="09:05", "same-day completion time");
    finished.tm_yday--; finished.tm_mday--;
    check(ntream::formatDownloadDate(finished,today)=="12-23", "same-year completion date");
    finished.tm_year--;
    check(ntream::formatDownloadDate(finished,today)=="2025-12-23", "previous-year completion date");
    const std::string dir=argv[3];
    static_assert(!ntream::requiresBigFile(0xffffffffULL) && ntream::requiresBigFile(1ULL<<32)
                  && ntream::requiresBigFile(11688841028ULL));
    {
        ntream::DownloadProgress p;
        p.sourceId="fixture";
        p.total.store(10);
        const auto base=ntream::downloadPartialPath(dir,"merge.bin",p.sourceId);
        std::ofstream(base+".resume")<<"ntream-resume-v1 10 3 0 0 0\n";
        std::ofstream(base)<<"stale";
        std::ofstream(base+".seg0")<<"abc";
        std::ofstream(base+".seg1")<<"def";
        std::ofstream(base+".seg2")<<"ghi";
        check(!ntream::finishSegments(dir,"merge.bin",p).ok(),"reject truncated segment");
        std::ofstream(base+".seg2")<<"ghij";
        p.cancel.store(true);
        check(!ntream::finishSegments(dir,"merge.bin",p).ok(),"respect cancellation");
        p.cancel.store(false);
        std::ofstream(dir+"/merge.bin")<<"keep";
        check(!ntream::finishSegments(dir,"merge.bin",p).ok(),"protect existing target");
        std::remove((dir+"/merge.bin").c_str());
        check(ntream::completeSegments(base,10) && ntream::finishSegments(dir,"merge.bin",p).ok(),"offline merge");
        std::string result;
        std::ifstream(dir+"/merge.bin")>>result;
        check(result=="abcdefghij" && p.merged.load()==10 && !std::ifstream(base+".seg0") &&
              !std::ifstream(base+".resume"),"exact output and cleanup");
    }
    ntream::DownloadProgress transfer;
    auto exists=[&](const std::string& name){struct stat s{};return stat((dir+"/"+name).c_str(),&s)==0;};
    check(ntream::compatibleDownloadDirectory("[尼尔 机械纪元 年度版]NieR Automata The End of YoRHa Edition")==
          "NieR Automata The End of YoRHa Edition","SD directory compatibility");
    check(ntream::compatibleDownloadDirectory("base/中文").find("base/Files-")==0 &&
          ntream::compatibleDownloadDirectory("../bad").empty() &&
          ntream::compatibleDownloadDirectory("ok//bad").empty(),"safe fallback components");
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
    const std::string scoped=".quark.cn\tTRUE\t/\tTRUE\t0\tfixture\tdemo\n";
    check(ntream::validDownloadName("测试 文件.txt")&&!ntream::validDownloadName("bad?.txt")&&
          !ntream::validDownloadName("CON.txt")&&!ntream::validDownloadName(std::string("\xc0\xaf",2)),"UTF-8 and FAT-safe filenames");
    check(ntream::downloadAuthorizedHttps(base+"redirect",dir,"测试 文件.txt",transfer,scoped,contents.size(),ca).ok()&&
          exists("测试 文件.txt"),"authorized HTTPS redirect, no foreign-domain cookie and exact size");
    check(ntream::downloadAuthorizedHttps(base+"requires-referer",dir,"referer.bin",transfer,scoped,contents.size(),ca).ok(),
          "authorized download supplies site referer");
    check(!ntream::downloadHttps(base+"requires-referer",dir,"no-referer.bin",transfer,ca).ok(),
          "plain download does not send site referer");
    check(!ntream::downloadAuthorizedHttps(base,dir,"short.bin",transfer,scoped,contents.size()+1,ca).ok()&&
          !exists("short.bin")&&!exists("short.bin.ntream.part"),"reject short cloud transfer");
    check(!ntream::downloadAuthorizedHttps(base,dir,"long.bin",transfer,scoped,contents.size()-1,ca).ok()&&
          !exists("long.bin")&&!exists("long.bin.ntream.part"),"reject oversized cloud transfer");
    check(!ntream::downloadAuthorizedHttps(base+"downgrade",dir,"downgrade.bin",transfer,scoped,contents.size(),ca).ok()&&
          !exists("downgrade.bin"),"reject HTTP redirect");
    check(!ntream::downloadAuthorizedHttps(base,dir,"unsafe.bin",transfer,"fixture=demo",contents.size(),ca).ok()&&
          !exists("unsafe.bin"),"reject unscoped credentials");
    std::string rangeFixture;
    for (int i = 0; i < 65536; ++i) rangeFixture += "0123456789abcdef";
    for (const std::string endpoint : {"range", "range-ignored", "range-invalid", "range-two", "range-six", "range-etag-mismatch", "range-flaky"}) {
        const auto name = endpoint + ".bin";
        transfer.byteLimit=endpoint=="range-two"?8388608:0;
        check(ntream::downloadAuthorizedHttps(base+endpoint,dir,name,transfer,scoped,rangeFixture.size(),ca).ok(),
              "range transfer or safe fallback");
        if(endpoint=="range")check(transfer.lanes.load()>1 && !transfer.fallback.load() &&
            transfer.laneSize[0].load()>0,"expose negotiated range layout");
        if(endpoint=="range-ignored")check(transfer.lanes.load()==1 && transfer.fallback.load(),
            "report fallback after ignored range");
        std::ifstream file(dir+"/"+name,std::ios::binary);
        const std::string payload((std::istreambuf_iterator<char>(file)),{});
        check(payload == rangeFixture && !exists(name+".ntream.part"), "range payload and cleanup");
        // Preallocated/segment range paths must never leave .seg scratch files behind.
        for (int i = 0; i < 6; ++i)
            check(!exists(name+".ntream.part.seg"+std::to_string(i)), "range segment cleanup");
    }
    // /range rejects non-range GETs, so a silent single-stream fallback fails.
    const std::string scratch = "Ntream-transfer-0.ntream.part.seg";
    for (const auto suffix : {"0","0.1","1","2"})
        std::ofstream(dir+"/"+scratch+suffix) << "preserve";
    forceSegments = true;
    check(ntream::downloadAuthorizedHttps(base+"range",dir,"collision.bin",transfer,scoped,rangeFixture.size(),ca).ok(),
          "orphan segments do not force fallback");
    constexpr std::size_t largeSize = 49 * 1024 * 1024 + 7;
    for (bool segments : {true,false}) {
        forceSegments = segments;
        const std::string filename = segments ? "windows-seg.bin" : "windows-direct.bin";
        check(ntream::downloadAuthorizedHttps(base+"windows",dir,filename,transfer,scoped,largeSize,ca).ok(),
              "bounded HTTP windows without fallback");
        std::ifstream stream(dir+"/"+filename,std::ios::binary);
        std::size_t offset = 0;
        char buffer[16384];
        bool correct = true;
        while (stream.read(buffer,sizeof(buffer)) || stream.gcount()) {
            for (std::streamsize j=0;j<stream.gcount();++j)
                if (static_cast<unsigned char>(buffer[j]) != (offset++ % 256)) correct = false;
        }
        check(correct && offset==largeSize && transfer.received.load()==largeSize,"window boundaries and progress");
    }
    forceSegments = false;
    std::ifstream merged(dir+"/collision.bin",std::ios::binary);
    check(std::string(std::istreambuf_iterator<char>(merged),{}) == rangeFixture, "exact merged bytes");
    for (const auto suffix : {"0","0.1","1","2"}) {
        std::ifstream old(dir+"/"+scratch+suffix);
        std::string value;
        old >> value;
        check(value=="preserve", "preserve orphan segment");
    }
    check(!exists(scratch+"0.2") && !exists(scratch+"1.1") && !exists(scratch+"2.1"), "clean new segments");
    const std::string stale = "old partial";
    for (const std::string name : {"stale.bin", "stale-failure.bin"}) {
        std::ofstream oldPart(dir+"/"+name+".ntream.part",std::ios::binary);
        oldPart << stale;
    }
    check(ntream::downloadHttps(base,dir,"stale.bin",transfer,ca).ok() &&
          exists("stale.bin") && !exists("stale.bin.1.ntream.part"), "stale partial does not block download");
    check(!ntream::downloadHttps(base+"missing",dir,"stale-failure.bin",transfer,ca).ok() &&
          !exists("stale-failure.bin") && !exists("stale-failure.bin.1.ntream.part"), "cleanup only new partial");
    for (const std::string name : {"stale.bin", "stale-failure.bin"}) {
        std::ifstream oldPart(dir+"/"+name+".ntream.part",std::ios::binary);
        const std::string payload((std::istreambuf_iterator<char>(oldPart)),{});
        check(payload == stale, "preserve original partial");
    }
    const std::string createdDir = dir + "/new-downloads";
    check(ntream::downloadHttps(base, createdDir, "sample.bin", transfer, ca).ok() &&
          exists("new-downloads/sample.bin"), "recreate missing download directory");
    {
        std::ofstream occupied(dir+"/Ntream-transfer-0.ntream.part", std::ios::binary);
        occupied << stale;
    }
    check(ntream::downloadHttps(base, dir, "slot-fallback.bin", transfer, ca).ok() &&
          !exists("Ntream-transfer-1.ntream.part"), "skip occupied temporary slot");
    check(!ntream::downloadHttps(base+"missing", dir, "slot-failure.bin", transfer, ca).ok() &&
          !exists("Ntream-transfer-1.ntream.part"), "clean failed temporary slot");
    {
        std::ifstream occupied(dir+"/Ntream-transfer-0.ntream.part", std::ios::binary);
        const std::string payload((std::istreambuf_iterator<char>(occupied)),{});
        check(payload == stale, "preserve occupied temporary slot");
    }
    for (const std::string endpoint : {"range", "requires-referer"}) {
        ntream::DownloadProgress pausable;
        pausable.pause.store(true);
        ntream::DownloadResult pausedResult;
        const auto expected = endpoint == "range" ? rangeFixture.size() : contents.size();
        std::thread worker([&] {
            pausedResult = ntream::downloadAuthorizedHttps(base+endpoint,dir,"paused-"+endpoint+".bin",pausable,scoped,expected,ca);
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        check(pausable.received.load()==0, "paused download does not write bytes");
        pausable.pause.store(false);
        worker.join();
        check(pausedResult.ok() && pausable.received.load()==expected, "paused download continues");
    }
    {
        constexpr std::size_t slice=512*1024, size=3*slice;
        ntream::DownloadProgress first;
        first.sourceId="file-id";
        const auto path=ntream::downloadPartialPath(dir,"restart.bin",first.sourceId);
        check(!ntream::downloadAuthorizedHttps(base+"interrupted",dir,"restart.bin",first,scoped,size,ca).ok(),
              "network interruption retains data");
        const auto saved=ntream::savedDownloadBytes(path,size);
        check(saved>=slice && saved<size && saved==first.received.load() && !exists("restart.bin"),
              "restored progress before first window");
        ntream::DownloadProgress restarted;
        restarted.sourceId=first.sourceId;
        restarted.rangeConnections=1;
        check(!ntream::downloadAuthorizedHttps(base+"changed",dir,"restart.bin",restarted,scoped,size,ca).ok() &&
              ntream::savedDownloadBytes(path,size)==saved,"reject changed validator without losing segments");
        check(ntream::downloadAuthorizedHttps(base+"continued",dir,"restart.bin",restarted,scoped,size,ca).ok(),
              "resume with changed concurrency and skip finished lane");
        std::ifstream result(dir+"/restart.bin",std::ios::binary);
        const std::string bytes((std::istreambuf_iterator<char>(result)),{});
        check(bytes==std::string(slice,'A')+std::string(slice,'B')+std::string(slice,'C') &&
              restarted.received.load()==size && ntream::savedDownloadBytes(path,size)==0,
              "exact resumed bytes and cleanup");
        const auto old=ntream::downloadPartialPath(dir,"legacy.bin","");
        for(int i=0;i<3;++i)
            std::ofstream(old+".seg"+std::to_string(i),std::ios::binary)<<std::string(i?123:slice,'A'+i);
        ntream::DownloadProgress legacy;
        legacy.rangeConnections=1;
        check(ntream::savedDownloadBytes(old,size)==slice+246 &&
              ntream::downloadAuthorizedHttps(base+"continued",dir,"legacy.bin",legacy,scoped,size,ca).ok(),
              "recover legacy three-lane segments without manifest");
    }
    const auto nroDir=dir+"/installed";
    check(mkdir(nroDir.c_str(),0700)==0,"create isolated install directory");
    std::string fixture(256,'\0');
    fixture.replace(16,4,"NRO0");
    fixture[25]=1;
    {
        std::ofstream nro(dir+"/homebrew.nro",std::ios::binary);nro.write(fixture.data(),fixture.size());
        std::ofstream invalid(dir+"/invalid.nro",std::ios::binary);invalid<<"not an NRO";
    }
    check(ntream::isNroName("demo.NRO")&&!ntream::isNroName("demo.nsp")&&!ntream::isNroName("../demo.nro"),"NRO action eligibility");
    check(ntream::installHomebrewNro(dir,nroDir,"homebrew.nro",transfer.cancel)==nullptr,"install synthetic NRO");
    check(ntream::installHomebrewNro(dir,nroDir,"homebrew.nro",transfer.cancel)!=nullptr,"never replace installed NRO");
    check(ntream::nroInstallTargetAvailable(nroDir,"fresh.nro") &&
          !ntream::nroInstallTargetAvailable(nroDir,"homebrew.nro") &&
          !ntream::nroInstallTargetAvailable(nroDir,"../fresh.nro"),"install target preflight");
    check(ntream::installHomebrewNro(dir,nroDir,"invalid.nro",transfer.cancel)!=nullptr && !exists("installed/invalid.nro"),"reject malformed NRO");
    std::ifstream installed(nroDir+"/homebrew.nro",std::ios::binary);
    const std::string installedBytes((std::istreambuf_iterator<char>(installed)),{});
    check(installedBytes==fixture && exists("homebrew.nro"),"installed bytes match and source retained");
    transfer.cancel.store(true);
    check(!ntream::downloadHttps(base,dir,"cancelled.bin",transfer,ca).ok() &&
          !exists("cancelled.bin") && !exists("cancelled.bin.ntream.part"),"download cancellation");
    ntream::shutdownHttp();
    return failures ? 1 : 0;
}
