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
std::string cloudShareProvider(const std::string& url) {
    if(!isBrowserUrl(url)) return {};
    struct Provider { const char* prefix; const char* name; };
    for(const auto& provider : {
        Provider{"https://pan.quark.cn/s/","夸克网盘"},
        Provider{"https://pan.baidu.com/s/","百度网盘"},
        Provider{"https://drive.uc.cn/s/","UC网盘"},
        Provider{"https://www.alipan.com/s/","阿里云盘"},
        Provider{"https://www.aliyundrive.com/s/","阿里云盘"},
        Provider{"https://cloud.189.cn/t/","天翼云盘"},
        Provider{"https://www.123pan.com/s/","123云盘"},
        Provider{"https://www.123684.com/s/","123云盘"},
        Provider{"https://www.123865.com/s/","123云盘"}}) {
        const std::string prefix=provider.prefix;
        if(url.compare(0,prefix.size(),prefix)!=0) continue;
        const auto end=url.find_first_of("?#",prefix.size());
        auto id=url.substr(prefix.size(),end==std::string::npos?end:end-prefix.size());
        if(!id.empty() && id.back()=='/') id.pop_back();
        if(id.empty() || id.size()>128) return {};
        for(unsigned char ch:id)
            if(!((ch>='a'&&ch<='z')||(ch>='A'&&ch<='Z')||(ch>='0'&&ch<='9')||ch=='-'||ch=='_')) return {};
        return provider.name;
    }
    return {};
}
std::string shareFromQrServiceUrl(const std::string& url) {
    const std::string prefix="https://api.qrserver.com/v1/create-qr-code/?";
    if(!isBrowserUrl(url) || url.compare(0,prefix.size(),prefix)!=0 ||
       url.find('#',prefix.size())!=std::string::npos) return {};
    std::string encoded;
    bool found=false;
    for(std::size_t start=prefix.size();start<url.size();) {
        auto end=url.find('&',start);
        if(end==std::string::npos) end=url.size();
        const auto field=url.substr(start,end-start);
        const auto eq=field.find('=');
        if(field.substr(0,eq)=="data") {
            if(found || eq==std::string::npos) return {};
            found=true;encoded=field.substr(eq+1);
        }
        start=end+1;
    }
    if(!found || encoded.empty()) return {};
    auto hex=[](char ch)->int {
        if(ch>='0'&&ch<='9') return ch-'0';
        if(ch>='a'&&ch<='f') return ch-'a'+10;
        if(ch>='A'&&ch<='F') return ch-'A'+10;
        return -1;
    };
    std::string payload;
    for(std::size_t i=0;i<encoded.size();++i) {
        char ch=encoded[i];
        if(ch=='%') {
            if(i+2>=encoded.size()) return {};
            const int a=hex(encoded[i+1]),b=hex(encoded[i+2]);
            if(a<0||b<0) return {};
            ch=static_cast<char>((a<<4)|b);i+=2;
        } else if(ch=='+') ch=' ';
        const auto byte=static_cast<unsigned char>(ch);
        if(byte<=32 || byte>=127 || ch=='\\') return {};
        payload+=ch;
    }
    if(cloudShareProvider(payload).empty()) return {};
    return payload;
}
}
