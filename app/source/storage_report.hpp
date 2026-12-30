#pragma once
#include <dirent.h>
#include <sys/stat.h>
#include <map>
#include <set>
#include <vector>
#include <string>
#include <ctime>
namespace storage_report {
inline std::pair<std::uint64_t,int> logs(bool clean){
    std::uint64_t sum=0;int removed=0;
    for(const char* kind:{"probe","live","speed","fallback","diagnostic"}){
        const auto path=std::string("sdmc:/switch/Ntream/download-")+kind+".log";
        struct stat st{};
        if(stat(path.c_str(),&st)||!S_ISREG(st.st_mode))continue;
        if(clean&&st.st_mtime>0&&std::difftime(std::time(nullptr),st.st_mtime)>7*86400&&std::remove(path.c_str())==0)++removed;
        else sum+=st.st_size;
    }
    return {sum,removed};
}
struct Scan {
    std::set<std::string> known;
    std::map<std::pair<std::string,std::uint64_t>,std::string> seen;
    std::vector<std::string> rows;
    unsigned visited=0,orphans=0,duplicates=0,packages=0;
    bool incomplete=false;
    void walk(const std::string& path,unsigned depth=0){
        if(depth>10||visited>=4096){incomplete=true;return;}
        DIR* dir=opendir(path.c_str());
        if(!dir){incomplete=true;return;}
        while(auto e=readdir(dir)){
            if(++visited>4096){incomplete=true;break;}
            const std::string name=e->d_name;
            if(name=="."||name=="..")continue;
            const auto file=path+"/"+name;
            struct stat st{};
            if(stat(file.c_str(),&st)){incomplete=true;continue;}
            if(S_ISDIR(st.st_mode)){walk(file,depth+1);continue;}
            if(!S_ISREG(st.st_mode))continue;
            if(name.find(".Ntream-")==0&&name.find(".part")!=name.npos){
                const auto base=file.substr(0,file.rfind(".part")+5);
                if(!known.count(base)&&known.insert(base).second){
                    ++orphans;rows.push_back("未关联 · "+base);
                }
            }else if(ntream::isGamePackageName(name)||ntream::isNroName(name)){
                ++packages;
                const auto key=std::make_pair(name,std::uint64_t(st.st_size));
                if(!seen.emplace(key,file).second){
                    ++duplicates;rows.push_back("疑似重复 · "+file+" / "+seen[key]);
                }else rows.push_back("安装包 · "+file);
            }
        }
        closedir(dir);
    }
};
}
