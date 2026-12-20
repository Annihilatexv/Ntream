#include "qr.hpp"
#include <ntream/share_link.hpp>
#include <fstream>
#include <iterator>
#include <iostream>
#include <stdexcept>
void check(bool ok,const char* what) { if(!ok) throw std::runtime_error(what); }
std::string read(const std::string& path) {
    std::ifstream f(path,std::ios::binary);
    return {std::istreambuf_iterator<char>(f),std::istreambuf_iterator<char>()};
}
int main(int argc,char** argv) {
    check(argc==2,"fixture directory");
    const std::string base=argv[1];
    const std::string expected="https://pan.quark.cn/s/fixture-example?pwd=TEST#example";
    for(const char* ext:{"png","jpg","webp"}) {
        const auto links=decodeShareQr(read(base+"/share."+ext));
        check(links.size()==1 && links[0].url==expected && links[0].label=="夸克网盘","original QR payload");
    }
    check(decodeShareQr(read(base+"/other.png")).empty(),"non-share ignored");
    check(decodeShareQr(read(base+"/fake.png")).empty(),"lookalike host ignored");
    check(decodeShareQr(read(base+"/blank.png")).empty(),"blank image ignored");
    check(decodeShareQr("<html>error</html>").empty(),"invalid image ignored");
    check(ntream::cloudShareProvider("https://pan.baidu.com/s/example?pwd=1234")=="百度网盘","baidu");
    check(ntream::cloudShareProvider("https://pan.quark.cn.evil.example/s/example").empty(),"spoofed host");
    check(ntream::cloudShareProvider("http://pan.quark.cn/s/example").empty(),"insecure scheme");
    check(ntream::cloudShareProvider("https://pan.quark.cn/s/").empty(),"empty share id");
    const std::string generator="https://api.qrserver.com/v1/create-qr-code/?";
    const std::string encoded="https%3A%2F%2Fpan.quark.cn%2Fs%2FNTREAMTESTONLY";
    check(ntream::shareFromQrServiceUrl(generator+"size=150x150&data="+encoded)=="https://pan.quark.cn/s/NTREAMTESTONLY","synthetic QR service payload");
    check(ntream::shareFromQrServiceUrl(generator+"data=https%3A%2F%2Fpan.baidu.com%2Fs%2Ffixture%3Fpwd%3DTEST%26x%3D1%23example")==
        "https://pan.baidu.com/s/fixture?pwd=TEST&x=1#example","preserve nested query and fragment");
    check(ntream::shareFromQrServiceUrl(generator+"data="+encoded+"&data="+encoded).empty(),"duplicate data rejected");
    check(ntream::shareFromQrServiceUrl(generator+"data="+encoded+"%00").empty(),"control rejected");
    check(ntream::shareFromQrServiceUrl(generator+"data="+encoded+"%GG").empty(),"invalid escapes rejected");
    check(ntream::shareFromQrServiceUrl(generator+"data=https%3A%2F%2Fexample.invalid%2Fs%2Ftest").empty(),"unsupported payload rejected");
    check(ntream::shareFromQrServiceUrl("https://api.qrserver.com.evil.example/v1/create-qr-code/?data="+encoded).empty(),"spoofed generator rejected");
    QrDecodeState state{};
    check(decodeShareQr(read(base+"/blank.png"),&state).empty()&&state==QrDecodeState::NotFound,"no QR status");
    check(decodeShareQr("<html>error</html>",&state).empty()&&state==QrDecodeState::InvalidImage,"invalid image status");
    check(decodeShareQr(read(base+"/other.png"),&state).empty()&&state==QrDecodeState::UnsupportedPayload,"unsupported payload status");
    check(!decodeShareQr(read(base+"/dense.png"),&state).empty()&&state==QrDecodeState::Success,"150px dense QR fixture");
    std::cout<<"PASS QR formats, QR service payloads and error classification\n";
}
