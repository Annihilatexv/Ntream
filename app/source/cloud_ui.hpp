#pragma once
#include "ui.hpp"
#include <ntream/cloud.hpp>
#include <ntream/cloud_auth.hpp>
#include <qrcodegen/qrcodegen.hpp>
#include <algorithm>
#include <fstream>
#include <memory>
#include <utility>
#include <set>
#include <functional>
#include <ntream/download.hpp>
#include <cstdio>
#include <cerrno>
#include <unistd.h>
#include <fcntl.h>

class CloudBrowser {
    struct Crumb { std::string id,name; };
    struct Job {
        std::string session,id,error;
        unsigned page=1;
        bool login=false;
        std::atomic<bool> cancel{false},done{false},qrReady{false};
        std::unique_ptr<qrcodegen::QrCode> qr;
        ntream::CloudPage result;
    };
    static constexpr const char* sessionFile="sdmc:/switch/Ntream/quark-session.dat";
    static constexpr const char* tempFile="sdmc:/switch/Ntream/quark-session.tmp";
    std::vector<Crumb> path{{"0","根目录"}};
    std::vector<ntream::CloudEntry> entries;
    std::string session,notice="按 X 使用夸克 App 扫码登录";
    std::unique_ptr<Job> job;
    Thread worker{};
    bool connected=false,hasNext=false,loaded=false,opened=false,qrDrawn=false;
    unsigned page=1;
    std::size_t selected=0;
    std::uint64_t generation=1;
    std::set<std::string> marked;
    static void erase(std::string& s) {
        for(std::size_t i=0;i<s.size();++i)static_cast<volatile char*>(&s[0])[i]=0;
        s.clear();
    }
    static bool removeFile(const char* file) {
        return std::remove(file)==0||errno==ENOENT;
    }
    static bool removeSession() {
        const bool a=removeFile(sessionFile),b=removeFile(tempFile);return a&&b;
    }
    static bool saveSession(const std::string& value) {
        if(!ntream::validQuarkSession(value)||!removeFile(tempFile))return false;
        const int fd=::open(tempFile,O_WRONLY|O_CREAT|O_EXCL,0600);
        if(fd<0)return false;
        std::size_t pos=0;bool ok=true;
        while(pos<value.size()){
            const auto n=::write(fd,value.data()+pos,value.size()-pos);
            if(n<=0){ok=false;break;}pos+=static_cast<std::size_t>(n);
        }
        if(::close(fd)!=0)ok=false;
        if(ok&&removeFile(sessionFile)&&std::rename(tempFile,sessionFile)==0)return true;
        removeFile(tempFile);return false;
    }
    void loadSession() {
        std::ifstream file(sessionFile,std::ios::binary);
        if(!file)return;
        std::string value(32769,'\0');
        file.read(&value[0],static_cast<std::streamsize>(value.size()));
        value.resize(static_cast<std::size_t>(file.gcount()));
        if(!file.bad()&&ntream::validQuarkSession(value))session.swap(value);
        else {removeSession();notice="已保存会话无效，请扫码";}
        erase(value);
    }
    static void work(void* opaque) {
        auto& j=*static_cast<Job*>(opaque);
        try {
            if(j.login){
                auto login=ntream::quarkQrLogin(j.cancel,[&](const std::string& url){
                    j.qr=std::make_unique<qrcodegen::QrCode>(qrcodegen::QrCode::encodeText(url.c_str(),qrcodegen::QrCode::Ecc::MEDIUM));
                    j.qrReady.store(true,std::memory_order_release);
                });
                if(login.ok()&&!j.cancel.load()){
                    j.session=std::move(login.session);
                    j.result=ntream::listQuarkFolder(j.session,"0",1,&j.cancel);
                    if(!j.result.ok())j.error="扫码后目录验证失败："+j.result.error;
                }else j.error=login.error.empty()?"登录已取消":login.error;
                erase(login.session);
            }else{
                j.result=ntream::listQuarkFolder(j.session,j.id,j.page,&j.cancel);
                erase(j.session);
            }
        }catch(...){j.error="网盘后台任务失败";}
        j.done.store(true,std::memory_order_release);
    }
    void reset(){marked.clear();path={{"0","根目录"}};page=1;entries.clear();selected=0;loaded=false;hasNext=false;}
    void start(bool login) {
        if(job)return;
        if(!login&&session.empty()){notice="请先扫码登录";return;}
        entries.clear();marked.clear();selected=0;loaded=false;hasNext=false;
        auto next=std::make_unique<Job>();
        next->login=login;
        if(!login)next->session=session;
        next->id=path.back().id;next->page=page;
        if(R_FAILED(threadCreate(&worker,work,next.get(),nullptr,384*1024,0x2c,-2))){
            erase(next->session);notice="无法启动网盘任务";return;
        }
        if(R_FAILED(threadStart(&worker))){threadClose(&worker);erase(next->session);notice="无法启动网盘任务";return;}
        job=std::move(next);qrDrawn=false;notice=login?"正在获取登录二维码…":"正在请求远程目录…";
    }
    void request(){start(false);}
    void login() {
        if(job){notice="请先取消当前请求";return;}
        ++generation;erase(session);connected=false;reset();
        if(!removeSession()){notice="无法清除旧会话，请检查 SD 卡";return;}
        start(true);
    }
    void logout() {
        if(job)job->cancel.store(true);
        ++generation;erase(session);connected=false;reset();
        notice=removeSession()?"已退出账号；按 X 重新扫码":"已清除内存会话，但 SD 会话删除失败";
    }
    static std::string sizeText(std::uint64_t n) {
        if(n>=1024ULL*1024)return std::to_string(n/(1024ULL*1024))+" MiB";
        if(n>=1024)return std::to_string(n/1024)+" KiB";
        return std::to_string(n)+" B";
    }
public:
    std::uint64_t accountGeneration() const { return generation; }
    std::string sessionFor(std::uint64_t epoch) const { return connected&&epoch==generation?session:std::string{}; }
    void show() {
        if(opened)return;
        opened=true;loadSession();
        if(!session.empty())request();else start(true);
    }
    bool tick() {
        if(!job)return false;
        if(!job->done.load(std::memory_order_acquire)){
            if(!qrDrawn&&job->qrReady.load(std::memory_order_acquire)){qrDrawn=true;return true;}
            return false;
        }
        threadWaitForExit(&worker);threadClose(&worker);
        if(!job->cancel.load()){
            auto& result=job->result;
            if(job->error.empty()&&result.ok()){
                if(job->login)session.swap(job->session);
                entries=std::move(result.entries);hasNext=result.hasNext;connected=true;loaded=true;
                notice=page==ntream::CloudMaxPage?"已到本版分页上限":"远程目录已读取";
                if(job->login&&!saveSession(session))notice="登录成功，但会话未能保存；本次仍可使用";
            }else{
                if(result.authRejected||job->login){
                    ++generation;erase(session);connected=false;reset();
                    if(!removeSession()){notice="会话失效且本地删除失败";erase(job->session);job.reset();return true;}
                }
                notice=job->error.empty()?result.error:job->error;
            }
        }
        erase(job->session);job.reset();return true;
    }
    void stop() {
        if(job){job->cancel.store(true);threadWaitForExit(&worker);threadClose(&worker);erase(job->session);job.reset();}
        erase(session);
    }
    using Enqueue=std::function<bool(const std::vector<ntream::CloudEntry>&,std::uint64_t,std::string&)>;
    bool input(u64 buttons,bool touched,int x,int y,const Enqueue& enqueue) {
        bool submit=false;
        if(touched){
            if(y>=116&&y<160&&x>=985){if(connected&&loaded&&!job)submit=true;else buttons|=HidNpadButton_X;}
            else if(y>=184&&y<624&&loaded){
                auto i=selected/8*8+static_cast<std::size_t>((y-184)/55);
                if(i<entries.size()){selected=i;if(entries[i].directory&&marked.empty())buttons|=HidNpadButton_A;
                    else if(!entries[i].directory&&x<345)buttons|=HidNpadButton_X;}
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
            if(job){job->cancel.store(true);notice="正在取消；按 X 可重新扫码";return true;}
            if(path.size()>1){path.pop_back();page=1;request();return true;}
            return false;
        }
        if(buttons&HidNpadButton_X){
            if(!connected){login();return true;}
            if(!job&&loaded&&selected<entries.size()&&!entries[selected].directory){
                const auto& id=entries[selected].id;
                if(!marked.erase(id)){
                    if(marked.size()>=32){notice="最多选择 32 个文件";return true;}
                    marked.insert(id);
                }
                notice="已选择 "+std::to_string(marked.size())+" 个文件；A 或顶部按钮加入下载";
            }
            return true;
        }
        if(job)return true;
        if(buttons&HidNpadButton_Y){if(session.empty())login();else request();return true;}
        if((buttons&HidNpadButton_ZL)&&page>1){--page;request();return true;}
        if((buttons&HidNpadButton_ZR)&&hasNext){++page;request();return true;}
        if((buttons&HidNpadButton_Up)&&selected>0)--selected;
        if((buttons&HidNpadButton_Down)&&selected+1<entries.size())++selected;
        if((submit||(buttons&HidNpadButton_A))&&loaded&&selected<entries.size()){
            const auto& e=entries[selected];
            if(marked.empty()&&e.directory){
                if(!submit&&path.size()<32){path.push_back({e.id,e.name});page=1;request();}
                else notice=submit?"请选择文件，不支持下载整个文件夹":"目录层级已达上限";
            }else{
                std::vector<ntream::CloudEntry> chosen;
                if(marked.empty())chosen.push_back(e);
                else for(const auto& item:entries)if(marked.count(item.id))chosen.push_back(item);
                if(enqueue(chosen,generation,notice))marked.clear();
            }
        }
        return true;
    }
    void draw(SearchUi& ui) {
        const auto white=RGBA8_MAXALPHA(236,241,252),muted=RGBA8_MAXALPHA(153,168,193),
            accent=RGBA8_MAXALPHA(85,217,179),panel=RGBA8_MAXALPHA(25,35,53),focus=RGBA8_MAXALPHA(36,91,86);
        ui.text(280,26,"我的网盘 / 夸克",32,white,940);
        ui.text(280,76,job?(job->login?"扫码登录进行中":"正在验证会话或读取目录"):
            connected?"已通过远程目录验证":"未连接 · 使用夸克 App 扫码",20,connected?accent:muted,940);
        std::string breadcrumb;
        for(const auto& p:path){if(!breadcrumb.empty())breadcrumb+=" / ";breadcrumb+=p.name;}
        ui.rect(274,116,970,44,panel);ui.text(286,124,breadcrumb,19,white,690);
        ui.rect(985,116,259,44,focus);ui.text(998,124,connected&&loaded?"下载所选":"X 扫码登录",20,accent,240);
        if(job&&job->login&&!job->cancel.load()&&job->qrReady.load(std::memory_order_acquire)){
            const auto& qr=*job->qr;const int n=qr.getSize(),scale=std::min(8,352/(n+8));
            const int side=(n+8)*scale,x=440,y=186;
            ui.rect(x,y,side,side,RGBA8_MAXALPHA(255,255,255));
            for(int row=0;row<n;++row)for(int col=0;col<n;++col)
                if(qr.getModule(col,row))ui.rect(x+(col+4)*scale,y+(row+4)*scale,scale,scale,RGBA8_MAXALPHA(0,0,0));
            ui.text(820,230,"打开手机夸克 App",25,white,400);
            ui.text(820,275,"扫描二维码并确认登录",22,accent,400);
            ui.text(820,325,"确认后自动验证网盘目录",19,muted,400);
            ui.text(820,365,"二维码最长有效 5 分钟",19,muted,400);
        }else{
            ui.text(286,164,"远程目录  ·  第 "+std::to_string(page)+" 页  ·  "+std::to_string(entries.size())+" 项  ·  已选 "+std::to_string(marked.size()),16,muted,910);
            const auto base=selected/8*8;
            for(std::size_t i=base;i<std::min(base+8,entries.size());++i){
                const auto& e=entries[i];const int y=184+static_cast<int>(i-base)*55;
                ui.rect(274,y,970,51,i==selected?focus:panel);
                ui.text(286,y+12,(e.directory?"[目录]  ":marked.count(e.id)?"[√]  ":"[ ]  ")+e.name,20,marked.count(e.id)?accent:white,710);
                ui.text(1030,y+12,e.directory?"文件夹":sizeText(e.bytes),19,muted,200);
            }
            if(entries.empty())ui.text(300,280,job?"正在加载…":loaded?"当前目录为空":
                session.empty()?"按 X 使用夸克 App 扫码登录":"尚未取得目录",24,muted,910);
        }
        ui.text(280,650,notice,16,muted,950);
        ui.text(280,684,connected?"B 返回   A 下载/进入   X 多选   Y 刷新   ZL/ZR 翻页   - 退出":"B 返回/取消   X 扫码登录   Y 刷新   - 退出账号",17,muted,950);
    }
};
