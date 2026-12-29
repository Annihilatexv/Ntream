#pragma once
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
    std::string edition,language;
    std::string dlc;
    for(std::size_t i=0;(i=raw.find("｜",i))!=raw.npos;++i)raw.replace(i,3,"|");
    const auto split=raw.find('|');
    out.name=trim(raw.substr(0,split));
    auto metadata=[&](std::string token,bool explicitVersion){
        token=trim(token);
        if(token.empty())return false;
        std::string upper=token;
        for(auto& c:upper)if(c>='a'&&c<='z')c-=32;
        bool recognized=false;
        if(token.find("移植")!=token.npos){edition="移植";recognized=true;}
        else if(token.find("原版")!=token.npos){if(edition.empty())edition="原版";recognized=true;}
        const auto pos=upper.find("DLC");
        if(pos!=upper.npos){
            // Read explicit counts only, never infer a count from a version.
            auto before=trim(upper.substr(0,pos));
            if(before.size()>=3&&before.compare(before.size()-3,3,"个")==0)
                before=trim(before.substr(0,before.size()-3));
            const auto first=before.find_last_not_of("0123456789");
            std::string digits;
            if(first==before.npos)digits=before;
            else if(before[first]!='.'&&before[first]!='V')digits=before.substr(first+1);
            if(digits.empty()){
                auto after=trim(upper.substr(pos+3));
                if(after.rfind("×",0)==0)after=trim(after.substr(2));
                else if(!after.empty()&&(after[0]=='X'||after[0]==':'))after=trim(after.substr(1));
                digits=after.substr(0,after.find_first_not_of("0123456789"));
            }
            if(before!="无"&&before!="不含"){
                if(digits.empty()){if(dlc.empty())dlc="DLC";}
                else if(digits.find_first_not_of('0')!=digits.npos)dlc=digits+" DLC";
            }
            recognized=true;
        }
        if(token.find("中文")!=token.npos||token.find("汉化")!=token.npos||
           token=="简中"||token=="繁中"||token=="简繁中"){
            language="中文";recognized=true;
        }else if(token=="英文"||token=="英语"||token=="日文"||token=="日语"||token=="多语言"||token=="多国语言"){
            if(language.empty())language=token=="多国语言"?"多语言":token;
            recognized=true;
        }
        if(recognized)return true;
        // Remove known metadata from the caption without displaying more badges.
        const auto first=token.find_first_of("0123456789");
        if(first!=token.npos && (explicitVersion || token.find("升补")!=token.npos ||
           token.find("补丁")!=token.npos || token.find("更新")!=token.npos ||
           (first==1&&upper[0]=='V') || (first==0&&token.find('.')!=token.npos)))return true;
        return upper=="NSP"||upper=="NSZ"||upper=="XCI"||upper=="XCZ"||
            token=="日版"||token=="美版"||token=="欧版"||token=="港版"||
            token=="本体"||token=="整合版"||token=="魔改"||token=="金手指"||token=="更新补丁";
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
    if(!version.empty())metadata(version,true);
    if(!edition.empty())out.tags.push_back(edition);
    if(!language.empty())out.tags.push_back(language);
    if(!dlc.empty())out.tags.push_back(dlc);
    if(out.name.empty())out.name=trim(raw);
    return out;
}
}
