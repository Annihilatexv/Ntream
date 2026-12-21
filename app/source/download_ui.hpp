#pragma once
#include "ui.hpp"
#include "cloud_ui.hpp"
#include <ntream/download.hpp>
#include <algorithm>
#include <chrono>
#include <dirent.h>
#include <sys/stat.h>
#include <memory>
#include <vector>
#include <string>
#include <set>
#include <cerrno>
#include <ntream/cloud.hpp>

class DownloadCenter {
    using Clock = std::chrono::steady_clock;
    enum class State { Waiting, Running, Complete, Failed, Cancelled };
    struct Task {
        std::string url, name, error, session;
        ntream::CloudEntry cloudFile;
        std::uint64_t accountEpoch=0;
        bool fromCloud=false;
        std::atomic<bool> authorizing{false};
        ntream::DownloadProgress progress;
        ntream::DownloadResult result;
        std::atomic<bool> done{false};
        State state = State::Waiting;
        Clock::time_point started{};
    };
    struct Entry { std::string name; std::uint64_t bytes; bool directory; };
    static constexpr const char* root = "sdmc:/downloads";
    std::vector<std::unique_ptr<Task>> tasks;
    std::vector<Entry> entries;
    std::string folder = root, notice;
    std::size_t taskSelected = 0, fileSelected = 0;
    bool visible = false, taskPage = false, sortSize = false, ready = false;
    CloudBrowser cloud;
    bool cloudPage = true, returnToCloud = false, taskDetails = false;
    Task* running = nullptr;
    Thread worker{};
    Clock::time_point lastPaint{};
    static void run(void* opaque) {
        auto& t = *static_cast<Task*>(opaque);
        try {
            if(t.fromCloud){
                t.progress.total.store(t.cloudFile.bytes);
                auto grant=ntream::requestQuarkDownload(t.session,t.cloudFile,&t.progress.cancel);
                t.authorizing.store(false);
                if(!grant.ok())t.result.error=grant.error;
                else t.result=ntream::downloadAuthorizedHttps(grant.url,root,t.name,t.progress,grant.session,t.cloudFile.bytes);
                for(std::size_t i=0;i<grant.session.size();++i)static_cast<volatile char*>(&grant.session[0])[i]=0;
            }else t.result=ntream::downloadHttps(t.url,root,t.name,t.progress);
        }catch(...){t.result.error="Download worker failed";}
        for(std::size_t i=0;i<t.session.size();++i)static_cast<volatile char*>(&t.session[0])[i]=0;
        t.session.clear();t.authorizing.store(false);
        t.done.store(true,std::memory_order_release);
    }
    static std::string bytes(std::uint64_t n) {
        if (n >= 1024ULL*1024*1024) return std::to_string(n/(1024ULL*1024))+" MiB";
        if (n >= 1024ULL*1024) return std::to_string(n/(1024ULL*1024))+" MiB";
        if (n >= 1024) return std::to_string(n/1024)+" KiB";
        return std::to_string(n)+" B";
    }
    static const char* stateText(State state) {
        switch (state) {
            case State::Waiting: return "等待中";
            case State::Running: return "下载中";
            case State::Complete: return "已完成";
            case State::Failed: return "失败";
            default: return "已取消";
        }
    }
    static std::string keyboard(const char* prompt,std::size_t max) {
        SwkbdConfig config;
        if (R_FAILED(swkbdCreate(&config,0))) return {};
        swkbdConfigMakePresetDefault(&config);
        swkbdConfigSetGuideText(&config,prompt);
        swkbdConfigSetStringLenMax(&config,static_cast<u32>(max));
        char value[2049]{};
        auto rc = swkbdShow(&config,value,sizeof(value));
        swkbdClose(&config);
        std::string result = R_SUCCEEDED(rc) ? value : "";
        for (volatile char* p=value;p<value+sizeof(value);++p) *p=0;
        return result;
    }
    void refresh() {
        entries.clear();
        DIR* dir = opendir(folder.c_str());
        if (!dir) { notice="无法读取本地目录"; fileSelected=0; return; }
        while (entries.size()<256) {
            auto* e = readdir(dir);
            if (!e) break;
            std::string name=e->d_name;
            if (name=="." || name==".." || name.find('/')!=std::string::npos ||
                name.find('\\')!=std::string::npos ||
                (name.size()>=12 && name.compare(name.size()-12,12,".ntream.part")==0)) continue;
            struct stat info{};
            if (stat((folder+"/"+name).c_str(),&info)!=0 ||
                (!S_ISREG(info.st_mode) && !S_ISDIR(info.st_mode))) continue;
            entries.push_back({name,static_cast<std::uint64_t>(std::max<off_t>(0,info.st_size)),S_ISDIR(info.st_mode)});
        }
        closedir(dir);
        std::sort(entries.begin(),entries.end(),[&](const Entry& a,const Entry& b) {
            if (a.directory!=b.directory) return a.directory;
            if (sortSize && !a.directory && a.bytes!=b.bytes) return a.bytes>b.bytes;
            return a.name<b.name;
        });
        if (fileSelected>=entries.size()) fileSelected=entries.empty()?0:entries.size()-1;
        if (entries.size()==256) notice="目录最多显示 256 项";
    }
    void add() {
        if (!ready) { notice="网络未初始化"; return; }
        if (tasks.size()>=32) { notice="任务上限 32，X 清理已结束任务"; return; }
        auto url=keyboard("Authorized direct HTTPS file URL",2048);
        if (url.empty()) return;
        if (!ntream::validDownloadUrl(url)) { notice="仅支持 HTTPS 直链，不支持分享页或带用户信息的 URL"; return; }
        auto name=keyboard("Filename including extension",128);
        if (name.empty()) return;
        if (!ntream::validDownloadName(name)) { notice="文件名不符合 SD 卡规则"; return; }
        auto t=std::make_unique<Task>();
        t->url=std::move(url);t->name=std::move(name);
        tasks.push_back(std::move(t));
        taskPage=true;taskSelected=tasks.size()-1;notice="已加入队列";
    }
    static std::string foldName(std::string value) {
        for(char& c:value)if(c>='A'&&c<='Z')c=static_cast<char>(c+32);
        return value;
    }
    bool enqueueCloud(const std::vector<ntream::CloudEntry>& files,std::uint64_t epoch,std::string& message) {
        if(!ready||files.empty()||epoch!=cloud.accountGeneration()){message="网盘未连接";return false;}
        if(files.size()>32-tasks.size()){message="任务上限 32，请先清理已结束任务";return false;}
        std::set<std::string> names;
        for(const auto& t:tasks)if(t->state==State::Waiting||t->state==State::Running)names.insert(foldName(t->name));
        for(const auto& e:files){
            if(e.directory||!ntream::validCloudId(e.id)||!ntream::validDownloadName(e.name)){
                message="所选文件名不符合 SD 卡规则或不是文件";return false;
            }
            if(e.bytes>ntream::MaxDownloadBytes){message="所选文件超过 4 GiB-1；本版暂不支持分片";return false;}
            if(!names.insert(foldName(e.name)).second){message="存在同名下载任务，请取消重复选择";return false;}
            struct stat st{};
            if(stat((std::string(root)+"/"+e.name).c_str(),&st)==0||errno!=ENOENT){
                message="目标文件已存在或无法访问，不会覆盖";return false;
            }
        }
        const auto first=tasks.size();
        for(const auto& e:files){
            auto t=std::make_unique<Task>();t->fromCloud=true;t->cloudFile=e;t->name=e.name;
            t->accountEpoch=epoch;t->progress.total.store(e.bytes);tasks.push_back(std::move(t));
        }
        taskSelected=first;cloudPage=false;taskPage=true;returnToCloud=true;taskDetails=false;
        notice="已加入 "+std::to_string(files.size())+" 个下载任务";
        message=notice;
        return true;
    }
    void cancelOrRemove() {
        if (tasks.empty()) return;
        auto& t=*tasks[taskSelected];
        if (t.state==State::Running) {t.progress.cancel.store(true);notice="正在取消…";}
        else if (t.state==State::Waiting) {t.state=State::Cancelled;notice="任务已取消";}
        else {
            tasks.erase(tasks.begin()+taskSelected);
            if (taskSelected>=tasks.size()) taskSelected=tasks.empty()?0:tasks.size()-1;
        }
    }
    void retry() {
        if (tasks.empty()) return;
        auto& t=*tasks[taskSelected];
        if (t.state!=State::Failed && t.state!=State::Cancelled) return;
        if(t.fromCloud&&t.accountEpoch!=cloud.accountGeneration()){notice="账号会话已切换，请从网盘重新添加文件";return;}
        t.progress.cancel.store(false);t.progress.received.store(0);t.progress.total.store(t.fromCloud?t.cloudFile.bytes:0);
        t.done.store(false);t.error.clear();t.state=State::Waiting;notice="已重新排队（从头下载）";
    }
public:
    explicit DownloadCenter(bool networkReady):ready(networkReady) {
        mkdir("sdmc:/switch",0777);mkdir("sdmc:/switch/Ntream",0777);mkdir(root,0777);
    }
    bool open() const { return visible; }
    void show(bool tasksTab) { visible=true;taskPage=tasksTab;cloudPage=!tasksTab;returnToCloud=false;taskDetails=false;notice.clear();if(cloudPage&&ready)cloud.show(); }
    // Always call, even while showing the game browser.
    bool tick() {
        bool changed=cloud.tick();
        if(running&&running->fromCloud&&running->accountEpoch!=cloud.accountGeneration())running->progress.cancel.store(true);
        if (running && running->done.load(std::memory_order_acquire)) {
            threadWaitForExit(&worker);threadClose(&worker);
            running->error=running->result.error;
            running->state=running->result.ok()?State::Complete:
                running->result.error=="Download cancelled"?State::Cancelled:State::Failed;
            if (running->state==State::Complete) running->url.clear();
            running=nullptr;
            if (visible && !taskPage && !cloudPage) refresh();
            changed=true;
        }
        if (!running && ready) {
            for (auto& t:tasks) if (t->state==State::Waiting) {
                if(t->fromCloud){
                    t->session=cloud.sessionFor(t->accountEpoch);
                    if(t->session.empty()){t->state=State::Failed;t->error="网盘会话已失效，请重新添加";changed=true;break;}
                    t->authorizing.store(true);
                }
                t->done.store(false);t->started=Clock::now();
                if (R_SUCCEEDED(threadCreate(&worker,run,t.get(),nullptr,256*1024,0x2c,-2))) {
                    if (R_SUCCEEDED(threadStart(&worker))) {running=t.get();t->state=State::Running;}
                    else threadClose(&worker);
                }
                if (!running) {t->state=State::Failed;t->error="无法启动下载任务";t->authorizing.store(false);
                    for(std::size_t i=0;i<t->session.size();++i)static_cast<volatile char*>(&t->session[0])[i]=0;
                    t->session.clear();}
                changed=true;break;
            }
        }
        if (running && visible && Clock::now()-lastPaint>=std::chrono::milliseconds(250)) changed=true;
        return changed;
    }
    void stop() {
        if (running) {
            running->progress.cancel.store(true);
            threadWaitForExit(&worker);threadClose(&worker);running=nullptr;
        }
        cloud.stop();
    }
    void input(u64 buttons,bool touched,int x,int y) {
        if(taskDetails){
            if((buttons&(HidNpadButton_B|HidNpadButton_A))||
               (touched&&(x<420||x>1150||y<150||y>580||y>=510)))taskDetails=false;
            return;
        }
        if(cloudPage&&cloud.modalOpen()){
            cloud.input(buttons,touched,x,y,[&](const auto& files,auto epoch,auto& message){
                return enqueueCloud(files,epoch,message);
            });return;
        }
        if (buttons & HidNpadButton_StickR) {visible=false;return;}
        auto selectTab=[&](int tab){
            cloudPage=tab==0;taskPage=tab==1;returnToCloud=false;taskDetails=false;
            if(cloudPage&&ready)cloud.show();
            if(tab==2)refresh();
        };
        if(touched && x<246){
            if(y>=140 && y<258){visible=false;return;}
            if(y>=272 && y<324){selectTab(0);return;}
            if(y>=338 && y<390){selectTab(1);return;}
            if(y>=404 && y<456){selectTab(2);return;}
        }
        if(buttons & (HidNpadButton_L|HidNpadButton_R)){
            int tab=cloudPage?0:taskPage?1:2;
            selectTab((tab+((buttons&HidNpadButton_L)?2:1))%3);return;
        }
        if(cloudPage){
            if(!cloud.input(buttons,touched,x,y,[&](const auto& files,auto epoch,auto& message){
                return enqueueCloud(files,epoch,message);
            }))visible=false;
            return;
        }
        if (touched) {
            if (x<246) {
                if (y>=140 && y<258) { visible=false;return; }
                if (y>=272 && y<324) {taskPage=false;refresh();}
                if (y>=338 && y<390) taskPage=true;
            } else if (y>=116 && y<160 && x>=985) buttons|=HidNpadButton_Minus;
            else if (y>=184 && y<624) {
                const auto row=static_cast<std::size_t>((y-184)/55);
                auto& selected=taskPage?taskSelected:fileSelected;
                const auto count=taskPage?tasks.size():entries.size();
                auto i=selected/8*8+row;
                if (i<count) {selected=i;buttons|=HidNpadButton_A;}
            } else if (y>=674) {
                if (x<520) buttons|=HidNpadButton_B;
                else if (x<850) buttons|=HidNpadButton_Y;
                else buttons|=taskPage?HidNpadButton_X:HidNpadButton_Minus;
            }
        }
        if (buttons & HidNpadButton_StickR) {visible=false;return;}
        if (buttons & (HidNpadButton_L|HidNpadButton_R)) {taskPage=!taskPage;if(!taskPage)refresh();}
        if (buttons & HidNpadButton_B) {
            if(taskPage&&returnToCloud){taskPage=false;cloudPage=true;returnToCloud=false;notice.clear();}
            else if (!taskPage && folder!=root) {folder.resize(folder.rfind('/'));fileSelected=0;refresh();}
            else visible=false;
            return;
        }
        auto& selected=taskPage?taskSelected:fileSelected;
        const auto count=taskPage?tasks.size():entries.size();
        if ((buttons & HidNpadButton_Up) && selected>0) --selected;
        if ((buttons & HidNpadButton_Down) && selected+1<count) ++selected;
        if (buttons & HidNpadButton_Minus) {add();return;}
        if (taskPage) {
            if (buttons & HidNpadButton_A) {if(tasks.empty())add();else taskDetails=true;}
            else if (buttons & HidNpadButton_X) cancelOrRemove();
            else if (buttons & HidNpadButton_Y) retry();
        } else {
            if (buttons & HidNpadButton_Y) refresh();
            if (buttons & HidNpadButton_X) {sortSize=!sortSize;refresh();}
            if ((buttons & HidNpadButton_A) && !entries.empty() && entries[selected].directory &&
                folder.size()+entries[selected].name.size()<900) {
                folder+="/"+entries[selected].name;fileSelected=0;refresh();
            }
        }
    }
    void draw(SearchUi& ui) {
        lastPaint=Clock::now();
        const auto white=RGBA8_MAXALPHA(236,241,252), muted=RGBA8_MAXALPHA(153,168,193),
            accent=RGBA8_MAXALPHA(85,217,179), panel=RGBA8_MAXALPHA(25,35,53),
            focus=RGBA8_MAXALPHA(36,91,86);
        ui.begin();
        ui.rect(0,0,246,720,RGBA8_MAXALPHA(20,28,44));
        ui.text(28,26,"Ntream",34,white,210);
        ui.text(30,72,"v0.0.41 / 文件管理",18,muted,210);
        const char* labels[]={"游戏源","聚合搜索","我的网盘","下载任务","本地文件"};
        for (int i=0;i<5;++i) {
            const bool active=i==(cloudPage?2:taskPage?3:4);
            if(active)ui.rect(18,140+i*66,210,52,focus);
            ui.text(36,150+i*66,labels[i],24,active?accent:muted,190);
        }
        ui.text(28,606,"+ 退出",18,muted,210);
        if(cloudPage){cloud.draw(ui);ui.end();return;}
        ui.text(280,26,taskPage?"下载任务":"本地文件",32,white,940);
        ui.text(280,76,taskPage?"应用内后台下载 / 单任务队列":"SD 卡下载目录",20,muted,940);
        ui.rect(274,116,970,44,panel);
        ui.text(286,124,taskPage?"任务 "+std::to_string(tasks.size())+"/32":folder,19,white,690);
        ui.rect(985,116,259,44,focus);
        ui.text(998,124,"- 新建 HTTPS 下载",20,accent,240);
        if (taskPage) {
            const auto base=taskSelected/8*8;
            for(std::size_t i=base;i<std::min(base+8,tasks.size());++i) {
                const auto& t=*tasks[i];const int y=184+static_cast<int>(i-base)*55;
                ui.rect(274,y,970,51,i==taskSelected?focus:panel);
                ui.text(286,y+2,(t.fromCloud?"[夸克] ":"")+t.name,20,white,450);
                const auto received=t.progress.received.load(), total=t.progress.total.load();
                auto status=std::string(t.authorizing.load()?"获取授权":stateText(t.state))+"  "+bytes(received);
                if (total) status+=" / "+bytes(total);
                if (t.state==State::Running) {
                    auto elapsed=std::max<long long>(1,std::chrono::duration_cast<std::chrono::seconds>(Clock::now()-t.started).count());
                    const auto rate=received/static_cast<std::uint64_t>(elapsed);
                    status+="  "+bytes(rate)+"/s";
                    if(rate&&total>received)status+="  剩 "+std::to_string((total-received)/rate)+"s";
                }
                ui.text(748,y+2,status,17,muted,480);
                const auto percent=t.state==State::Complete?100:total?static_cast<int>(std::min(100.0,100.0*received/total)):0;
                ui.rect(286,y+30,432,5,RGBA8_MAXALPHA(64,76,95));
                if(percent)ui.rect(286,y+30,432*percent/100,5,accent);
                ui.text(748,y+28,t.error,15,muted,480);
            }
            if(tasks.empty())ui.text(300,285,"暂无任务。从我的网盘选择文件，或按 - 添加 HTTPS 直链。",23,muted,920);
        } else {
            ui.text(286,164,"本地已下载文件",16,muted,720);
            const auto base=fileSelected/8*8;
            for(std::size_t i=base;i<std::min(base+8,entries.size());++i) {
                const auto& e=entries[i];const int y=184+static_cast<int>(i-base)*55;
                ui.rect(274,y,970,51,i==fileSelected?focus:panel);
                ui.text(286,y+12,(e.directory?"[目录]  ":"[文件]  ")+e.name,20,white,710);
                ui.text(1030,y+12,e.directory?"文件夹":bytes(e.bytes),19,muted,200);
            }
            if(entries.empty())ui.text(300,285,"本地下载目录为空",23,muted,920);
        }
        ui.text(280,650,notice,16,muted,950);
        ui.text(280,684,taskPage?"B 返回   L/R 切换   A 详情   Y 重试   X 取消/清除   - 新建":
            "B 返回   L/R 切换   A 进入目录   Y 刷新   X 排序   - 下载",17,muted,950);
        if(taskPage&&taskDetails&&taskSelected<tasks.size()){
            const auto& t=*tasks[taskSelected];
            ui.rect(400,130,770,470,RGBA8_MAXALPHA(12,20,33));
            ui.rect(420,150,730,430,panel);
            ui.text(444,168,"下载详情",30,white,680);
            ui.text(444,222,t.name,22,white,680);
            ui.text(444,270,std::string("状态：")+(t.authorizing.load()?"获取授权":stateText(t.state)),20,accent,680);
            ui.text(444,310,"进度："+bytes(t.progress.received.load())+" / "+bytes(t.progress.total.load()),20,muted,680);
            ui.text(444,350,"保存位置：SD:/downloads/",20,muted,680);
            if(!t.error.empty()){
                ui.text(444,392,t.error,19,RGBA8_MAXALPHA(245,174,113),680);
                if(t.error.find("23018")!=std::string::npos)
                    ui.text(444,434,"请先测试较小文件，核对夸克下载权限。",18,muted,680);
            }
            ui.rect(444,510,680,48,focus);ui.text(466,521,"A / B 返回",22,accent,640);
        }
        ui.end();
    }
};
