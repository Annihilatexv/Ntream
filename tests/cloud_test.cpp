#include <ntream/cloud.hpp>
#include <cassert>
#include <iostream>
int main() {
    using namespace ntream;
    assert(validCloudCookie("fixture=example; other=demo"));
    assert(!validCloudCookie("fixture=example\r\nInjected: value"));
    assert(!validCloudCookie("fixture"));
    assert(!validCloudCookie(std::string(8193,'a')));
    assert(validCloudId("0") && validCloudId("abc-def_123"));
    assert(!validCloudId("a&x=1") && !validCloudId("../a"));
    assert(quarkListUrl("abc",2).find("pdir_fid=abc&_page=2")!=std::string::npos);
    assert(quarkListUrl("a&x=1",1).empty());
    assert(quarkListUrl("0",0).empty() && quarkListUrl("0",51).empty());
    const auto good=parseQuarkPage(R"({"status":200,"code":0,"data":{"total":101,"list":[{"fid":"folder","file_name":"目录","dir":true},{"fid":"file","file_name":"demo.txt","dir":false,"size":17}]}})",1);
    assert(good.ok() && good.entries.size()==2 && good.entries[0].directory && good.entries[1].bytes==17 && good.hasNext);
    const auto empty=parseQuarkPage(R"({"status":200,"code":0,"data":{"list":[]}})",1);
    assert(empty.ok() && empty.entries.empty() && !empty.hasNext);
    assert(!parseQuarkPage("{}",1).ok());
    assert(!parseQuarkPage("<html>verification</html>",1).ok());
    assert(parseQuarkPage(R"({"status":403,"code":1})",1).authRejected);
    assert(!parseQuarkPage(R"({"status":200,"code":1,"data":{"list":[]}})",1).ok());
    assert(!parseQuarkPage(R"({"status":200,"code":0,"data":{"list":[{"fid":"bad&x","file_name":"demo","dir":true}]}})",1).ok());
    assert(!parseQuarkPage(R"({"status":200,"code":0,"data":{"list":[{"fid":"f","file_name":"demo","dir":false,"size":-1}]}})",1).ok());
    assert(!parseQuarkPage(R"({"status":200,"code":0,"data":{"list":[{"fid":"f","file_name":"demo","dir":true},{"fid":"f","file_name":"demo","dir":true}]}})",1).ok());
    std::atomic<bool> cancel{true};
    assert(!listQuarkFolder("fixture=example","0",1,&cancel).ok());
    assert(!listQuarkFolder("bad\ncookie","0",1).ok());
    std::cout<<"PASS cloud session validation and synthetic directory responses\n";
}
