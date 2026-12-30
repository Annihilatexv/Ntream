#pragma once
#include "personal.hpp"
#include "history_records.hpp"
#include "library_status.hpp"
#include "queue_policy.hpp"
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
    std::string title, cover, pageUrl;
};
#include "storage_report.hpp"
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
        mutable bool outputChecked=false,filePresent=false;
        std::time_t completedAt=0;
        std::uint64_t batchId=0;
        bool installAfterDownload=false;
        bool manualStart=false,cancelRequested=false,parking=false;
        std::atomic<bool> authorizing{false};
        ntream::DownloadProgress progress;
        ntream::DownloadResult result;
        std::atomic<bool> done{false};
        State state = State::Waiting;
        Clock::time_point sampledAt{};
        std::uint64_t peak=0,sessionBytes=0,order=0;
        double seconds=0;
        std::array<std::uint64_t,8> laneRates{},lastLane{};
        std::array<std::uint64_t,36> graph{};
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
    enum class Filter { All, Active, Complete, Attention, Count };
    Filter filter=Filter::All;
    int mouseX=-1,mouseY=-1;
    static constexpr int filterCount=static_cast<int>(Filter::Count);
    static constexpr int filterWidth=132,filterTop=82,filterHeight=48;
    static constexpr const char* filters[filterCount]={"全部","进行中","已完成","需处理"};
    const std::map<std::string,Cover>* covers=nullptr;
    static constexpr int rowsPerPage(){return 6;}
    static constexpr int rowHeight(){return 80;}
    static constexpr int rowsTop=144;
    std::uint64_t nextOrder=0;
    std::string queryText,newDirectory;
    int limitIndex=0;
    static constexpr int limits[]={0,1,2,4,8,16,32};
    int sortMode=0,toolsIndex=0;
    bool toolsOpen=false,advanced=false,limitDirty=false;
    int sliderDrag=-1;
    std::array<std::uint64_t,filterCount> anchors{};
    static constexpr const char* sorts[]={"队列顺序","最新添加","名称","大小","完成时间","下载进度"};
    bool matches(const Task& t,Filter filter) const {
        if(!queryText.empty() && foldName(t.name+" "+t.game.title).find(queryText)==std::string::npos)return false;
        if(filter==Filter::All)return true;
        if(t.state==State::Running || t.state==State::Waiting)
            return filter==Filter::Active;
        if(t.state==State::Complete)return filter==Filter::Complete;
        if(t.state==State::Cancelled)return false;
        return filter==Filter::Attention;
    }
    bool onPage(const Task& t) const {return matches(t,filter);}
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
    enum class DownloadAction { Verify, Front,Earlier,Later,Last,RetryFailed,Merge, Forget, Details, Retry, Pause, ResumeBatch, InspectPackage, Install, Remove, MarkedPause, MarkedResume, MarkedRemove, MarkedInstall, MarkedClear };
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
        std::vector<char> data(3145729);
        const auto size = std::fread(data.data(), 1, data.size(), file);
        const bool readOk = !std::ferror(file);
        std::fclose(file);
        if (!readOk || size == data.size()) return false;
        try {
            auto doc = nlohmann::json::parse(data.data(), data.data()+size, nullptr, false);
            if(!history_records::unpack(doc))return false;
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
                task->game.pageUrl=item.value("pageUrl",std::string{});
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
                task->order=item.value("order",++nextOrder);nextOrder=std::max(task->order,nextOrder);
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
                else if (status == "interrupted" || status=="waiting" || queue_policy::restorePaused(status)) {
                    task->state = State::Interrupted;
                    task->manualStart=status=="waiting";task->progress.pause.store(queue_policy::restorePaused(status));
                }
                else return false;
                task->error=item.value("error",std::string{});
                if(task->state!=State::Complete)task->localMerge=localReady(*task);
                restored.push_back(std::move(task));
            }
            if(doc.contains("subdir")&&doc["subdir"].is_string()){
                auto dir=doc["subdir"].get<std::string>();
                if(validRelativeDirectory(dir))newDirectory=dir;
            }
            if(doc.contains("limit")&&doc["limit"].is_number_unsigned()&&doc["limit"]<7)limitIndex=doc["limit"].get<int>();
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
                    task->state == State::Cancelled ? "cancelled" :
                    task->progress.pause.load() ? "paused" : task->state==State::Waiting || task->manualStart ? "waiting" : "interrupted";
                rows.push_back({{"order",task->order},{"name", task->name}, {"directory", task->relativeDirectory}, {"gameTitle",task->game.title},{"pageUrl",task->game.pageUrl},{"gameCover",task->game.cover}, {"batch", task->batchId}, {"state", status}, {"error", task->state==State::Failed ? task->error : std::string{}}, {"quark", task->fromCloud}, {"keyed",!task->progress.sourceId.empty()}, {"fid", task->fromCloud ? task->cloudFile.id : std::string{}},
                    {"completedAt", task->state==State::Complete ? task->completedAt : 0}, {"received", task->progress.received.load()}, {"total", task->progress.total.load()}});
            }
            const auto data = history_records::pack(std::move(rows),newDirectory,limitIndex).dump();
            if (data.size() > 3145728) return false;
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
        bool ok = false,removeAfter=false;
        struct stat original{};
        ntream::GameInstallProgress progress;
        std::atomic<bool> cancel{false}, done{false};
    };
    std::unique_ptr<InstallJob> installing;
    std::vector<std::unique_ptr<InstallJob>> installQueue;
    Thread installWorker{};
    bool confirmInstall = false,removeAfterInstall=false,confirmBulk=false;
    std::uint64_t bulkBytes=0;
    Clock::time_point lastInstallPaint{};
    std::string installNotice;
    bool installNoticeError = false,installationView=false;
    std::vector<std::string>& installationHistory=personal::data.installs;
    std::size_t installationOffset=0;
    struct InspectionJob {
        std::string path,expected;
        std::atomic<bool> cancel{false};
        ntream::GamePackageInspection result;
        std::atomic<bool> done{false};
    };
    std::unique_ptr<InspectionJob> inspection;
    Thread inspectionWorker{};
    bool showInspection = false;
    ntream::GamePackageInspection lastInspection;
    static void inspectWork(void* opaque) {
        auto& job=*static_cast<InspectionJob*>(opaque);
        try {
            if(job.expected.empty())job.result=ntream::inspectGamePackage(job.path);
            else{
                std::vector<unsigned char> data(256*1024);
                std::unique_ptr<FILE,decltype(&std::fclose)> file(std::fopen(job.path.c_str(),"rb"),std::fclose);
                Sha256Context ctx{};sha256ContextCreate(&ctx);
                while(file&&!job.cancel.load()){
                    const auto n=std::fread(data.data(),1,data.size(),file.get());
                    if(!n)break;
                    sha256ContextUpdate(&ctx,data.data(),n);
                }
                if(!file||std::ferror(file.get())||job.cancel.load())job.result.summary="校验未完成，读取中断";
                else{
                    unsigned char digest[32]{};
                    sha256ContextGetHash(&ctx,digest);
                    std::string hex;
                    const char* digits="0123456789abcdef";
                    for(const auto c:digest){hex+=digits[c>>4];hex+=digits[c&15];}
                    job.result.summary=hex==job.expected?"SHA-256 校验通过":"SHA-256 不匹配，请勿安装";
                }
            }
        }
        catch (...) {job.result.summary="安装包预检任务失败";}
        job.done.store(true,std::memory_order_release);
    }
    void inspectSelectedPackage(bool verify=false) {
        if (inspection || taskSelected>=tasks.size()) return;
        const auto& task=*tasks[taskSelected];
        if (task.state!=State::Complete || outputState(task)!=OutputState::Present ||
            (!verify&&!ntream::isGamePackageName(task.name))) {
            notice="仅对大小核对通过的已完成 NSP/NSZ/XCI/XCZ 文件进行预检";return;
        }
        auto next=std::make_unique<InspectionJob>();
        next->path=taskDirectory(task.relativeDirectory)+"/"+task.name;
        if(verify){
            SwkbdConfig kb;
            if(R_FAILED(swkbdCreate(&kb,0))){notice="无法打开校验键盘";return;}
            swkbdConfigMakePresetDefault(&kb);swkbdConfigSetStringLenMax(&kb,64);
            swkbdConfigSetGuideText(&kb,"输入可信来源提供的 SHA-256（64 位）");
            char buf[260]{};
            const auto result=swkbdShow(&kb,buf,sizeof(buf));swkbdClose(&kb);
            if(R_FAILED(result))return;
            next->expected=foldName(buf);
            if(next->expected.size()!=64||next->expected.find_first_not_of("0123456789abcdef")!=std::string::npos){
                notice="请输入 64 位十六进制校验值";return;
            }
        }
        if (R_FAILED(threadCreate(&inspectionWorker,inspectWork,next.get(),nullptr,128*1024,0x2c,-2))) {
            notice="无法启动安装包预检";return;
        }
        if (R_FAILED(threadStart(&inspectionWorker))) {
            threadClose(&inspectionWorker);notice="无法启动安装包预检";return;
        }
        inspection=std::move(next);
        notice=verify?"正在校验 SHA-256，请稍候…":"正在检查 NSP/NSZ/XCI/XCZ 容器结构…";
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
    bool queueInstall(const std::string& directory,const std::string& name,bool removeAfter=false) {
        const bool game=ntream::isGamePackageName(name);
        const bool nro=ntream::isNroName(name);
        if (!game && !nro) {notice="请选择 NRO、NSP、NSZ、XCI 或 XCZ 安装包";return false;}
        if (nro && !ntream::nroInstallTargetAvailable("sdmc:/switch",name)) {
            notice="SD:/switch/ 下已有同名文件或不可访问，未覆盖";return false;
        }
        if (installationUses(directory+"/"+name) || installQueue.size()>=512) {
            notice=installQueue.size()>=512?"安装队列已满":"安装任务已存在";return false;
        }
        auto job=std::make_unique<InstallJob>();
        job->directory=directory;job->name=name;job->game=game;
        if(stat((directory+"/"+name).c_str(),&job->original)!=0||!S_ISREG(job->original.st_mode)){
            notice="安装文件不可访问";return false;
        }
        job->removeAfter=removeAfter&&game;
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
            if(success&&installing->removeAfter){
                const auto file=installing->directory+"/"+installing->name;
                for(auto& t:tasks)if(taskDirectory(t->relativeDirectory)+"/"+t->name==file)t->outputChecked=false;
                const auto& before=installing->original;
                struct stat now{};
                if(!stat(file.c_str(),&now)&&S_ISREG(now.st_mode)&&before.st_size==now.st_size&&
                   before.st_ino==now.st_ino&&before.st_mtime==now.st_mtime&&unlink(file.c_str())==0)
                    installNotice+=" · 已删除安装包";
                else installNotice+=" · 未清理，请核对文件";
            }
            installNoticeError=!success;
            installationHistory.insert(installationHistory.begin(),success?installNotice:installing->name+" · "+installNotice);
            if(installationHistory.size()>50)installationHistory.pop_back();
            personal::data.save();
            if(success)library_status::cache.clear();
            if(success&&!personal::data.installAlerts)installNotice.clear();
            notice.clear();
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
    static std::string packageLabel(const std::string& name){
        if(!ntream::isGamePackageName(name))return {};
        const auto lower=foldName(name);
        std::string label;
        if(lower.find("dlc")!=std::string::npos)label="DLC";
        else if(lower.find("update")!=std::string::npos||lower.find("[upd]")!=std::string::npos)label="更新";
        else if(lower.find("base")!=std::string::npos)label="本体";
        const auto pos=lower.find("[v");
        if(pos!=std::string::npos){
            const auto end=lower.find_first_not_of("0123456789.",pos+2);
            if(end!=std::string::npos&&end>pos+2&&end-pos<15&&lower[end]==']')label+=" "+lower.substr(pos+1,end-pos-1);
        }
        return label.empty()?"":label+"  ·  ";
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
            if(!newDirectory.empty())e.relativeDirectory=newDirectory+(e.relativeDirectory.empty()?"":"/"+e.relativeDirectory);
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
        const auto incomplete=std::count_if(tasks.begin(),tasks.end(),[](const auto& t){return t->state!=State::Complete&&t->state!=State::Cancelled;});
        if(incomplete+accepted.size()>512){message="待处理任务超过 512 项，请先完成部分下载";return false;}
        if(tasks.size()+accepted.size()>history_records::capacity){message="历史记录已满，请移除已完成记录";return false;}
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
            t->order=++nextOrder;t->accountEpoch=epoch;t->batchId=batch;t->game=game;
            t->installAfterDownload=autoInstall;t->progress.total.store(e.bytes);tasks.push_back(std::move(t));
        }
        queryText.clear();sortMode=0;filter=Filter::All;markedTasks.clear();expandedGames.clear();selectedGroupRow=!game.title.empty();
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
    static const std::string& gameOf(const Task& t) {return t.game.pageUrl.empty()?t.game.title:t.game.pageUrl;}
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
        if(key.empty() || groupCount(key)<2)return false;
        if(!onPage(*tasks[index]))return false;
        return true;
    }
    struct TaskRow { std::size_t index; bool group; };
    bool selectedGroupRow=true;
    std::vector<TaskRow> visibleTaskRows() const {
        std::vector<TaskRow> rows;
        std::set<std::string> seen;
        std::map<std::string,std::size_t> counts;
        std::vector<std::size_t> order;
        std::vector<double> fractions;
        for(std::size_t i=0;i<tasks.size();++i){
            if(!gameOf(*tasks[i]).empty())++counts[gameOf(*tasks[i])];
            if(!onPage(*tasks[i])){fractions.push_back(0);continue;}
            order.push_back(i);
            const auto& p=tasks[i]->progress;
            const auto total=p.total.load();
            fractions.push_back(total?double(p.received.load())/total:0);
        }
        if(sortMode)std::stable_sort(order.begin(),order.end(),[&](auto i,auto j){
            const auto& a=*tasks[i];const auto& b=*tasks[j];
            switch(sortMode){
                case 1:return a.order>b.order;
                case 2:return a.name<b.name;
                case 3:return a.cloudFile.bytes>b.cloudFile.bytes;
                case 4:return a.completedAt>b.completedAt;
                default:return fractions[i]>fractions[j];
            }
        });
        for(auto i:order) {
            if(!onPage(*tasks[i]))continue;
            if(gameOf(*tasks[i]).empty()){rows.push_back({i,false});continue;}
            const auto& key=gameOf(*tasks[i]);
            if(!seen.insert(key).second)continue;
            const bool group=counts[key]>1;
            rows.push_back({i,group});
            if(group && gameExpanded(key))
                for(auto j:order)
                    if(onPage(*tasks[j]) && gameOf(*tasks[j])==key)rows.push_back({j,false});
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
        const int rowTop = rowsTop+static_cast<int>(selected-firstVisible(selected))*rowHeight();
        return std::min(rowTop, 608-menuHeight());
    }
    int menuHeight() const {return 72+static_cast<int>(actions.size())*menuRowHeight;}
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
            if(onPage(*tasks[i]) && gameOf(*tasks[i])==key && !markedTasks.count(i))return false;
        return true;
    }
    void toggleMark(std::size_t index,bool group) {
        if(index>=tasks.size())return;
        std::vector<std::size_t> indices{index};
        if(group) {
            const auto key=gameOf(*tasks[index]);indices.clear();
            for(std::size_t i=0;i<tasks.size();++i)if(onPage(*tasks[i]) && gameOf(*tasks[i])==key)indices.push_back(i);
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
        auto any=[&](auto pred){return std::any_of(markedTasks.begin(),markedTasks.end(),[&](auto i){return i<tasks.size()&&pred(*tasks[i]);});};
        if(canResume||any([](const Task& t){return t.state==State::Interrupted&&!pendingMerge(t);}))actions.push_back(DownloadAction::MarkedResume);
        if(canRetry&&any([](const Task& t){return t.state==State::Failed&&!pendingMerge(t);}))actions.push_back(DownloadAction::RetryFailed);
        if(any([](const Task& t){return pendingMerge(t)&&t.state!=State::Waiting;}))actions.push_back(DownloadAction::Merge);
        if(any([](const Task& t){return t.state==State::Waiting;}))actions.push_back(DownloadAction::Front);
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
            if(t.state==State::Complete&&state==OutputState::Present)ok=deleteLocal(path,false);
            else if(t.state==State::Complete&&state==OutputState::Changed)ok=false;
            if(!ok){++failures;continue;}
            eraseIdx.push_back(idx);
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
        if(action==DownloadAction::MarkedInstall&&!confirmBulk){
            bulkBytes=0;
            for(auto i:markedTasks)if(i<tasks.size())bulkBytes+=tasks[i]->progress.total.load();
            confirmBulk=true;return;
        }
        if(action==DownloadAction::MarkedRemove){
            confirmMarkedRemove=true;return;
        }
        std::vector<std::size_t> chosen(markedTasks.begin(),markedTasks.end());
        markedTasks.clear();
        if(action==DownloadAction::MarkedInstall){
            confirmBulk=false;
            std::map<std::string,std::vector<std::size_t>> positions;
            for(std::size_t i=0;i<chosen.size();++i){
                if(chosen[i]>=tasks.size())continue;
                const auto& t=*tasks[chosen[i]];
                if(!t.game.pageUrl.empty()&&personal::packageKind(t.name,ntream::isGamePackageName(t.name))!=4)
                    positions[t.game.pageUrl].push_back(i);
            }
            for(const auto& group:positions){
                std::vector<std::size_t> order;
                for(auto i:group.second)order.push_back(chosen[i]);
                std::stable_sort(order.begin(),order.end(),[&](auto a,auto b){
                    return personal::packageKind(tasks[a]->name,true)<personal::packageKind(tasks[b]->name,true);
                });
                for(std::size_t i=0;i<order.size();++i)chosen[group.second[i]]=order[i];
            }
            queue_policy::InstallSummary summary;
            unsigned duplicates=0,full=0;
            for(std::size_t idx:chosen){
                if(idx>=tasks.size())continue;
                const auto& t=*tasks[idx];
                if(t.state==State::Complete && outputState(t)==OutputState::Present &&
                   (ntream::isGamePackageName(t.name)||ntream::isNroName(t.name))){
                    const bool queued=queueInstall(taskDirectory(t.relativeDirectory),t.name);
                    summary.add(queued);
                    if(!queued){duplicates+=notice=="安装任务已存在";full+=notice=="安装队列已满";}
                }else {summary.add(false);}
            }
            notice="已加入安装队列 "+std::to_string(summary.accepted)+" 项";
            if(summary.skipped)notice+=" · 重复 "+std::to_string(duplicates)+" · 队满 "+std::to_string(full)+
                " · 不可用 "+std::to_string(summary.skipped-duplicates-full);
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
            }else if(!pause && t.state==State::Interrupted && !pendingMerge(t) && retryTask(t)) ++count;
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
        return displayTitle(task.game.title);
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
            bool canPause=false,canResume=false,canRetry=false,canMerge=false;
            for(const auto& member:tasks) if(onPage(*member)&&gameOf(*member)==key) {
                if(member->state==State::Running||member->state==State::Waiting) {
                    if(member->progress.pause.load())canResume=true;else canPause=true;
                }
                const bool missing=member->historyOnly&&member->cloudFile.id.empty();
                if(pendingMerge(*member)&&member->state!=State::Waiting)canMerge=true;
                else if(member->state==State::Failed&&!missing)canRetry=true;
                if(queue_policy::groupResume(member->state==State::Interrupted,pendingMerge(*member),missing))canResume=true;
            }
            actions.clear();
            if(canPause)actions.push_back(DownloadAction::Pause);
            if(canResume)actions.push_back(DownloadAction::ResumeBatch);
            if(canRetry)actions.push_back(DownloadAction::RetryFailed);
            if(canMerge)actions.push_back(DownloadAction::Merge);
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
        if(task.state==State::Waiting){
            actions.push_back(DownloadAction::Front);actions.push_back(DownloadAction::Earlier);
            actions.push_back(DownloadAction::Later);actions.push_back(DownloadAction::Last);
        }
        if (task.state==State::Complete && ntream::isGamePackageName(task.name) &&
            outputState(task)==OutputState::Present) {
            actions.push_back(DownloadAction::InspectPackage);
            actions.push_back(DownloadAction::Install);
        }
        if (task.state==State::Complete && ntream::isNroName(task.name) &&
            outputState(task)==OutputState::Present) actions.push_back(DownloadAction::Install);
        if(task.state==State::Complete){
            if(outputState(task)==OutputState::Present)actions.push_back(DownloadAction::Verify);
            actions.push_back(DownloadAction::Forget);
        }
        actions.push_back(DownloadAction::Remove);
        selectedAction = 0;
        actionMenu = true;
    }
    void moveWaiting(DownloadAction op){
        std::vector<std::size_t> slots;
        for(std::size_t i=0;i<tasks.size();++i)if(tasks[i]->state==State::Waiting)slots.push_back(i);
        auto ids=slots;
        const auto* focused=taskSelected<tasks.size()?tasks[taskSelected].get():nullptr;
        if(op==DownloadAction::Front||op==DownloadAction::Last){
            std::stable_partition(ids.begin(),ids.end(),[&](auto i){return (markedTasks.count(i)!=0)==(op==DownloadAction::Front);});
        }else{
            auto pos=std::find(ids.begin(),ids.end(),taskSelected);
            if(pos==ids.end()){notice="任务已离开等待队列";return;}
            const int steps=reordering?std::max(1,std::abs(dragDistance)/rowHeight()):1;
            reordering=false;
            for(int n=0;n<steps;++n){
                if(op==DownloadAction::Earlier&&pos!=ids.begin()){std::iter_swap(pos,pos-1);--pos;}
                if(op==DownloadAction::Later&&pos+1!=ids.end()){std::iter_swap(pos,pos+1);++pos;}
            }
        }
        std::vector<std::unique_ptr<Task>> reordered;
        reordered.reserve(ids.size());
        for(auto i:ids)reordered.push_back(std::move(tasks[i]));
        for(std::size_t i=0;i<ids.size();++i){
            tasks[slots[i]]=std::move(reordered[i]);
            if(tasks[slots[i]].get()==focused)taskSelected=slots[i];
        }
        notice="已调整等待顺序，运行中的任务不受影响";saveHistory();
    }
    void editDownloadText(bool directory){
        SwkbdConfig kb;
        if(R_FAILED(swkbdCreate(&kb,0))){notice="当前模式无法打开键盘";return;}
        swkbdConfigMakePresetDefault(&kb);swkbdConfigSetStringLenMax(&kb,40);
        swkbdConfigSetInitialText(&kb,directory?newDirectory.c_str():queryText.c_str());
        swkbdConfigSetGuideText(&kb,directory?"SD:/downloads/ 子目录，留空恢复默认":"搜索游戏名或文件名");
        char text[192]{};
        if(R_SUCCEEDED(swkbdShow(&kb,text,sizeof(text)))){
            if(directory){
                if(!validRelativeDirectory(text))notice="目录名称无效";
                else{newDirectory=text;saveHistory();notice="新下载保存到 "+taskDirectory(newDirectory);}
            }else{queryText=foldName(text);filter=Filter::All;markedTasks.clear();}
        }
        swkbdClose(&kb);
    }
    static constexpr int trackLeft=700,trackWidth=456;
    static constexpr int trackY(int row){return 235+row*110;}
    void finishSlider(){
        sliderDrag=-1;
        if(limitDirty){saveHistory();limitDirty=false;}
    }
    void toolsInput(u64 keys,bool tap,int x,int y){
        if((keys&HidNpadButton_B)||(tap&&(!UiBox{642,104,572,512}.contains(x,y)||UiBox{1040,548,146,48}.contains(x,y)))){
            finishSlider();toolsOpen=false;return;
        }
        if(keys&HidNpadButton_Up)toolsIndex=(toolsIndex+3)%4;
        if(keys&HidNpadButton_Down)toolsIndex=(toolsIndex+1)%4;
        if(tap){
            if(y<414||y>=534)return;
            toolsIndex=y<474?2:3;
            keys|=(toolsIndex==2&&x<960)?HidNpadButton_Left:HidNpadButton_A;
        }
        const int d=(keys&HidNpadButton_Left)?-1:(keys&HidNpadButton_Right)?1:0;
        if(toolsIndex==0&&d)setParallelDownloads(parallelDownloads+d);
        if(toolsIndex==1&&d){
            limitIndex=std::clamp(limitIndex+d,0,6);limitDirty=true;
        }
        if(toolsIndex==2&&(d||(keys&HidNpadButton_A)))sortMode=(sortMode+(d<0?5:1))%6;
        if(toolsIndex==3&&(keys&HidNpadButton_A)){
            finishSlider();toolsOpen=false;editDownloadText(true);
        }
        if(toolsIndex<2&&(keys&HidNpadButton_A)){finishSlider();toolsOpen=false;}
    }
    void selectAction() {
        const auto op=actions[selectedAction];
        if(op==DownloadAction::Verify){actionMenu=false;inspectSelectedPackage(true);return;}
        if(op==DownloadAction::RetryFailed||op==DownloadAction::Merge){
            if(!markedMenu&&!selectedGroup().empty()){
                const auto key=selectedGroup();
                for(std::size_t i=0;i<tasks.size();++i)
                    if(onPage(*tasks[i])&&gameOf(*tasks[i])==key)markedTasks.insert(i);
            }
            std::size_t n=0;
            for(auto i:markedTasks)if(i<tasks.size()){
                auto& t=*tasks[i];
                if((op==DownloadAction::Merge?pendingMerge(t)&&t.state!=State::Waiting:t.state==State::Failed&&!pendingMerge(t))&&retryTask(t))++n;
            }
            if(n)notice="已提交 "+std::to_string(n)+" 项";
            actionMenu=markedMenu=false;markedTasks.clear();saveHistory();return;
        }
        if(op==DownloadAction::Front||op==DownloadAction::Last||op==DownloadAction::Earlier||op==DownloadAction::Later){
            if(!markedMenu)markedTasks.insert(taskSelected);
            moveWaiting(op);markedTasks.clear();actionMenu=markedMenu=false;return;
        }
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
            removeAfterInstall=false;confirmInstall=true;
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
            saveHistory();
            task.currentRate = 0;
            task.sampledAt = Clock::now();
            task.sampledBytes = task.progress.received.load();
            notice = pause ? "已暂停，可以在任务菜单中继续" : "正在继续下载";
        } else {
            detailOpened=Clock::now();
            nameScrolling=false;
            taskDetails=true;advanced=false;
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
        t.manualStart=false;t.cancelRequested=false;t.waitingSpace=false;t.reusableScratch=0;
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
    std::vector<std::string> storageItems() const {
        storage_report::Scan scan;
        for(const auto& t:tasks){
            auto dir=taskDirectory(t->relativeDirectory);
            scan.known.insert(ntream::downloadPartialPath(dir,t->name,t->progress.sourceId));
            if(t->state==State::Complete&&outputState(*t)!=OutputState::Present)
                scan.rows.push_back("缺失或已变化 · "+dir+"/"+t->name);
            if(pendingMerge(*t))scan.rows.push_back("可合并 · "+t->name);
        }
        scan.walk(root);
        scan.rows.insert(scan.rows.begin(),std::string(scan.incomplete?"部分扫描":"扫描完成")+" · 安装包 "+std::to_string(scan.packages)+
            " · 未关联 "+std::to_string(scan.orphans)+" · 疑似重复 "+std::to_string(scan.duplicates));
        return scan.rows;
    }
    std::string storageSummary() const {
        std::uint64_t completed=0,segments=0,partials=0;
        unsigned missing=0;
        std::set<std::string> checked;
        auto bytes=[&](const std::string& path)->std::uint64_t{
            struct stat st{};
            return checked.insert(path).second && stat(path.c_str(),&st)==0 &&
                S_ISREG(st.st_mode)&&st.st_size>0?st.st_size:0;
        };
        for(const auto& t:tasks){
            const auto dir=taskDirectory(t->relativeDirectory);
            if(t->state==State::Complete){
                t->outputChecked=false;
                const auto n=bytes(dir+"/"+t->name);
                completed+=n;
                if(!n&&outputState(*t)!=OutputState::Present)++missing;
                continue;
            }
            const auto base=ntream::downloadPartialPath(dir,t->name,t->progress.sourceId);
            partials+=bytes(base);
            for(int i=0;i<8;++i)segments+=bytes(base+".seg"+std::to_string(i));
        }
        return "记录内文件 "+ntream::formatDownloadBytes(completed)+"   分段 "+ntream::formatDownloadBytes(segments)+
            "   临时 "+ntream::formatDownloadBytes(partials)+"   异常 "+std::to_string(missing);
    }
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
        return !visible || !(confirmBulk || installationView || toolsOpen || cloud.modalOpen() || taskDetails || actionMenu || markedMenu ||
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
    void setCloudGrid(bool grid){cloud.gridMode=grid;cloud.revealSelection();}
    bool cloudGridEnabled()const{return cloud.gridMode;}
    int parallelLimit()const{return parallelDownloads;}
    bool sliderTouch(bool start,bool held,int x,int y){
        if(!toolsOpen)return false;
        if(start&&x>=trackLeft-24&&x<=trackLeft+trackWidth+24)
            for(int row=0;row<2;++row)if(std::abs(y-trackY(row))<=32)sliderDrag=toolsIndex=row;
        if(sliderDrag<0)return false;
        if(!held){finishSlider();return true;}
        const int steps=sliderDrag==0?4:6;
        const int index=(std::clamp(x-trackLeft,0,trackWidth)*steps+trackWidth/2)/trackWidth;
        if(sliderDrag==0)setParallelDownloads(index+1);
        else if(index!=limitIndex){limitIndex=index;limitDirty=true;}
        return true;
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
                total+=size;received+=std::min(size,t->progress.merging.load()?t->progress.merged.load():t->progress.received.load());
            }
        }
        if(total)s.percent=static_cast<unsigned>(received*100/total);
        return s;
    }
    void restoreQuarkSession() { if(ready) cloud.restoreSessionForShare(); }
    bool quarkSessionPending() const { return cloud.sessionCheckPending(); }
    std::string quarkSession() const { return cloud.connectedSession(); }
    int dragDistance=0;
    std::size_t scrollStart=0;
    bool fingerScroll=false;
    std::size_t firstVisible(std::size_t pos)const{
        return fingerScroll&&pos>=scrollStart&&pos<scrollStart+rowsPerPage()?scrollStart:pos/rowsPerPage()*rowsPerPage();
    }
    int fling=0,lastDrag=0;
    Clock::time_point dragAt{},flingAt{};
    std::uint64_t heldOrder=0;
    bool reordering=false;
    void beginScroll(int x,int y){
        dragDistance=fling=lastDrag=0;heldOrder=0;reordering=false;
        if(cloudPage||!sidebarNavigationReady()||!markedTasks.empty()||sortMode||x<ntream::theme::contentX||y<rowsTop||y>=rowsTop+rowsPerPage()*rowHeight())return;
        const auto rows=visibleTaskRows();
        const auto idx=firstVisible(selectedRow(rows))+(y-rowsTop)/rowHeight();
        if(idx<rows.size()&&!rows[idx].group&&tasks[rows[idx].index]->state==State::Waiting)
            heldOrder=tasks[rows[idx].index]->order;
    }
    bool dragTask(int dy,bool held){
        if(cloudPage)return cloud.scrollDrag(dy);
        if(held&&heldOrder&&sidebarNavigationReady()&&!lastDrag){
            reordering=true;dragDistance-=dy;notice="松开调整等待顺序";return true;
        }
        dragAt=Clock::now();lastDrag=dy;return cloudScrollDrag(dy);
    }
    void endScroll(){
        if(reordering){
            const auto it=std::find_if(tasks.begin(),tasks.end(),[&](const auto& t){return t->order==heldOrder;});
            if(it==tasks.end()||(*it)->state!=State::Waiting){reordering=false;notice="任务已开始，队列未调整";return;}
            taskSelected=it-tasks.begin();selectedGroupRow=false;
            moveWaiting(dragDistance<0?DownloadAction::Earlier:DownloadAction::Later);
        }else if(!cloudPage&&ntream::settings::motion&&Clock::now()-dragAt<std::chrono::milliseconds(85)){
            fling=std::clamp(lastDrag/12,-4,4);flingAt=Clock::now();
        }
    }
    bool cloudScrollDrag(int dy) {
        if(cloudPage)return cloud.scrollDrag(dy);
        if(!sidebarNavigationReady())return false;
        dragDistance+=dy;
        if(std::abs(dragDistance)<48)return false;
        const auto rows=visibleTaskRows();
        if(rows.size()<=rowsPerPage())return false;
        const auto pos=selectedRow(rows);
        const int base=int(firstVisible(pos));
        scrollStart=std::clamp(base+dragDistance/48,0,int(rows.size())-rowsPerPage());
        dragDistance%=48;fingerScroll=true;
        selectRow(rows[std::clamp(pos,scrollStart,scrollStart+rowsPerPage()-1)]);
        return true;
    }
    void useCovers(const std::map<std::string,Cover>& cache){covers=&cache;}
    std::vector<std::string> visibleCovers() const {
        std::vector<std::string> urls;
        if(cloudPage || !visible)return urls;
        const auto rows=visibleTaskRows();
        const std::size_t n=rowsPerPage(), start=firstVisible(selectedRow(rows));
        for(auto i=start;i<std::min(start+n,rows.size());++i){
            const auto& game=tasks[rows[i].index]->game;
            if(!game.cover.empty() && !gameExpanded(gameOf(*tasks[rows[i].index])))urls.push_back(game.cover);
        }
        return urls;
    }
    bool enqueueCloud(const std::vector<ntream::CloudEntry>& files,std::uint64_t epoch,std::string& message,bool autoInstall,bool downloadAgain=false,const DownloadGame& game={}){
        return enqueueCloudImpl(files,epoch,message,autoInstall,downloadAgain,game);
    }
    void show(bool tasksTab) { toolsOpen=false;sliderDrag=-1;visible=true;markedTasks.clear();cloudPage=!tasksTab;returnToCloud=false;taskDetails=false;actionMenu=false;markedMenu=false;confirmRemoval=false;confirmInstall=false;showInspection=false;expandedGames.clear();notice.clear();if(cloudPage&&ready)cloud.show(); }
    bool libraryFileReady(const Task& task)const{
        if(!task.outputChecked){
            task.filePresent=outputState(task)==OutputState::Present;
            task.outputChecked=true;
        }
        return task.filePresent;
    }
    std::string gameAction(const std::string& url)const{
        if(groupCount(url)>1)return "查看任务组";
        for(const auto& task:tasks)if(task->game.pageUrl==url&&task->state!=State::Cancelled&&task->state!=State::Complete){
            if(pendingMerge(*task)&&task->state!=State::Waiting)return "合并文件";
            if(task->progress.pause.load())return "继续下载";
            if(task->state==State::Interrupted)return task->manualStart?"启动下载":"恢复下载";
            if(task->state==State::Failed)return "查看失败原因";
            return "查看下载进度";
        }
        return "查看本地文件";
    }
    std::string previewDownload(const std::vector<std::pair<std::string,std::uint64_t>>& files,bool unknown)const{
        unsigned existing=0,queued=0,resume=0,invalid=0;
        std::uint64_t bytes=0;
        for(const auto& file:files){
            if(!ntream::validDownloadName(file.first)||file.second>ntream::MaxDownloadBytes){++invalid;continue;}
            const auto path=taskDirectory(newDirectory)+"/"+file.first;
            struct stat info{};
            if(stat(path.c_str(),&info)==0){++existing;continue;}
            bool found=false;
            for(const auto& task:tasks)if(task->relativeDirectory==newDirectory&&foldName(task->name)==foldName(file.first)){
                if(task->state==State::Running||task->state==State::Waiting){++queued;found=true;break;}
                if(task->state==State::Interrupted&&task->progress.received.load()){++resume;found=true;break;}
            }
            if(!found)bytes+=file.second;
        }
        const auto free=sdAvailableBytes();
        return "本地同名 "+std::to_string(existing)+" · 队列 "+std::to_string(queued)+" · 中断 "+std::to_string(resume)+
            " · 不支持 "+std::to_string(invalid)+"\n"+(unknown?"大小待确认":"预计新增 "+ntream::formatDownloadBytes(bytes))+
            " · SD "+(free<0?"空间未知":ntream::formatDownloadBytes(free)+" 可用")+(!unknown&&free>=0&&bytes>std::uint64_t(free)?" · 空间不足":"");
    }
    int gameProgress(const std::string& url) const {
        if(url.empty())return -1;
        std::uint64_t total=0,received=0;
        bool found=false,complete=true;
        for(const auto& task:tasks)if(task->game.pageUrl==url&&task->state!=State::Cancelled){
            if(task->state==State::Complete&&!libraryFileReady(*task))continue;
            found=true;complete&=task->state==State::Complete;
            total+=task->progress.total.load();received+=task->progress.received.load();
        }
        return !found?-1:complete?100:total?std::min(99,int(100.0*received/total)):0;
    }
    bool focusGame(const std::string& url){
        if(url.empty())return false;
        for(bool done:{false,true})for(std::size_t i=0;i<tasks.size();++i)
            if(tasks[i]->game.pageUrl==url&&tasks[i]->state!=State::Cancelled&&(tasks[i]->state==State::Complete)==done){
            show(true);filter=Filter::All;queryText.clear();taskSelected=i;
            expandedGames.insert(gameOf(*tasks[i]));selectedGroupRow=false;
            auto& task=*tasks[i];
            if(groupCount(url)==1){
                if(task.state==State::Interrupted||(pendingMerge(task)&&task.state==State::Failed)){
                    if(retryTask(task))saveHistory();
                }else if(task.progress.pause.load()&&(task.state==State::Waiting||task.state==State::Running))
                    changeDownloads(false,{i});
                else if(done||task.state==State::Failed){taskDetails=true;detailOpened=Clock::now();advanced=false;}
            }
            return true;
        }
        return false;
    }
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
            showInspection=inspection->expected.empty();
            notice=lastInspection.summary;
            inspection.reset();
            changed=true;
        }
        // Account session changed: cancel cloud workers tied to the old epoch.
        for (auto& w : workers)
            if (w.task && !w.task->localMerge && w.task->fromCloud && w.task->accountEpoch != cloud.accountGeneration())
                w.task->progress.cancel.store(true);
        // Release paused transfers without deleting resumable data.
        for(auto& w:workers) if(w.task && w.task->progress.pause.load() &&
            !w.task->cancelRequested && !w.task->done.load() && !w.task->authorizing.load()){
            w.task->parking=true;
            w.task->progress.cancel.store(true);
        }
        // Reap completed workers.
        for (auto& w : workers) {
            if (!w.task || !w.task->done.load(std::memory_order_acquire)) continue;
            threadWaitForExit(&w.thread);threadClose(&w.thread);
            auto* t = w.task;
            t->currentRate=0;
            if(queue_policy::park(t->parking,t->cancelRequested,t->result.ok()) &&
               t->result.error=="Download cancelled"){
                t->parking=false;
                t->progress.cancel.store(false);
                t->progress.merging.store(false);
                t->progress.activeRequests.store(0);
                t->localMerge=localReady(*t);
                t->state=State::Waiting;
                w.task=nullptr;
                saveHistory();changed=true;continue;
            }
            t->parking=false;
            t->progress.pause.store(false);
            t->error=t->result.error;
            if(!t->error.empty() && !t->cancelRequested) notice=t->error;

            t->state=t->result.ok()?State::Complete:
                t->result.error=="Download cancelled"?State::Cancelled:
                t->progress.received.load()>0?State::Interrupted:State::Failed;
            t->progress.activeRequests.store(0);t->progress.merging.store(false);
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
            int queueWindow=32-active;
            for (auto& t:tasks) {
                if(active>=parallelDownloads)break;
                if(t->state!=State::Waiting || t->progress.pause.load() ||
                   (!pendingGameGroupDeletion.empty() && gameOf(*t)==pendingGameGroupDeletion)) continue;
                if(!t->localMerge && (!ready || (t->fromCloud && cloud.sessionCheckPending())))continue;
                if(!t->waitingSpace && queueWindow--<=0)break;
                auto freeSlot=std::find_if(workers.begin(),workers.end(),[](const auto& w){return !w.task;});
                if(freeSlot==workers.end())break;
                auto& slot=*freeSlot;
                Task* chosen=t.get();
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
                const auto freeBytes=sdAvailableBytes(active==0&&!chosen->waitingSpace);
                if(freeBytes>=0){
                    auto budget=static_cast<std::uint64_t>(freeBytes);
                    for(const auto& running:workers)if(running.task)
                        budget=ntream::remainingSpace(budget,spaceFor(*running.task));
                    if(!queue_policy::fits(needed,budget)){
                        if(!chosen->waitingSpace)changed=true;
                        chosen->waitingSpace=true;
                        continue;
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
                chosen->progress.lanes.store(0);chosen->progress.activeRequests.store(0);chosen->progress.fallback.store(false);
                chosen->seconds=0;chosen->sessionBytes=chosen->peak=0;chosen->graph.fill(0);
                for(int i=0;i<8;++i){
                    chosen->progress.laneBytes[i].store(0);chosen->progress.laneSize[i].store(0);
                    chosen->lastLane[i]=chosen->laneRates[i]=0;
                }
                chosen->done.store(false);chosen->sampledAt=Clock::now();chosen->sampledBytes=chosen->progress.received.load();chosen->currentRate=0;chosen->idleSeconds=0;
                const int waiting=static_cast<int>(std::count_if(tasks.begin(),tasks.end(),[](const auto& t){
                    return t->state==State::Waiting && !t->progress.pause.load();
                }));
                chosen->progress.byteLimit=std::uint64_t(limits[limitIndex])*1024*1024;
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
                    auto& t=*w.task;
                    if(!t.authorizing.load()){
                        t.seconds+=elapsed;t.sessionBytes+=delta;t.peak=std::max(t.peak,std::uint64_t(fresh));
                        std::rotate(t.graph.begin(),t.graph.begin()+1,t.graph.end());t.graph.back()=std::uint64_t(fresh);
                        for(int i=0;i<8;++i){
                            const auto bytes=t.progress.laneBytes[i].load();
                            t.laneRates[i]=t.lastLane[i]&&bytes>=t.lastLane[i]?(bytes-t.lastLane[i])/elapsed:0;
                            t.lastLane[i]=bytes;
                        }
                    }
                    const double weight=elapsed/(3.0+elapsed);
                    w.task->currentRate=w.task->idleSeconds>=4.0?0:
                        static_cast<std::uint64_t>(w.task->currentRate*(1.0-weight)+fresh*weight);
                }
                w.task->sampledAt=now;
                w.task->sampledBytes=received;
            }
        }
        if(fling&&visible&&!cloudPage&&sidebarNavigationReady()&&Clock::now()>=flingAt){
            const int dir=fling>0?1:-1;
            if(!cloudScrollDrag(dir*48))fling=0;else fling-=dir;
            flingAt=Clock::now()+std::chrono::milliseconds(65);changed=true;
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
            inspection->cancel.store(true);threadWaitForExit(&inspectionWorker);threadClose(&inspectionWorker);
            inspection.reset();
        }
        cloud.stop();
    }
    void input(u64 buttons,bool touched,int x,int y,bool longTap=false) {
        fling=0;
        if(installationView){
            if(touched||(buttons&(HidNpadButton_A|HidNpadButton_B)))installationView=false;
            else if((buttons&HidNpadButton_Up)&&installationOffset)--installationOffset;
            else if((buttons&HidNpadButton_Down)&&installationOffset+8<installationHistory.size()+installQueue.size())++installationOffset;
            return;
        }
        if(!cloudPage&&sidebarNavigationReady()&&(buttons&HidNpadButton_StickRDown)){
            installationOffset=0;installationView=true;return;
        }
        if(toolsOpen){toolsInput(buttons,touched,x,y);return;}
        if (!installNotice.empty() && (buttons || touched)) installNotice.clear();
        if (showInspection) {
            if ((buttons&(HidNpadButton_A|HidNpadButton_B)) ||
                (touched && controls::inspectionBack.contains(x,y))) showInspection=false;
            return;
        }
        if(confirmBulk){
            if((buttons&HidNpadButton_B)||(touched&&controls::downloadBack.contains(x,y)))confirmBulk=false;
            else if((buttons&HidNpadButton_A)||(touched&&controls::downloadNext.contains(x,y)))applyMarkedAction(DownloadAction::MarkedInstall);
            return;
        }
        if (confirmInstall) {
            if(taskSelected>=tasks.size()){confirmInstall=false;actionMenu=false;return;}
            if(ntream::isGamePackageName(tasks[taskSelected]->name)&&
               ((buttons&HidNpadButton_X)||(touched&&x>=440&&x<1100&&y>=400&&y<448))){
                removeAfterInstall=!removeAfterInstall;return;
            }
            if ((buttons&HidNpadButton_B)||(touched && controls::downloadBack.contains(x,y)))
                confirmInstall=false;
            else if ((buttons&HidNpadButton_A)||(touched && controls::downloadNext.contains(x,y))) {
                const auto& task=*tasks[taskSelected];
                if(outputState(task)==OutputState::Present) queueInstall(taskDirectory(task.relativeDirectory),task.name,removeAfterInstall);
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
            if((buttons&HidNpadButton_X)||(touched&&x>=900&&x<=1130&&y>=155&&y<220)){advanced=!advanced;return;}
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
        if((touched&&x>=980&&x<1032&&y>=16&&y<64)||(buttons&HidNpadButton_StickRUp)){
            editDownloadText(false);return;
        }
        if((touched&&x>=1044&&x<1188&&y>=16&&y<64)||(buttons&HidNpadButton_StickR)){
            toolsIndex=0;toolsOpen=true;return;
        }
        bool groupMenu=longTap&&!touched;
        if(buttons)fingerScroll=false;
        const int tabX=ntream::theme::contentX;
        const bool tabTouch=touched && y>=filterTop && y<filterTop+filterHeight &&
            x>=tabX && x<tabX+filterWidth*filterCount;
        if(tabTouch || (buttons&(HidNpadButton_L|HidNpadButton_R))){
            const int direction=(buttons&HidNpadButton_L)?-1:1;
            const auto next=static_cast<Filter>(tabTouch?(x-tabX)/filterWidth:
                (static_cast<int>(filter)+direction+filterCount)%filterCount);
            if(next!=filter){
                if(taskSelected<tasks.size())anchors[static_cast<int>(filter)]=tasks[taskSelected]->order;
                fingerScroll=false;filter=next;markedTasks.clear();notice.clear();
                const auto nextRows=visibleTaskRows();
                normalizeSelectedTask(nextRows);
                if(!nextRows.empty()){
                    selectRow(nextRows.front());
                    for(auto row:nextRows)if(tasks[row.index]->order==anchors[static_cast<int>(filter)]){selectRow(row);break;}
                }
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
                const auto index=firstVisible(rowSelection)+row;
                if (index<rows.size()) {
                    rowSelection=index;
                    const bool header=rows[index].group;
                    if(longTap)buttons|=HidNpadButton_X;
                    else if(header&&x>=1196){groupMenu=true;buttons|=HidNpadButton_A;}
                    else if(!header&&x>=1176&&markedTasks.empty())buttons|=HidNpadButton_Right;
                    else if(!header&&y>=rowsTop+int(row)*rowHeight()+54&&x>ntream::theme::contentX+100&&markedTasks.empty()){
                        selectRow(rows[index]);taskDetails=true;advanced=false;detailOpened=Clock::now();return;
                    }
                    else if(x<ntream::theme::contentX+((!header && gameExpanded(gameOf(*tasks[rows[index].index])))?72:36))buttons|=HidNpadButton_X;
                    else buttons|=HidNpadButton_A;
                }
            }
        }
        if (buttons & HidNpadButton_B) {
            if(!markedTasks.empty()){markedTasks.clear();notice.clear();return;}
            if(!queryText.empty()){queryText.clear();return;}
            if(!expandedGames.empty()) {
                expandedGames.clear();
                normalizeSelectedTask(visibleTaskRows());
            }
            else if(returnToCloud){cloudPage=true;returnToCloud=false;notice.clear();}
            else visible=false;
            return;
        }
        if((buttons&HidNpadButton_Up)&&rowSelection==0){toolsOpen=true;toolsIndex=0;return;}
        if(rows.empty()) return;
        if ((buttons & HidNpadButton_ZL) && rowSelection>=pageSize) rowSelection-=pageSize;
        if ((buttons & HidNpadButton_ZR) && rowSelection/pageSize*pageSize+pageSize<rows.size())
            rowSelection=std::min(rowSelection+pageSize,rows.size()-1);
        if ((buttons & HidNpadButton_Up) && rowSelection>0) --rowSelection;
        if ((buttons & HidNpadButton_Down) && rowSelection+1<rows.size()) ++rowSelection;
        selectRow(rows[rowSelection]);
        if (buttons & HidNpadButton_X) { toggleMark(taskSelected,selectedGroupRow); return; }
        if (buttons & HidNpadButton_Y) { toggleMarkAll(); return; }
        if(groupMenu&&!selectedGroupRow)buttons|=HidNpadButton_Right;
        if((buttons&HidNpadButton_Right)&&!selectedGroupRow&&markedTasks.empty()){
            auto& t=*tasks[taskSelected];
            if(t.state==State::Waiting&&!t.progress.pause.load()){markedTasks.insert(taskSelected);moveWaiting(DownloadAction::Front);markedTasks.clear();return;}
            if(t.state==State::Running||t.state==State::Waiting){changeDownloads(!t.progress.pause.load(),{taskSelected});return;}
            if(t.state==State::Failed||t.state==State::Interrupted){retry();saveHistory();return;}
            openActionMenu();return;
        }
        if((buttons&HidNpadButton_Right) && selectedGroupRow && isGroupHeader(taskSelected)) {
            expandedGames.insert(gameOf(*tasks[taskSelected]));return;
        }
        if((buttons&HidNpadButton_Left) && selectedGroupRow && isGroupHeader(taskSelected)) {
            expandedGames.erase(gameOf(*tasks[taskSelected]));normalizeSelectedTask(visibleTaskRows());return;
        }
        if (buttons & HidNpadButton_A) {
            if(!markedTasks.empty()){openActionMenu();return;}
            if(selectedGroupRow){
                if(groupMenu){toggleMark(taskSelected,true);openMarkedMenu();}
                else toggleGameExpanded(gameOf(*tasks[taskSelected]));
                return;
            }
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
    void draw(SearchUi& ui, const std::string& version,bool settingsSaved=true) {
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
            const bool multi=!markedTasks.empty();
            const char* downloadHints[]={
                "L/R  筛选","ZL/ZR  翻页",
                multi?"A  批量操作":selectedGroupRow&&!tasks.empty()?"A  展开/收起":"A  任务操作",
                "X  勾选",multi&&markedTasks.size()==pageCount()?"Y  取消全选":"Y  全选",
                multi?"B  退出多选":!queryText.empty()?"B  清除搜索":expandedGames.empty()?"B  返回":"B  收起",
                "R3  设置","右杆↑搜索 ↓安装",selectedGroupRow?"A  长按组操作":"→  快捷操作"};
            const char* settingsHints[]={"↑/↓  选择","←/→  调整",toolsIndex==3?"A  编辑目录":toolsIndex==2?"A  切换排序":"A  完成","B  完成"};
            const char* detailsHints[]={advanced?"X  基本信息":"X  传输诊断","A  返回","B  返回"};
            const char* menuHints[]={"↑/↓  选择","A  确定","B  返回"};
            const char* confirmHints[]={"A  确认","B  返回"};
            const char* backHints[]={"A  返回","B  返回"};
            const char* const* hints=downloadHints;
            std::size_t count=multi||tasks.empty()?8:9;
            if(installationView){hints=menuHints;count=3;}
            else if(toolsOpen){hints=settingsHints;count=4;}
            else if(showInspection){hints=backHints;count=2;}
            else if(confirmBulk||confirmRemoval||confirmMarkedRemove||confirmInstall){hints=confirmHints;count=2;}
            else if(taskDetails){hints=detailsHints;count=3;}
            else if(actionMenu){hints=menuHints;count=3;}
            ui.drawSidebar(cloudPage?1:2, version,
                cloudPage ? (!cloud.connectedSession().empty() ? static_cast<const char* const*>(cloudHintsConnected)
                                             : static_cast<const char* const*>(cloudHintsGuest))
                          : hints,
                cloudPage ? (!cloud.connectedSession().empty() ? 6 : 4) : count, &sp);
        }
        if(sidebarNavigationReady())ui.themeButton();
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
        if(!markedTasks.empty()){
            std::uint64_t bytes=0;
            for(auto i:markedTasks)if(i<tasks.size())bytes+=tasks[i]->progress.total.load();
            ui.text(left+166,32,"已选 "+std::to_string(markedTasks.size())+" 项  ·  "+ntream::formatDownloadBytes(bytes),17,accent,270);
        }else if(sortMode||!queryText.empty())ui.filename(left+166,32,queryText.empty()?sorts[sortMode]:"搜索  "+queryText,17,muted,250);
        if(summary.bytesPerSecond)ui.text(704,27,ntream::formatDownloadBytes(summary.bytesPerSecond)+"/s",23,accent,254,true);
        ui.roundRect(980,16,52,48,12,queryText.empty()?focus:accent);
        ui.icon(993,27,26,1,queryText.empty()?accent:panel);
        ui.roundRect(1044,16,144,48,12,focus);
        ui.icon(1068,27,26,6,accent);
        ui.text(1106,28,"设置",19,accent,72);
        ui.rect(left,filterTop+filterHeight-1,width,1,ntream::theme::separator);
        for(int i=0;i<filterCount;++i){
            const int x=left+i*filterWidth;
            const bool active=static_cast<int>(filter)==i;
            if(!toolsOpen&&overFilters() && mouseX>=x && mouseX<x+filterWidth && !actionMenu)
                ui.roundRect(x+3,filterTop,filterWidth-6,filterHeight-4,9,focus);
            const int pad=12;
            const auto n=std::count_if(tasks.begin(),tasks.end(),[&](const auto& t){return matches(*t,static_cast<Filter>(i));});
            ui.text(x+pad,filterTop+10,filters[i],17,active?accent:muted,58);
            ui.text(x+74,filterTop+12,std::to_string(n),15,i==static_cast<int>(Filter::Attention)&&n?ntream::theme::gold:active?accent:muted,34,true);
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
        const auto base=firstVisible(current);
        if(rows.size()>pageSize) {
            ui.text(916,93,std::to_string(current+1)+" / "+std::to_string(rows.size()),17,muted,88,true);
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
                for(const auto& member:tasks) if(onPage(*member)&&gameOf(*member)==key) {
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
                    groupReceived+=member->progress.merging.load()?member->progress.merged.load():member->progress.received.load();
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
                const bool full=rowMarked(rows[i].index,true);
                ui.checkBox(L+12,y+28,18,full,accent);
                if(!full&&std::any_of(markedTasks.begin(),markedTasks.end(),[&](auto n){return n<tasks.size()&&gameOf(*tasks[n])==key;}))
                    ui.rect(L+16,y+36,10,3,accent);
                const int labelX=L+161;
                drawDownloadCover(ui,t.game,L+42,y+9);
                ui.filename(labelX,y+7,displayTitle(t.game.title),20,white,993-labelX);
                ui.text(1000,y+10,done==count?"已完成":std::to_string(done)+" / "+std::to_string(count)+" 项     "+std::to_string(pct)+"%",17,color,195,true);
                ui.icon(labelX-25,y+24,19,expanded?9:11,expanded?accent:muted);
                ui.text(1213,y+21,"•••",18,accent,44);
                std::string line;
                if(done==count){
                    std::tm finished{};
                    const auto date=hasToday && latestComplete>0 && localtime_r(&latestComplete,&finished)
                        ? ntream::formatDownloadDate(finished,today) : std::string{};
                    line=std::to_string(count)+" 个文件  ·  "+ntream::formatDownloadBytes(groupTotal);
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
                if(done!=count)ui.progress(i-base,"group:"+key,labelX,y+60,track,groupTotal?double(groupReceived)/groupTotal:pct/100.0,color);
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
            const int nameW=914-textX, statusW=nameW;
            const bool merging=t.progress.merging.load();
            const auto received=merging?t.progress.merged.load():t.progress.received.load(), total=t.progress.total.load();
            const bool completed=t.state==State::Complete;
            ui.checkBox(checkX,rowY+21,18,rowMarked(rows[i].index,header),accent);
            const auto fmt=ntream::gamePackageFormat(t.name);
            const int iconKind=fmt!=ntream::GamePackageFormat::Unsupported?1:ntream::isNroName(t.name)?2:3;
            if(hasGame)drawDownloadCover(ui,t.game,L+42,y+9);
            else ui.themedIcon(iconX,rowY+18,iconKind==1?14:iconKind==2?13:12,i==current?accent:ntream::theme::textSecondary);
            ui.roundRect(1178,rowY+7,72,42,10,i==current?panel:focus);
            const auto quick=completed||t.state==State::Cancelled?"更多":t.progress.pause.load()?"继续":
                t.state==State::Waiting?"优先":pendingMerge(t)?"合并":t.state==State::Running?"暂停":t.state==State::Failed?"重试":"继续";
            ui.text(1196,rowY+16,quick,17,accent,52);
            ui.filename(textX,rowY+(completed && !hasGame?18:2),hasGame?displayTitle(t.game.title):packageLabel(t.name)+t.name,child?18:19,markedTasks.count(rows[i].index)?accent:white,nameW);
            if (completed) {
                if(hasGame)ui.filename(textX,rowY+32,t.name,15,muted,statusW);
                ui.text(927,rowY+17,"已完成",17,ntream::theme::mint,65);
                std::tm finished{};
                const auto date=hasToday && t.completedAt>0 && localtime_r(&t.completedAt,&finished)
                    ? ntream::formatDownloadDate(finished,today) : std::string{};
                ui.text(998,rowY+(date.empty()?18:5),ntream::formatDownloadBytes(total?total:received),18,white,168,true);
                if(!date.empty()) ui.text(998,rowY+33,date,15,muted,168,true);
                continue;
            }
            const auto status=t.manualStart?"等待启动":t.progress.pause.load() ? "已暂停" :
                t.state==State::Waiting && t.waitingSpace?"等待释放空间":
                merging?"正在合并":pendingMerge(t)?"待合并":t.authorizing.load() ? "正在获取下载地址" : t.state==State::Waiting && cloud.sessionCheckPending()?"正在连接网盘":stateText(t.state);
            const auto statusColor = pendingMerge(t)?ntream::theme::gold:t.state==State::Failed || t.state==State::Interrupted ?
                ntream::theme::danger : t.progress.pause.load()?ntream::theme::gold:t.state==State::Running ? accent : muted;
            ui.filename(textX,rowY+30,t.error.empty()?std::string(status)+(total?"   "+std::to_string(std::min<std::uint64_t>(100,received*100/total))+"%":"")+(hasGame?"   ·   "+t.name:""):t.error,15,statusColor,statusW);
            auto size=ntream::formatDownloadBytes(received);
            if (total) size+=" / "+ntream::formatDownloadBytes(total);
            ui.text(932,rowY+5,size,17,white,234,true);
            if(t.state==State::Waiting&&!t.progress.pause.load()){
                const auto rank=std::count_if(tasks.begin(),tasks.begin()+rows[i].index,[](const auto& item){return item->state==State::Waiting&&!item->progress.pause.load();});
                ui.text(932,rowY+33,"队列第 "+std::to_string(rank+1)+" 位",15,muted,234,true);
            }else if(pendingMerge(t))ui.text(932,rowY+33,"本地分段齐全",16,statusColor,234,true);
            else if (t.state==State::Running && !t.progress.pause.load() && !t.authorizing.load())
                ui.text(932,rowY+33,transferStatus(t,received,total),16,statusColor,234,true);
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
            ui.text(990,650,sdSpaceLabel(),16,muted,234,true);
            const auto free=sdAvailableBytes();
            std::uint64_t remaining=0,scratch=0;
            for(const auto& task:tasks)if(task->state==State::Waiting||task->state==State::Running){
                const auto total=task->progress.total.load();
                remaining+=ntream::remainingSpace(total,task->progress.received.load());
                if(task->reserveMerge||(task->state==State::Waiting&&total>=1024*1024))
                    scratch=std::max(scratch,ntream::remainingSpace(total,task->progress.merged.load()));
            }
            if(sdTotalBytes>0&&free>=0){
                const auto used=sdTotalBytes-std::min(free,sdTotalBytes);
                ui.meter(1012,682,240,5,std::min(1.0,(used+remaining+scratch)/double(sdTotalBytes)),ntream::theme::gold);
                ui.rect(1012,682,int(240.0*used/sdTotalBytes),5,accent);
            }
            if(!completionVisible()&&settingsSaved&&!historyError&&(remaining||scratch))
                ui.text(left+6,644,"剩余下载  "+ntream::formatDownloadBytes(remaining)+"    最大单项合并预留  "+ntream::formatDownloadBytes(scratch),16,
                    free>=0&&remaining+scratch>std::uint64_t(free)?ntream::theme::gold:muted,760);
            ui.filename(ntream::theme::contentX+6,674,!settingsSaved?"设置保存失败":historyError ? "下载历史保存失败，请检查 SD 卡" : completionVisible()?completionToast:notice,16,muted,980-left);
        }
        if(taskDetails&&taskSelected<tasks.size()){
            const auto& t=*tasks[taskSelected];
            ui.dialog({420,150,730,430});
            ui.dialogTitle(444,168,680,"下载详情",3);
            const auto elapsed=std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-detailOpened).count();
            nameScrolling=ui.scrollingFilename(444,222,t.name,22,white,680,elapsed);
            ui.text(923,174,advanced?"基本信息":"传输诊断",18,accent,201,true);
            if(advanced){
                const auto& p=t.progress;
                auto rate=[](std::uint64_t n){return ntream::formatDownloadBytes(n)+"/s";};
                const int lanes=p.lanes.load();
                const bool network=t.state==State::Running&&!p.merging.load()&&!p.pause.load();
                const std::string mode=p.merging.load()?"本地合并":p.fallback.load()?"已回退至单连接":lanes>1?"分段下载":lanes==1?"单路下载":"暂无传输数据";
                ui.text(444,261,mode+"   ·   活动请求 "+std::to_string(network?p.activeRequests.load():0)+" / "+std::to_string(lanes),18,accent,680);
                ui.text(444,294,"平均 "+rate(t.seconds>0?t.sessionBytes/t.seconds:0)+"     峰值 "+rate(t.peak),17,white,680);
                for(int j=0;j<36;++j){
                    const int h=t.peak?int(45.*t.graph[j]/t.peak):0;
                    ui.rect(444+j*19,376-h,15,h+1,h?accent:muted);
                }
                if(lanes>1){
                    for(int j=0;j<std::min(8,lanes);++j){
                        const int x=444+(j%2)*346,y=387+j/2*27;
                        const auto size=p.laneSize[j].load();
                        ui.text(x,y,"#"+std::to_string(j+1),15,muted,36);
                        ui.meter(x+36,y+8,138,5,size?double(p.laneBytes[j].load())/size:0,accent);
                        ui.text(x+180,y,rate(network?t.laneRates[j]:0),15,white,145,true);
                    }
                }else ui.text(444,410,p.merging.load()?"正在写入 SD 卡，当前无需网络":"曲线显示本次任务最近 36 个速度采样",17,muted,670);
            }else{
            ui.text(444,270,std::string("状态：")+(t.manualStart?"等待启动":t.waitingSpace?"等待释放空间":t.progress.pause.load() ? "已暂停" : t.progress.merging.load()?"正在合并":pendingMerge(t)?"待合并":t.authorizing.load()?"获取授权":stateText(t.state)),20,accent,680);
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
                else ui.text(444,434,pendingMerge(t)?"本地分段齐全，请检查空间后选择合并文件":t.error.find("空间")!=std::string::npos?"清理 SD 卡后，在任务操作中选择重试":
                    t.error.find("登录")!=std::string::npos?"请前往我的网盘，重新扫码登录":"检查网络和保存目录，确认后手动继续或重试",17,muted,680);
            }
            const auto total=t.progress.total.load();
            if(total)ui.meter(444,476,680,6,double(t.progress.merging.load()?t.progress.merged.load():t.progress.received.load())/total,accent);
            }
            ui.button(controls::detailsBack,"返回",ButtonTone::Primary);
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
                const char* label=action==DownloadAction::Verify?"校验 SHA-256":action==DownloadAction::Front?"移至队首":action==DownloadAction::Last?"移至队尾":
                    action==DownloadAction::Earlier?"上移一位":action==DownloadAction::Later?"下移一位":
                    action==DownloadAction::RetryFailed?"仅重试失败任务":action==DownloadAction::Merge?"合并已下载分段":
                    action==DownloadAction::Forget?"移除已完成记录（保留文件）":markedMenu?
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
            ui.button(controls::inspectionBack,"返回",ButtonTone::Primary);
        }
        if(confirmBulk){
            ui.dialog({410,200,720,355});
            ui.dialogTitle(440,226,660,"确认批量安装？",13);
            ui.text(440,285,"所选文件 "+ntream::formatDownloadBytes(bulkBytes)+"   ·   "+sdSpaceLabel(),18,white,660);
            ui.text(440,330,"同一游戏按明确的文件名标记排列本体、更新和 DLC。",18,muted,660);
            ui.text(440,374,"压缩包实际占用可能更大。安装完成后保留文件。",17,muted,660);
            ui.button(controls::downloadBack,"返回");
            ui.button(controls::downloadNext,"确认安装",ButtonTone::Primary);
        }
        if (confirmInstall && taskSelected<tasks.size()) {
            const bool game=ntream::isGamePackageName(tasks[taskSelected]->name);
            ui.dialog({410,200,720,355});
            ui.roundRect(432,280,676,54,12,ntream::theme::cardElevated);
            ui.dialogTitle(440,226,660,game?"安装游戏？":"安装 NRO？",13);
            ui.filename(440,292,tasks[taskSelected]->name,21,white,660);
            ui.text(440,354,game?"安装到 SD 卡内容存储，完成后可从主菜单启动":
                "复制到 SD:/switch/，从 Homebrew Menu 启动",19,muted,660);
            ui.button(controls::downloadBack,"返回");
            if(game)ui.text(440,404,removeAfterInstall?"X  安装成功后删除此安装包":"X  安装后保留此安装包",17,removeAfterInstall?ntream::theme::danger:accent,640);
            ui.button(controls::downloadNext,"确认安装",ButtonTone::Primary);
        }
        if (confirmMarkedRemove) {
            ui.dialog({410,200,720,355});
            ui.roundRect(432,280,676,54,12,ntream::theme::cardElevated);
            ui.dialogTitle(440,226,660,"删除所选文件？",18,true);
            ui.filename(440,292,"将删除所选 "+std::to_string(markedTasks.size())+" 项及其本地文件",21,white,660);
            std::uint64_t released=0;
            for(auto i:markedTasks)if(i<tasks.size())released+=tasks[i]->progress.received.load();
            ui.text(440,354,"已下载 "+ntream::formatDownloadBytes(released)+"，删除后无法撤销。",19,muted,660);
            ui.button(controls::downloadBack,"返回");
            ui.button(controls::downloadNext,"确认删除",ButtonTone::Danger);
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
            ui.button(controls::downloadBack,"返回");
            ui.button(controls::downloadNext,cancel?"确认取消":"确认删除",ButtonTone::Danger);
        }
        if(installationView){
            ui.dialog({364,88,834,544});
            ui.dialogTitle(394,110,760,"安装记录与等待任务",3);
            ui.filename(394,166,installing?"正在安装 · "+installing->name:"当前没有正在安装的任务",18,accent,760);
            for(std::size_t row=0;row<8;++row){
                const auto i=row+installationOffset;
                if(i>=installQueue.size()+installationHistory.size())break;
                const auto text=i<installQueue.size()?"等待安装 · "+installQueue[i]->name:installationHistory[i-installQueue.size()];
                ui.filename(394,212+int(row)*47,text,17,white,760);
            }
        }
        if(toolsOpen){
            ui.dialog({642,104,572,512});
            ui.dialogTitle(670,122,512,"下载设置",6);
            const char* rates[]={"不限","1","2","4","8","16","32"};
            for(int row=0;row<2;++row){
                const int y=trackY(row),steps=row?6:4,value=row?limitIndex:parallelDownloads-1;
                const bool selected=toolsIndex==row;
                const auto color=selected?accent:white;
                ui.row(660,y-59,536,105,selected);
                ui.text(684,y-48,row?"单文件限速":"同时下载",19,color,240);
                ui.text(936,y-48,row?(limitIndex?std::to_string(limits[limitIndex])+" MiB/s":std::string("不限速")):
                        std::to_string(parallelDownloads)+" 项",19,color,234,true);
                ui.meter(trackLeft,y-3,trackWidth,6,double(value)/steps,accent);
                for(int i=0;i<=steps;++i){
                    const int x=trackLeft+trackWidth*i/steps;
                    ui.roundRect(x-4,y-4,8,8,4,i<=value?accent:muted);
                    ui.text(x-(row&&i==0?15:row&&i>=5?9:5),y+15,row?std::string(rates[i]):std::to_string(i+1),15,i==value?accent:muted,42);
                }
                const int knob=trackLeft+trackWidth*value/steps;
                ui.roundRect(knob-12,y-12,24,24,12,accent);
                ui.roundRect(knob-5,y-5,10,10,5,panel);
            }
            for(int row=2;row<=3;++row){
                const int y=414+(row-2)*60;
                ui.row(660,y,536,54,toolsIndex==row);
                ui.text(684,y+14,row==2?"显示排序":"新任务目录",19,toolsIndex==row?accent:white,154);
                if(row==2)ui.icon(904,y+17,18,10,muted);
                ui.text(row==2?930:844,y+15,row==2?sorts[sortMode]:"/downloads/"+newDirectory,17,muted,row==2?208:294,true);
                ui.icon(1154,y+17,18,11,muted);
            }
            ui.text(678,560,"限速对新启动的任务生效",16,muted,348);
            ui.button({1040,548,146,48},"完成",ButtonTone::Primary);
        }
        drawPointer(ui);
        ui.end();
    }
};
