#pragma once
#include "theme.hpp"
#include "settings_document.hpp"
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
        if(!validSettings(body))continue;
        const auto doc=nlohmann::json::parse(body);
        out.shareGrid=doc.value("shareGrid",false);out.cloudGrid=doc.value("cloudGrid",false);
        verboseDownloads.store(doc.value("verbose",false));
        motion=doc.value("motion",true);compact=doc.value("compact",false);
        hd=doc.value("hd",true);notify=doc.value("notify",true);
        defaultSource=doc.value("source",std::string{});
        out.parallelDownloads=doc.value("parallelDownloads",2);
        out.mode=doc["theme"]=="light"?theme::Mode::Light:theme::Mode::Dark;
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
    const bool ok = validSettings(body) && std::fwrite(body.data(), 1, body.size(), f) == body.size();
    if (std::fclose(f) != 0) return false;
    if (!ok) { std::remove(Temp); return false; }
    if(FILE* old=std::fopen(Path,"rb")){
        std::string prior(1025,0);
        prior.resize(std::fread(prior.data(),1,prior.size(),old));
        const bool failed=std::ferror(old);
        std::fclose(old);
        if(failed)return false;
        if(!validSettings(prior)){
            if(std::remove(Path)!=0)return false;
            return std::rename(Temp,Path)==0;
        }
        if(std::remove(Backup)!=0 && errno!=ENOENT)return false;
        if(std::rename(Path,Backup)!=0)return false;
    }else if(errno!=ENOENT)return false;
    if (std::rename(Temp, Path) == 0) return true;
    std::rename(Backup,Path);
    std::remove(Temp);
    return false;
}
}
