#pragma once
#include <cstdint>
#include <string>
#include <map>
namespace library_status {
inline std::uint64_t baseId(const std::string& value){
    if(value.size()!=16||value.compare(0,3,"010")!=0)return 0;
    std::uint64_t id=0;
    for(char c:value){
        if(c>='A'&&c<='F')c+='a'-'A';
        if(c>='0'&&c<='9')id=id*16+c-'0';
        else if(c>='a'&&c<='f')id=id*16+c-'a'+10;
        else return 0;
    }
    return (id&0xfff)==0?id:0;
}
inline unsigned revision(const std::string& value){
    if(value.size()<2 || value.size()>11 || value.front()!='v')return 0;
    std::uint64_t n=0;
    for(std::size_t i=1;i<value.size();++i){
        if(value[i]<'0'||value[i]>'9')return 0;
        n=n*10+value[i]-'0';
    }
    return n<=0xffffffff && n%65536==0?unsigned(n):0;
}
#if defined(__SWITCH__) || defined(R_SUCCEEDED)
struct Installed { bool present=false; unsigned version=0; };
inline std::map<std::uint64_t,Installed> cache;
inline Installed lookup(std::uint64_t id){
    if(!id)return {};
    if(cache.count(id))return cache.at(id);
    Installed result;
    if(R_FAILED(ncmInitialize()))return {};
    for(auto storage:{NcmStorageId_SdCard,NcmStorageId_BuiltInUser}){
        NcmContentMetaDatabase db{};
        if(R_FAILED(ncmOpenContentMetaDatabase(&db,storage)))continue;
        NcmContentMetaKey key{};
        if(R_SUCCEEDED(ncmContentMetaDatabaseGetLatestContentMetaKey(&db,&key,id)))
            result.present=true;
        if(R_SUCCEEDED(ncmContentMetaDatabaseGetLatestContentMetaKey(&db,&key,id+0x800))&&key.version>result.version)
            result.version=key.version;
        ncmContentMetaDatabaseClose(&db);
    }
    ncmExit();
    cache[id]=result;
    return result;
}
#endif
}
