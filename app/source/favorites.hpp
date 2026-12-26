#pragma once
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>
#include <sys/stat.h>
#include <nlohmann/json.hpp>
#include <ntream/search.hpp>

namespace ntream::favorites {
inline constexpr const char* Path="sdmc:/switch/Ntream/favorites.json";
inline constexpr const char* Legacy="sdmc:/switch/Ntream/favorites.txt";
inline constexpr std::size_t Limit=500, MaxBytes=8*1024*1024;
using Collection=std::vector<GameResult>;
using Json=nlohmann::json;
inline bool matches(const GameResult& a,const GameResult& b) {
    for(const auto& x:a.listings) for(const auto& y:b.listings)
        if(!x.pageUrl.empty() && x.pageUrl==y.pageUrl) return true;
    return false;
}
inline bool has(const Collection& saved,const GameResult& game) {
    return std::any_of(saved.begin(),saved.end(),[&](const auto& x){return matches(x,game);});
}
// Store only the public listing data needed to render and reopen game cards.
inline Json encode(const Collection& saved) {
    auto result=Json::array();
    for(const auto& game:saved) {
        auto ls=Json::array();
        for(const auto& l:game.listings) if(!l.pageUrl.empty())
            ls.push_back(Json{{"id",l.id},{"title",l.title},{"aliases",l.aliases},
               {"version",l.version},{"updated",l.updated},{"cover",l.cover},
               {"pageUrl",l.pageUrl},{"sourceId",l.sourceId},{"sourceName",l.sourceName},{"summary",l.summary}});
        if(!ls.empty()) result.push_back(Json{{"title",game.title},{"version",game.version},
            {"updated",game.updated},{"listings",std::move(ls)}});
    }
    return result;
}
inline bool decode(const std::string& text,Collection& out) {
    try {
        const auto json=Json::parse(text);
        if(!json.is_array() || json.size()>Limit) return false;
        Collection result;
        for(const auto& j:json) {
            GameResult g;
            g.title=j.value("title",std::string{}); g.version=j.value("version",std::string{});
            g.updated=j.value("updated",std::string{});
            const auto& ls=j.at("listings");
            if(!ls.is_array() || ls.size()>100) return false;
            for(const auto& e:ls) {
                GameListing l;
                l.id=e.value("id",std::string{}); l.title=e.value("title",std::string{});
                l.aliases=e.value("aliases",std::vector<std::string>{});
                l.version=e.value("version",std::string{}); l.updated=e.value("updated",std::string{});
                l.cover=e.value("cover",std::string{}); l.pageUrl=e.value("pageUrl",std::string{});
                l.sourceId=e.value("sourceId",std::string{}); l.sourceName=e.value("sourceName",std::string{});
                l.summary=e.value("summary",std::string{});
                if(!l.pageUrl.empty()) g.listings.push_back(std::move(l));
            }
            if(!g.listings.empty() && !has(result,g)) result.push_back(std::move(g));
        }
        out=std::move(result); return true;
    } catch(const std::exception&) {return false;}
}
inline bool read(const std::string& path,std::string& out) {
    std::ifstream f(path,std::ios::binary); if(!f) return false;
    std::string body; char buf[4096];
    while(f.read(buf,sizeof(buf)) || f.gcount()) {
        if(body.size()+static_cast<std::size_t>(f.gcount())>MaxBytes) return false;
        body.append(buf,static_cast<std::size_t>(f.gcount()));
    }
    if(f.bad()) return false;
    out=std::move(body); return true;
}
inline Collection load(const std::string& path=Path,const std::string& legacy=Legacy) {
    Collection out; std::string body;
    if(read(path,body) && decode(body,out)) return out;
    if(read(path+".bak",body) && decode(body,out)) return out;
    // Preserve URL-only entries from v0.2.13 until the game is seen again.
    if(read(legacy,body)) {
        std::size_t pos=0;
        while(pos<body.size() && out.size()<Limit) {
            const auto end=body.find('\n',pos);
            auto u=body.substr(pos,end==std::string::npos?end:end-pos);
            while(!u.empty() && (u.back()=='\r' || u.back()==' ')) u.pop_back();
            if(!u.empty()) {
                GameListing l; l.title=u; l.pageUrl=u;
                GameResult g; g.title=u; g.listings.push_back(std::move(l));
                if(!has(out,g)) out.push_back(std::move(g));
            }
            if(end==std::string::npos) break;
            pos=end+1;
        }
    }
    return out;
}
inline bool save(const Collection& saved,const std::string& path=Path) {
    std::string body;
    try {body=encode(saved).dump();} catch(const std::exception&) {return false;}
    if(body.size()>MaxBytes) return false;
    const auto tmp=path+".tmp", bak=path+".bak";
    std::ofstream f(tmp,std::ios::binary|std::ios::trunc); if(!f) return false;
    f.write(body.data(),static_cast<std::streamsize>(body.size())); f.close();
    if(!f) {std::remove(tmp.c_str());return false;}
    if(std::rename(tmp.c_str(),path.c_str())==0) {std::remove(bak.c_str());return true;}
    struct stat info{};
    if(stat(path.c_str(),&info)!=0 || !S_ISREG(info.st_mode)) {std::remove(tmp.c_str());return false;}
    std::remove(bak.c_str());
    if(std::rename(path.c_str(),bak.c_str())!=0) {std::remove(tmp.c_str());return false;}
    if(std::rename(tmp.c_str(),path.c_str())!=0) {
        std::rename(bak.c_str(),path.c_str()); std::remove(tmp.c_str());return false;
    }
    std::remove(bak.c_str());return true;
}
inline bool toggle(Collection& saved,const GameResult& game,const std::string& path=Path) {
    if(std::none_of(game.listings.begin(),game.listings.end(),[](const auto& l){return !l.pageUrl.empty();})) return false;
    auto next=saved;
    if(has(next,game)) next.erase(std::remove_if(next.begin(),next.end(),
        [&](const auto& x){return matches(x,game);}),next.end());
    else if(next.size()<Limit) next.insert(next.begin(),game);
    else return false;
    if(!save(next,path)) return false;
    saved=std::move(next);return true;
}
inline bool hydrate(Collection& saved,const Collection& observed,const std::string& path=Path) {
    auto next=saved; bool changed=false;
    for(auto& x:next) {
        if(x.listings.empty() || !x.listings.front().sourceId.empty()) continue;
        const auto it=std::find_if(observed.begin(),observed.end(),[&](const auto& y){return matches(x,y);});
        if(it!=observed.end()) {x=*it;changed=true;}
    }
    if(!changed) return true;
    if(!save(next,path)) return false;
    saved=std::move(next);return true;
}
} // namespace ntream::favorites
