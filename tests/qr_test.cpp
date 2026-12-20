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
    std::cout<<"PASS QR formats and share validation\n";
}
