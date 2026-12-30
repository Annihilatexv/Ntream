#pragma once
#include "personal.hpp"
#include "save_target.hpp"
#include "nro_install.hpp"
#include "package_inspect.hpp"
#include "ui.hpp"
#include "cover.hpp"
#include <ntream/http.hpp>
#include <ntream/cloud.hpp>
#include <ntream/cloud_auth.hpp>
#include <ntream/share_save.hpp>
#include <qrcodegen/qrcodegen.hpp>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <ctime>
#include <map>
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
    using Enqueue=std::function<bool(const std::vector<ntream::CloudEntry>&,std::uint64_t,std::string&,bool)>;
    struct Crumb { std::string id,name; unsigned returnPage=1; std::size_t returnSelected=0; };
    struct Job {
        int sort=0;
        std::string session,id,error,operation,destination,keyword;
        std::vector<std::string> names;
        unsigned page=1;
        bool login=false,expand=false,expandInstall=true;
        std::vector<ntream::CloudEntry> seeds,expanded;
        std::atomic<bool> cancel{false},done{false},qrReady{false};
        std::unique_ptr<qrcodegen::QrCode> qr;
        ntream::CloudPage result;
    };
    static constexpr const char* sessionFile="sdmc:/switch/Ntream/quark-session.dat";
    static constexpr const char* tempFile="sdmc:/switch/Ntream/quark-session.tmp";
    std::vector<Crumb> path{{"0","根目录"}};
    std::vector<ntream::CloudEntry> entries,originalPage;
    std::string searchTerm,lastQuery;
    int fileFilter=0;
    void filterPage(){
        auto fold=[](std::string s){for(auto& c:s)if(c>='A'&&c<='Z')c+=32;return s;};
        const auto needle=fold(searchTerm);
        entries.clear();
        for(const auto& e:originalPage){
            if(fileFilter==1&&!e.directory)continue;
            if(fileFilter==2&&(e.directory||!ntream::isGamePackageName(e.name)))continue;
            if(fold(e.name).find(needle)!=std::string::npos)entries.push_back(e);
        }
        selected=restoreSelected=0;scrollY=0;orderDates();
    }
    std::string session,notice="按 X 使用夸克 App 扫码登录";
    std::unique_ptr<Job> job;
    Thread worker{};
    bool connected=false,hasNext=false,loaded=false,opened=false,qrDrawn=false;
    bool silentLoading=false;
    bool sessionLoaded=false;
    struct CacheItem { ntream::CloudPage page; std::chrono::steady_clock::time_point saved; };
    std::map<std::string,CacheItem> cache;
    std::string cacheKey(const std::string& id,unsigned p){return std::to_string(sortMode)+":"+id+":"+std::to_string(p);}
    void putCache(const std::string& id,unsigned p,const ntream::CloudPage& pg){
        cache[cacheKey(id,p)]={pg,std::chrono::steady_clock::now()};
        if(cache.size()>48){
            auto oldest=cache.begin();
            for(auto it=cache.begin();it!=cache.end();++it)if(it->second.saved<oldest->second.saved)oldest=it;
            cache.erase(oldest);
        }
    }
    // Lightweight background prefetch for next page and first subfolder.
    struct PrefetchJob { int sort=0; std::string session,id,key; unsigned page=1; Thread thread{}; std::atomic<bool> done{false},cancel{false}; ntream::CloudPage result; bool active=false; };
    std::vector<std::unique_ptr<PrefetchJob>> prefetches;
    static void prefetchWork(void* opaque){
        auto* p=static_cast<PrefetchJob*>(opaque);
        p->result=ntream::listQuarkFolder(p->session,p->id,p->page,&p->cancel,p->sort);
        erase(p->session);p->done.store(true,std::memory_order_release);
    }
    void collectPrefetches(){
        for(auto it=prefetches.begin();it!=prefetches.end();){
            auto& p=**it;
            if(p.done.load(std::memory_order_acquire)){
                threadWaitForExit(&p.thread);threadClose(&p.thread);
                if(!p.cancel.load()&&p.result.ok())cache[p.key]={std::move(p.result),std::chrono::steady_clock::now()};
                it=prefetches.erase(it);
            }else ++it;
        }
    }
    void schedulePrefetches(const std::string& dirId,const std::vector<ntream::CloudEntry>& list,unsigned curPage,bool nextOk){
        std::vector<std::pair<std::string,unsigned>> tasks;
        if(nextOk)tasks.emplace_back(dirId,curPage+1);
        for(const auto& e:list){if(e.directory){tasks.emplace_back(e.id,1);break;}}
        for(const auto& [id,pg]:tasks){
            const auto key=cacheKey(id,pg);
            if(prefetches.size()>=2)break;
            if(cache.count(key)||std::any_of(prefetches.begin(),prefetches.end(),[&](const auto& p){return p->key==key;}))continue;
            auto jobp=std::make_unique<PrefetchJob>();
            jobp->sort=sortMode;jobp->session=session;jobp->id=id;jobp->key=key;jobp->page=pg;
            if(R_FAILED(threadCreate(&jobp->thread,prefetchWork,jobp.get(),nullptr,256*1024,0x2c,-2)))continue;
            if(R_FAILED(threadStart(&jobp->thread))){threadClose(&jobp->thread);continue;}
            jobp->active=true;prefetches.push_back(std::move(jobp));
        }
    }
    unsigned page=1;
    std::size_t selected=0,restoreSelected=0;
    std::uint64_t generation=1;
    std::set<std::string> marked;
    enum class Menu { None, Account, Folders, Queries, Summary, File, Batch, Details, Install, InstallBatch, EditConfirm, SignOut };
    std::vector<ntream::CloudEntry> editItems;
    std::vector<std::string> editNames;
    std::string editOperation,editSource,editReport;
    bool choosingDestination=false;
    Menu menu=Menu::None;
    std::size_t menuIndex=0;
    std::chrono::steady_clock::time_point detailsOpened{};
    bool detailNameScrolling=false;
    void closeMenu(){menu=Menu::None;menuIndex=0;}
    void openMenu(Menu mode){menu=mode;menuIndex=0;detailsOpened=std::chrono::steady_clock::now();detailNameScrolling=false;}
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
    static std::vector<ntream::CloudEntry> expandInstallables(const std::string& session,
        const std::vector<ntream::CloudEntry>& seeds, const std::atomic<bool>* cancel, std::string& error) {
        std::vector<ntream::CloudEntry> found;
        std::set<std::string> seenFiles, seenDirs;
        std::vector<std::pair<std::string,unsigned>> queue;
        for(const auto& e:seeds){
            if(cancel&&cancel->load()){error="已取消";return {};}
            if(e.directory){
                if(ntream::validCloudId(e.id)&&seenDirs.insert(e.id).second)queue.emplace_back(e.id,1);
            }else if(ntream::isInstallableCloudName(e.name)&&ntream::validCloudId(e.id)&&seenFiles.insert(e.id).second){
                found.push_back(e);
            }
        }
        while(!queue.empty()){
            if(cancel&&cancel->load()){error="已取消";return {};}
            const auto item=queue.front();queue.erase(queue.begin());
            if(item.second>4)continue;
            for(unsigned p=1;;++p){
            const auto listing=ntream::listQuarkFolder(session,item.first,p,cancel);
            if(!listing.ok()){error=listing.error;return {};}
            for(const auto& e:listing.entries){
                if(e.directory){
                    if(ntream::validCloudId(e.id)&&seenDirs.insert(e.id).second&&queue.size()<128)
                        queue.emplace_back(e.id,item.second+1);
                }else if(ntream::isInstallableCloudName(e.name)&&ntream::validCloudId(e.id)&&seenFiles.insert(e.id).second){
                    if(found.size()>=512){error="超过 512 个文件，请分批选择";return {};}
                    found.push_back(e);
                }
            }
            if(!listing.hasNext)break;
            if(p>=ntream::CloudMaxPage){error="超过分页上限";return {};}
            }
        }
        return found;
    }
    static void work(void* opaque) {
        auto& j=*static_cast<Job*>(opaque);
        try {
            if(!j.operation.empty()){
                std::vector<std::string> ids;
                for(const auto& entry:j.seeds)ids.push_back(entry.id);
                if(j.operation=="rename"){
                    for(std::size_t i=0;i<ids.size();++i){
                        if(j.names[i]==j.seeds[i].name) continue;
                        j.error=ntream::editQuarkFiles(j.session,j.operation,{ids[i]},j.names[i],&j.cancel);
                        if(!j.error.empty()){j.error=j.seeds[i].name+"："+j.error;break;}
                    }
                }else j.error=ntream::editQuarkFiles(j.session,j.operation,ids,j.destination,&j.cancel);
                erase(j.session);
            }else if(j.expand){
                if(j.expandInstall) j.expanded=expandInstallables(j.session,j.seeds,&j.cancel,j.error);
                else {
                    std::vector<std::string> names;
                    for(const auto& entry:j.seeds) names.push_back(entry.name);
                    j.expanded=ntream::collectQuarkDownloads(j.session,j.id,names,&j.cancel,j.error);
                }
                erase(j.session);
            }else if(j.login){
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
                if(j.keyword.empty())j.result=ntream::listQuarkFolder(j.session,j.id,j.page,&j.cancel,j.sort);
                else{
                    auto fold=[](std::string s){for(auto& c:s)if(c>='A'&&c<='Z')c+=32;return s;};
                    const auto needle=fold(j.keyword);
                    for(unsigned p=1;!j.cancel.load();++p){
                        auto part=ntream::listQuarkFolder(j.session,j.id,p,&j.cancel,j.sort);
                        if(!part.ok()){j.result=std::move(part);break;}
                        for(auto& entry:part.entries)if(fold(entry.name).find(needle)!=std::string::npos){
                            if(j.result.entries.size()>=512){j.error="匹配超过 512 项，请缩短搜索范围";break;}
                            j.result.entries.push_back(std::move(entry));
                        }
                        if(!j.error.empty()||!part.hasNext)break;
                        if(p>=ntream::CloudMaxPage){j.error="目录超过分页上限";break;}
                    }
                }
                erase(j.session);
            }
        }catch(...){j.error="网盘后台任务失败";}
        j.done.store(true,std::memory_order_release);
    }
    void reset(){personal::data.folders.clear();personal::data.cloudQueries.clear();personal::data.save();
        SaveTargetStore::store(SaveTarget{});originalPage.clear();lastQuery.clear();searchTerm.clear();fileFilter=0;pathHits.clear();dateOrder=sortMode=0;profile={};avatar={};profilePending=true;profileJob.cancel.store(true);cache.clear();for(auto& p:prefetches)p->cancel.store(true);choosingDestination=false;editItems.clear();editReport.clear();closeMenu();marked.clear();path={{"0","根目录"}};page=1;entries.clear();selected=0;restoreSelected=0;loaded=false;hasNext=false;silentLoading=false;}
    // forceRefresh=true (Y button) ignores fresh cache and re-reads from server.
    void start(bool login,bool forceRefresh=false,std::string keyword={}) {
        if(job)return;
        if(!login&&session.empty()){notice="请先扫码登录";return;}
        closeMenu();marked.clear();originalPage.clear();searchTerm.clear();fileFilter=0;
        const auto key=login?std::string{}:cacheKey(path.back().id,page);
        bool freshCache=false;
        if(!login&&keyword.empty()){
            const auto it=cache.find(key);
            if(it!=cache.end()){
                const auto age=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-it->second.saved).count();
                if(forceRefresh||age<120000){
                    freshCache=true;
                    localSizeSort=it->second.page.localSizeSort;entries=it->second.page.entries;orderDates();hasNext=it->second.page.hasNext;loaded=true;connected=true;
                    selected=entries.empty()?0:std::min(restoreSelected,entries.size()-1);restoreSelected=0;revealSelection();
                    if(freshCache){
                        notice="目录已就绪（缓存，Y 强制刷新）";
                        schedulePrefetches(path.back().id,entries,page,hasNext);
                        // Still refresh in background without disrupting the view.
                    }
                }
            }
        }
        if(login){entries.clear();loaded=false;hasNext=false;selected=0;}
        const bool keepView=!login&&loaded&&!entries.empty();
        silentLoading=keepView;
        auto next=std::make_unique<Job>();
        next->sort=sortMode;next->login=login;next->keyword=std::move(keyword);
        if(!login)next->session=session;
        next->id=path.back().id;next->page=page;
        if(R_FAILED(threadCreate(&worker,work,next.get(),nullptr,384*1024,0x2c,-2))){
            erase(next->session);notice="无法启动网盘任务";silentLoading=false;return;
        }
        if(R_FAILED(threadStart(&worker))){threadClose(&worker);erase(next->session);notice="无法启动网盘任务";silentLoading=false;return;}
        job=std::move(next);qrDrawn=false;
        notice=login?"正在获取登录二维码…":(silentLoading?"已显示缓存列表，后台更新中…":"正在请求远程目录…");
    }
    void request(){ scrollY=0;start(false,false);}
    void startExpand(const std::vector<ntream::CloudEntry>& seeds,bool install=true){
        if(job||seeds.empty()||session.empty())return;
        closeMenu();
        auto next=std::make_unique<Job>();
        next->expand=true;next->expandInstall=install;next->id=path.back().id;next->session=session;next->seeds=seeds;
        if(R_FAILED(threadCreate(&worker,work,next.get(),nullptr,384*1024,0x2c,-2))){
            erase(next->session);notice="无法启动目录展开任务";return;
        }
        if(R_FAILED(threadStart(&worker))){threadClose(&worker);erase(next->session);notice="无法启动目录展开任务";return;}
        job=std::move(next);
        openMenu(Menu::InstallBatch);
        notice=install?"正在筛选可安装文件…":"正在读取文件夹内容…";
    }
    void enterFolder(){
        if(job||!loaded||selected>=entries.size()||!entries[selected].directory)return;
        if(path.size()>=32){notice="目录层级已达上限";return;}
        const auto e=entries[selected];path.push_back({e.id,e.name,page,selected});
        page=1;restoreSelected=0;request();
    }
    // Allow entering folders even while a background refresh is in flight.
    void enterFolderNow(){
        if(!loaded||selected>=entries.size()||!entries[selected].directory)return;
        if(job){job->cancel.store(true);threadWaitForExit(&worker);threadClose(&worker);erase(job->session);job.reset();}
        silentLoading=false;
        enterFolder();
    }
    void goParent(){
        if(path.size()<=1)return;
        const auto crumb=path.back();path.pop_back();page=crumb.returnPage;restoreSelected=crumb.returnSelected;request();
    }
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
        for(int shift:{40,30})if(n>=(1ULL<<shift)){
            auto tenths=(n>>(shift-10))*10/1024;
            return std::to_string(tenths/10)+"."+std::to_string(tenths%10)+(shift==40?" TiB":" GiB");
        }
        if(n>=1024ULL*1024)return std::to_string(n/(1024ULL*1024))+" MiB";
        if(n>=1024)return std::to_string(n/1024)+" KiB";
        return std::to_string(n)+" B";
    }
public:
    bool modalOpen() const {return menu!=Menu::None || choosingDestination || (job && !job->operation.empty());}
    bool nameAnimationActive() const {return menu==Menu::Details && detailNameScrolling;}
    void dismissMenu(){closeMenu();}
    std::uint64_t accountGeneration() const { return generation; }
    std::string sessionFor(std::uint64_t epoch) const { return connected&&epoch==generation?session:std::string{}; }
    std::string connectedSession() const { return connected?session:std::string{}; }
    void restoreSessionForShare() {
        if(sessionLoaded)return;
        sessionLoaded=true;
        loadSession();
        if(!session.empty())request();
    }
    // A restored download can be selected before the cloud page is opened.
    bool prepareDownloadSession() {
        if(!sessionLoaded) restoreSessionForShare();
        else if(!connected && !job && !session.empty()) request();
        return connected || sessionCheckPending();
    }
    bool sessionConnected() const { return connected; }
    bool hasSavedSession() const { return !session.empty(); }
    bool sessionCheckPending() const {return job && !connected && !job->login;}
    void show() {
        if(opened)return;
        opened=true;
        restoreSessionForShare();
        if(job || connected)return;
        if(!session.empty())request();else start(true);
    }
    bool tick(const Enqueue& enqueue={}) {
        collectPrefetches();
        if(tickProfile())return true;
        if(!job)return false;
        if(!job->done.load(std::memory_order_acquire)){
            if(!qrDrawn&&job->qrReady.load(std::memory_order_acquire)){qrDrawn=true;return true;}
            return false;
        }
        threadWaitForExit(&worker);threadClose(&worker);
        if(!job->operation.empty()){
            editReport=job->error.empty()?"夸克已接受操作，请核对目录":"操作未全部完成："+job->error;
            job.reset();profilePending=true;cache.clear();for(auto& p:prefetches)p->cancel.store(true);
            start(false,true);return true;
        }
        if(job->expand){
            std::string message;
            if(!job->error.empty())notice=job->error;
            else if(job->expanded.empty())notice="所选文件夹没有可用文件";
            else if(enqueue&&enqueue(job->expanded,generation,message,job->expandInstall)){notice=message;marked.clear();}
            else notice=message.empty()?"无法加入安装队列":message;
            closeMenu();
            erase(job->session);job.reset();return true;
        }
        if(!job->cancel.load()){
            auto& result=job->result;
            if(job->error.empty()&&result.ok()){
                if(job->login)session.swap(job->session);
                if(job->keyword.empty())putCache(job->id,job->page,result);
                localSizeSort=result.localSizeSort;entries=std::move(result.entries);orderDates();hasNext=result.hasNext;connected=true;loaded=true;
                selected=entries.empty()?0:std::min(restoreSelected,entries.size()-1);restoreSelected=0;revealSelection();
                notice=silentLoading?"远程目录已同步":(page==ntream::CloudMaxPage?"已到本版分页上限":"远程目录已读取");
                silentLoading=false;
                if(job->login&&!saveSession(session))notice="登录成功，但会话未能保存；本次仍可使用";
                if(job->keyword.empty())schedulePrefetches(job->id,entries,job->page,hasNext);
                else {searchTerm=job->keyword;originalPage=entries;notice="当前目录搜索完成";}
            }else{
                silentLoading=false;
                if(result.authRejected||job->login){
                    cache.clear();++generation;erase(session);connected=false;reset();
                    if(!removeSession()){notice="会话失效且本地删除失败";erase(job->session);job.reset();return true;}
                }
                notice=job->error.empty()?result.error:job->error;
            }
        }
        erase(job->session);job.reset();return true;
    }
    void stop() {
        if(profileJob.active){
            profileJob.cancel.store(true);threadWaitForExit(&profileJob.thread);
            threadClose(&profileJob.thread);profileJob.active=false;
        }
        for(auto& p:prefetches){p->cancel.store(true);threadWaitForExit(&p->thread);threadClose(&p->thread);erase(p->session);}
        prefetches.clear();
        if(job){job->cancel.store(true);threadWaitForExit(&worker);threadClose(&worker);erase(job->session);job.reset();}
        silentLoading=false;
        cache.clear();
        erase(session);
    }
    void toggleMark(){
        if(selected>=entries.size())return;
        const auto& id=entries[selected].id;
        if(!marked.erase(id)){
            if(marked.size()>=512){notice="最多选择 512 项";return;}
            marked.insert(id);
        }
        notice="已选择 "+std::to_string(marked.size())+" 项";
    }
    std::vector<ntream::CloudEntry> batch() const {
        std::vector<ntream::CloudEntry> chosen;
        for(const auto& item:entries)if(marked.count(item.id))chosen.push_back(item);
        return chosen;
    }
    std::vector<std::string> menuLabels() const {
        if(menu==Menu::Folders){
            std::vector<std::string> rows={"收藏或移除当前目录"};
            for(const auto& f:personal::data.folders)rows.push_back(f.second);
            return rows;
        }
        if(menu==Menu::Queries){
            std::vector<std::string> rows={"输入文件名","清空搜索记录"};
            for(const auto& q:personal::data.cloudQueries)rows.push_back(q);
            return rows;
        }
        if(menu==Menu::Account)return {"搜索当前目录",fileFilter==0?"仅文件夹":fileFilter==1?"仅游戏包":"全部类型","清除筛选","刷新账户和目录","常用目录","设为默认转存目录","退出登录"};
        if(menu==Menu::Batch)return {"下载所选文件","下载并批量安装","移动所选项","重命名所选项","删除所选项","清除选择","查看所选信息"};
        if(menu==Menu::File&&selected<entries.size()){
            if(entries[selected].directory){
                std::vector<std::string> out={"查看属性","下载文件夹","下载文件夹并批量安装",
                    marked.count(entries[selected].id)?"取消勾选文件夹":"勾选此文件夹"};
                if(!marked.empty())out.push_back("批量操作");
                else out.insert(out.end(),{"移动","重命名","删除"});
            return out;
            }
            std::vector<std::string> out={"下载","查看属性",marked.count(entries[selected].id)?"取消勾选":"勾选此文件"};
            if(ntream::isNroName(entries[selected].name) || ntream::isGamePackageName(entries[selected].name))
                out.insert(out.begin()+1,"下载并安装");
            if(!marked.empty())out.push_back("批量操作");
            else out.insert(out.end(),{"移动","重命名","删除"});
            return out;
        }
        return {};
    }
    bool menuInput(u64 buttons,bool touched,int x,int y,const Enqueue& enqueue){
        if(job&&(job->expand||!job->operation.empty())){
            if(buttons&HidNpadButton_B){job->cancel.store(true);notice="正在取消…";}
            return true;
        }
        if(touched && (menu==Menu::Install||menu==Menu::EditConfirm||menu==Menu::SignOut)
           && controls::cloudBack.contains(x,y))buttons|=HidNpadButton_B;
        if(buttons&HidNpadButton_B){if(menu==Menu::Details||menu==Menu::Install)openMenu(Menu::File);else if(menu==Menu::Summary)openMenu(Menu::Batch);else closeMenu();return true;}
        if(menu==Menu::Summary){
            if(touched||(buttons&HidNpadButton_A))openMenu(Menu::Batch);
            return true;
        }
        if(menu==Menu::SignOut){
            if(buttons&HidNpadButton_X){closeMenu();login();return true;}
            if((buttons&HidNpadButton_A)||(touched&&controls::cloudNext.contains(x,y))){closeMenu();logout();}
            return true;
        }
        if(menu==Menu::EditConfirm){
            if((buttons&HidNpadButton_A)||(touched&&controls::cloudNext.contains(x,y))){
                if(job)return true;
                auto next=std::make_unique<Job>();
                next->operation=editOperation;next->session=session;next->destination=path.back().id;
                next->seeds=editItems;next->names=editNames;
                if(R_SUCCEEDED(threadCreate(&worker,work,next.get(),nullptr,384*1024,0x2c,-2))){
                    if(R_SUCCEEDED(threadStart(&worker))){job=std::move(next);editReport="正在处理所选项…";}
                    else threadClose(&worker);
                }
                if(next){erase(next->session);editReport="无法启动文件操作";}
                choosingDestination=false;closeMenu();
            }
            return true;
        }
        if(menu==Menu::Install){
            if((buttons&HidNpadButton_A)||(touched&&controls::cloudNext.contains(x,y))){
                if(selected<entries.size() && !entries[selected].directory &&
                   (ntream::isNroName(entries[selected].name) || ntream::isGamePackageName(entries[selected].name)))
                    enqueue({entries[selected]},generation,notice,true);
                closeMenu();
            }
            return true;
        }
        if(menu==Menu::Details){
            if((buttons&HidNpadButton_A)||(touched&&controls::cloudDetails.contains(x,y)))openMenu(Menu::File);
            return true;
        }
        const auto labels=menuLabels();
        if(labels.empty()){closeMenu();return true;}
        if(touched){
            if(x<470||x>=1080||y<132||y>=606){closeMenu();return true;}
            if(x>=490&&x<1060&&y>=248&&y<248+static_cast<int>(labels.size())*44&&(y-248)%44<42){
                menuIndex=static_cast<std::size_t>((y-248)/44);buttons|=HidNpadButton_A;
            }
        }
        if((buttons&HidNpadButton_Up)&&menuIndex>0)--menuIndex;
        if((buttons&HidNpadButton_Down)&&menuIndex+1<labels.size())++menuIndex;
        if(!(buttons&HidNpadButton_A))return true;
        auto action=labels[menuIndex];
        if(menu==Menu::Folders){
            auto& dirs=personal::data.folders;
            if(menuIndex==0){
                auto found=std::find_if(dirs.begin(),dirs.end(),[&](const auto& p){return p.first==path.back().id;});
                if(found!=dirs.end())dirs.erase(found);
                else if(dirs.size()<6)dirs.emplace_back(path.back().id,path.back().name);
                else {notice="最多收藏六个目录";closeMenu();return true;}
                personal::data.save();return true;
            }
            const auto dir=dirs.at(menuIndex-1);closeMenu();
            path={{"0","根目录"}};
            if(dir.first!="0")path.push_back({dir.first,dir.second});
            page=1;selected=restoreSelected=0;request();return true;
        }
        if(menu==Menu::Account&&menuIndex==0){openMenu(Menu::Queries);return true;}
        if(menu==Menu::Queries&&menuIndex==1){personal::data.cloudQueries.clear();personal::data.save();menuIndex=0;return true;}
        if(menu==Menu::Queries&&menuIndex>=2){
            auto term=personal::data.cloudQueries.at(menuIndex-2);
            closeMenu();start(false,true,term);return true;
        }
        if(menu==Menu::Queries||(menu==Menu::Account && menuIndex<3)){
            const auto choice=menuIndex;
            closeMenu();
            if(searchTerm.empty()&&!fileFilter)originalPage=entries;
            if(choice==0){
                SwkbdConfig keyboard;
                if(R_FAILED(swkbdCreate(&keyboard,0)))return true;
                swkbdConfigMakePresetDefault(&keyboard);swkbdConfigSetInitialText(&keyboard,lastQuery.c_str());
                swkbdConfigSetStringLenMax(&keyboard,80);
                char text[336]={};auto rc=swkbdShow(&keyboard,text,sizeof(text));swkbdClose(&keyboard);
                if(R_FAILED(rc))return true;
                if(!text[0])return true;
                lastQuery=text;personal::Profile::push(personal::data.cloudQueries,lastQuery,5);
                personal::data.save();start(false,true,lastQuery);return true;
            }else if(choice==1)fileFilter=(fileFilter+1)%3;
            else {start(false,true);return true;}
            filterPage();return true;
        }
        if(action=="常用目录"){openMenu(Menu::Folders);return true;}
        if(action=="设为默认转存目录"){
            closeMenu();notice=SaveTargetStore::store({path.back().id,path.back().name,true})?"默认转存目录已保存":"保存失败";return true;
        }
        if(action=="刷新账户和目录"){closeMenu();profilePending=true;restoreSelected=selected;start(false,true);return true;}
        const bool single=action=="移动"||action=="重命名"||action=="删除";
        if(single)action+="所选项";
        if(action=="退出登录"){openMenu(Menu::SignOut);return true;}
        if(action=="下载并安装"){openMenu(Menu::Install);return true;}
        if(action=="下载文件夹") {startExpand({entries[selected]},false);return true;}
        if(action=="下载文件夹并批量安装"){
            if(selected<entries.size()&&entries[selected].directory)startExpand({entries[selected]});
            return true;
        }
        if(action=="下载并批量安装"){
            const auto chosen=batch();
            if(chosen.empty()){notice="请先勾选文件或文件夹";closeMenu();}
            else startExpand(chosen);
            return true;
        }
        if(action=="查看所选信息"){openMenu(Menu::Summary);return true;}
        if(action=="查看属性"){openMenu(Menu::Details);return true;}
        if(action=="勾选此文件"||action=="取消勾选"||
           action=="勾选此文件夹"||action=="取消勾选文件夹"){toggleMark();closeMenu();return true;}
        if(action=="批量操作"){openMenu(Menu::Batch);return true;}
        if(action=="删除所选项"||action=="移动所选项"||action=="重命名所选项"){
            editItems=batch();if(single&&selected<entries.size())editItems={entries[selected]};editNames.clear();editReport.clear();editSource=path.back().id;
            if(job||editItems.empty()){closeMenu();return true;}
            if(action=="移动所选项"){
                editOperation="move";choosingDestination=true;marked.clear();closeMenu();return true;
            }
            editOperation=action=="删除所选项"?"delete":"rename";
            if(editOperation=="rename"){
                for(const auto& item:editItems){
                    SwkbdConfig keyboard;
                    if(R_FAILED(swkbdCreate(&keyboard,0))){closeMenu();return true;}
                    swkbdConfigMakePresetDefault(&keyboard);swkbdConfigSetInitialText(&keyboard,item.name.c_str());
                    swkbdConfigSetStringLenMax(&keyboard,255);
                    char name[1024]={};auto rc=swkbdShow(&keyboard,name,sizeof(name));swkbdClose(&keyboard);
                    if(R_FAILED(rc)||!name[0]){closeMenu();return true;}
                    editNames.emplace_back(name);
                }
            }
            openMenu(Menu::EditConfirm);return true;
        }
        if(action=="清除选择"){marked.clear();notice="已清除选择";closeMenu();return true;}
        if(action=="下载"||action=="下载所选文件"){
            const auto chosen=action=="下载所选文件"?batch():std::vector<ntream::CloudEntry>{entries[selected]};
            if(std::any_of(chosen.begin(),chosen.end(),[](const auto& entry){return entry.directory;})) {
                startExpand(chosen,false);return true;
            }
            if(enqueue(chosen,generation,notice,false)){
                for(const auto& item:chosen)marked.erase(item.id);
            }
            closeMenu();return true;
        }
        closeMenu();return true;
    }
    // Touch gesture support: drag moves the selection / turns pages; only a tap
    // (no drag) triggers open / mark / menu actions.
    bool gridMode=false;
    static constexpr int RowPitch=63;
    static UiBox viewBox(){return {ntream::theme::contentRight-246,28,148,44};}
    static FileGrid cloudGrid(){return {{ntream::theme::contentX,202,ntream::theme::contentRight-ntream::theme::contentX,440}};}
    int columns()const{return gridMode?FileGrid::columns:1;}
    int pitch()const{return gridMode?FileGrid::pitch:RowPitch;}
    int visibleRows()const{return gridMode?4:7;}
    void revealSelection(){
        const int top=static_cast<int>(selected)/columns()*pitch();
        const int bottom=top+pitch();
        if(top<scrollY)scrollY=top;
        if(bottom>scrollY+visibleRows()*pitch())scrollY=bottom-visibleRows()*pitch();
        scrollY=std::clamp(scrollY,0,maxScrollY());
    }
    int scrollY=0; // continuous scroll offset for web-like dragging
    int maxScrollY() const { return std::max(0, ((static_cast<int>(entries.size())+columns()-1)/columns())*pitch() - visibleRows()*pitch()); }
    // Web-like drag: scroll the directory continuously; crossing the window
    // edge auto-turns pages. Returns true if the view changed.
    bool scrollDrag(int dy) {
        if(menu!=Menu::None || entries.empty())return false;
        const int before=scrollY;
        scrollY=std::clamp(scrollY+dy,0,maxScrollY());
        if(scrollY==before && dy!=0){
            // At the edge: auto page turn like a webview would load more.
            if(dy>0 && hasNext && !job){++page;restoreSelected=0;selected=0;scrollY=0;request();return true;}
            if(dy<0 && page>1 && !job){--page;restoreSelected=0;selected=6;scrollY=maxScrollY();request();return true;}
            return false;
        }
        // Keep the highlight inside the visible window while scrolling.
        const auto first=static_cast<std::size_t>((scrollY+pitch()/2)/pitch()*columns());
        const auto last=std::min(entries.size()-1,first+visibleRows()*columns()-1);
        selected=std::clamp(selected,first,last);
        return scrollY!=before;
    }

    int sortMode=0;
    int dateOrder=0;
    struct Kind {int icon;const char* label;};
    static Kind fileKind(const ntream::CloudEntry& e){
        if(e.directory)return {2,"文件夹"};
        if(ntream::isGamePackageName(e.name))return {0,"游戏包"};
        if(ntream::isNroName(e.name))return {13,"应用"};
        const auto dot=e.name.rfind('.');
        auto ext=dot==e.name.npos?std::string{}:e.name.substr(dot+1);
        for(char& ch:ext)if(ch>='A'&&ch<='Z')ch+=32;
        if(ext=="rar"||ext=="zip"||ext=="7z"||ext=="tar"||ext=="gz")return {14,"压缩包"};
        if(ext=="webp"||ext=="png"||ext=="jpg"||ext=="jpeg"||ext=="gif")return {19,"图片"};
        if(ext=="mp4"||ext=="mkv"||ext=="mov")return {17,"视频"};
        if(ext=="pdf"||ext=="txt"||ext=="md")return {12,"文档"};
        return {12,"文件"};
    }
    bool hasDates() const {
        return std::any_of(entries.begin(),entries.end(),[](const auto& e){return e.modified!=0;});
    }
    void orderDates(){
        if(!dateOrder)return;
        std::stable_sort(entries.begin(),entries.end(),[&](const auto& a,const auto& b){
            if(a.directory!=b.directory)return a.directory;
            if(!a.modified||!b.modified)return a.modified>b.modified;
            return dateOrder==1?a.modified>b.modified:a.modified<b.modified;
        });
    }
    static std::string displayDate(std::uint64_t stamp){
        std::time_t when=stamp;
        std::tm tm{};char value[32]{};
        if(!stamp||!localtime_r(&when,&tm))return "—";
        std::strftime(value,sizeof(value),"%Y-%m-%d %H:%M",&tm);return value;
    }
    struct PathHit {int x,w;std::size_t index;};
    std::vector<PathHit> pathHits;
    bool localSizeSort=false;
    ntream::CloudProfile profile;
    Cover avatar;
    bool profilePending=true;
    struct ProfileJob {
        std::string session;
        Thread thread{};
        bool active=false;
        std::atomic<bool> cancel{false},done{false};
        ntream::CloudProfile data;
        Cover picture;
    } profileJob;
    static void readProfile(void* param){
        auto& p=*static_cast<ProfileJob*>(param);
        try{
            p.data=ntream::loadCloudProfile(p.session,&p.cancel);
            erase(p.session);
            if(!p.data.avatar.empty()&&!p.cancel.load()){
                auto image=ntream::httpsGet(p.data.avatar,{},512*1024,false,&p.cancel);
                if(image.ok()&&!p.cancel.load())decodeCover(p.picture,image.body);
            }
        }catch(...){}
        erase(p.session);
        p.done.store(true,std::memory_order_release);
    }
    bool tickProfile(){
        auto& p=profileJob;
        if(p.active){
            if(!p.done.load(std::memory_order_acquire))return false;
            threadWaitForExit(&p.thread);threadClose(&p.thread);p.active=false;
            if(!p.cancel.load()&&connected){
                profile=std::move(p.data);avatar=std::move(p.picture);
            }
            return true;
        }
        if(opened&&connected&&profilePending){
            profilePending=false;p.done.store(false);p.cancel.store(false);
            p.session=session;p.data={};p.picture={};
            if(R_SUCCEEDED(threadCreate(&p.thread,readProfile,&p,nullptr,384*1024,0x2c,-2))){
                p.active=R_SUCCEEDED(threadStart(&p.thread));
                if(!p.active)threadClose(&p.thread);
            }
            if(!p.active)erase(p.session);
            return true;
        }
        return false;
    }
    void touchTap(int x,int y,u64& buttons) {
        if(menu!=Menu::None)return;
        if(y>=102&&y<150&&x>=ntream::theme::contentRight-259){
            if(connected&&loaded&&!job){
                if(!marked.empty())openMenu(Menu::Batch);
                else if(selected<entries.size())openMenu(Menu::File);
                return;
            }
            if(!connected)buttons|=HidNpadButton_X;
        }else if(y>=202&&y<643&&loaded){
            if(gridMode){
                auto grid=cloudGrid();
                grid.bounds.h+=scrollY%pitch();
                const int slot=grid.hit(x,y+scrollY%pitch());
                if(slot<0)return;
                const auto index=static_cast<std::size_t>(scrollY/pitch()*columns()+slot);
                if(index>=entries.size())return;
                const auto box=grid.cell(slot);
                selected=index;
                const bool check=x<box.x+44&&y+scrollY%pitch()<box.y+44;
                buttons|=check&&!choosingDestination?HidNpadButton_X:HidNpadButton_A;
                return;
            }
            auto i=static_cast<std::size_t>((y-202+scrollY)/RowPitch);
            if(i<entries.size()){
                selected=i;
                if(x<ntream::theme::contentX+52)buttons|=HidNpadButton_X;
                else buttons|=HidNpadButton_A;
            }
        }
    }
    bool input(u64 buttons,bool touched,int x,int y,const Enqueue& enqueue) {
        if(job && !job->operation.empty())return true;
        if(menu!=Menu::None)return menuInput(buttons,touched,x,y,enqueue);
        if(connected&&!job&&!choosingDestination&&marked.empty()&&touched&&UiBox{ntream::theme::contentRight-310,26,56,48}.contains(x,y)){
            openMenu(Menu::Queries);return true;
        }
        if(connected&&!job&&!choosingDestination&&marked.empty()&&
           ((buttons&HidNpadButton_StickRDown)||(touched&&x>=ntream::theme::contentX&&y>=652&&y<710))){
            openMenu(Menu::Account);return true;
        }
        if(connected&&((buttons&HidNpadButton_StickR)||(touched&&viewBox().contains(x,y)))){
            gridMode=!gridMode;scrollY=0;revealSelection();return true;
        }
        if(gridMode&&loaded&&!entries.empty()&&(buttons&(HidNpadButton_Left|HidNpadButton_Right|HidNpadButton_Up|HidNpadButton_Down))){
            selected=FileGrid::move(selected,entries.size(),
                buttons&HidNpadButton_Left?-1:buttons&HidNpadButton_Right?1:0,
                buttons&HidNpadButton_Up?-1:buttons&HidNpadButton_Down?1:0);
            revealSelection();return true;
        }
        if(!job && connected && !choosingDestination){
            if((buttons&HidNpadButton_StickRUp)&&hasDates() && (dateOrder||sortMode==3)){
                if(dateOrder<2){++dateOrder;orderDates();selected=restoreSelected=0;scrollY=0;return true;}
            }
            if(touched && y>=648 && y<712 && x>=ntream::theme::contentX && marked.empty() && editReport.empty()){
                if(!profileJob.active)profilePending=true;
                return true;
            }
            const bool header=touched&&y>=154&&y<202&&x>=ntream::theme::contentX&&x<ntream::theme::contentRight;
            if(header && hasDates() && x>=ntream::theme::contentRight-534 && x<ntream::theme::contentRight-350){
                dateOrder=dateOrder==1?2:1;orderDates();selected=restoreSelected=0;scrollY=0;
                return true;
            }
            if((buttons&HidNpadButton_StickRUp)||(header&&(x<ntream::theme::contentRight-(hasDates()?534:370)||x>=ntream::theme::contentRight-220))){
                dateOrder=0;sortMode=header?(x<ntream::theme::contentRight-220?(sortMode==0?1:0):(sortMode==2?3:2)):(sortMode+1)%4;
                page=1;selected=restoreSelected=0;scrollY=0;
                entries.clear();loaded=false;hasNext=false;editReport.clear();request();
                return true;
            }
            if(touched&&y>=102&&y<150&&x>=ntream::theme::contentX&&x<ntream::theme::contentRight-259){
                for(const auto& hit:pathHits){
                    if(x<hit.x||x>=hit.x+hit.w||hit.index+1>=path.size())continue;
                    const auto back=path[hit.index+1];
                    path.resize(hit.index+1);page=back.returnPage;restoreSelected=back.returnSelected;
                    entries.clear();loaded=false;editReport.clear();request();break;
                }
                return true;
            }
            if(touched && !marked.empty() && controls::batchHit(x,y)>=0){
                static constexpr int actions[]={0,2,3,4,5};
                openMenu(Menu::Batch);
                menuIndex=actions[controls::batchHit(x,y)];
                return menuInput(HidNpadButton_A,false,0,0,enqueue);
            }
        }
        if(choosingDestination){
            if(touched && y>=102 && y<150 && x>=ntream::theme::contentRight-259 && x<ntream::theme::contentRight)buttons|=HidNpadButton_Y;
            else if(touched)touchTap(x,y,buttons);
            if(job)return true;
            if(buttons&HidNpadButton_X){choosingDestination=false;return true;}
            if(buttons&HidNpadButton_B){if(path.size()>1)goParent();else choosingDestination=false;}
            else if(buttons&HidNpadButton_Y){
                bool invalid=path.back().id==editSource;
                for(const auto& parent:path)for(const auto& item:editItems)if(parent.id==item.id)invalid=true;
                if(!invalid)openMenu(Menu::EditConfirm);
                else editReport="请选择其他目标目录";
            }else if((buttons&HidNpadButton_A)&&selected<entries.size()&&entries[selected].directory)enterFolder();
            else if((buttons&HidNpadButton_Up)&&selected){--selected;revealSelection();}
            else if((buttons&HidNpadButton_Down)&&selected+1<entries.size()){++selected;revealSelection();}
            else if((buttons&HidNpadButton_ZL)&&page>1){--page;request();}
            else if((buttons&HidNpadButton_ZR)&&hasNext){++page;request();}
            return true;
        }
        if(touched)touchTap(x,y,buttons);
        if(buttons&HidNpadButton_B){
            if(!marked.empty()){marked.clear();return true;}
            if(!job&&(!searchTerm.empty()||fileFilter)){start(false,true);return true;}
            if(job){job->cancel.store(true);notice="正在取消；按 X 可重新扫码";return true;}
            if(path.size()>1){goParent();return true;}
            return false;
        }
        if(buttons&HidNpadButton_X){
            if(!connected){login();return true;}
            if(loaded)toggleMark();
            return true;
        }
        // Allow moving the highlight and entering cached folders even while a
        // background refresh is in progress.
        if(buttons&HidNpadButton_Y){
            if(session.empty()){login();return true;}
            if(job){job->cancel.store(true);threadWaitForExit(&worker);threadClose(&worker);erase(job->session);job.reset();}
            editReport.clear();profilePending=true;restoreSelected=selected;start(false,true);return true;
        }
        if(job){
            if((buttons&HidNpadButton_Up)&&selected>0){--selected;revealSelection();}
            if((buttons&HidNpadButton_Down)&&selected+1<entries.size()){++selected;revealSelection();}
            if((buttons&HidNpadButton_A)&&loaded&&selected<entries.size()){
                if(!marked.empty())openMenu(Menu::Batch);
                else if(entries[selected].directory)enterFolderNow();else openMenu(Menu::File);
            }
            return true;
        }
        if((buttons&HidNpadButton_ZL)&&page>1){--page;request();return true;}
        if((buttons&HidNpadButton_ZR)&&hasNext){++page;request();return true;}
        if((buttons&HidNpadButton_Up)&&selected>0){--selected;revealSelection();}
        if((buttons&HidNpadButton_Down)&&selected+1<entries.size()){++selected;revealSelection();}
        if((buttons&HidNpadButton_A)&&loaded&&selected<entries.size()){
            if(!marked.empty())openMenu(Menu::Batch);
            else if(entries[selected].directory)enterFolder();else openMenu(Menu::File);
        }
        return true;
    }
    void drawMenu(SearchUi& ui){
        if(menu==Menu::None)return;
        const auto white=ntream::theme::textPrimary,muted=ntream::theme::textSecondary,
            accent=ntream::theme::accent;
        ui.dialog({470,132,610,474});
        const bool valid=selected<entries.size();
        const bool deleting=menu==Menu::EditConfirm && editOperation=="delete";
        const auto title=menu==Menu::Summary?"所选项目信息":menu==Menu::Folders?"常用目录":menu==Menu::Queries?"搜索当前目录":menu==Menu::Account?"网盘账户":menu==Menu::SignOut?"退出夸克网盘？":menu==Menu::EditConfirm?"确认网盘操作":
            menu==Menu::Details?"文件属性":menu==Menu::Batch?"批量操作":menu==Menu::Install?"下载并安装":
            menu==Menu::InstallBatch?"读取文件夹":"文件操作";
        ui.dialogTitle(490,148,566,title,menu==Menu::SignOut?23:deleting?18:menu==Menu::Install?3:2,deleting||menu==Menu::SignOut);
        ui.rect(490,232,570,1,ntream::theme::separator);
        if(menu==Menu::Summary){
            unsigned folders=0;std::uint64_t bytes=0;
            const auto chosen=batch();
            for(const auto& e:chosen)if(e.directory)++folders;else bytes+=e.bytes;
            ui.text(490,254,"文件 "+std::to_string(chosen.size()-folders)+" 项 · 文件夹 "+std::to_string(folders)+" 项",20,white,560);
            ui.text(490,308,"文件大小 "+sizeText(bytes),20,accent,560);
            ui.text(490,364,"不包含未展开文件夹中的内容",16,muted,560);
            ui.button(controls::cloudDetails,"A / B  返回",ButtonTone::Primary);return;
        }
        if(menu==Menu::SignOut){
            ui.text(490,354,"X  退出并重新扫码登录",18,accent,562);
            ui.text(490,251,"退出后需重新扫码才能访问网盘。",20,white,562);
            ui.text(490,300,"本地文件将保留，未完成的网盘任务可能需要重新授权。",17,muted,563);
            ui.button(controls::cloudBack,"B  返回");
            ui.button(controls::cloudNext,"A  退出登录",ButtonTone::Danger);
            return;
        }
        const std::string name=menu==Menu::Folders||menu==Menu::Queries?path.back().name:menu==Menu::Account?profile.name+"    "+sizeText(profile.used)+" / "+sizeText(profile.total):menu==Menu::Batch?std::to_string(marked.size())+" 个已选项目":
            menu==Menu::EditConfirm&&!editItems.empty()?editItems.front().name:valid?entries[selected].name:"";
        if (menu==Menu::Details) {
            const auto elapsed=std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now()-detailsOpened).count();
            detailNameScrolling=ui.scrollingFilename(490,192,name,20,muted,566,elapsed);
        } else ui.filename(490,192,name,20,muted,566);
        if(menu==Menu::Install&&valid){
            const bool game=ntream::isGamePackageName(entries[selected].name);
            ui.text(490,252,game?"下载完成后安装到 SD 卡内容存储":"下载完成后复制到 SD:/switch/",22,white,566);
            ui.text(490,300,game?"安装后可从系统主菜单启动":"安装后从 Homebrew Menu 启动",20,muted,566);
            ui.button(controls::cloudBack,"B  返回");
            ui.button(controls::cloudNext,"A  下载并安装",ButtonTone::Primary);
        }else if(menu==Menu::EditConfirm){
            const std::string label=editOperation=="delete"?"删除":editOperation=="move"?"移动":"重命名";
            ui.text(490,260,label+" "+std::to_string(editItems.size())+" 个项目？",23,white,560);
            if(editOperation=="move")ui.filename(490,320,"移动到 "+path.back().name,20,white,560);
            if(deleting)ui.text(490,320,"将从夸克网盘中删除所选内容，请核对后确认。",18,ntream::theme::danger,562);
            if(editOperation=="rename"&&!editNames.empty())ui.filename(490,320,"新名称  "+editNames.front(),19,white,562);
            ui.button(controls::cloudBack,"B  返回");
            ui.button(controls::cloudNext,"A  确认"+label,deleting?ButtonTone::Danger:ButtonTone::Primary);
        }else if(menu==Menu::InstallBatch){
            ui.text(490,252,job?"正在读取文件夹内容…":"准备下载队列",22,white,566);
            ui.text(490,300,job&&job->expandInstall?"将下载并依次安装所选目录中的游戏包":"正在整理所选目录中的文件",19,muted,566);
            ui.text(490,570,job?"B  取消":"B  返回",18,muted,566);
            return;
        }else if(menu==Menu::Details&&valid){
            const auto& e=entries[selected];
            ui.text(490,250,std::string("类型  ")+fileKind(e).label,22,white,566);
            ui.text(490,294,e.directory?"大小：未提供":"大小："+sizeText(e.bytes)+" ("+std::to_string(e.bytes)+" 字节)",20,white,566);
            std::string breadcrumb;for(const auto& c:path){if(!breadcrumb.empty())breadcrumb+=" / ";breadcrumb+=c.name;}
            ui.filename(490,338,"位置："+breadcrumb,18,muted,566);
            ui.text(490,384,"来源：夸克网盘",18,muted,566);
            if(e.modified)ui.text(490,426,"修改时间  "+displayDate(e.modified),18,white,566);
            ui.button(controls::cloudDetails,"A / B  返回操作菜单",ButtonTone::Primary);
        }else{
            const auto labels=menuLabels();
            for(std::size_t i=0;i<labels.size();++i){
                const int y=248+static_cast<int>(i)*44;
                ui.row(490,y,570,42,i==menuIndex);
                ui.text(510,y+8,labels[i],20,labels[i].find("删除")!=std::string::npos?ntream::theme::danger:i==menuIndex?accent:white,530);
            }
        }
        ui.text(490,570,"A 确认    B 返回",18,muted,566);
    }
    void draw(SearchUi& ui,int mouseX,int mouseY) {
        const std::uint32_t white=ntream::theme::textPrimary,muted=ntream::theme::textSecondary,
            accent=ntream::theme::accent,
            panel=ntream::theme::card,focus=ntream::theme::focus;
        const bool dates=hasDates();
        const int left=ntream::theme::contentX,right=ntream::theme::contentRight,width=right-left;
        ui.text(left+6,20,searchTerm.empty()&&!fileFilter?"我的网盘":"筛选 · "+searchTerm,30,white,400);
        ui.text(left+6,66,job?(job->login?"扫码登录进行中":"正在更新目录…"):
            connected?"夸克网盘   ·   第 "+std::to_string(page)+" 页   ·   "+std::to_string(entries.size())+" 项":"使用夸克 App 扫码登录",17,muted,720);
        if(connected&&!choosingDestination)ui.text(right-650,40,loaded && ((dates&&dateOrder)||(sortMode>=2 && localSizeSort))?"仅本页排序   ·   右杆↑ 切换":"右杆↑ 排序   ↓ 账户与搜索",17,muted,330,true);
        if(connected){ui.viewToggle(viewBox(),gridMode,"R3");ui.icon(right-298,37,24,1,accent);}
        ui.roundRect(left,102,width-264,48,12,ntream::theme::sidebar);
        pathHits.clear();
        const int visible=static_cast<int>(std::min<std::size_t>(path.size(),5));
        const int slot=std::min(210,(width-276)/visible);
        for(int i=0;i<visible;++i){
            const auto index=i==0?std::size_t(0):path.size()-visible+i;
            const int px=left+8+i*slot;
            pathHits.push_back({px,slot,index});
            if(i)ui.icon(px,117,18,i==1&&index>1?16:11,muted);
            ui.filename(px+22,115,path[index].name,18,index+1==path.size()?white:accent,slot-26);
        }
        ui.button({right-259,102,259,48},connected?(choosingDestination?"Y  移到此处":marked.empty()?"文件操作":"批量操作"):"X  扫码登录",
                  choosingDestination?ButtonTone::Primary:ButtonTone::Neutral);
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

            ui.clipVertical(202,643);
            if(gridMode){
                const auto grid=cloudGrid();
                const std::size_t base=scrollY/pitch()*columns();
                for(auto i=base;i<std::min(entries.size(),base+FileGrid::capacity+FileGrid::columns);++i){
                    auto box=grid.cell(int(i-base));
                    box.y-=scrollY%pitch();
                    const auto& e=entries[i];
                    const auto kind=fileKind(e);
                    ui.fileTile(box,e.name,e.directory?"":sizeText(e.bytes),kind.icon,
                        choosingDestination?-1:marked.count(e.id)?2:0,i==selected,
                        !modalOpen()&&box.contains(mouseX,mouseY));
                }
            }else{
            const auto base=scrollY/RowPitch;
            for(std::size_t i=base;i<std::min<std::size_t>(base+8,entries.size());++i){
                const auto& e=entries[i];const int y=202+static_cast<int>(i)*RowPitch-scrollY;
                if(y<143||y>641)continue;
                ui.roundRect(ntream::theme::contentX,y,ntream::theme::contentW,60,ntream::theme::radiusSmall,i==selected?focus:
                    !modalOpen()&&mouseX>=left&&mouseX<right&&mouseY>=202&&mouseY<643&&mouseY>=y&&mouseY<y+60?
                    ntream::theme::cardElevated:panel);
                if(i==selected)ui.selection(1,left,y,60);
                ui.checkBox(ntream::theme::contentX+16,y+20,19,marked.count(e.id)!=0,accent);
                const int iconX=ntream::theme::contentX+54;
                const auto kind=fileKind(e);
                ui.icon(iconX,y+16,28,kind.icon,e.directory?ntream::theme::gold:i==selected?accent:
                    kind.icon==19?ntream::theme::mint:muted);
                const int titleW=width-(dates?648:475);
                const auto ink=marked.count(e.id)?accent:white;
                if(ui.textWidth(e.name,18)<=titleW)ui.text(iconX+44,y+18,e.name,18,ink,titleW);
                else{
                    size_t cut=0;int pixels=0;
                    while(cut<e.name.size()){
                        auto end=cut+1;
                        while(end<e.name.size()&&(e.name[end]&0xc0)==0x80)++end;
                        pixels+=ui.textWidth(e.name.substr(cut,end-cut),16);
                        if(pixels>titleW)break;
                        cut=end;
                    }
                    ui.text(iconX+44,y+7,e.name.substr(0,cut),16,ink,titleW);
                    ui.filename(iconX+44,y+31,e.name.substr(cut),16,ink,titleW);
                }
                if(dates)ui.text(right-534,y+19,displayDate(e.modified),16,muted,180);
                ui.text(right-350,y+19,kind.label,17,muted,122);
                ui.text(right-214,y+19,e.directory?"—":sizeText(e.bytes),18,muted,194,true);
            }
            }
            ui.resetClip();
            if(entries.empty() && job && connected&&gridMode){
                for(int i=0;i<FileGrid::capacity;++i){const auto b=cloudGrid().cell(i);ui.roundRect(b.x,b.y,b.w,b.h,10,panel);}
            }else if(entries.empty() && job && connected){
                for(int i=0;i<7;++i){
                    const int y=202+i*RowPitch;
                    ui.roundRect(left,y,width,60,ntream::theme::radiusSmall,panel);
                    ui.roundRect(left+55,y+17,26,26,6,ntream::theme::separator);
                    ui.roundRect(left+98,y+23,width*(3+i%3)/12,13,6,ntream::theme::separator);
                    ui.roundRect(right-122,y+23,100,13,6,ntream::theme::separator);
                }
            }else if(entries.empty())ui.emptyState(left+30,264,width-60,2,job?"正在加载…":loaded?"当前目录为空":
                session.empty()?"尚未登录":"尚未取得目录",session.empty()?"按 X 使用夸克 App 扫码登录":loaded?"B 返回上一级   ·   Y 刷新":"请检查网络，按 Y 刷新");
        }
        if(connected){
            ui.rect(left,150,width,52,ntream::theme::backdrop);
            ui.rect(left,200,width,1,ntream::theme::separator);
            if(!modalOpen()&&!job&&mouseY>=154&&mouseY<202&&mouseX>=left&&mouseX<right){
                if(mouseX<right-(dates?534:370))ui.roundRect(left,154,width-(dates?534:370),44,8,focus);
                else if(dates&&mouseX<right-350)ui.roundRect(right-534,154,180,44,8,focus);
                if(mouseX>=right-220)ui.roundRect(right-220,154,220,44,8,focus);
            }
            ui.text(left+54,165,dates&&dateOrder?"名称":sortMode==0?"名称  ↑":sortMode==1?"名称  ↓":"名称",18,sortMode<2&&!(dates&&dateOrder)?accent:muted,210);
            if(dates)ui.text(right-534,165,dateOrder==1?"修改时间  ↓":dateOrder==2?"修改时间  ↑":"修改时间",18,dateOrder?accent:muted,180);
            ui.text(right-350,165,gridMode?"图标视图":"类型",18,muted,122);
            ui.text(right-214,165,dates&&dateOrder?"大小":sortMode==2?"大小  ↓":sortMode==3?"大小  ↑":"大小",18,sortMode>=2&&!(dates&&dateOrder)?accent:muted,194,true);
        }
        ui.rect(left,643,width,77,ntream::theme::backdrop);
        ui.rect(left,647,width,1,ntream::theme::separator);
        const bool busyNotice = !connected || (!job && (notice.find("失败")!=std::string::npos || notice.find("正在")==0 || !loaded));
        if(choosingDestination)ui.text(ntream::theme::contentX+18,664,"A 进入目录   B 上一级   Y 移到此处   X 退出",17,ntream::theme::accent,600);
        else if(!editReport.empty())ui.filename(ntream::theme::contentX+18,664,editReport,17,ntream::theme::accent,600);
        else if(busyNotice) ui.text(ntream::theme::contentX+18,664,notice,17,ntream::theme::textSecondary,600);
        else {
            if(marked.empty()){
                const std::string name=profile.name.empty()?"夸克网盘":profile.name;
                if(!avatar.pixels.empty())ui.coverCropped(left+10,660,42,42,21,avatar);
                else{
                    ui.roundRect(left+10,660,42,42,21,focus);
                    size_t end=1;
                    while(end<name.size()&&(name[end]&0xc0)==0x80)++end;
                    ui.text(left+21,668,name.substr(0,end),20,accent,26);
                }
                ui.filename(left+66,668,name+"  ▾",20,white,width-584);
                if(profileJob.active){
                    ui.text(right-420,668,"正在更新网盘信息…",17,muted,400,true);
                }else if(profile.total){
                    ui.text(right-476,655,"已用  "+sizeText(profile.used)+"  /  "+sizeText(profile.total),17,muted,456,true);
                    ui.roundRect(right-418,688,398,6,3,ntream::theme::separator);
                    int filled=static_cast<int>(398.0*profile.used/profile.total);
                    if(filled>0)ui.roundRect(right-418,688,filled,6,std::min(3,filled/2),filled>378?ntream::theme::danger:accent);
                }else ui.text(right-420,668,"容量暂不可用 · 点击刷新",17,muted,400,true);
            }else{
                ui.text(ntream::theme::contentX+18,664,"已选 "+std::to_string(marked.size())+" 项",18,accent,340);
                const char* labels[]={"下载","移动","重命名","删除","取消选择"};
                for(int k=0;k<5;++k){
                    ui.button(controls::batchButton(k),labels[k],k==3?ButtonTone::Danger:k==0?ButtonTone::Primary:ButtonTone::Neutral);
                }
            }
        }
        drawMenu(ui);
    }
};
