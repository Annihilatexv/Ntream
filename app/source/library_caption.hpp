#pragma once
#include <algorithm>
#include <string>
#include <vector>
#include <utility>

namespace ntream {
struct LibraryCaption {
    std::string name;
    std::vector<std::string> tags;
};

// Presentation only. Keep the source title intact for details, matching and favorites.
inline LibraryCaption libraryCaption(std::string raw,const std::string& version){
    LibraryCaption out;
    auto trim=[](std::string text){
        const auto begin=text.find_first_not_of(" \t\r\n");
        if(begin==text.npos)return std::string{};
        return text.substr(begin,text.find_last_not_of(" \t\r\n")-begin+1);
    };
    auto add=[&](std::string text){
        if(!text.empty() && std::find(out.tags.begin(),out.tags.end(),text)==out.tags.end())
            out.tags.push_back(std::move(text));
    };
    for(std::size_t i=0;(i=raw.find("｜",i))!=raw.npos;++i)raw.replace(i,3,"|");
    const auto split=raw.find('|');
    out.name=trim(raw.substr(0,split));
    std::vector<std::string> extra;
    auto metadata=[&](std::string token,bool explicitVersion){
        token=trim(token);
        if(token.empty())return false;
        std::string upper=token;
        for(auto& c:upper)if(c>='a'&&c<='z')c-=32;
        const auto dlc=upper.find("DLC");
        if(dlc!=upper.npos){
            auto start=dlc;
            while(start&&upper[start-1]>='0'&&upper[start-1]<='9')--start;
            add(start==dlc?"DLC":upper.substr(start,dlc-start)+" DLC");
            return true;
        }
        const auto first=token.find_first_of("0123456789");
        if(first!=token.npos && (explicitVersion || token.find("升补")!=token.npos ||
           token.find("补丁")!=token.npos || token.find("更新")!=token.npos ||
           (first==1&&upper[0]=='V') || (first==0&&token.find('.')!=token.npos))){
            auto end=token.find_first_not_of("0123456789.",first);
            auto number=token.substr(first,end-first);
            while(!number.empty()&&number.back()=='.')number.pop_back();
            add("v"+number);return true;
        }
        if(upper=="NSP"||upper=="NSZ"||upper=="XCI"||upper=="XCZ"){add(upper);return true;}
        if(token.find("中文")!=token.npos||token.find("汉化")!=token.npos||
           token=="日版"||token=="美版"||token=="欧版"||token=="港版"||token=="英文"){
            add(token);return true;
        }
        if(token=="本体"||token=="原版"||token=="整合版"||token=="魔改"||token=="金手指"||token=="更新补丁"){
            extra.push_back(token);return true;
        }
        return false;
    };
    // Only unwrap recognized metadata at the edges. Preserve subtitle punctuation.
    for(const auto& pair: {std::pair<std::string,std::string>{"【","】"},{"[","]"},{"（","）"},{"(",")"}}){
        const auto& left=pair.first;
        const auto& right=pair.second;
        for(;;){
            const bool prefix=out.name.rfind(left,0)==0;
            const auto start=prefix?0:out.name.rfind(left);
            if(start==out.name.npos)break;
            const auto end=out.name.find(right,start+left.size());
            if(end==out.name.npos||(!prefix&&end+right.size()!=out.name.size()))break;
            auto rest=trim(prefix?out.name.substr(end+right.size()):out.name.substr(0,start));
            const auto part=out.name.substr(start+left.size(),end-start-left.size());
            if(rest.empty()||part.size()>24||!metadata(part,false))break;
            out.name=std::move(rest);
        }
    }
    if(split!=raw.npos){
        auto tail=raw.substr(split+1);
        for(std::size_t i=0;(i=tail.find("＋",i))!=tail.npos;++i)tail.replace(i,3,"+");
        for(std::size_t i=0;i<tail.size();){
            const auto end=tail.find_first_of("|+",i);
            metadata(tail.substr(i,end-i),false);
            if(end==tail.npos)break;
            i=end+1;
        }
    }
    if(!version.empty()&&!metadata(version,true))add(trim(version));
    for(const auto& text:extra)add(text);
    if(out.name.empty())out.name=trim(raw);
    return out;
}
}
