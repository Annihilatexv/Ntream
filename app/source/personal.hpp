#pragma once
#include <nlohmann/json.hpp>
#include <algorithm>
#include <fstream>
#include <map>
#include <vector>
#include <cstdio>
namespace personal {
struct Profile {
    std::vector<std::string> searches,cloudQueries,installs;
    std::vector<std::pair<std::string,std::string>> folders;
    std::map<std::string,std::string> categories;
    std::map<std::string,std::pair<unsigned,unsigned>> positions;
    bool remember=true,history=true,installAlerts=true;
    bool recovered=false;
    static void push(std::vector<std::string>& v,const std::string& value,std::size_t limit=12){
        if(value.empty())return;
        v.erase(std::remove(v.begin(),v.end(),value),v.end());
        v.insert(v.begin(),value);
        if(v.size()>limit)v.resize(limit);
    }
    std::string path="sdmc:/switch/Ntream/library.json";
    void load(){
        for(const auto& file:{path,path+".bak"}){
            std::ifstream in(file,std::ios::binary|std::ios::ate);
            if(!in||in.tellg()>1048576)continue;
            in.seekg(0);
            try{
                auto doc=nlohmann::json::parse(in);
                if(doc.at("schema")!=1)continue;
                Profile p;p.path=path;p.recovered=file!=path;
                p.searches=doc.value("search",p.searches);
                p.folders=doc.value("folders",p.folders);
                if(p.folders.size()>6)continue;
                p.cloudQueries=doc.value("cloud",p.cloudQueries);
                p.installs=doc.value("installs",p.installs);
                p.categories=doc.value("categories",p.categories);
                p.positions=doc.value("positions",p.positions);
                p.remember=doc.value("remember",true);
                p.history=doc.value("history",true);
                p.installAlerts=doc.value("alerts",true);
                if(p.searches.size()>12||p.cloudQueries.size()>12||p.installs.size()>50)continue;
                *this=std::move(p);return;
            }catch(...){}
        }
    }
    bool save(){
        try{
            nlohmann::json doc={{"schema",1},{"search",searches},{"cloud",cloudQueries},{"folders",folders},{"categories",categories},
                {"positions",remember?positions:decltype(positions){}},{"remember",remember},{"history",history},
                {"alerts",installAlerts},{"installs",installs}};
            auto data=doc.dump();
            if(data.size()>1048576)return false;
            auto tmp=path+".tmp",bak=path+".bak";
            std::ofstream out(tmp,std::ios::binary|std::ios::trunc);
            out<<data;out.close();if(!out)return false;
            if(!recovered){
                std::ifstream prior(path);
                if(prior){
                    prior.close();std::remove(bak.c_str());
                    if(std::rename(path.c_str(),bak.c_str()))return false;
                    recovered=true;
                }
            }else std::remove(path.c_str());
            if(std::rename(tmp.c_str(),path.c_str()))return false;
            recovered=false;return true;
        }catch(...){return false;}
    }
};
inline Profile data;
inline int packageKind(std::string name,bool package){
    if(!package)return 4;
    for(auto& c:name)if(c>='A'&&c<='Z')c+=32;
    auto has=[&](const char* s){return name.find(s)!=name.npos;};
    bool dlc=has("[dlc")||has(" dlc")||has("追加内容")||name.find("dlc")==0;
    bool update=has("[update")||has(" update")||has("更新")||has("补丁")||name.find("update")==0;
    bool base=has("[base")||has(" base")||has("本体")||name.find("base")==0;
    return int(dlc)+int(update)+int(base)!=1?4:dlc?3:update?2:1;
}
}
