#pragma once
#include <nlohmann/json.hpp>
#include "library_status.hpp"
namespace release_update {
struct Asset {
    std::string version,url,hash;
    std::size_t bytes=0;
};
inline Asset parse(const std::string& body,const std::string& current){
    try{
        const auto release=nlohmann::json::parse(body);
        if(release.at("draft")!=false||release.at("prerelease")!=false)return {};
        const auto tag=release.at("tag_name").get<std::string>();
        if(tag.empty()||tag.front()!='v')return {};
        const auto version=tag.substr(1);
        library_status::VersionNumber from(current),to(version);
        if(!from.valid||!to.valid||to.parts<=from.parts)return {};
        const auto url="https://github.com/Annihilatexv/Ntream/releases/download/"+tag+"/Ntream.nro";
        for(const auto& asset:release.at("assets")){
            if(asset.at("name")!="Ntream.nro"||asset.at("state")!="uploaded"||asset.at("browser_download_url")!=url)continue;
            const auto hash=asset.at("digest").get<std::string>();
            const auto bytes=asset.at("size").get<std::size_t>();
            if(bytes>=4096&&bytes<=16*1024*1024&&hash.size()==71&&hash.substr(0,7)=="sha256:"&&
               hash.find_first_not_of("0123456789abcdef",7)==hash.npos)return {version,url,hash.substr(7),bytes};
        }
    }catch(...){}
    return {};
}
#if defined(NTREAM_SWITCH) || defined(__SWITCH__) || defined(R_SUCCEEDED)
inline std::string digest(const std::string& data){
    Sha256Context ctx{};sha256ContextCreate(&ctx);
    sha256ContextUpdate(&ctx,data.data(),data.size());
    unsigned char bytes[32]{};sha256ContextGetHash(&ctx,bytes);
    std::string hex;const char* digits="0123456789abcdef";
    for(auto c:bytes){hex+=digits[c>>4];hex+=digits[c&15];}
    return hex;
}
inline std::string install(const Asset& asset,const std::atomic<bool>& cancel){
    auto response=ntream::httpsGet(asset.url,{},asset.bytes,true,&cancel);
    auto& data=response.body;
    if(cancel.load())return "已取消升级";
    if(!response.ok()||data.size()!=asset.bytes||data.compare(16,4,"NRO0")||digest(data)!=asset.hash||
       data.find("Ntream/"+asset.version)==data.npos)return "下载或版本校验失败，已保留原版";
    const auto target="sdmc:/switch/Ntream/Ntream-v"+asset.version+".nro";
    const auto temp=target+".tmp";
    struct stat st{};
    if(stat(target.c_str(),&st)==0||errno!=ENOENT)return "目标版本已存在或无法访问";
    int fd=::open(temp.c_str(),O_WRONLY|O_CREAT|O_EXCL,0600);
    if(fd<0)return "无法创建升级文件";
    bool ok=::write(fd,data.data(),data.size())==ssize_t(data.size());
    if(::close(fd))ok=false;
    if(ok){
        std::ifstream in(temp,std::ios::binary);
        ok=bool(in.read(data.data(),data.size()))&&digest(data)==asset.hash;
    }
    if(!ok||cancel.load()||stat(target.c_str(),&st)==0||errno!=ENOENT||std::rename(temp.c_str(),target.c_str())){
        std::remove(temp.c_str());return "写入失败或已取消，已保留原版";
    }
    return "已安装 v"+asset.version+"，请从相册启动新版";
}
#endif
}
