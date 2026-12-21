#include <ntream/cloud.hpp>
#include <ntream/cloud_auth.hpp>
#include <qrcodegen/qrcodegen.hpp>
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
    const auto limited=quarkDownloadHttpError(400,R"({"status":400,"code":23018,"message":"download file size limit[52428800]"})");
    assert(limited.find("50 MiB")!=std::string::npos&&limited.find("23018")!=std::string::npos);
    const auto unknownLimit=quarkDownloadHttpError(400,R"({"status":400,"code":23018,"message":"https://example.invalid/secret"})");
    assert(unknownLimit.find("23018")!=std::string::npos&&unknownLimit.find("secret")==std::string::npos);
    const auto limitedGrant=parseQuarkDownload(R"({"status":400,"code":23018,"msg":"download file size limit[52428800]"})","f",17);
    assert(!limitedGrant.ok()&&limitedGrant.error.find("50 MiB")!=std::string::npos);
    const auto diag=quarkDownloadHttpError(400,R"({"status":400,"code":-12,"message":"secret-fixture","data":{"download_url":"https://example.invalid/private"}})");
    assert(diag.find("400")!=std::string::npos&&diag.find("-12")!=std::string::npos);
    assert(diag.find("secret-fixture")==std::string::npos&&diag.find("example.invalid")==std::string::npos);
    assert(quarkDownloadHttpError(400,"<html>private</html>").find("private")==std::string::npos);
    const std::string record="#HttpOnly_.quark.cn\tTRUE\t/\tTRUE\t0\tfixture\tdemo";
    assert(validQuarkSession(record+"\n"));
    assert(!validQuarkSession(record));
    assert(!validQuarkSession("fixture=demo"));
    assert(validQuarkSession("drive.quark.cn\tFALSE\t/\tTRUE\t0\tfixture\tdemo\n"));
    assert(!validQuarkSession("drive.quark.cn.evil.invalid\tFALSE\t/\tTRUE\t0\tfixture\tdemo\n"));
    assert(!validQuarkSession("pan.quark.cn\tFALSE\t/\tTRUE\t0\tfixture\tdemo\n"));
    assert(!validQuarkSession(".evilquark.cn\tTRUE\t/\tTRUE\t0\tfixture\tdemo\n"));
    assert(!validQuarkSession("quark.cn\tFALSE\t/\tTRUE\t0\tfixture\tdemo\n"));
    assert(filterQuarkSession({record,record,"pan.quark.cn\tFALSE\t/\tTRUE\t0\tfixture\tdemo"})==record+"\n");
    assert(parseQrToken(R"({"status":2000000,"data":{"members":{"token":"fixture-qr"}}})")=="fixture-qr");
    assert(parseQrToken(R"({"status":2000000,"data":{"members":{"token":"bad\nvalue"}}})").empty());
    assert(parseQrToken(R"({"status":50004001})").empty());
    std::string ticket;
    assert(parseQrPoll(R"({"status":50004001})",ticket)==QrPoll::Waiting&&ticket.empty());
    assert(parseQrPoll(R"({"status":50004002})",ticket)==QrPoll::Rejected);
    assert(parseQrPoll(R"({"status":2000000,"data":{"members":{"service_ticket":"fixture-ticket"}}})",ticket)==QrPoll::Confirmed&&ticket=="fixture-ticket");
    assert(parseQrPoll(R"({"status":2000000})",ticket)==QrPoll::Invalid&&ticket.empty());
    assert(parseQrPoll("{}",ticket)==QrPoll::Invalid);
    assert(quarkQrUrl("a&b").find("token=a%26b&")!=std::string::npos);
    const auto qr=qrcodegen::QrCode::encodeText(quarkQrUrl("fixture-qr").c_str(),qrcodegen::QrCode::Ecc::MEDIUM);
    assert(qr.getSize()>21&&qr.getModule(0,0));
    assert(parseQuarkDownload(R"({"status":200,"code":0,"data":[{"fid":"f","size":17,"download_url":"https://example.invalid/fixture"}]})","f",17).ok());
    assert(!parseQuarkDownload(R"({"status":200,"code":0,"data":[{"fid":"other","download_url":"https://example.invalid/fixture"}]})","f",17).ok());
    assert(!parseQuarkDownload(R"({"status":200,"code":0,"data":[{"fid":"f","size":18,"download_url":"https://example.invalid/fixture"}]})","f",17).ok());
    assert(!parseQuarkDownload(R"({"status":200,"code":0,"data":[{"download_url":"http://example.invalid/fixture"}]})","f",17).ok());
    assert(!parseQuarkDownload(R"({"status":200,"code":0,"data":[{"download_url":"https://example.invalid/a"},{"download_url":"https://example.invalid/b"}]})","f",17).ok());
    assert(!parseQuarkDownload(R"({"status":403,"code":2,"data":[{"download_url":"https://example.invalid/fixture"}]})","f",17).ok());
    assert(parseQuarkDownload(R"({"status":200,"code":0,"data":{"download_url":"https://example.invalid/fixture"}})","f",17).ok());
    std::atomic<bool> cancel{true};
    assert(!requestQuarkDownload(record+"\n",CloudEntry{"f","sample.txt",17,false},&cancel).ok());
    assert(!quarkQrLogin(cancel,[](const std::string&){assert(false);}).ok());
    assert(!listQuarkFolder(record+"\n","0",1,&cancel).ok());
    assert(!listQuarkFolder("bad\ncookie","0",1).ok());
    std::cout<<"PASS cloud session validation and synthetic directory responses\n";
}
