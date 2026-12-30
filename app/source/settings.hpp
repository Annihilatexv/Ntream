#pragma once
#include "theme.hpp"
#include <ntream/download.hpp>
#include <cerrno>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace ntream::settings {
inline constexpr const char* Path = "sdmc:/switch/Ntream/settings.json";
inline constexpr const char* Temp = "sdmc:/switch/Ntream/settings.tmp";

inline constexpr const char* Backup="sdmc:/switch/Ntream/settings.bak";
inline bool motion=true,compact=false,hd=true,notify=true;
inline std::string defaultSource;
struct Settings { theme::Mode mode = theme::Mode::Dark; int parallelDownloads=2; bool shareGrid=false,cloudGrid=false; };

inline Settings load() {
    Settings out;
    for(auto path:{Path,Backup}) if (FILE* f = std::fopen(path, "rb")) {
        std::string body(1025, '\0');
        const auto n = std::fread(body.data(), 1, body.size(), f);
        std::fclose(f);
        body.resize(n);
        if(n==0 || n>=1025 || body[0]!='{' || body.find_last_not_of(" \r\n\t")!=body.rfind('}')) continue;
        auto enabled=[&](const char* key,bool fallback){
            const auto p=body.find(std::string("\"")+key+"\":");
            if(p==body.npos)return fallback;
            return body.compare(p+std::char_traits<char>::length(key)+3,4,"true")==0;
        };
        out.shareGrid=enabled("shareGrid",false);out.cloudGrid=enabled("cloudGrid",false);
        verboseDownloads.store(enabled("verbose",false));
        motion=enabled("motion",true);compact=enabled("compact",false);
        hd=enabled("hd",true);notify=enabled("notify",true);
        const auto source=body.find("\"source\":\"");
        if(source!=body.npos)defaultSource=body.substr(source+10,body.find('"',source+10)-source-10);
        const auto key=body.find("\"parallelDownloads\"");
        if(key!=std::string::npos){
            const auto colon=body.find(':',key);
            if(colon!=std::string::npos){
                const auto value=std::strtol(body.c_str()+colon+1,nullptr,10);
                if(value>=1 && value<=5)out.parallelDownloads=static_cast<int>(value);
            }
        }
        if (body.find("\"light\"") != std::string::npos) out.mode = theme::Mode::Light;
        else if (body.find("\"dark\"") != std::string::npos) out.mode = theme::Mode::Dark;
        break;
    }
    return out;
}

inline bool save(theme::Mode mode,const Settings& prefs) {
    std::remove(Temp);
    FILE* f = std::fopen(Temp, "wb");
    if (!f) return false;
    const std::string body = std::string("{\"schema\":1,\"theme\":\"") +
        (mode == theme::Mode::Light ? "light" : "dark") +
        "\",\"parallelDownloads\":" + std::to_string(std::clamp(prefs.parallelDownloads,1,5)) +
        ",\"shareGrid\":"+(prefs.shareGrid?"true":"false")+",\"cloudGrid\":"+(prefs.cloudGrid?"true":"false")+
        ",\"verbose\":"+(verboseDownloads.load()?"true":"false")+
        ",\"motion\":"+(motion?"true":"false")+",\"compact\":"+(compact?"true":"false")+
        ",\"hd\":"+(hd?"true":"false")+",\"notify\":"+(notify?"true":"false")+
        ",\"source\":\""+defaultSource+"\"}\n";
    const bool ok = std::fwrite(body.data(), 1, body.size(), f) == body.size();
    if (std::fclose(f) != 0) return false;
    if (!ok) { std::remove(Temp); return false; }
    if(FILE* old=std::fopen(Path,"rb")){
        std::fclose(old);
        if(std::remove(Backup)!=0 && errno!=ENOENT)return false;
        if(std::rename(Path,Backup)!=0)return false;
    }else if(errno!=ENOENT)return false;
    if (std::rename(Temp, Path) == 0) return true;
    std::rename(Backup,Path);
    std::remove(Temp);
    return false;
}
}
