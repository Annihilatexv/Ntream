#pragma once
#include "library_caption.hpp"
#include "library_status.hpp"
#include <cctype>
#include <ntream/search.hpp>
#include <ntream/http.hpp>
namespace favorite_check {
inline std::string pageTitle(const std::string& body){
    auto start=body.find("<title>");
    if(start==body.npos)return {};
    start+=7;
    const auto end=body.find("</title>",start);
    if(end==body.npos||end-start>768)return {};
    auto text=body.substr(start,end-start);
    if(text.find_first_of("<>\r\n")!=text.npos)return {};
    return text;
}
inline std::string version(const std::string& text){
    std::string found;
    for(std::size_t i=0;i+1<text.size();++i){
        if((text[i]!='v'&&text[i]!='V')||text[i+1]<'0'||text[i+1]>'9')continue;
        if(i&&std::isalnum(static_cast<unsigned char>(text[i-1])))continue;
        auto end=text.find_first_not_of("0123456789.",i+1);
        auto v=text.substr(i+1,end-i-1);
        if(!library_status::VersionNumber(v).valid&&!library_status::revision("v"+v))continue;
        if(!found.empty()&&found!=v)return {};
        found=v;
    }
    return found;
}
inline std::string compare(const ntream::GameListing& item,const std::string& title){
    const auto prior=version(item.version+" "+item.title),latest=version(title);
    std::string result;
    if(!prior.empty()&&!latest.empty()&&prior!=latest){
        library_status::VersionNumber a(prior),b(latest);
        auto av=library_status::revision("v"+prior),bv=library_status::revision("v"+latest);
        if((a.valid&&b.valid&&b.parts>a.parts)||(av&&bv>av))result="新版本 v"+latest;
        else result="版本标注变化";
    }
    auto count=[](const std::string& name){
        for(auto& tag:ntream::libraryCaption(name,"").tags)
            if(tag.size()>4&&tag.substr(tag.size()-4)==" DLC")return std::atoi(tag.c_str());
        return -1;
    };
    int before=count(item.title),now=count(title);
    if(before>=0&&now>before)result+=" 新增 "+std::to_string(now-before)+" DLC";
    if(result.empty())result=latest.empty()?"未识别版本":"页面 v"+latest;
    return result;
}
#if defined(__SWITCH__) || defined(R_SUCCEEDED)
struct Worker {
    std::vector<ntream::GameListing> entries;
    std::vector<std::string> results;
    Thread thread{};
    std::atomic<bool> done{false},cancel{false};
    std::atomic<unsigned> completed{0};
    bool active=false;
    static void run(void* ptr){
        auto& job=*static_cast<Worker*>(ptr);
        try{
            for(const auto& item:job.entries){
                if(job.cancel.load())break;
                auto response=ntream::httpsGet(item.pageUrl,{},4*1024*1024,false,&job.cancel);
                if(job.cancel.load())break;
                std::string result="页面暂不可用";
                if(response.ok()){
                    auto title=pageTitle(response.body);
                    auto detail=ntream::parseSiteDetail(item,response.body);
                    result=title.empty()?"页面版本未知":compare(item,title);
                    result+=detail.links.empty()&&detail.resourceImages.empty()?" · 资源待核实":" · 有资源入口";
                }
                job.results.push_back(result+" · "+item.title);
                ++job.completed;
                svcSleepThread(250000000);
            }
        }catch(...){job.results.push_back("检查中断");}
        job.done.store(true,std::memory_order_release);
    }
    bool start(const std::vector<ntream::GameResult>& games){
        if(active)return false;
        entries.clear();results.clear();completed=0;done=false;cancel=false;
        for(const auto& g:games)for(const auto& item:g.listings)
            if(ntream::supportsSiteDetail(item))entries.push_back(item);
        if(entries.empty()||R_FAILED(threadCreate(&thread,run,this,nullptr,384*1024,0x2c,-2)))return false;
        if(R_FAILED(threadStart(&thread))){threadClose(&thread);return false;}
        return active=true;
    }
    void join(){
        if(!active)return;
        threadWaitForExit(&thread);threadClose(&thread);active=false;
    }
};
#endif
}
