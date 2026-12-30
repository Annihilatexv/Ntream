#pragma once
#include <string>
#include <cstdint>
namespace ntream {
inline std::uint64_t applicationId(const std::string& text){
    if(text.size()!=16||text.compare(0,3,"010"))return 0;
    std::uint64_t value=0;
    for(char c:text){
        if(c>='A'&&c<='F')c+='a'-'A';
        if(c>='0'&&c<='9')value=value*16+c-'0';
        else if(c>='a'&&c<='f')value=value*16+c-'a'+10;
        else return 0;
    }
    return (value&0xfff)==0?value:0;
}
inline std::uint64_t listingIdentity(const std::string& id,const std::string& title){
    auto found=applicationId(id);
    for(auto pos=title.find('[');pos!=title.npos;pos=title.find('[',pos+1)){
        if(pos+17>=title.size()||title[pos+17]!=']')continue;
        auto candidate=applicationId(title.substr(pos+1,16));
        if(!candidate)continue;
        if(found&&candidate!=found)return 0;
        found=candidate;
    }
    return found;
}
}
