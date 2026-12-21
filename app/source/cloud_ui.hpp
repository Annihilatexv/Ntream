#pragma once
#include "ui.hpp"
#include <ntream/cloud.hpp>
#include <algorithm>
#include <fstream>
#include <memory>
#include <utility>

class CloudBrowser {
    struct Crumb { std::string id,name; };
    struct Job {
        std::string cookie,id;
        unsigned page=1;
        std::atomic<bool> cancel{false},done{false};
        ntream::CloudPage result;
    };
    std::vector<Crumb> path{{"0","根目录"}};
    std::vector<ntream::CloudEntry> entries;
    std::string cookie,notice="请先导入本人账号的会话文件";
    std::unique_ptr<Job> job;
    Thread worker{};
    bool connected=false,hasNext=false,loaded=false;
    unsigned page=1;
    std::size_t selected=0;
    static void erase(std::string& s) {
        for (volatile char* p=s.empty()?nullptr:&s[0];p && p!=&s[0]+s.size();++p) *p=0;
        s.clear();
    }
    static void work(void* opaque) {
        auto& j=*static_cast<Job*>(opaque);
        try { j.result=ntream::listQuarkFolder(j.cookie,j.id,j.page,&j.cancel); }
        catch (...) {j.result.error="Directory worker failed";}
        erase(j.cookie);
        j.done.store(true,std::memory_order_release);
    }
    void reset() {path={{"0","根目录"}};page=1;entries.clear();selected=0;loaded=false;hasNext=false;}
    void request() {
        if(job)return;
        if(cookie.empty()){notice="未导入会话";return;}
        entries.clear();selected=0;loaded=false;hasNext=false;
        auto next=std::make_unique<Job>();
        next->cookie=cookie;next->id=path.back().id;next->page=page;
        if(R_FAILED(threadCreate(&worker,work,next.get(),nullptr,256*1024,0x2c,-2))){
            erase(next->cookie);notice="无法启动目录请求";return;
        }
        if(R_FAILED(threadStart(&worker))){threadClose(&worker);erase(next->cookie);notice="无法启动目录请求";return;}
        job=std::move(next);notice="正在请求远程目录…";
    }
    void import() {
        if(job){notice="请先取消当前请求";return;}
        std::ifstream file("sdmc:/switch/Ntream/quark-cookie.txt",std::ios::binary);
        if(!file){notice="未找到 SD:/switch/Ntream/quark-cookie.txt";return;}
        char buf[8193]{};
        file.read(buf,sizeof(buf));
        const auto n=file.gcount();
        std::string value(buf,static_cast<std::size_t>(n));
        for(volatile char* p=buf;p!=buf+sizeof(buf);++p)*p=0;
        if(n<=8192 && !file.bad()){
            while(!value.empty() && (value.back()=='\r'||value.back()=='\n'||value.back()==' '))value.pop_back();
            if(ntream::validCloudCookie(value)){
                erase(cookie);cookie.swap(value);erase(value);connected=false;reset();request();return;
            }
        }
        erase(value);notice="会话文件格式无效（仅一行 Cookie，最大 8192 字节）";
    }
    void logout() {
        if(job)job->cancel.store(true);
        erase(cookie);connected=false;reset();notice="已清除内存会话；SD 导入文件请自行删除";
    }
    static std::string sizeText(std::uint64_t n) {
        if(n>=1024ULL*1024*1024)return std::to_string(n/(1024ULL*1024))+" MiB";
        if(n>=1024ULL*1024)return std::to_string(n/(1024ULL*1024))+" MiB";
        if(n>=1024)return std::to_string(n/1024)+" KiB";
        return std::to_string(n)+" B";
    }
public:
    bool tick() {
        if(!job || !job->done.load(std::memory_order_acquire))return false;
        threadWaitForExit(&worker);threadClose(&worker);
        if(!job->cancel.load()){
            auto& result=job->result;
            if(result.ok()){
                entries=std::move(result.entries);hasNext=result.hasNext;connected=true;loaded=true;
                notice=page==ntream::CloudMaxPage?"已到本版分页上限": "远程目录已读取";
            }else{
                if(result.authRejected){erase(cookie);connected=false;reset();}
                notice=result.error;
            }
        }
        job.reset();return true;
    }
    void stop() {
        if(job){job->cancel.store(true);threadWaitForExit(&worker);threadClose(&worker);job.reset();}
        erase(cookie);
    }
    // False means the user pressed Back at the root and wants to leave the file center.
    bool input(u64 buttons,bool touched,int x,int y) {
        if(touched){
            if(y>=116 && y<160 && x>=985)buttons|=HidNpadButton_X;
            else if(y>=184 && y<624 && loaded){
                const auto i=selected/8*8+static_cast<std::size_t>((y-184)/55);
                if(i<entries.size()){selected=i;buttons|=HidNpadButton_A;}
            }else if(y>=674){
                if(x<470)buttons|=HidNpadButton_B;
                else if(x<670)buttons|=HidNpadButton_Y;
                else if(x<845)buttons|=HidNpadButton_ZL;
                else if(x<1020)buttons|=HidNpadButton_ZR;
                else buttons|=HidNpadButton_Minus;
            }
        }
        if(buttons&HidNpadButton_Minus){logout();return true;}
        if(buttons&HidNpadButton_B){
            if(job){job->cancel.store(true);notice="正在取消请求；取消后可刷新";return true;}
            if(path.size()>1){path.pop_back();page=1;request();return true;}
            return false;
        }
        if(buttons&HidNpadButton_X){import();return true;}
        if(job)return true;
        if(buttons&HidNpadButton_Y){request();return true;}
        if((buttons&HidNpadButton_ZL) && page>1){--page;request();return true;}
        if((buttons&HidNpadButton_ZR) && hasNext){++page;request();return true;}
        if((buttons&HidNpadButton_Up) && selected>0)--selected;
        if((buttons&HidNpadButton_Down) && selected+1<entries.size())++selected;
        if((buttons&HidNpadButton_A) && selected<entries.size()){
            const auto& e=entries[selected];
            if(e.directory && path.size()<32){path.push_back({e.id,e.name});page=1;request();}
            else notice=e.directory?"目录层级已达上限":"网盘文件下载尚未接入";
        }
        return true;
    }
    void draw(SearchUi& ui) {
        const auto white=RGBA8_MAXALPHA(236,241,252),muted=RGBA8_MAXALPHA(153,168,193),
            accent=RGBA8_MAXALPHA(85,217,179),panel=RGBA8_MAXALPHA(25,35,53),focus=RGBA8_MAXALPHA(36,91,86);
        ui.text(280,26,"我的网盘 / 夸克",32,white,940);
        ui.text(280,76,job?"正在验证会话或读取目录":connected?"已通过远程目录验证（本次会话）":
            "未连接 · 扫码接口尚未验证",20,connected?accent:muted,940);
        std::string breadcrumb;
        for(const auto& p:path){if(!breadcrumb.empty())breadcrumb+=" / ";breadcrumb+=p.name;}
        ui.rect(274,116,970,44,panel);ui.text(286,124,breadcrumb,19,white,690);
        ui.rect(985,116,259,44,focus);ui.text(998,124,"X 导入会话",20,accent,240);
        ui.text(286,164,"远程目录  ·  第 "+std::to_string(page)+" 页  ·  "+std::to_string(entries.size())+" 项",16,muted,910);
        const auto base=selected/8*8;
        for(std::size_t i=base;i<std::min(base+8,entries.size());++i){
            const auto& e=entries[i];const int y=184+static_cast<int>(i-base)*55;
            ui.rect(274,y,970,51,i==selected?focus:panel);
            ui.text(286,y+12,(e.directory?"[目录]  ":"[文件]  ")+e.name,20,white,710);
            ui.text(1030,y+12,e.directory?"文件夹":sizeText(e.bytes),19,muted,200);
        }
        if(entries.empty()){
            ui.text(300,280,job?"正在加载…":loaded?"当前目录为空":cookie.empty()?"导入自己的夸克账号会话":"尚未取得目录",24,muted,910);
            if(cookie.empty() && !job){
                ui.text(300,325,"SD:/switch/Ntream/quark-cookie.txt",20,muted,910);
                ui.text(300,360,"仅在本机导入；不要上传或分享该文件。",19,muted,910);
            }
        }
        ui.text(280,650,notice,16,muted,950);
        ui.text(280,684,"B 返回    Y 刷新    ZL 上页    ZR 下页    - 退出账号",17,muted,950);
    }
};
