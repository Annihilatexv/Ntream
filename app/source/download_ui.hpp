#pragma once
#include "ui.hpp"
#include "cover.hpp"
#include <map>
#include "theme.hpp"
#include "settings.hpp"
#include "cloud_ui.hpp"
#include "download_format.hpp"
#include "package_inspect.hpp"
#include "game_install.hpp"
#include <ntream/download.hpp>
#include <algorithm>
#include <chrono>
#include <sys/stat.h>
#include <memory>
#include <vector>
#include <string>
#include <set>
#include <cerrno>
#include <array>
#include <cstdio>
#include <unistd.h>
#include <string_view>
#include <nlohmann/json.hpp>
#include <ntream/cloud.hpp>

inline std::int64_t sdTotalBytes=0;
inline std::int64_t sdAvailableBytes(bool force=false){
    static std::int64_t available=-1;
    static std::chrono::steady_clock::time_point checked{};
    const auto now=std::chrono::steady_clock::now();
    if(!force && checked.time_since_epoch().count() && now-checked<std::chrono::seconds(4))return available;
    checked=now;
    FsFileSystem sd{};
    s64 bytes=0;
    available=-1;
    if(R_SUCCEEDED(fsOpenSdCardFileSystem(&sd))){
        if(R_SUCCEEDED(fsFsGetFreeSpace(&sd,"/",&bytes)))available=bytes;
        sdTotalBytes=R_SUCCEEDED(fsFsGetTotalSpace(&sd,"/",&bytes))?bytes:0;
        fsFsClose(&sd);
    }
    return available;
}
inline std::string sdSpaceLabel(){
    const auto bytes=sdAvailableBytes();
    return bytes<0?"SD 卡空间未知":"可用 "+ntream::formatDownloadBytes(bytes);
}
struct DownloadGame {
    std::string title, cover;
};
class DownloadCenter {
    using Clock = std::chrono::steady_clock;
    enum class State { Waiting, Running, Complete, Failed, Cancelled, Interrupted };
    struct Task {
        bool reserveMerge=false,waitingSpace=false,localMerge=false;
        std::uint64_t reusableScratch=0;
        std::string name, error, session, relativeDirectory;
        DownloadGame game;
        ntream::CloudEntry cloudFile;
        std::uint64_t accountEpoch=0;
        bool fromCloud=false;
        bool historyOnly=false;
        std::time_t completedAt=0;
        std::uint64_t batchId=0;
        bool installAfterDownload=false;
        bool cancelRequested=false;
        std::atomic<bool> authorizing{false};
        ntream::DownloadProgress progress;
        ntream::DownloadResult result;
        std::atomic<bool> done{false};
        State state = State::Waiting;
        Clock::time_point sampledAt{};
        std::uint64_t sampledBytes = 0, currentRate = 0;
        double idleSeconds=0;
    };
    static constexpr const char* root = "sdmc:/downloads";
    static bool localReady(const Task& t){
        const auto total=t.progress.total.load();
        return t.fromCloud && total && t.progress.received.load()==total &&
            ntream::completeSegments(ntream::downloadPartialPath(taskDirectory(t.relativeDirectory),
                t.name,t.progress.sourceId),total);
    }
    static bool pendingMerge(const Task& t){
        return t.localMerge && (t.state==State::Interrupted||t.state==State::Failed||t.state==State::Waiting);
    }
    static bool validRelativeDirectory(const std::string& value) {
        if(value.size()>512 || (!value.empty() && value.back()=='/'))return false;
        for(std::size_t start=0;start<value.size();) {
            const auto end=value.find('/',start);
            if(!ntream::validDownloadName(value.substr(start,end-start)))return false;
            if(end==std::string::npos)break;
            start=end+1;
        }
        return true;
    }
    static std::string taskDirectory(const std::string& relative) {
        return relative.empty()?root:std::string(root)+"/"+relative;
    }
    static int ensureTaskDirectory(const std::string& relative) {
        if(!validRelativeDirectory(relative))return EINVAL;
        auto ensure=[](const std::string& path){
            struct stat info{};
            if(stat(path.c_str(),&info)==0)return S_ISDIR(info.st_mode)?0:ENOTDIR;
            if(mkdir(path.c_str(),0777)==0)return 0;
            const int error=errno;
            // Another worker may already have created the same directory.
            if(stat(path.c_str(),&info)==0 && S_ISDIR(info.st_mode))return 0;
            return error;
        };
        if(const int error=ensure(root))return error;
        for(std::size_t start=0;start<relative.size();) {
            const auto end=relative.find('/',start);
            if(const int error=ensure(taskDirectory(relative.substr(0,end))))return error;
            if(end==std::string::npos)break;
            start=end+1;
        }
        return 0;
    }
    std::vector<std::unique_ptr<Task>> tasks;
    // Resolve on the queue thread so progress, history and installation all
    // see the same path. Never redirect an existing partial download.
    int prepareDirectory(Task& task) {
        const auto error=ensureTaskDirectory(task.relativeDirectory);
        if(!error || task.progress.received.load() || task.relativeDirectory.empty() ||
           error==ENOSPC || error==EROFS || error==EACCES || error==ENOTDIR)return error;
        const auto alternate=ntream::compatibleDownloadDirectory(task.relativeDirectory);
        if(alternate.empty() || alternate==task.relativeDirectory)return error;
        const auto original=taskDirectory(task.relativeDirectory);
        struct stat st{};
        if(stat(original.c_str(),&st)==0 || (errno!=ENOENT && errno!=ENAMETOOLONG && errno!=EINVAL))return error;
        if(const auto rc=ensureTaskDirectory(alternate))return rc;
        const auto target=taskDirectory(alternate)+"/"+task.name;
        if(stat(target.c_str(),&st)==0)return EEXIST;
        if(errno!=ENOENT)return errno;
        for(const auto& other:tasks)if(other.get()!=&task &&
            foldName(taskDirectory(other->relativeDirectory)+"/"+other->name)==foldName(target))return EEXIST;
        task.relativeDirectory=task.cloudFile.relativeDirectory=alternate;
        saveHistory();
        notice="已使用兼容目录 SD:/downloads/"+alternate;
        return 0;
    }
    std::set<std::size_t> markedTasks;
    enum class Filter { All, Active, Paused, Complete, Attention, Cancelled, Count };
    Filter filter=Filter::All;
    int mouseX=-1,mouseY=-1;
    static constexpr int filterCount=static_cast<int>(Filter::Count);
    static constexpr int filterWidth=114,filterTop=82,filterHeight=48;
    static constexpr const char* filters[filterCount]={"全部","下载中","已暂停","已完成","需处理","已取消"};
    const std::map<std::string,Cover>* covers=nullptr;
    static constexpr int rowsPerPage(){return 6;}
    static constexpr int rowHeight(){return 80;}
    static constexpr int rowsTop=144;
    bool onPage(const Task& t) const {
        if(filter==Filter::All)return true;
        if(t.state==State::Running || t.state==State::Waiting)
            return filter==(t.progress.pause.load()?Filter::Paused:Filter::Active);
        if(t.state==State::Complete)return filter==Filter::Complete;
        if(t.state==State::Cancelled)return filter==Filter::Cancelled;
        return filter==Filter::Attention;
    }
    std::size_t pageCount() const {
        return std::count_if(tasks.begin(),tasks.end(),[&](const auto& t){return onPage(*t);});
    }
    std::string notice,completionToast;
    Clock::time_point toastEnd{};
    std::size_t taskSelected = 0;
    std::uint64_t lastBatch=0;
    // Multiple game groups may stay expanded on the unfiltered list.
    std::set<std::string> expandedGames;
    bool visible = false, ready = false;
    CloudBrowser cloud;
    // Sidebar button hints, split per page. Counts must match array sizes.
    const char* cloudHintsConnected[6] = {"B  返回","A  操作","X  多选","Y  刷新","ZL/ZR  翻页","-  侧栏"};
    const char* cloudHintsGuest[4] = {"B  返回/取消","X  扫码登录","Y  刷新","-  侧栏"};
    const char* downloadHints[6] = {"L/R  筛选","ZL/ZR  翻页","A  操作","X  多选","Y  全选","B  返回"};
    bool cloudPage = true, returnToCloud = false, taskDetails = false;
    static constexpr std::size_t kMaxConcurrentDownloads = 5;
    int parallelDownloads=2;
    struct ActiveWorker {
        Task* task = nullptr;
        Thread thread{};
        bool started = false;
    };
    std::array<ActiveWorker, kMaxConcurrentDownloads> workers{};
    bool hasRunningWorker() const {
        return std::any_of(workers.begin(), workers.end(), [](const auto& w){return w.task != nullptr;});
    }
    Task* removalTask = nullptr;
    std::string removalGameGroup, pendingGameGroupDeletion;
    enum class DownloadAction { Forget, Details, Retry, Pause, ResumeBatch, InspectPackage, Install, Remove, MarkedPause, MarkedResume, MarkedRemove, MarkedInstall, MarkedClear };
    bool actionMenu = false;
    bool markedMenu = false;
    bool confirmMarkedRemove = false;
    std::size_t selectedAction = 0;
    std::vector<DownloadAction> actions;
    bool confirmRemoval = false;
    std::string removalName;
    Clock::time_point lastPaint{}, detailOpened{};
    bool nameScrolling=false;
    static constexpr const char* historyPath = "sdmc:/switch/Ntream/download-history.json";
    static constexpr const char* historyBackup = "sdmc:/switch/Ntream/download-history.bak";
    static constexpr const char* historyTemp = "sdmc:/switch/Ntream/download-history.tmp";
    bool historyError = false;
    bool historyLoadedFromBackup = false;

    bool readHistory(const char* path) {
        auto* file = std::fopen(path, "rb");
        if (!file) return false;
        std::vector<char> data(196609);
        const auto size = std::fread(data.data(), 1, data.size(), file);
        const bool readOk = !std::ferror(file);
        std::fclose(file);
        if (!readOk || size == data.size()) return false;
        try {
            const auto doc = nlohmann::json::parse(data.data(), data.data()+size, nullptr, false);
            if (!doc.is_object() || !doc.contains("schema") || doc["schema"] != 1 ||
                !doc.contains("tasks") || !doc["tasks"].is_array() || doc["tasks"].size() > 32) return false;
            std::vector<std::unique_ptr<Task>> restored;
            for (const auto& item : doc["tasks"]) {
                if (!item.is_object()) return false;
                auto name = item.value("name", std::string{});
                const auto status = item.value("state", std::string{});
                if (!ntream::validDownloadName(name) || !item.contains("received") ||
                    !item.contains("total") || !item["received"].is_number_unsigned() ||
                    !item["total"].is_number_unsigned()) return false;
                const auto received = item["received"].get<std::uint64_t>();
                const auto total = item["total"].get<std::uint64_t>();
                if (received > ntream::MaxDownloadBytes || total > ntream::MaxDownloadBytes) return false;
                auto task = std::make_unique<Task>();
                task->name = std::move(name);
                task->fromCloud = item.value("quark", false);
                if (task->fromCloud) {
                    const auto fid = item.find("fid");
                    if (fid != item.end() && fid->is_string()) task->cloudFile.id = fid->get<std::string>();
                    const auto sizeIt = item.find("total");
                    if (sizeIt != item.end() && sizeIt->is_number_unsigned())
                        task->cloudFile.bytes = sizeIt->get<std::uint64_t>();
                    task->cloudFile.name = name;
                    task->cloudFile.relativeDirectory = item.value("directory", std::string{});
                }
                task->historyOnly = true;
                task->relativeDirectory=item.value("directory",std::string{});
                if(!validRelativeDirectory(task->relativeDirectory)) return false;
                // Older history did not record the originating screen. Never
                // infer game ownership from a cloud filename or folder.
                task->game.title=item.value("gameTitle",std::string{});
                task->game.cover=item.value("gameCover",std::string{});
                if(task->game.title.size()>2048)task->game.title.clear();
                if(task->game.cover.size()>2048 || task->game.cover.compare(0,8,"https://")!=0)
                    task->game.cover.clear();
                const auto batch=item.find("batch");
                if(batch!=item.end() && batch->is_number_unsigned()) {
                    const auto id=batch->get<std::uint64_t>();
                    if(id<=0xffffffffULL) task->batchId=id;
                }
                task->progress.sourceId=item.value("keyed",false)?task->cloudFile.id:std::string{};
                const auto saved = task->fromCloud && status!="complete" ?
                    ntream::savedDownloadBytes(ntream::downloadPartialPath(taskDirectory(task->relativeDirectory),
                        task->name,task->progress.sourceId),total) : received;
                task->progress.received.store(saved);
                task->progress.total.store(total);
                if (status == "complete") {
                    task->state = State::Complete;
                    const auto completedAt=item.find("completedAt");
                    if(completedAt!=item.end() && completedAt->is_number_integer()) {
                        const auto seconds=completedAt->get<std::int64_t>();
                        if(seconds>0 && seconds<=253402300799LL) task->completedAt=static_cast<std::time_t>(seconds);
                    }
                    if(!task->completedAt) {
                        struct stat info{};
                        if(stat((taskDirectory(task->relativeDirectory)+"/"+task->name).c_str(),&info)==0 &&
                           S_ISREG(info.st_mode) && info.st_size>=0 &&
                           static_cast<std::uint64_t>(info.st_size)==total && info.st_mtime>0)
                            task->completedAt=info.st_mtime;
                    }
                }
                else if (status == "failed") task->state = State::Failed;
                else if (status == "cancelled") task->state = State::Cancelled;
                else if (status == "interrupted") task->state = State::Interrupted;
                else return false;
                if(task->state!=State::Complete)task->localMerge=localReady(*task);
                restored.push_back(std::move(task));
            }
            tasks = std::move(restored);
            for(const auto& task:tasks) lastBatch=std::max(lastBatch,task->batchId);
            return true;
        } catch (...) {
            return false;
        }
    }
    bool writeHistory() {
        try {
            auto rows = nlohmann::json::array();
            for (const auto& task : tasks) {
                const char* status = task->state == State::Complete ? "complete" :
                    task->state == State::Failed ? "failed" :
                    task->state == State::Cancelled ? "cancelled" : "interrupted";
                rows.push_back({{"name", task->name}, {"directory", task->relativeDirectory}, {"gameTitle",task->game.title},{"gameCover",task->game.cover}, {"batch", task->batchId}, {"state", status}, {"quark", task->fromCloud}, {"keyed",!task->progress.sourceId.empty()}, {"fid", task->fromCloud ? task->cloudFile.id : std::string{}},
                    {"completedAt", task->state==State::Complete ? task->completedAt : 0}, {"received", task->progress.received.load()}, {"total", task->progress.total.load()}});
            }
            const auto data = nlohmann::json{{"schema", 1}, {"tasks", std::move(rows)}}.dump();
            if (data.size() > 196608) return false;
            auto* file = std::fopen(historyTemp, "wb");
            if (!file) return false;
            const bool written = std::fwrite(data.data(), 1, data.size(), file) == data.size();
            const bool closed = std::fclose(file) == 0;
            if (!written || !closed) return false;
            if (historyLoadedFromBackup) {
                if (std::remove(historyPath) != 0 && errno != ENOENT) return false;
            } else {
                struct stat existing{};
                if (stat(historyPath, &existing) == 0) {
                    if (std::remove(historyBackup) != 0 && errno != ENOENT) return false;
                    if (std::rename(historyPath, historyBackup) != 0) return false;
                    historyLoadedFromBackup = true;
                } else if (errno != ENOENT) return false;
            }
            if (std::rename(historyTemp, historyPath) != 0) return false;
            historyLoadedFromBackup = false;
            return true;
        } catch (...) {
            return false;
        }
    }
    void saveHistory() { historyError = !writeHistory(); }

    struct InstallJob {
        std::string directory, name, error;
        bool game = false;
        bool ok = false;
        ntream::GameInstallProgress progress;
        std::atomic<bool> cancel{false}, done{false};
    };
    std::unique_ptr<InstallJob> installing;
    std::vector<std::unique_ptr<InstallJob>> installQueue;
    Thread installWorker{};
    bool confirmInstall = false;
    Clock::time_point lastInstallPaint{};
    std::string installNotice;
    bool installNoticeError = false;
    struct InspectionJob {
        std::string path;
        ntream::GamePackageInspection result;
        std::atomic<bool> done{false};
    };
    std::unique_ptr<InspectionJob> inspection;
    Thread inspectionWorker{};
    bool showInspection = false;
    ntream::GamePackageInspection lastInspection;
    static void inspectWork(void* opaque) {
        auto& job=*static_cast<InspectionJob*>(opaque);
        try {job.result=ntream::inspectGamePackage(job.path);}
        catch (...) {job.result.summary="安装包预检任务失败";}
        job.done.store(true,std::memory_order_release);
    }
    void inspectSelectedPackage() {
        if (inspection || taskSelected>=tasks.size()) return;
        const auto& task=*tasks[taskSelected];
        if (task.state!=State::Complete || outputState(task)!=OutputState::Present ||
            !ntream::isGamePackageName(task.name)) {
            notice="仅对大小核对通过的已完成 NSP/NSZ/XCI/XCZ 文件进行预检";return;
        }
        auto next=std::make_unique<InspectionJob>();
        next->path=taskDirectory(task.relativeDirectory)+"/"+task.name;
        if (R_FAILED(threadCreate(&inspectionWorker,inspectWork,next.get(),nullptr,128*1024,0x2c,-2))) {
            notice="无法启动安装包预检";return;
        }
        if (R_FAILED(threadStart(&inspectionWorker))) {
            threadClose(&inspectionWorker);notice="无法启动安装包预检";return;
        }
        inspection=std::move(next);
        notice="正在检查 NSP/NSZ/XCI/XCZ 容器结构…";
    }
    static void installWork(void* opaque) {
        auto& job=*static_cast<InstallJob*>(opaque);
        try {
            if (job.game) {
                job.ok=ntream::installGamePackage(job.directory+"/"+job.name,job.cancel,job.error,&job.progress);
            } else {
                const char* error=ntream::installHomebrewNro(job.directory,"sdmc:/switch",job.name,job.cancel);
                if (error) job.error=error;
                else job.ok=true;
            }
        } catch (...) {
            job.error="安装任务失败";
            job.ok=false;
        }
        job.done.store(true,std::memory_order_release);
    }
    bool installationUses(const std::string& path) const {
        const auto uses=[&](const auto& job) {
            return job && foldName(job->directory+"/"+job->name)==foldName(path);
        };
        return uses(installing) || std::any_of(installQueue.begin(),installQueue.end(),uses);
    }
    bool queueInstall(const std::string& directory,const std::string& name) {
        const bool game=ntream::isGamePackageName(name);
        const bool nro=ntream::isNroName(name);
        if (!game && !nro) {notice="请选择 NRO、NSP、NSZ、XCI 或 XCZ 安装包";return false;}
        if (nro && !ntream::nroInstallTargetAvailable("sdmc:/switch",name)) {
            notice="SD:/switch/ 下已有同名文件或不可访问，未覆盖";return false;
        }
        if (installationUses(directory+"/"+name) || installQueue.size()>=32) {
            notice="无法加入安装队列";return false;
        }
        auto job=std::make_unique<InstallJob>();
        job->directory=directory;job->name=name;job->game=game;
        installQueue.push_back(std::move(job));
        installNotice.clear();
        notice=game?"已加入游戏安装队列":"已加入 NRO 安装队列";
        return true;
    }
    bool tickInstall() {
        bool changed=false;
        if (installing && installing->done.load(std::memory_order_acquire)) {
            threadWaitForExit(&installWorker);threadClose(&installWorker);
            const bool success=installing->ok;
            if (success) {
                installNotice=installing->game ?
                    ("游戏安装完成："+installing->name+"，可在主菜单启动") :
                    ("NRO 安装完成："+installing->name);
                notice=installing->game?"游戏已安装，可在主菜单启动":"NRO 已安装，可从 Homebrew Menu 启动";
            } else {
                installNotice="安装失败："+(installing->error.empty()?std::string("未知错误"):installing->error);
                notice=installing->error;
            }
            installNoticeError=!success;
            lastInstallPaint=Clock::now();
            installing.reset();
            changed=true;
        }
        if (installing) {
            const auto now=Clock::now();
            if (now-lastInstallPaint>=std::chrono::milliseconds(150)) {
                lastInstallPaint=now;
                changed=true;
            }
        } else if (!installQueue.empty()) {
            installing=std::move(installQueue.front());
            installQueue.erase(installQueue.begin());
            installNotice.clear();
            lastInstallPaint=Clock::now();
            if (R_SUCCEEDED(threadCreate(&installWorker,installWork,installing.get(),nullptr,128*1024,0x2c,-2))) {
                if (R_SUCCEEDED(threadStart(&installWorker))) return true;
                threadClose(&installWorker);
            }
            installing.reset();
            notice="无法启动安装任务";
            changed=true;
        }
        return changed;
    }
    static void run(void* opaque) {
        auto& t = *static_cast<Task*>(opaque);
        try {
            if(t.localMerge)t.result=ntream::finishSegments(taskDirectory(t.relativeDirectory),t.name,t.progress);
            else {
            t.progress.total.store(t.cloudFile.bytes);
            auto grant=ntream::requestQuarkDownload(t.session,t.cloudFile,&t.progress.cancel);
            t.authorizing.store(false);
            if(!grant.ok())t.result.error=grant.error;
            else t.result=ntream::downloadAuthorizedHttps(grant.url,taskDirectory(t.relativeDirectory),t.name,t.progress,grant.session,t.cloudFile.bytes);
            for(std::size_t i=0;i<grant.session.size();++i)static_cast<volatile char*>(&grant.session[0])[i]=0;
            }
        }catch(...){t.result.error="Download worker failed";}
        for(std::size_t i=0;i<t.session.size();++i)static_cast<volatile char*>(&t.session[0])[i]=0;
        t.session.clear();t.authorizing.store(false);
        t.done.store(true,std::memory_order_release);
    }
    static std::string transferStatus(const Task& task, std::uint64_t received, std::uint64_t total) {
        if(task.progress.merging.load())return "正在写入 SD 卡";
        if (task.authorizing.load()) return "获取下载地址";
        if (task.progress.pause.load()) return "已暂停";
        const auto rate = task.currentRate;
        const auto speed = rate ? ntream::formatDownloadBytes(rate)+"/s" : "—";
        const auto eta = rate && total > received ?
            ntream::formatDownloadEta((total-received+rate-1)/rate) : total && received>=total ? "00:00" : "--:--";
        return speed+"  ·  剩 "+eta;
    }
    static const char* stateText(State state) {
        switch (state) {
            case State::Waiting: return "等待下载";
            case State::Running: return "下载中";
            case State::Complete: return "已完成";
            case State::Failed: return "下载失败";
            case State::Interrupted: return "已中断";
            default: return "已取消";
        }
    }
    static std::string foldName(std::string value) {
        for(char& c:value)if(c>='A'&&c<='Z')c=static_cast<char>(c+32);
        return value;
    }
    bool enqueueCloudImpl(const std::vector<ntream::CloudEntry>& files,std::uint64_t epoch,std::string& message,bool autoInstall,bool downloadAgain=false,const DownloadGame& game={}) {
        if(!ready||files.empty()||epoch!=cloud.accountGeneration()){message="网盘未连接";return false;}
        std::set<std::string> names;
        for(const auto& t:tasks)if(t->state==State::Waiting||t->state==State::Running)names.insert(foldName(taskDirectory(t->relativeDirectory)+"/"+t->name));
        std::vector<ntream::CloudEntry> accepted;
        std::size_t skipped=0;
        for(auto e:files){
            if(e.directory||!validRelativeDirectory(e.relativeDirectory)||!ntream::validCloudId(e.id)||!ntream::validDownloadName(e.name)){
                message="所选文件名不符合 SD 卡规则或不是文件";return false;
            }
            if(e.bytes>ntream::MaxDownloadBytes){message="所选文件超过单文件上限 64 GiB";return false;}
            auto outputKey=[&]{return foldName(taskDirectory(e.relativeDirectory)+"/"+e.name);};
            if(names.count(outputKey()) || std::any_of(tasks.begin(),tasks.end(),[&](const auto& t){
                return (t->state==State::Interrupted||t->state==State::Failed) && t->cloudFile.id==e.id &&
                    foldName(taskDirectory(t->relativeDirectory)+"/"+t->name)==outputKey();
            })){++skipped;continue;}
            struct stat st{};
            if(stat((taskDirectory(e.relativeDirectory)+"/"+e.name).c_str(),&st)==0){
                if(!downloadAgain){++skipped;continue;}
                const auto original=e.relativeDirectory;
                bool available=false;
                for(unsigned n=1;n<=32;++n){
                    e.relativeDirectory="Redownload-"+std::to_string(n)+(original.empty()?"":"/"+original);
                    if(!validRelativeDirectory(e.relativeDirectory))break;
                    if(names.count(outputKey()))continue;
                    if(stat((taskDirectory(e.relativeDirectory)+"/"+e.name).c_str(),&st)!=0){
                        if(errno==ENOENT)available=true;
                        break;
                    }
                }
                if(!available){message="无法为重新下载分配保存路径";return false;}
            }else if(errno!=ENOENT){
                message="无法检查 SD 卡下载路径";return false;
            }
            names.insert(outputKey());
            accepted.push_back(e);
        }
        if(accepted.empty()){
            message="文件已存在或已有任务，请检查下载管理（跳过 "+std::to_string(skipped)+" 项）";
            notice=message;return false;
        }
        if(accepted.size()>32-tasks.size()){message="任务上限 32，请先清理已结束任务";return false;}
        if(autoInstall){
            for(const auto& e:accepted){
                if(!ntream::isNroName(e.name)&&!ntream::isGamePackageName(e.name)){
                    message="仅支持安装 NRO、NSP、NSZ、XCI 或 XCZ 文件";return false;
                }
            }
            for(const auto& e:accepted){
                if(ntream::isNroName(e.name)&&!ntream::nroInstallTargetAvailable("sdmc:/switch",e.name)){
                    message="SD:/switch/ 下已有同名文件或不可访问，未覆盖";return false;
                }
            }
        }
        const auto first=tasks.size();
        const auto batch=accepted.size()>1 || !accepted.front().relativeDirectory.empty() ? ++lastBatch : 0;
        for(const auto& e:accepted){
            auto t=std::make_unique<Task>();t->fromCloud=true;t->cloudFile=e;t->progress.sourceId=e.id;t->name=e.name;t->relativeDirectory=e.relativeDirectory;
            t->accountEpoch=epoch;t->batchId=batch;t->game=game;
            t->installAfterDownload=autoInstall;t->progress.total.store(e.bytes);tasks.push_back(std::move(t));
        }
        filter=Filter::All;markedTasks.clear();expandedGames.clear();selectedGroupRow=!game.title.empty();
        taskSelected=first;cloudPage=false;returnToCloud=true;taskDetails=false;
        notice="已加入 "+std::to_string(accepted.size())+" 个下载任务";
        if(skipped)notice+="，已跳过 "+std::to_string(skipped)+" 个已存在/重复文件";
        if (autoInstall){
            const bool allNro=std::all_of(accepted.begin(),accepted.end(),
                [](const ntream::CloudEntry& e){return ntream::isNroName(e.name);});
            notice+="；下载完成后自动安装 "+std::to_string(accepted.size())+" 个"+
                (allNro?" NRO":"游戏安装包");
        }
        saveHistory();
        message=notice;
        if(historyError)message+="；任务已入队，下载历史写入失败";
        return true;
    }
    void removePartialsFor(const Task& task) {
        const auto dir = taskDirectory(task.relativeDirectory);
        const auto base=ntream::downloadPartialPath(dir,task.name,task.progress.sourceId);
        std::remove(base.c_str());
        std::remove((base + ".resume").c_str());
        std::remove((base + ".resume.tmp").c_str());
        for (int i = 0; i < 8; ++i) std::remove((base + ".seg" + std::to_string(i)).c_str());
    }
    bool deleteLocal(const std::string& path, bool missingOk) {
        if (installationUses(path)) {notice="该文件正在等待安装或安装中";return false;}
        struct stat info{};
        if (stat(path.c_str(), &info) != 0) {
            if (missingOk && errno == ENOENT) return true;
            notice="无法读取所选文件";return false;
        }
        if (!S_ISREG(info.st_mode)) {notice="只能删除普通文件";return false;}
        if (unlink(path.c_str()) != 0) {notice="删除失败，请检查 SD 卡";return false;}
        return true;
    }
    static constexpr int menuLeft = 888;
    static constexpr int menuWidth = 356;
    static constexpr int menuRowHeight = 40;
    static const std::string& gameOf(const Task& t) {return t.game.title;}
    bool gameExpanded(const std::string& key) const { return expandedGames.count(key)!=0; }
    void pruneExpandedGames() {
        for(auto it=expandedGames.begin();it!=expandedGames.end();) {
            if(!groupCount(*it)) it=expandedGames.erase(it);
            else ++it;
        }
    }
    void toggleGameExpanded(const std::string& key) {
        if(!expandedGames.erase(key)) expandedGames.insert(key);
    }
    std::size_t groupCount(const std::string& key) const {
        return static_cast<std::size_t>(std::count_if(tasks.begin(),tasks.end(),
            [&](const auto& task){return gameOf(*task)==key;}));
    }
    bool isGroupHeader(std::size_t index) const {
        if(index>=tasks.size())return false;
        const auto& key=gameOf(*tasks[index]);
        if(filter!=Filter::All || key.empty() || groupCount(key)<2)return false;
        for(std::size_t i=0;i<index;++i) if(gameOf(*tasks[i])==key) return false;
        return true;
    }
    struct TaskRow { std::size_t index; bool group; };
    bool selectedGroupRow=true;
    std::vector<TaskRow> visibleTaskRows() const {
        std::vector<TaskRow> rows;
        std::set<std::string> seen;
        for(std::size_t i=0;i<tasks.size();++i) {
            if(!onPage(*tasks[i]))continue;
            if(filter!=Filter::All || gameOf(*tasks[i]).empty()){rows.push_back({i,false});continue;}
            const auto& key=gameOf(*tasks[i]);
            if(!seen.insert(key).second)continue;
            const bool group=isGroupHeader(i);
            rows.push_back({i,group});
            if(group && gameExpanded(key))
                for(std::size_t j=i;j<tasks.size();++j)
                    if(gameOf(*tasks[j])==key)rows.push_back({j,false});
        }
        return rows;
    }
    std::size_t selectedRow(const std::vector<TaskRow>& rows) const {
        for(std::size_t i=0;i<rows.size();++i)
            if(rows[i].index==taskSelected && rows[i].group==selectedGroupRow)return i;
        for(std::size_t i=0;i<rows.size();++i)if(rows[i].index==taskSelected)return i;
        if(taskSelected<tasks.size()){
            const auto key=gameOf(*tasks[taskSelected]);
            for(std::size_t i=0;i<rows.size();++i)if(gameOf(*tasks[rows[i].index])==key)return i;
        }
        return 0;
    }
    void selectRow(const TaskRow& row) {
        taskSelected=row.index;
        selectedGroupRow=row.group;
    }
    void normalizeSelectedTask(const std::vector<TaskRow>& rows) {
        if(rows.empty()){taskSelected=0;selectedGroupRow=true;return;}
        selectRow(rows[selectedRow(rows)]);
    }
    int menuTop() const {
        const auto selected = selectedRow(visibleTaskRows());
        const int rowTop = rowsTop+static_cast<int>(selected%rowsPerPage())*rowHeight();
        return std::min(rowTop, 608-menuHeight());
    }
    int menuHeight() const {return 94+static_cast<int>(actions.size())*menuRowHeight;}
    enum class OutputState { Present, Missing, Changed };
    static OutputState outputState(const Task& task) {
        struct stat info{};
        const auto path=taskDirectory(task.relativeDirectory)+"/"+task.name;
        if (stat(path.c_str(), &info)!=0)
            return errno==ENOENT ? OutputState::Missing : OutputState::Changed;
        const auto expected=task.progress.total.load();
        return S_ISREG(info.st_mode) && info.st_size>=0 &&
            static_cast<std::uint64_t>(info.st_size)==expected ? OutputState::Present : OutputState::Changed;
    }
    std::string selectedGroup() const {
        if(taskSelected>=tasks.size())return {};
        const auto key=gameOf(*tasks[taskSelected]);
        return selectedGroupRow && isGroupHeader(taskSelected) ? key : std::string();
    }
    bool rowMarked(std::size_t index,bool group) const {
        if(index>=tasks.size())return false;
        if(!group)return markedTasks.count(index)!=0;
        const auto key=gameOf(*tasks[index]);
        for(std::size_t i=0;i<tasks.size();++i)
            if(gameOf(*tasks[i])==key && !markedTasks.count(i))return false;
        return true;
    }
    void toggleMark(std::size_t index,bool group) {
        if(index>=tasks.size())return;
        std::vector<std::size_t> indices{index};
        if(group) {
            const auto key=gameOf(*tasks[index]);indices.clear();
            for(std::size_t i=0;i<tasks.size();++i)if(gameOf(*tasks[i])==key)indices.push_back(i);
        }
        const bool all=std::all_of(indices.begin(),indices.end(),[&](auto i){return markedTasks.count(i)!=0;});
        for(auto i:indices)if(all)markedTasks.erase(i);else markedTasks.insert(i);
        notice="已选择 "+std::to_string(markedTasks.size())+" 项";
    }
    void toggleMarkAll() {
        const bool all=markedTasks.size()==pageCount();
        markedTasks.clear();
        if(!all)for(std::size_t i=0;i<tasks.size();++i)if(onPage(*tasks[i]))markedTasks.insert(i);
        notice=all?"已清空选择":"已选择全部 "+std::to_string(markedTasks.size())+" 项";
    }
    void openMarkedMenu() {
        bool canPause=false,canResume=false,canRetry=false,canInstall=false;
        for(std::size_t idx:markedTasks){
            if(idx>=tasks.size())continue;
            const auto& t=*tasks[idx];
            if(t.state==State::Running||t.state==State::Waiting){
                if(t.progress.pause.load())canResume=true;else canPause=true;
            }
            if(!t.historyOnly && (t.state==State::Failed||t.state==State::Cancelled||t.state==State::Interrupted))canRetry=true;
            if(t.historyOnly && t.fromCloud && !t.cloudFile.id.empty() &&
               (t.state==State::Failed||t.state==State::Cancelled||t.state==State::Interrupted))canRetry=true;
            if(t.state==State::Complete && outputState(t)==OutputState::Present &&
               (ntream::isGamePackageName(t.name)||ntream::isNroName(t.name)))canInstall=true;
        }
        actions.clear();
        if(std::any_of(markedTasks.begin(),markedTasks.end(),[&](auto i){return i<tasks.size() && tasks[i]->state==State::Complete;}))actions.push_back(DownloadAction::Forget);
        if(canInstall)actions.push_back(DownloadAction::MarkedInstall);
        if(canPause)actions.push_back(DownloadAction::MarkedPause);
        if(canResume || canRetry)actions.push_back(DownloadAction::MarkedResume);
        actions.push_back(DownloadAction::MarkedRemove);
        actions.push_back(DownloadAction::MarkedClear);
        selectedAction=0;markedMenu=true;actionMenu=true;
    }
    void finishMarkedRemove() {
        confirmMarkedRemove=false;
        const std::vector<std::size_t> chosen(markedTasks.begin(),markedTasks.end());
        markedTasks.clear();
        std::vector<std::size_t> eraseIdx;
        std::size_t removed=0,failures=0;
        for(std::size_t idx:chosen){
            if(idx>=tasks.size())continue;
            auto& t=*tasks[idx];
            if(t.state==State::Running){
                t.cancelRequested=true;t.progress.cancel.store(true);
                ++removed;continue;
            }
            if(t.state==State::Waiting){
                removePartialsFor(t);t.progress.received.store(0);
                t.state=State::Cancelled;++removed;continue;
            }
            const auto path=taskDirectory(t.relativeDirectory)+"/"+t.name;
            const auto state=outputState(t);
            bool ok=true;
            if(state==OutputState::Present) ok=deleteLocal(path,false);
            else if(state==OutputState::Changed) ok=false;
            if(!ok){++failures;continue;}
            if(state==OutputState::Missing || state==OutputState::Present) eraseIdx.push_back(idx);
            removePartialsFor(t);
            ++removed;
        }
        std::sort(eraseIdx.rbegin(),eraseIdx.rend());
        for(std::size_t idx:eraseIdx) if(idx<tasks.size())tasks.erase(tasks.begin()+idx);
        if(taskSelected>=tasks.size())taskSelected=tasks.empty()?0:tasks.size()-1;
        notice=failures?"部分文件删除失败，已保留对应任务":"已删除 "+std::to_string(removed)+" 项及本地文件";
        saveHistory();
    }
    void applyMarkedAction(DownloadAction action) {
        markedMenu=false;actionMenu=false;
        if(action==DownloadAction::MarkedClear){
            markedTasks.clear();notice="已取消选择";return;
        }
        if(action==DownloadAction::MarkedRemove){
            confirmMarkedRemove=true;return;
        }
        const std::vector<std::size_t> chosen(markedTasks.begin(),markedTasks.end());
        markedTasks.clear();
        if(action==DownloadAction::MarkedInstall){
            std::size_t count=0;
            for(std::size_t idx:chosen){
                if(idx>=tasks.size())continue;
                const auto& t=*tasks[idx];
                if(t.state==State::Complete && outputState(t)==OutputState::Present &&
                   (ntream::isGamePackageName(t.name)||ntream::isNroName(t.name))){
                    queueInstall(taskDirectory(t.relativeDirectory),t.name);++count;
                }
            }
            notice="已加入安装队列 "+std::to_string(count)+" 项";
        }else if(action==DownloadAction::MarkedPause||action==DownloadAction::MarkedResume){
            changeDownloads(action==DownloadAction::MarkedPause,chosen);
        }
    }
    void changeDownloads(bool pause,const std::vector<std::size_t>& indices){
        std::size_t count=0;
        notice.clear();
        for(auto i:indices){
            if(i>=tasks.size()) continue;
            auto& t=*tasks[i];
            if(t.state==State::Running || t.state==State::Waiting){
                if(t.progress.pause.load()==pause || t.cancelRequested) continue;
                t.progress.pause.store(pause);
                t.currentRate=0;t.sampledAt=Clock::now();t.sampledBytes=t.progress.received.load();
                ++count;
            }else if(!pause && retryTask(t)) ++count;
        }
        if(!count){
            if(notice.empty()) notice="没有可操作的任务";
            return;
        }
        saveHistory();
        if(pause) notice="已暂停 "+std::to_string(count)+" 个任务";
        else if(!cloud.sessionCheckPending()) notice="已继续 "+std::to_string(count)+" 个任务";
    }
    std::string groupLabel(const Task& task) const {
        return displayTitle(gameOf(task));
    }
    void deleteGameGroupFiles(const std::string& key) {
        std::size_t failures=0;
        for(auto it=tasks.begin();it!=tasks.end();) {
            const auto& task=**it;
            if(gameOf(task)!=key) {++it;continue;}
            const auto path=taskDirectory(task.relativeDirectory)+"/"+task.name;
            const auto state=outputState(task);
            if((task.state==State::Complete && state==OutputState::Changed) ||
               (task.state==State::Complete && state==OutputState::Present && !deleteLocal(path,false))) {
                ++failures;++it;continue;
            }
            removePartialsFor(**it);
            it=tasks.erase(it);
        }
        taskSelected=tasks.empty()?0:std::min(taskSelected,tasks.size()-1);
        markedTasks.clear();expandedGames.erase(key);
        notice=failures?"部分文件未删除，已保留对应任务":"整组下载已删除";
        saveHistory();
    }
    void applyBatchAction(DownloadAction action) {
        const auto id=selectedGroup();
        if(id.empty())return;
        actionMenu=false;
        if(action==DownloadAction::Details) {
            toggleGameExpanded(id);
            normalizeSelectedTask(visibleTaskRows());
            return;
        }
        if(action==DownloadAction::Remove) {
            removalGameGroup=id;removalName=groupLabel(*tasks[taskSelected]);
            confirmRemoval=true;return;
        }
        std::vector<std::size_t> members;
        for(std::size_t i=0;i<tasks.size();++i) if(gameOf(*tasks[i])==id) members.push_back(i);
        changeDownloads(action==DownloadAction::Pause,members);
    }
    void openActionMenu() {
        if(!markedTasks.empty()){openMarkedMenu();return;}
        if(taskSelected>=tasks.size())return;
        if(!selectedGroup().empty()) {
            const auto key=selectedGroup();
            bool canPause=false,canResume=false,canRetry=false;
            for(const auto& member:tasks) if(gameOf(*member)==key) {
                if(member->state==State::Running||member->state==State::Waiting) {
                    if(member->progress.pause.load())canResume=true;else canPause=true;
                }
                if((member->state==State::Failed||member->state==State::Cancelled||member->state==State::Interrupted) &&
                   (!member->historyOnly || !member->cloudFile.id.empty()))canRetry=true;
            }
            actions.clear();
            if(canPause)actions.push_back(DownloadAction::Pause);
            if(canResume || canRetry)actions.push_back(DownloadAction::ResumeBatch);
            actions.push_back(DownloadAction::Details);
            if(std::any_of(tasks.begin(),tasks.end(),[&](const auto& t){return gameOf(*t)==key && t->state==State::Complete;}))actions.push_back(DownloadAction::Forget);
            actions.push_back(DownloadAction::Remove);
            selectedAction=0;actionMenu=true;return;
        }
        actions.clear();
        const auto& task = *tasks[taskSelected];
        if ((task.state == State::Running || task.state == State::Waiting) && !task.authorizing.load() && !task.cancelRequested)
            actions.push_back(DownloadAction::Pause);
        if ((!task.historyOnly || (task.fromCloud && !task.cloudFile.id.empty())) &&
            (task.state == State::Failed || task.state == State::Cancelled || task.state == State::Interrupted))
            actions.push_back(DownloadAction::Retry);
        actions.push_back(DownloadAction::Details);
        if (task.state==State::Complete && ntream::isGamePackageName(task.name) &&
            outputState(task)==OutputState::Present) {
            actions.push_back(DownloadAction::InspectPackage);
            actions.push_back(DownloadAction::Install);
        }
        if (task.state==State::Complete && ntream::isNroName(task.name) &&
            outputState(task)==OutputState::Present) actions.push_back(DownloadAction::Install);
        if(task.state==State::Complete)actions.push_back(DownloadAction::Forget);
        actions.push_back(DownloadAction::Remove);
        selectedAction = 0;
        actionMenu = true;
    }
    void selectAction() {
        if(actions[selectedAction]==DownloadAction::Forget){
            const auto group=selectedGroup();
            std::size_t removed=0;
            for(std::size_t i=tasks.size();i-->0;){
                const bool chosen=markedMenu?markedTasks.count(i)!=0:group.empty()?i==taskSelected:gameOf(*tasks[i])==group;
                if(chosen && tasks[i]->state==State::Complete){
                    tasks.erase(tasks.begin()+i);
                    ++removed;
                }
            }
            markedTasks.clear();markedMenu=actionMenu=false;
            normalizeSelectedTask(visibleTaskRows());
            notice="已移除 "+std::to_string(removed)+" 条记录，文件已保留";
            saveHistory();return;
        }
        if(markedMenu){applyMarkedAction(actions[selectedAction]);return;}
        if(!selectedGroup().empty()) {applyBatchAction(actions[selectedAction]);return;}
        if (actions[selectedAction] == DownloadAction::InspectPackage) {
            actionMenu=false;
            inspectSelectedPackage();
            return;
        }
        if (actions[selectedAction] == DownloadAction::Install) {
            confirmInstall=true;
            return;
        }
        if (actions[selectedAction] == DownloadAction::Remove) {
            requestRemoval();
            return;
        }
        actionMenu = false;
        if (actions[selectedAction] == DownloadAction::Retry) retry();
        else if (actions[selectedAction] == DownloadAction::Pause) {
            auto& task = *tasks[taskSelected];
            if ((task.state != State::Running && task.state != State::Waiting) || task.authorizing.load() || task.cancelRequested) return;
            const bool pause = !task.progress.pause.load();
            task.progress.pause.store(pause);
            task.currentRate = 0;
            task.sampledAt = Clock::now();
            task.sampledBytes = task.progress.received.load();
            notice = pause ? "已暂停，可以在任务菜单中继续" : "正在继续下载";
        } else {
            detailOpened=Clock::now();
            nameScrolling=false;
            taskDetails=true;
        }
    }
    void requestRemoval() {
        if (taskSelected >= tasks.size()) return;
        removalTask = tasks[taskSelected].get();
        removalName = removalTask->name;
        confirmRemoval = true;
    }
    void finishRemoval() {
        confirmRemoval = false;
        actionMenu = false;
        if(!removalGameGroup.empty()) {
            const auto key=removalGameGroup;
            removalGameGroup.clear();
            bool stoppingAny = false;
            for (auto& w : workers) if (w.task &&
                (gameOf(*w.task)==key)) {
                pendingGameGroupDeletion=key;
                w.task->cancelRequested = true;
                w.task->progress.cancel.store(true);
                stoppingAny = true;
            }
            if (stoppingAny) { notice="正在停止整组任务，随后删除文件…"; return; }
            deleteGameGroupFiles(key);
            return;
        }
        auto& task = *removalTask;
        if (task.state == State::Running) {
            task.cancelRequested = true;
            task.progress.cancel.store(true);
            notice="正在取消并清理临时文件…";return;
        }
        if (task.state == State::Waiting) {
            removePartialsFor(task);task.progress.received.store(0);
            task.state=State::Cancelled;
            notice="任务已取消";
        } else {
            if (task.state == State::Complete) {
                const auto state=outputState(task);
                if (state==OutputState::Changed) {
                    notice="下载文件已变更或无法读取，未删除";return;
                }
                if (state==OutputState::Present && !deleteLocal(taskDirectory(task.relativeDirectory)+"/"+task.name, false)) return;
            }
            removePartialsFor(task);
            tasks.erase(tasks.begin()+taskSelected);
            if (taskSelected>=tasks.size()) taskSelected=tasks.empty()?0:tasks.size()-1;
            notice="已删除任务记录及其本地文件";
        }
        saveHistory();
    }
    bool retryTask(Task& t) {
        if (t.state!=State::Failed && t.state!=State::Cancelled && t.state!=State::Interrupted) return false;
        installNotice.clear();
        t.localMerge=localReady(t);
        if(!ready&&!t.localMerge){notice="网络不可用，请检查网络连接";return false;}
        if (t.historyOnly && !t.localMerge) {
            if (!t.fromCloud || t.cloudFile.id.empty()) {
                notice = t.fromCloud ? "历史记录缺少文件 ID，请从我的网盘重新添加" : "旧版直链记录无法续传，请重新添加";
                return false;
            }
        }
        if(!t.localMerge && t.fromCloud && !cloud.prepareDownloadSession()){
            notice=cloud.hasSavedSession()?"无法连接网盘，请检查网络后重试":"请先在「我的网盘」登录夸克";
            return false;
        }
        if(!t.localMerge && !t.historyOnly && t.fromCloud && t.accountEpoch!=cloud.accountGeneration()){
            notice="账号会话已切换，请从网盘重新添加文件";
            return false;
        }
        t.cancelRequested=false;t.waitingSpace=false;t.reusableScratch=0;
        t.progress.merging.store(false);t.progress.merged.store(0);
        t.progress.pause.store(false);
        if(t.fromCloud) {
            t.accountEpoch=cloud.accountGeneration();
            t.historyOnly=cloud.sessionCheckPending();
        }
        t.progress.cancel.store(false);
        t.progress.total.store(t.fromCloud?(t.cloudFile.bytes?t.cloudFile.bytes:t.progress.total.load()):0);
        t.done.store(false);t.error.clear();t.state=State::Waiting;
        notice=t.localMerge?"分段已齐全，准备本地合并":cloud.sessionCheckPending()?"正在连接夸克网盘…":"已加入下载队列";
        return true;
    }
    void retry() {
        if(taskSelected<tasks.size() && retryTask(*tasks[taskSelected])){
            if(filter!=Filter::All) filter=Filter::Active;
            saveHistory();
        }
    }
public:
    void sortCompletedDownloads() {
        std::set<const Task*> marked;
        for(auto idx:markedTasks)if(idx<tasks.size())marked.insert(tasks[idx].get());
        const auto* selected=taskSelected<tasks.size()?tasks[taskSelected].get():nullptr;
        std::stable_sort(tasks.begin(),tasks.end(),[](const auto& a,const auto& b) {
            const bool aComplete=a->state==State::Complete, bComplete=b->state==State::Complete;
            if(aComplete!=bComplete) return !aComplete;
            return aComplete && a->completedAt>b->completedAt;
        });
        markedTasks.clear();
        for(std::size_t i=0;i<tasks.size();++i)if(marked.count(tasks[i].get()))markedTasks.insert(i);
        if(selected) {
            const auto it=std::find_if(tasks.begin(),tasks.end(),[&](const auto& task){return task.get()==selected;});
            taskSelected=static_cast<std::size_t>(it-tasks.begin());
        }
    }
    explicit DownloadCenter(bool networkReady):ready(networkReady) {
        mkdir("sdmc:/switch",0777);mkdir("sdmc:/switch/Ntream",0777);mkdir(root,0777);
        if (!readHistory(historyPath)) historyLoadedFromBackup = readHistory(historyBackup);
        sortCompletedDownloads();
        taskSelected=0;
    }
    int sidebarIndex() const { return !visible ? 0 : cloudPage ? 1 : 2; }
    bool sidebarNavigationReady() const {
        return !visible || !(cloud.modalOpen() || taskDetails || actionMenu || markedMenu ||
                             confirmRemoval || confirmMarkedRemove || confirmInstall || showInspection);
    }
    bool open() const { return visible; }
    std::uint64_t accountGeneration() const { return cloud.accountGeneration(); }
    // Sidebar progress widget data: active task count and aggregate throughput.
    struct ProgressSummary { unsigned active = 0, waiting = 0; std::uint64_t bytesPerSecond = 0; unsigned percent=0; };
    void drawPointer(SearchUi& ui) const {
        if(mouseX>=0 && mouseY>=0){
            for(int dy=0;dy<17;++dy){
                const int w=dy<12?dy+1:4;
                const int x=mouseX+(dy<12?0:5+(dy-12)/2);
                ui.rect(x,mouseY+dy,w+2,1,RGBA8_MAXALPHA(16,24,36));
                if(dy && dy<16)ui.rect(x+1,mouseY+dy,w,1,RGBA8_MAXALPHA(250,252,255));
            }
        }
    }
    bool completionVisible() const {return !completionToast.empty() && ntream::settings::notify;}
    void drawCompletion(SearchUi& ui) const {
        if(!completionVisible())return;
        constexpr int x=410,y=635,w=620;
        ui.roundRect(x,y,w,56,14,ntream::theme::cardElevated);
        ui.roundRect(x+14,y+18,6,20,3,ntream::theme::mint);
        ui.filename(x+34,y+15,completionToast,19,ntream::theme::textPrimary,w-56);
    }
    bool pointer(int x,int y) {
        const bool moved=x!=mouseX || y!=mouseY;
        mouseX=x;mouseY=y;
        return moved;
    }
    bool overFilters() const {
        return !cloudPage && mouseX>=ntream::theme::contentX && mouseX<ntream::theme::contentX+filterCount*filterWidth &&
            mouseY>=filterTop && mouseY<filterTop+filterHeight;
    }
    void setParallelDownloads(int limit){parallelDownloads=std::clamp(limit,1,5);}
    ProgressSummary progressSummary() const {
        ProgressSummary s;
        std::uint64_t received=0,total=0;
        for (const auto& t : tasks) {
            if(t->progress.pause.load())continue;
            if (t->state == State::Running) ++s.active;
            else if (t->state == State::Waiting) ++s.waiting;
            if(t->state==State::Running)s.bytesPerSecond+=t->currentRate;
            if(t->state==State::Running || t->state==State::Waiting){
                const auto size=t->progress.total.load();
                total+=size;received+=std::min(size,t->progress.received.load());
            }
        }
        if(total)s.percent=static_cast<unsigned>(received*100/total);
        return s;
    }
    void restoreQuarkSession() { if(ready) cloud.restoreSessionForShare(); }
    bool quarkSessionPending() const { return cloud.sessionCheckPending(); }
    std::string quarkSession() const { return cloud.connectedSession(); }
    bool cloudScrollDrag(int dy) { return cloudPage ? cloud.scrollDrag(dy) : false; }
    void useCovers(const std::map<std::string,Cover>& cache){covers=&cache;}
    std::vector<std::string> visibleCovers() const {
        std::vector<std::string> urls;
        if(cloudPage || !visible)return urls;
        const auto rows=visibleTaskRows();
        const std::size_t n=rowsPerPage(), start=selectedRow(rows)/n*n;
        for(auto i=start;i<std::min(start+n,rows.size());++i){
            const auto& game=tasks[rows[i].index]->game;
            if(!game.cover.empty() && !gameExpanded(game.title))urls.push_back(game.cover);
        }
        return urls;
    }
    bool enqueueCloud(const std::vector<ntream::CloudEntry>& files,std::uint64_t epoch,std::string& message,bool autoInstall,bool downloadAgain=false,const DownloadGame& game={}){
        return enqueueCloudImpl(files,epoch,message,autoInstall,downloadAgain,game);
    }
    void show(bool tasksTab) { visible=true;markedTasks.clear();cloudPage=!tasksTab;returnToCloud=false;taskDetails=false;actionMenu=false;markedMenu=false;confirmRemoval=false;confirmInstall=false;showInspection=false;expandedGames.clear();notice.clear();if(cloudPage&&ready)cloud.show(); }
    void showQueuedDownloads(const std::string& message) { show(true); notice=message; }
    void hide() { visible=false; }
    void dismissCloudMenu() { cloud.dismissMenu(); }
    // Always call, even while showing the game browser.
    static std::uint64_t spaceFor(const Task& task){
        return ntream::downloadSpace(task.progress.total.load(),task.progress.received.load(),task.reserveMerge);
    }
    bool tick() {
        const bool expired=!completionToast.empty() && Clock::now()>=toastEnd;
        if(expired)completionToast.clear();
        bool changed=cloud.tick([&](const auto& files,auto epoch,auto& message,bool install){
            return enqueueCloudImpl(files,epoch,message,install);
        });
        changed=tickInstall()||changed||expired;
        if (inspection && inspection->done.load(std::memory_order_acquire)) {
            threadWaitForExit(&inspectionWorker);threadClose(&inspectionWorker);
            lastInspection=std::move(inspection->result);
            showInspection=true;
            notice=lastInspection.summary;
            inspection.reset();
            changed=true;
        }
        // Account session changed: cancel cloud workers tied to the old epoch.
        for (auto& w : workers)
            if (w.task && !w.task->localMerge && w.task->fromCloud && w.task->accountEpoch != cloud.accountGeneration())
                w.task->progress.cancel.store(true);
        // Reap completed workers.
        for (auto& w : workers) {
            if (!w.task || !w.task->done.load(std::memory_order_acquire)) continue;
            threadWaitForExit(&w.thread);threadClose(&w.thread);
            auto* t = w.task;
            t->currentRate=0;
            t->error=t->result.error;
            if(!t->error.empty() && !t->cancelRequested) notice=t->error;

            t->state=t->result.ok()?State::Complete:
                t->result.error=="Download cancelled"?State::Cancelled:
                t->progress.received.load()>0?State::Interrupted:State::Failed;
            t->progress.merging.store(false);
            t->localMerge=!t->result.ok() && !t->cancelRequested && localReady(*t);
            if (t->cancelRequested && t->result.ok() &&
                deleteLocal(taskDirectory(t->relativeDirectory)+"/"+t->name, true))
                t->state=State::Cancelled;
            if (t->cancelRequested && t->state==State::Cancelled) {
                removePartialsFor(*t);
                t->progress.received.store(0);
                notice="任务已取消，临时文件已清理";
            }
            if (t->state==State::Complete) {
                t->completedAt=std::time(nullptr);
                if(ntream::settings::notify){
                    completionToast="下载完成  ·  "+t->name;
                    toastEnd=Clock::now()+std::chrono::seconds(3);
                }
            }
            if (t->state==State::Complete && t->installAfterDownload && !t->cancelRequested)
                queueInstall(taskDirectory(t->relativeDirectory),t->name);
            w.task=nullptr;
            sortCompletedDownloads();
            saveHistory();
            changed=true;
        }
        const bool pendingGroupStillRunning=!pendingGameGroupDeletion.empty() &&
            std::any_of(workers.begin(),workers.end(),[&](const auto& w){
                return w.task && gameOf(*w.task)==pendingGameGroupDeletion;
            });
        if(!pendingGameGroupDeletion.empty() && !pendingGroupStillRunning) {
            const auto key=pendingGameGroupDeletion;
            pendingGameGroupDeletion.clear();
            deleteGameGroupFiles(key);
            changed=true;
        }
        // Launch up to kMaxConcurrentDownloads tasks in parallel.
        {
            int active=static_cast<int>(std::count_if(workers.begin(),workers.end(),[](const auto& slot){return slot.task!=nullptr;}));
            for (auto& slot : workers) {
                if(active>=parallelDownloads)break;
                if (slot.task) continue;
                Task* chosen=nullptr;
                for (auto& t:tasks) {
                    if(t->state!=State::Waiting || t->progress.pause.load() ||
                       (!pendingGameGroupDeletion.empty() && gameOf(*t)==pendingGameGroupDeletion)) continue;
                    if(!t->localMerge && (!ready || (t->fromCloud && cloud.sessionCheckPending())))continue;
                    chosen=t.get();
                    break;
                }
                if (!chosen) break;
                const auto size=chosen->progress.total.load();
                if(!chosen->waitingSpace)chosen->reserveMerge=chosen->fromCloud && size>=1024*1024;
                if(!chosen->waitingSpace && chosen->reserveMerge && chosen->progress.received.load()){
                    const auto base=ntream::downloadPartialPath(taskDirectory(chosen->relativeDirectory),
                                                                chosen->name,chosen->progress.sourceId);
                    struct stat st{};
                    if(chosen->localMerge && stat(base.c_str(),&st)==0 && S_ISREG(st.st_mode) && st.st_size>0 &&
                       std::uint64_t(st.st_size)<=size)chosen->reusableScratch=st.st_size;
                    if(stat(base.c_str(),&st)==0 && st.st_size>0 &&
                       access((base+".resume").c_str(),F_OK)!=0 && errno==ENOENT &&
                       access((base+".seg0").c_str(),F_OK)!=0 && errno==ENOENT)
                        chosen->reserveMerge=false;
                }
                const auto needed=ntream::remainingSpace(spaceFor(*chosen),chosen->reusableScratch);
                const auto freeBytes=sdAvailableBytes(active==0);
                if(freeBytes>=0){
                    auto budget=static_cast<std::uint64_t>(freeBytes);
                    for(const auto& running:workers)if(running.task)
                        budget=ntream::remainingSpace(budget,spaceFor(*running.task));
                    if(needed>budget){
                        if(active){
                            if(!chosen->waitingSpace)changed=true;
                            chosen->waitingSpace=true;
                            break;
                        }
                        chosen->waitingSpace=false;
                        chosen->state=State::Failed;
                        chosen->error="SD 卡空间不足，需要 "+ntream::formatDownloadBytes(needed)+
                            "，可用 "+ntream::formatDownloadBytes(freeBytes);
                        notice=chosen->error;saveHistory();changed=true;continue;
                    }
                }
                chosen->waitingSpace=false;
                if(const int error=prepareDirectory(*chosen)){
                    chosen->state=State::Failed;
                    chosen->error=error==ENOSPC?"SD 卡空间不足":error==EROFS?"SD 卡只读":
                        error==EEXIST?"目标文件已存在":error==ENOTDIR?"同名文件占用下载目录":
                        "无法创建下载目录（SD 错误 "+std::to_string(error)+"）";
                    notice=chosen->error;
                    saveHistory();changed=true;continue;
                }
                if(chosen->fromCloud&&!chosen->localMerge){
                    chosen->session=cloud.sessionFor(chosen->accountEpoch);
                    if(chosen->session.empty()){
                        chosen->state=State::Interrupted;
                        chosen->error=!cloud.hasSavedSession()?"登录已失效，请在「我的网盘」重新登录":
                            !cloud.sessionConnected()?"连接网盘失败，请检查网络后重试":"账号已切换，请从网盘重新添加";
                        notice=chosen->error;
                        saveHistory();changed=true;continue;
                    }
                    chosen->historyOnly=false;
                    if(notice=="正在连接夸克网盘…") notice="已连接夸克网盘";
                    chosen->authorizing.store(true);
                }
                chosen->progress.merging.store(chosen->localMerge);chosen->progress.merged.store(0);
                chosen->done.store(false);chosen->sampledAt=Clock::now();chosen->sampledBytes=chosen->progress.received.load();chosen->currentRate=0;chosen->idleSeconds=0;
                const int waiting=static_cast<int>(std::count_if(tasks.begin(),tasks.end(),[](const auto& t){
                    return t->state==State::Waiting && !t->progress.pause.load();
                }));
                chosen->progress.rangeConnections=ntream::downloadLanes(parallelDownloads,active,waiting);
                const auto created=threadCreate(&slot.thread,run,chosen,nullptr,512*1024,0x2c,-2);
                if (R_SUCCEEDED(created) && R_SUCCEEDED(threadStart(&slot.thread))) {
                    slot.task=chosen;
                    ++active;
                    chosen->state=State::Running;
                } else {
                    if(R_SUCCEEDED(created))threadClose(&slot.thread);
                    chosen->state=State::Failed;chosen->error="无法启动下载任务";chosen->authorizing.store(false);
                    for(std::size_t i=0;i<chosen->session.size();++i)static_cast<volatile char*>(&chosen->session[0])[i]=0;
                    chosen->session.clear();saveHistory();
                }
                changed=true;
            }
        }
        const auto now=Clock::now();
        for (auto& w : workers) if (w.task) {
            const auto received=w.task->progress.received.load();
            const double elapsed=std::chrono::duration<double>(now-w.task->sampledAt).count();
            const bool reset=w.task->progress.pause.load() || w.task->progress.merging.load() || received<w.task->sampledBytes;
            if(reset || elapsed>=1.0){
                if(reset){
                    w.task->currentRate=0;
                    w.task->idleSeconds=0;
                }else{
                    const auto delta=received-w.task->sampledBytes;
                    w.task->idleSeconds=delta?0:w.task->idleSeconds+elapsed;
                    const double fresh=delta/elapsed;
                    const double weight=elapsed/(3.0+elapsed);
                    w.task->currentRate=w.task->idleSeconds>=4.0?0:
                        static_cast<std::uint64_t>(w.task->currentRate*(1.0-weight)+fresh*weight);
                }
                w.task->sampledAt=now;
                w.task->sampledBytes=received;
            }
        }
        const auto sincePaint=Clock::now()-lastPaint;
        if (visible && hasRunningWorker() && sincePaint>=std::chrono::milliseconds(250)) changed=true;
        if (visible && ((taskDetails && nameScrolling) || (cloudPage && cloud.nameAnimationActive())) &&
            sincePaint>=std::chrono::milliseconds(40)) changed=true;
        return changed;
    }
    void stop() {
        for(auto& w:workers) if(w.task) w.task->progress.cancel.store(true);
        for (auto& w : workers) if (w.task) {
            threadWaitForExit(&w.thread);threadClose(&w.thread);
            w.task->state = w.task->result.ok() ? State::Complete : State::Interrupted;
            if (w.task->cancelRequested && w.task->result.ok() &&
                deleteLocal(taskDirectory(w.task->relativeDirectory)+"/"+w.task->name, true))
                w.task->state=State::Cancelled;
            if (w.task->state==State::Complete) w.task->completedAt=std::time(nullptr);
            w.task=nullptr;
        }
        saveHistory();
        if (installing) {
            installing->cancel.store(true);
            threadWaitForExit(&installWorker);threadClose(&installWorker);
            installing.reset();
        }
        installQueue.clear();
        if (inspection) {
            threadWaitForExit(&inspectionWorker);threadClose(&inspectionWorker);
            inspection.reset();
        }
        cloud.stop();
    }
    void input(u64 buttons,bool touched,int x,int y) {
        if (!installNotice.empty() && (buttons || touched)) installNotice.clear();
        if (showInspection) {
            if ((buttons&(HidNpadButton_A|HidNpadButton_B)) ||
                (touched && controls::inspectionBack.contains(x,y))) showInspection=false;
            return;
        }
        if (confirmInstall) {
            if(taskSelected>=tasks.size()){confirmInstall=false;actionMenu=false;return;}
            if ((buttons&HidNpadButton_B)||(touched && controls::downloadBack.contains(x,y)))
                confirmInstall=false;
            else if ((buttons&HidNpadButton_A)||(touched && controls::downloadNext.contains(x,y))) {
                const auto& task=*tasks[taskSelected];
                if(outputState(task)==OutputState::Present) queueInstall(taskDirectory(task.relativeDirectory),task.name);
                else notice="下载文件不存在或已变更";
                confirmInstall=false;actionMenu=false;markedMenu=false;
            }
            return;
        }
        if (confirmMarkedRemove) {
            if ((buttons & HidNpadButton_B) || (touched && controls::downloadBack.contains(x,y)))
                confirmMarkedRemove=false;
            else if ((buttons & HidNpadButton_A) || (touched && controls::downloadNext.contains(x,y)))
                finishMarkedRemove();
            return;
        }
        if (confirmRemoval) {
            if (removalGameGroup.empty() &&
                (!removalTask || taskSelected>=tasks.size() || tasks[taskSelected].get()!=removalTask)) {
                confirmRemoval=false;removalTask=nullptr;return;
            }
            if ((buttons & HidNpadButton_B) || (touched && controls::downloadBack.contains(x,y)))
                {confirmRemoval=false;removalGameGroup.clear();removalTask=nullptr;}
            else if ((buttons & HidNpadButton_A) || (touched && controls::downloadNext.contains(x,y)))
                finishRemoval();
            return;
        }
        if (actionMenu) {
            if ((markedMenu && markedTasks.empty()) || (!markedMenu && taskSelected>=tasks.size()) || actions.empty()) {
                actionMenu=false;markedMenu=false;return;
            }
            if (buttons & HidNpadButton_B) {actionMenu=false;markedMenu=false;return;}
            if ((buttons & HidNpadButton_Up) && selectedAction>0) --selectedAction;
            if ((buttons & HidNpadButton_Down) && selectedAction+1<actions.size()) ++selectedAction;
            if (touched) {
                const int top=menuTop();
                if (x<menuLeft || x>=menuLeft+menuWidth || y<top || y>=top+menuHeight()) {
                    actionMenu=false;markedMenu=false;
                } else if (y>=top+61) {
                    const auto offset=y-top-61;
                    const auto row=static_cast<std::size_t>(offset/menuRowHeight);
                    if (row<actions.size() && offset%menuRowHeight<35) {
                        selectedAction=row;
                        selectAction();
                    } else if (row>=actions.size()) {actionMenu=false;markedMenu=false;}
                }
            } else if (buttons & HidNpadButton_A) selectAction();
            return;
        }
        if(taskDetails){
            if(taskSelected>=tasks.size()){taskDetails=false;return;}
            if((buttons&(HidNpadButton_B|HidNpadButton_A))||
               (touched&&(!UiBox{420,150,730,430}.contains(x,y)||controls::detailsBack.contains(x,y))))taskDetails=false;
            return;
        }
        if(cloudPage&&cloud.modalOpen()){
            cloud.input(buttons,touched,x,y,[&](const auto& files,auto epoch,auto& message,bool install){
                return enqueueCloud(files,epoch,message,install);
            });return;
        }
        if(cloudPage){
            if(!cloud.input(buttons,touched,x,y,[&](const auto& files,auto epoch,auto& message,bool install){
                return enqueueCloud(files,epoch,message,install);
            }))visible=false;
            return;
        }
        const int tabX=ntream::theme::contentX;
        const bool tabTouch=touched && y>=filterTop && y<filterTop+filterHeight &&
            x>=tabX && x<tabX+filterWidth*filterCount;
        if(tabTouch || (buttons&(HidNpadButton_L|HidNpadButton_R))){
            const int direction=(buttons&HidNpadButton_L)?-1:1;
            const auto next=static_cast<Filter>(tabTouch?(x-tabX)/filterWidth:
                (static_cast<int>(filter)+direction+filterCount)%filterCount);
            if(next!=filter){
                filter=next;markedTasks.clear();expandedGames.clear();notice.clear();
                const auto nextRows=visibleTaskRows();
                normalizeSelectedTask(nextRows);
                if(!nextRows.empty())selectRow(nextRows.front());
            }
            return;
        }
        const std::size_t pageSize=rowsPerPage();
        pruneExpandedGames();
        const auto rows=visibleTaskRows();
        normalizeSelectedTask(rows);
        auto rowSelection=selectedRow(rows);
        if (touched && x>=ntream::theme::contentX) {
            if(y>=filterTop && y<filterTop+filterHeight && x>=1018 && x<ntream::theme::contentRight)
                buttons|=x<1140?HidNpadButton_ZL:HidNpadButton_ZR;
            else if (y>=rowsTop && y<rowsTop+rowHeight()*rowsPerPage()) {
                const auto row=static_cast<std::size_t>((y-rowsTop)/rowHeight());
                const auto index=rowSelection/pageSize*pageSize+row;
                if (index<rows.size()) {
                    rowSelection=index;
                    const bool header=rows[index].group;
                    if(header && x>=1196) buttons|=gameExpanded(gameOf(*tasks[rows[index].index]))?HidNpadButton_Left:HidNpadButton_Right;
                    else if(x<ntream::theme::contentX+((!header && gameExpanded(gameOf(*tasks[rows[index].index])))?72:36))buttons|=HidNpadButton_X;
                    else buttons|=HidNpadButton_A;
                }
            } else if (y>=674) {
                if (x>=ntream::theme::contentX && x<420) buttons|=HidNpadButton_B;
                else if (x>=430 && x<600) buttons|=HidNpadButton_X;
                else if (x>=610 && x<780) buttons|=HidNpadButton_Y;
                else if (x>=1024 && x<ntream::theme::contentRight) buttons|=HidNpadButton_A;
            }
        }
        if (buttons & HidNpadButton_B) {
            if(!expandedGames.empty()) {
                expandedGames.clear();
                normalizeSelectedTask(visibleTaskRows());
            }
            else if(returnToCloud){cloudPage=true;returnToCloud=false;notice.clear();}
            else visible=false;
            return;
        }
        if(rows.empty()) return;
        if ((buttons & HidNpadButton_ZL) && rowSelection>=pageSize) rowSelection-=pageSize;
        if ((buttons & HidNpadButton_ZR) && rowSelection/pageSize*pageSize+pageSize<rows.size())
            rowSelection=std::min(rowSelection+pageSize,rows.size()-1);
        if ((buttons & HidNpadButton_Up) && rowSelection>0) --rowSelection;
        if ((buttons & HidNpadButton_Down) && rowSelection+1<rows.size()) ++rowSelection;
        selectRow(rows[rowSelection]);
        if (buttons & HidNpadButton_X) { toggleMark(taskSelected,selectedGroupRow); return; }
        if (buttons & HidNpadButton_Y) { toggleMarkAll(); return; }
        if((buttons&HidNpadButton_Right) && selectedGroupRow && isGroupHeader(taskSelected)) {
            expandedGames.insert(gameOf(*tasks[taskSelected]));return;
        }
        if((buttons&HidNpadButton_Left) && selectedGroupRow && isGroupHeader(taskSelected)) {
            expandedGames.erase(gameOf(*tasks[taskSelected]));normalizeSelectedTask(visibleTaskRows());return;
        }
        if (buttons & HidNpadButton_A) {
            if(!markedTasks.empty()){openActionMenu();return;}
            // rowSelection is the canonical visible-row position. Resolve the
            // real task index again after navigation so a hidden child cannot
            // receive a group-header action after collapse.
            selectRow(rows[rowSelection]);
            openActionMenu();
        }
    }
    static std::string displayTitle(const std::string& title){
        const auto bar=title.find('|');
        return bar==0?title:title.substr(0,bar);
    }
    void drawDownloadCover(SearchUi& ui,const DownloadGame& game,int x,int y) const {
        if(covers && !game.cover.empty()){
            const auto it=covers->find(game.cover);
            if(it!=covers->end() && !it->second.pixels.empty()){
                ui.coverCropped(x,y,105,56,8,it->second);
                return;
            }
        }
        ui.roundRect(x,y,105,56,8,ntream::theme::focus);
        ui.themedIcon(x+40,y+16,14,ntream::theme::accent);
    }
    void drawInstallStrip(SearchUi& ui) {
        if (!installing) return;
        const auto accent=ntream::theme::accent,muted=ntream::theme::textSecondary,panel=ntream::theme::card;
        const int left=ntream::theme::contentX,width=ntream::theme::contentW;
        const auto& p=installing->progress;
        const auto done=p.done.load(), total=p.total.load();
        const auto stage=p.stage.load();
        const char* stageText=stage==0?"解析安装包":stage==1?"写入游戏内容":
            stage==2?"提交安装信息":"完成";
        ui.roundRect(left,628,width,52,12,panel);
        ui.filename(left+14,630,installing->name,15,muted,width-28);
        std::string status=std::string("正在安装 · ")+stageText+"  "+
            ntream::formatDownloadBytes(done)+(total?" / "+ntream::formatDownloadBytes(total):"");
        if (total) status+="  "+std::to_string(static_cast<int>(std::min<std::uint64_t>(100,done*100/total)))+"%";
        ui.text(left+14,650,status,15,accent,width-28);
        ui.meter(left+14,672,width-28,4,total?double(done)/total:0,accent);
    }
    void draw(SearchUi& ui, const std::string& version,bool concurrencyOpen=false,bool settingsSaved=true) {
        lastPaint=Clock::now();
        const std::uint32_t white=ntream::theme::textPrimary, muted=ntream::theme::textSecondary,
            textTertiary=ntream::theme::textTertiary,
            accent=ntream::theme::accent, panel=ntream::theme::card,
            focus=ntream::theme::focus;
        ui.begin();
        {
            SearchUi::SidebarProgress sp;
            const auto sum = progressSummary();
            sp.show = true; sp.active = sum.active; sp.waiting = sum.waiting; sp.bytesPerSecond = sum.bytesPerSecond; sp.percent=sum.percent;
            ui.drawSidebar(cloudPage?1:2, version,
                cloudPage ? (!cloud.connectedSession().empty() ? static_cast<const char* const*>(cloudHintsConnected)
                                             : static_cast<const char* const*>(cloudHintsGuest))
                          : static_cast<const char* const*>(downloadHints),
                cloudPage ? (!cloud.connectedSession().empty() ? 6 : 4) : 6, &sp);
        }
        if(sidebarNavigationReady()&&!concurrencyOpen)ui.themeButton();
        if(cloudPage){
            cloud.draw(ui,mouseX,mouseY);
            if(!installing && !cloud.modalOpen())drawCompletion(ui);
            if(installing && !cloud.modalOpen())drawInstallStrip(ui);
            drawPointer(ui);
            ui.end();return;
        }
        const int left=ntream::theme::contentX, width=ntream::theme::contentW;
        const auto summary=progressSummary();
        ui.text(left+6,24,"下载管理",ntream::theme::titleSize,white,200);
        if(!markedTasks.empty())ui.text(left+170,33,"已选 "+std::to_string(markedTasks.size())+" 项",17,accent,180);
        else if(!tasks.empty()){
            unsigned waiting=0,attention=0;
            for(const auto& t:tasks){
                waiting+=t->state==State::Waiting;
                attention+=t->state==State::Interrupted||t->state==State::Failed;
            }
            ui.text(left+170,33,std::to_string(tasks.size())+" 项  ·  排队 "+std::to_string(waiting)+
                "  ·  待处理 "+std::to_string(attention),16,attention?ntream::theme::gold:muted,260);
        }
        if(summary.bytesPerSecond)ui.text(690,27,ntream::formatDownloadBytes(summary.bytesPerSecond)+"/s",24,accent,280,true);
        ui.roundRect(1000,18,188,44,12,focus);
        ui.text(1014,30,"R3  同时下载 "+std::to_string(parallelDownloads),18,accent,162);
        ui.rect(left,filterTop+filterHeight-1,width,1,ntream::theme::separator);
        for(int i=0;i<filterCount;++i){
            const int x=left+i*filterWidth;
            const bool active=static_cast<int>(filter)==i;
            if(overFilters() && mouseX>=x && mouseX<x+filterWidth && !actionMenu && !concurrencyOpen)
                ui.roundRect(x+3,filterTop,filterWidth-6,filterHeight-4,9,focus);
            const int pad=i?24:36;
            ui.text(x+pad,filterTop+9,filters[i],20,active?accent:muted,filterWidth-pad);
            if(active)ui.roundRect(x+pad,filterTop+filterHeight-4,filterWidth-2*pad,4,2,accent);
        }
        const auto now=std::time(nullptr);
        std::tm today{};
        const bool hasToday=localtime_r(&now,&today)!=nullptr;
        pruneExpandedGames();
        const auto rows=visibleTaskRows();
        if(!actionMenu && !confirmRemoval && !confirmInstall && !taskDetails && !confirmMarkedRemove){
            normalizeSelectedTask(rows);
            for(auto it=markedTasks.begin();it!=markedTasks.end();){
                if(*it>=tasks.size() || !onPage(*tasks[*it]))it=markedTasks.erase(it);else ++it;
            }
        }
        const auto current=selectedRow(rows);
        const std::size_t pageSize=rowsPerPage();
        const auto base=current/pageSize*pageSize;
        if(rows.size()>pageSize) {
            ui.text(916,93,std::to_string(current/pageSize+1)+" / "+std::to_string((rows.size()+pageSize-1)/pageSize),17,muted,88,true);
            if(base) {ui.roundRect(1018,82,113,44,12,focus);ui.icon(1064,93,22,21,accent);}
            if(base+pageSize<rows.size()) {ui.roundRect(1144,82,113,44,12,focus);ui.icon(1190,93,22,22,accent);}
        }
        for(std::size_t i=base;i<std::min(base+pageSize,rows.size());++i) {
            const auto& t=*tasks[rows[i].index];
            const int y=rowsTop+static_cast<int>(i-base)*rowHeight();
            const auto& key=gameOf(t);
            const bool header=rows[i].group;
            const bool hovered=mouseX>=left&&mouseX<left+width&&mouseY>=y&&mouseY<y+74&&!actionMenu;
            if(header) {
                bool combining=false,needsMerge=false;
                unsigned count=0, done=0;
                bool running=false,waiting=false,paused=false,interrupted=false,authorizing=false;
                std::uint64_t groupReceived=0,groupTotal=0,groupRate=0;
                std::time_t latestComplete=0;
                for(const auto& member:tasks) if(gameOf(*member)==key) {
                    ++count;
                    if(member->state==State::Running || member->state==State::Waiting){
                        if(member->progress.pause.load()) paused=true;
                        else if(member->state==State::Waiting) waiting=true;
                        else if(member->authorizing.load()) authorizing=true;
                        else running=true;
                    }else if(member->state==State::Interrupted || member->state==State::Failed) interrupted=true;
                    if(member->state==State::Complete){
                        ++done;
                        latestComplete=std::max(latestComplete,member->completedAt);
                    }
                    combining|=member->progress.merging.load();
                    needsMerge|=pendingMerge(*member);
                    groupReceived+=member->progress.received.load();
                    groupTotal+=member->progress.total.load();
                    if(member->state==State::Running)groupRate+=member->currentRate;
                }
                const int pct=groupTotal?static_cast<int>(std::min<std::uint64_t>(100,groupReceived*100/groupTotal)):
                    (done==count?100:0);
                const bool expanded=gameExpanded(key);
                const int L=ntream::theme::contentX;
                const auto color=done==count?ntream::theme::mint:interrupted && !running && !waiting && !authorizing ? ntream::theme::gold : accent;
                ui.roundRect(L,y,width,74,12,i==current?ntream::theme::focus:hovered?ntream::theme::cardElevated:panel);
                if(i==current)ui.selection(2,L,y,74);
                ui.checkBox(L+12,y+28,18,rowMarked(rows[i].index,true),accent);
                const int labelX=L+161;
                drawDownloadCover(ui,t.game,L+42,y+9);
                ui.filename(labelX,y+7,displayTitle(key),20,white,993-labelX);
                ui.text(1000,y+10,std::to_string(done)+" / "+std::to_string(count)+" 项     "+std::to_string(pct)+"%",17,color,195,true);
                ui.icon(1212,y+29,23,expanded?9:11,expanded?accent:muted);
                std::string line;
                if(done==count){
                    std::tm finished{};
                    const auto date=hasToday && latestComplete>0 && localtime_r(&latestComplete,&finished)
                        ? ntream::formatDownloadDate(finished,today) : std::string{};
                    line="已完成  ·  "+ntream::formatDownloadBytes(groupTotal);
                    if(!date.empty())line+="  ·  "+date;
                }else{
                    line=combining?"合并中":running?"下载中":needsMerge?"待合并":authorizing?"获取下载地址":waiting?
                        (cloud.sessionCheckPending()?"连接网盘":"等待下载"):paused?"已暂停":interrupted?"已中断":"已取消";
                    line+="  ·  "+ntream::formatDownloadBytes(groupReceived)+" / "+ntream::formatDownloadBytes(groupTotal);
                }
                ui.text(labelX,y+35,line,16,muted,930-labelX);
                if(groupRate){
                    auto speed=ntream::formatDownloadBytes(groupRate)+"/s";
                    if(groupTotal>groupReceived) speed+="  ·  剩 "+ntream::formatDownloadEta((groupTotal-groupReceived+groupRate-1)/groupRate);
                    ui.text(934,y+35,speed,16,accent,261,true);
                }
                const int track=1195-labelX;
                ui.progress(i-base,"group:"+key,labelX,y+60,track,groupTotal?double(groupReceived)/groupTotal:pct/100.0,color);
                continue;
            }
            const bool child=!key.empty() && gameExpanded(key);
            const bool hasGame=!key.empty() && !child;
            const int L=ntream::theme::contentX;
            const int rowY=y+5;
            if(child){
                ui.rect(L+19,y,2,rowHeight(),ntream::theme::separator);
                ui.rect(L+19,rowY+30,17,2,ntream::theme::separator);
            }
            const int inset=child?42:0;
            ui.roundRect(L+inset,y,width-inset,74,12,i==current?ntream::theme::cardFocused:hovered?ntream::theme::cardElevated:child?ntream::theme::sidebar:panel);
            if(i==current)ui.selection(2,L+inset,y,74);
            const int checkX=L+inset+12, iconX=L+inset+41, textX=hasGame?L+161:L+inset+82;
            const int nameW=960-textX, statusW=nameW;
            const bool merging=t.progress.merging.load();
            const auto received=merging?t.progress.merged.load():t.progress.received.load(), total=t.progress.total.load();
            const bool completed=t.state==State::Complete;
            ui.checkBox(checkX,rowY+21,18,rowMarked(rows[i].index,header),accent);
            const auto fmt=ntream::gamePackageFormat(t.name);
            const int iconKind=fmt!=ntream::GamePackageFormat::Unsupported?1:ntream::isNroName(t.name)?2:3;
            if(hasGame)drawDownloadCover(ui,t.game,L+42,y+9);
            else ui.themedIcon(iconX,rowY+18,iconKind==1?14:iconKind==2?13:12,i==current?accent:ntream::theme::textSecondary);
            ui.filename(textX,rowY+(completed && !hasGame?18:2),hasGame?displayTitle(key):t.name,child?19:20,markedTasks.count(rows[i].index)?accent:white,nameW);
            if (completed) {
                if(hasGame)ui.filename(textX,rowY+32,t.name,15,muted,statusW);
                ui.icon(958,rowY+18,20,7,ntream::theme::mint);
                std::tm finished{};
                const auto date=hasToday && t.completedAt>0 && localtime_r(&t.completedAt,&finished)
                    ? ntream::formatDownloadDate(finished,today) : std::string{};
                ui.text(990,rowY+(date.empty()?18:5),ntream::formatDownloadBytes(total?total:received),20,white,262,true);
                if(!date.empty()) ui.text(990,rowY+33,date,15,muted,262,true);
                continue;
            }
            const auto status=t.progress.pause.load() && (t.state==State::Running || t.state==State::Waiting) ? "已暂停" :
                t.state==State::Waiting && t.waitingSpace?"等待释放空间":
                merging?"正在合并":pendingMerge(t)?"待合并":t.authorizing.load() ? "正在获取下载地址" : t.state==State::Waiting && cloud.sessionCheckPending()?"正在连接网盘":stateText(t.state);
            const auto statusColor = pendingMerge(t)?ntream::theme::gold:t.state==State::Failed || t.state==State::Interrupted ?
                ntream::theme::danger : t.progress.pause.load()?ntream::theme::gold:t.state==State::Running ? accent : muted;
            ui.filename(textX,rowY+30,t.error.empty()?std::string(status)+(total?"   "+std::to_string(std::min<std::uint64_t>(100,received*100/total))+"%":"")+(hasGame?"   ·   "+t.name:""):t.error,15,statusColor,statusW);
            auto size=ntream::formatDownloadBytes(received);
            if (total) size+=" / "+ntream::formatDownloadBytes(total);
            ui.text(990,rowY+5,size,17,white,262,true);
            if(pendingMerge(t)&&t.state!=State::Waiting)ui.text(990,rowY+33,"A  合并文件",16,statusColor,262,true);
            else if (t.state==State::Running && !t.progress.pause.load() && !t.authorizing.load())
                ui.text(990,rowY+33,transferStatus(t,received,total),16,statusColor,262,true);
            if (total) {
                ui.progress(i-base,t.relativeDirectory+"/"+t.name,textX,rowY+56,1252-textX,double(received)/total,statusColor);
            }
        }
        if(rows.empty()){
            ui.emptyState(left,rowsTop+48,width,3,tasks.empty()?"暂无下载任务":"没有符合条件的任务",
                          tasks.empty()?"从游戏详情或我的网盘添加下载任务":"选择「全部」查看其他任务");
        }
        if (installing) {
            drawInstallStrip(ui);
        } else if (!installNotice.empty()) {
            const auto color=installNoticeError?ntream::theme::danger:accent;
            ui.rect(ntream::theme::contentX,632,ntream::theme::contentW,46,panel);
            ui.rect(ntream::theme::contentX,632,4,46,color);
            ui.filename(ntream::theme::contentX+18,646,installNotice,17,color,936);
        } else {
            ui.text(990,635,sdSpaceLabel(),16,muted,262,true);
            const auto free=sdAvailableBytes();
            if(sdTotalBytes>0&&free>=0)ui.meter(1012,658,240,5,1.0-double(free)/sdTotalBytes,free<sdTotalBytes/10?ntream::theme::danger:accent);
            ui.filename(ntream::theme::contentX+6,640,!settingsSaved?"设置保存失败":historyError ? "下载历史保存失败，请检查 SD 卡" : completionVisible()?completionToast:notice,16,muted,980-left);
        }
        ui.roundRect(ntream::theme::contentX,668,ntream::theme::contentW,44,ntream::theme::radiusSmall,ntream::theme::sidebar,230);
        ui.text(left+14,679,expandedGames.empty()?"B  返回":"B  收起",17,muted,150);
        if(!rows.empty()){
            ui.text(446,679,"X  勾选",17,white,130);
            ui.text(626,679,markedTasks.size()==pageCount()?"Y  清空":"Y  全选",17,white,130);
            ui.roundRect(1024,672,226,36,12,focus);
            ui.text(1046,679,markedTasks.empty()?"A  任务操作":"A  批量操作",17,accent,190);
        }

        if(taskDetails&&taskSelected<tasks.size()){
            const auto& t=*tasks[taskSelected];
            ui.dialog({420,150,730,430});
            ui.dialogTitle(444,168,680,"下载详情",3);
            const auto elapsed=std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-detailOpened).count();
            nameScrolling=ui.scrollingFilename(444,222,t.name,22,white,680,elapsed);
            ui.text(444,270,std::string("状态：")+(t.progress.pause.load() && t.state==State::Running ? "已暂停" : t.progress.merging.load()?"正在合并":pendingMerge(t)?"待合并":t.authorizing.load()?"获取授权":stateText(t.state)),20,accent,680);
            ui.text(444,310,"进度："+ntream::formatDownloadBytes(t.progress.merging.load()?t.progress.merged.load():t.progress.received.load())+" / "+ntream::formatDownloadBytes(t.progress.total.load()),20,muted,680);
            ui.filename(444,350,"保存位置：SD:/downloads/"+t.relativeDirectory,20,muted,680);
            if(t.state == State::Running)
                ui.text(444,392,transferStatus(t,t.progress.received.load(),t.progress.total.load()),19,muted,680);
            if(t.historyOnly && t.state != State::Complete && t.error.empty())
                ui.text(444,392,pendingMerge(t)?"本地分段已齐全，选择「合并文件」即可完成":t.fromCloud?(!t.cloudFile.id.empty()?"在任务菜单选择「继续下载」即可恢复进度":"历史记录缺少文件 ID · 请从网盘重新添加"):"历史记录 · 旧版直链记录，仅可查看或删除",18,muted,680);
            if(!t.error.empty()){
                ui.filename(444,392,t.error,19,ntream::theme::danger,680);
                if(t.error.find("23018")!=std::string::npos)
                    ui.text(444,434,"请先测试较小文件，核对夸克下载权限。",18,muted,680);
                else ui.text(444,434,t.error.find("空间")!=std::string::npos?"清理 SD 卡后，在任务操作中选择重试":
                    t.error.find("登录")!=std::string::npos?"请前往我的网盘，重新扫码登录":"检查网络和保存目录，确认后手动继续或重试",17,muted,680);
            }
            const auto total=t.progress.total.load();
            if(total)ui.meter(444,476,680,6,double(t.progress.received.load())/total,accent);
            ui.button(controls::detailsBack,"A / B  返回",ButtonTone::Primary);
        }
        if (actionMenu && !confirmRemoval && !confirmInstall && !confirmMarkedRemove && !showInspection && !taskDetails) {
            if ((!markedMenu && taskSelected>=tasks.size()) || actions.empty()) {
                actionMenu=false;markedMenu=false;
            } else {
            const int top=menuTop();
            ui.dialog({menuLeft,top,menuWidth,menuHeight()});
            const bool group=!selectedGroup().empty();
            ui.text(menuLeft+12,top+8,markedMenu?"批量操作":group?"任务组":"任务管理",20,white,menuWidth-24);
            ui.filename(menuLeft+12,top+34,markedMenu?("已选 "+std::to_string(markedTasks.size())+" 项"):(group?groupLabel(*tasks[taskSelected]):tasks[taskSelected]->name),16,muted,menuWidth-24);
            const auto danger=ntream::theme::danger;
            for (std::size_t i=0;i<actions.size();++i) {
                const int y=top+61+static_cast<int>(i)*menuRowHeight;
                const auto action=actions[i];
                ui.row(menuLeft+8,y,menuWidth-16,35,i==selectedAction);
                const bool cancel=!markedMenu && (tasks[taskSelected]->state==State::Waiting ||
                    tasks[taskSelected]->state==State::Running);
                const char* label=action==DownloadAction::Forget?"移除已完成记录（保留文件）":markedMenu?
                    (action==DownloadAction::MarkedInstall?"安装所选游戏":
                     action==DownloadAction::MarkedPause?"暂停下载":
                     action==DownloadAction::MarkedResume?"继续下载":
                     action==DownloadAction::MarkedRemove?"删除任务及文件":"取消选择") :
                    group ?
                    (action==DownloadAction::Details?(gameExpanded(selectedGroup())?"收起文件":"展开文件"):
                     action==DownloadAction::Pause?"暂停全部":
                     action==DownloadAction::ResumeBatch?"继续全部":"删除任务组及文件") :
                    action==DownloadAction::Details?"任务详情":
                    action==DownloadAction::Retry?(pendingMerge(*tasks[taskSelected])?"合并文件":tasks[taskSelected]->state==State::Failed?"重试":tasks[taskSelected]->state==State::Cancelled?"重新下载":"继续下载"):
                    action==DownloadAction::Install?
                        (ntream::isGamePackageName(tasks[taskSelected]->name)?"安装游戏":"安装 NRO"):
                    action==DownloadAction::InspectPackage?"检查安装包":
                    action==DownloadAction::Pause?(tasks[taskSelected]->progress.pause.load()?"继续下载":"暂停下载"):
                    cancel?"取消下载":"删除任务及文件";
                const bool destructive=action==DownloadAction::Remove||action==DownloadAction::MarkedRemove;
                ui.icon(menuLeft+20,y+8,19,destructive?18:action==DownloadAction::Details?12:
                    action==DownloadAction::Forget?8:action==DownloadAction::Retry?17:16,destructive?danger:accent);
                ui.text(menuLeft+50,y+6,label,17,destructive?danger:white,menuWidth-64);
            }
            ui.text(menuLeft+12,top+menuHeight()-27,"A 确定    B 返回",15,muted,menuWidth-24);
            }
        }
        if (showInspection) {
            ui.dialog({350,174,820,390});
            ui.dialogTitle(380,194,750,"安装包结构预检",13);
            const auto format=lastInspection.format==ntream::GamePackageFormat::Nsp?"NSP":
                lastInspection.format==ntream::GamePackageFormat::Nsz?"NSZ":
                lastInspection.format==ntream::GamePackageFormat::Xci?"XCI":
                lastInspection.format==ntream::GamePackageFormat::Xcz?"XCZ":"不支持";
            ui.text(380,247,std::string("格式：")+format,19,muted,740);
            ui.text(380,282,"文件大小："+ntream::formatDownloadBytes(lastInspection.bytes),19,muted,740);
            ui.text(380,317,"容器表项："+std::to_string(lastInspection.entries),19,muted,740);
            ui.text(380,356,lastInspection.valid?"结果：结构边界检查通过":"结果：结构检查失败",19,
                lastInspection.valid?ntream::theme::mint:ntream::theme::danger,740);
            ui.filename(380,390,lastInspection.summary,16,white,760);
            ui.text(380,424,"此检查不解析包内容、不确认签名或安装授权",16,muted,760);
            ui.text(380,448,"可在任务操作菜单中选择「安装游戏」",15,muted,760);
            ui.button(controls::inspectionBack,"A / B  返回",ButtonTone::Primary);
        }
        if (confirmInstall && taskSelected<tasks.size()) {
            const bool game=ntream::isGamePackageName(tasks[taskSelected]->name);
            ui.dialog({410,200,720,355});
            ui.roundRect(432,280,676,54,12,ntream::theme::cardElevated);
            ui.dialogTitle(440,226,660,game?"安装游戏？":"安装 NRO？",13);
            ui.filename(440,292,tasks[taskSelected]->name,21,white,660);
            ui.text(440,354,game?"安装到 SD 卡内容存储，完成后可从主菜单启动":
                "复制到 SD:/switch/，从 Homebrew Menu 启动",19,muted,660);
            ui.button(controls::downloadBack,"B  返回");
            ui.button(controls::downloadNext,"A  确认安装",ButtonTone::Primary);
        }
        if (confirmMarkedRemove) {
            ui.dialog({410,200,720,355});
            ui.roundRect(432,280,676,54,12,ntream::theme::cardElevated);
            ui.dialogTitle(440,226,660,"删除所选文件？",18,true);
            ui.filename(440,292,"将删除所选 "+std::to_string(markedTasks.size())+" 项及其本地文件",21,white,660);
            ui.text(440,354,"此操作无法撤销，对应任务记录也会一并移除。",19,muted,660);
            ui.button(controls::downloadBack,"B  返回");
            ui.button(controls::downloadNext,"A  确认删除",ButtonTone::Danger);
        }
        if (confirmRemoval) {
            const bool groupRemoval=!removalGameGroup.empty();
            const bool cancel = !groupRemoval && removalTask && (removalTask->state == State::Waiting ||
                removalTask->state == State::Running);
            ui.dialog({410,200,720,355});
            ui.roundRect(432,280,676,54,12,ntream::theme::cardElevated);
            ui.dialogTitle(440,226,660,groupRemoval?"删除整组下载？":cancel?"取消下载？":"删除所选项目？",18,true);
            ui.filename(440,292,removalName,21,white,660);
            ui.text(440,354,groupRemoval?"将停止该组任务并删除组内已下载文件。":cancel?"停止任务并清理本次下载的数据。":
                "将删除对应的 SD 卡文件，此操作无法撤销。",19,muted,660);
            ui.button(controls::downloadBack,"B  返回");
            ui.button(controls::downloadNext,cancel?"A  确认取消":"A  确认删除",ButtonTone::Danger);
        }
        if(concurrencyOpen){
            ui.dialog({490,250,510,238});
            ui.dialogTitle(520,270,360,"同时下载任务数",3);
            ui.text(875,274,std::to_string(parallelDownloads)+" 项",20,accent,92,true);
            ui.meter(540,337,400,6,(parallelDownloads-1)/4.0,accent);
            for(int i=0;i<5;++i){
                const int x=540+i*100;
                ui.roundRect(x-5,335,10,10,5,i<parallelDownloads?accent:muted);
                ui.text(x-5,358,std::to_string(i+1),17,i==parallelDownloads-1?accent:muted,26);
            }
            const int knob=540+(parallelDownloads-1)*100;
            ui.roundRect(knob-13,327,26,26,13,accent);
            ui.roundRect(knob-6,334,12,12,6,panel);
            ui.text(520,390,"降低上限后，已运行的任务会继续。",16,muted,450);
            ui.text(520,434,"← / →  调整并发数",17,muted,280);
            ui.button(controls::sliderDone,"A / B  完成",ButtonTone::Primary);
        }
        drawPointer(ui);
        ui.end();
    }
};
