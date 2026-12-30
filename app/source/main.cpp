#include <switch.h>
#include "ui.hpp"
#include "share_names.hpp"
#include "library_caption.hpp"
#include "filename_layout.hpp"
#include "theme.hpp"
#include "settings.hpp"
#include "personal.hpp"
#include "favorite_check.hpp"
#include "choice_panel.hpp"
#include "favorites.hpp"
#include "download_ui.hpp"
#include "library_status.hpp"
#include "save_target.hpp"
#include "release_update.hpp"
#include <map>
#include <array>
#include <chrono>
#include <cstdlib>
#include "cover.hpp"
#include "qr.hpp"
#include <ntream/share_link.hpp>
#include <ntream/share_save.hpp>
#include <stdexcept>
#include <ntream/http.hpp>
#include <ntream/search.hpp>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>
#include <sys/stat.h>

namespace {
using namespace ntream;
constexpr const char* Version = "0.8.1";
std::string readFile(const std::string& path, std::size_t limit) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("Cannot open configuration/resource file");
    std::string result;
    char buffer[4096];
    while (file.read(buffer, sizeof(buffer)) || file.gcount()) {
        if (result.size() + static_cast<std::size_t>(file.gcount()) > limit)
            throw std::runtime_error("File exceeds size limit");
        result.append(buffer, static_cast<std::size_t>(file.gcount()));
    }
    if (file.bad()) throw std::runtime_error("Cannot read file");
    return result;
}
constexpr const char* BrowseConfig = "sdmc:/switch/Ntream/browse.json";
bool saveBrowsePreferences(const BrowsePreferences& prefs) {
    mkdir("sdmc:/switch", 0777);
    mkdir("sdmc:/switch/Ntream", 0777);
    const std::string temporary = std::string(BrowseConfig) + ".tmp";
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    if (!file) return false;
    file << serializeBrowsePreferences(prefs);
    file.close();
    if (!file) {
        std::remove(temporary.c_str());
        return false;
    }
    // libnx's rename delegates to FS RenameFile and may reject an existing
    // destination. Keep the previous file until the new one is installed.
    const std::string backup = std::string(BrowseConfig) + ".bak";
    if (std::rename(temporary.c_str(), BrowseConfig) == 0) {
        std::remove(backup.c_str());
        return true;
    }
    struct stat info{};
    if (stat(BrowseConfig, &info) != 0 || !S_ISREG(info.st_mode)) {
        std::remove(temporary.c_str());
        return false;
    }
    std::remove(backup.c_str());
    if (std::rename(BrowseConfig, backup.c_str()) != 0) {
        std::remove(temporary.c_str());
        return false;
    }
    if (std::rename(temporary.c_str(), BrowseConfig) != 0) {
        std::rename(backup.c_str(), BrowseConfig);
        std::remove(temporary.c_str());
        return false;
    }
    std::remove(backup.c_str());
    return true;
}
struct LoginJob {
    Thread thread{};
    std::atomic<bool> done{false},cancel{false};
    bool active=false;
    std::string article,error;
    Cover qr;
};
void fetchLogin(void* opaque) {
    auto& job=*static_cast<LoginJob*>(opaque);
    try {
        for(const auto& url: {std::string("https://www.switch618.com/login"),job.article}) {
            if(job.cancel.load()) break;
            auto response=httpsGet(url,{},4*1024*1024,false,&job.cancel);
            if(!response.ok()) continue;
            const auto qr=parse618LoginQr(response.body);
            if(qr.empty()) continue;
            auto image=httpsGet(qr,{},2*1024*1024,false,&job.cancel);
            if(image.ok() && decodeCover(job.qr,image.body)) {job.error.clear();break;}
        }
        if(job.qr.pixels.empty()) job.error="未找到可验证的原站微信二维码";
    } catch (...) {job.error="登录页面读取失败";}
    job.done.store(true,std::memory_order_release);
}
struct ResourceJob {
    std::string key,status;
    std::vector<std::string> images;
    std::vector<DetailLink> links;
    Thread thread{};
    std::atomic<bool> done{false},cancel{false};
    bool active=false,complete=false;
    std::size_t embedded=0,total=0;
};
void fetchResources(void* opaque) {
    auto& job=*static_cast<ResourceJob*>(opaque);
    std::size_t urlCount=0,imageCount=0,failed=0;
    std::string firstFailure;
    auto failure=[&](const std::string& message) {
        ++failed;if(firstFailure.empty()) firstFailure=message;
    };
    auto append=[&](DetailLink link) {
        if(job.links.size()<16 && std::none_of(job.links.begin(),job.links.end(),
            [&](const auto& old){return old.url==link.url;})) job.links.push_back(std::move(link));
    };
    try {
        for(const auto& url:job.images) {
            if(job.cancel.load(std::memory_order_relaxed)) break;
            // For an authorized public QR generator URL, the encoded payload is
            // already present. No request to the share itself or generator is needed.
            const auto embedded=shareFromQrServiceUrl(url);
            if(!embedded.empty()) {
                append({cloudShareProvider(embedded),embedded});++urlCount;continue;
            }
            const auto response=httpsGet(url,{},4*1024*1024,true,&job.cancel);
            if(job.cancel.load(std::memory_order_relaxed)) break;
            if(!response.ok()) {
                // libcurl error text is from curl_easy_strerror, never a URL.
                failure("网络: "+response.error+(response.status?" HTTP "+std::to_string(response.status):""));continue;
            }
            QrDecodeState state{};
            auto decoded=decodeShareQr(response.body,&state);
            if(decoded.empty()) {
                switch(state) {
                    case QrDecodeState::InvalidImage: failure("图片格式或尺寸不支持");break;
                    case QrDecodeState::AllocationFailed: failure("二维码内存分配失败");break;
                    case QrDecodeState::NotFound: failure("图片中未发现二维码");break;
                    case QrDecodeState::DecodeFailed: failure("二维码解码失败");break;
                    default: failure("二维码不是支持的分享地址");break;
                }
                continue;
            }
            ++imageCount;
            for(auto& link:decoded) append(std::move(link));
        }
        job.complete=!job.cancel.load() && failed==0 && urlCount+imageCount==job.images.size() && !job.links.empty();
        job.status="资源 "+std::to_string(job.embedded+urlCount+imageCount)+"/"+std::to_string(job.total)+
            " | 地址解析 "+std::to_string(job.embedded+urlCount)+" | 图片识别 "+std::to_string(imageCount);
        if(!firstFailure.empty()) job.status+=" | "+firstFailure;
    } catch (...) {job.complete=false;job.status="二维码任务异常";}
    job.done.store(true,std::memory_order_release);
}
struct DetailJob {
    GameListing listing;
    GameDetail result;
    Thread thread{};
    std::atomic<bool> done{false},cancel{false};
    bool active=false;
};
void fetchDetail(void* opaque) {
    auto& job=*static_cast<DetailJob*>(opaque);
    try {
        auto response=httpsGet(job.listing.pageUrl,{},4*1024*1024,false,&job.cancel);
        if(response.ok()) {
            job.result=parseSiteDetail(job.listing,response.body);
            if(job.listing.sourceId=="gamer520") {
                // Secondary download page: some games put resources only on
                // /go?post_id=... -> window.location='https://520.gamers520.com/<id>.html'.
                std::string secondaryNote;
                if(!job.cancel.load(std::memory_order_relaxed) &&
                   job.result.links.empty() && job.result.resourceImages.empty()) {
                    const auto goUrl=findSecondaryDownloadUrl(response.body);
                    if(!goUrl.empty()) {
                        auto goResp=httpsGet(goUrl,{},262144,false,&job.cancel);
                        if(goResp.ok() && !job.cancel.load(std::memory_order_relaxed)) {
                            std::string target=resolveSecondaryDownloadUrl(goResp.body);
                            if(target.empty() && goResp.body.find("bdp-container")!=std::string::npos &&
                               goResp.body.find("<div")!=std::string::npos) target=goUrl;
                            if(!target.empty()) {
                                auto secResp=httpsGet(target,{},4*1024*1024,false,&job.cancel);
                                if(secResp.ok() && !job.cancel.load(std::memory_order_relaxed)) {
                                    GameListing secListing=job.listing;
                                    GameDetail sec=parseSiteDetail(secListing,secResp.body);
                                    std::size_t addedLinks=0, addedImgs=0;
                                    for(const auto& l:sec.links) {
                                        if(job.result.links.size()>=16) break;
                                        if(std::none_of(job.result.links.begin(),job.result.links.end(),
                                            [&](const auto& o){return o.url==l.url;})) {
                                            job.result.links.push_back(l); ++addedLinks;
                                        }
                                    }
                                    for(const auto& u:sec.resourceImages) {
                                        if(job.result.resourceImages.size()>=8) break;
                                        if(u==job.result.cover || u==job.listing.cover) continue;
                                        if(std::find(job.result.resourceImages.begin(),job.result.resourceImages.end(),u)==job.result.resourceImages.end()) {
                                            job.result.resourceImages.push_back(u); ++addedImgs;
                                        }
                                    }
                                    job.result.resourceContainers+=sec.resourceContainers;
                                    job.result.resourceCandidates=job.result.resourceImages.size();
                                    secondaryNote=" | 二级页 HTTP "+std::to_string(secResp.status)+
                                        " 链接+"+std::to_string(addedLinks)+" 图+"+std::to_string(addedImgs);
                                    if(addedLinks+addedImgs>0) job.result.resourceStatus.clear();
                                }
                            }
                        }
                    }
                }
                resolveEmbeddedResources(job.result);
                job.result.resourceDiagnostics="详情 HTTP "+std::to_string(response.status)+" | "+
                    response.mediaKind+" | "+std::to_string(response.body.size())+" B"+secondaryNote+
                    "\n"+job.result.resourceDiagnostics;
            }
        } else {
            job.result.error=response.error+(response.status?" HTTP "+std::to_string(response.status):"");
            if(job.listing.sourceId=="gamer520") {
                job.result.resourceStatus="详情请求失败，Y 重试";
                job.result.resourceDiagnostics="详情 HTTP "+std::to_string(response.status)+" | "+
                    response.mediaKind+" | "+job.result.error;
            }
        }
    } catch (...) {job.result.error="详情读取失败";}
    job.done.store(true,std::memory_order_release);
}
enum class ShareSaveMode { SaveOnly, SaveAndDownload };
struct ShareSaveJob {
    std::string url, session, status, error, targetFid = "0";
    ShareSaveMode mode = ShareSaveMode::SaveOnly;
    std::vector<ntream::CloudEntry> downloadFiles;
    ntream::QuarkSaveResult result;
    ntream::QuarkShareTree preview;
    std::vector<bool> selected;
    bool previewOnly=false;
    std::uint64_t accountEpoch=0;
    Thread thread{};
    std::atomic<bool> done{false}, cancel{false};
    bool active = false;
};
void shareSaveWork(void* opaque) {
    auto& job = *static_cast<ShareSaveJob*>(opaque);
    try {
        if(job.previewOnly) {
            job.preview=ntream::previewQuarkShare(job.session,job.url,&job.cancel);
        } else {
            job.result=ntream::saveSelectedQuarkShare(job.session,job.preview,job.selected,job.targetFid,&job.cancel);
            if(!job.result.ok()) job.error=job.result.error;
            else if(job.mode==ShareSaveMode::SaveAndDownload) {
                std::string error;
                job.downloadFiles=ntream::collectQuarkDownloads(job.session,job.result.toPdirFid,job.result.entryNames,&job.cancel,error);
                job.status=error.empty()?"转存成功，准备下载":"转存成功，但未加入下载："+error;
            } else job.status="转存成功，可在「我的网盘」查看";
        }
    } catch (...) {
        if(job.previewOnly)job.preview.error="分享列表读取异常";else job.error = "转存任务异常";
    }
    for (volatile char* p = job.session.empty() ? nullptr : &job.session[0];
         p && p < &job.session[0] + job.session.size(); ++p) *p = 0;
    job.session.clear();
    job.done.store(true, std::memory_order_release);
}
struct ShareDirJob {
    std::string session, id;
    unsigned page = 1;
    ntream::CloudPage result;
    Thread thread{};
    std::atomic<bool> done{false}, cancel{false};
    bool active = false;
};
void shareDirWork(void* opaque) {
    auto& job = *static_cast<ShareDirJob*>(opaque);
    try {
        job.result = ntream::listQuarkFolder(job.session, job.id, job.page, &job.cancel);
    } catch (...) {
        job.result.error = "目录读取异常";
    }
    for (volatile char* p = job.session.empty() ? nullptr : &job.session[0];
         p && p < &job.session[0] + job.session.size(); ++p) *p = 0;
    job.session.clear();
    job.done.store(true, std::memory_order_release);
}
struct Job {
    SearchSource source;
    SourceResult result;
    BrowseMode mode = BrowseMode::Latest;
    std::string query, websiteUrl;
    std::size_t page = 1;
    Thread thread{};
    bool started = false;
    bool collected = false;
    std::atomic<bool> done{false}, cancel{false};
};
void fetch(void* opaque) {
    auto& job = *static_cast<Job*>(opaque);
    try {
        const auto url = job.websiteUrl.empty() ? requestUrl(job.source, job.mode, job.query, job.page) : job.websiteUrl;
        const auto response = httpsGet(url, {}, job.websiteUrl.empty() ? 2 * 1024 * 1024 : 4 * 1024 * 1024, false, &job.cancel);
        if (response.ok()) {
            job.result = job.websiteUrl.empty() ? parseListings(job.source, response.body) : parseSiteListings(job.source, response.body);
            if (job.mode == BrowseMode::Popular && job.source.format == SourceFormat::WordPress)
                for (std::size_t i = 0; i < job.result.games.size(); ++i)
                    job.result.games[i].popularRank = static_cast<int>(i + 1);
        } else {
            job.result = {job.source, {}, "HTTP " + std::to_string(response.status) + ": " + response.error};
        }
    } catch (const std::exception&) {
        job.result = {job.source, {}, job.mode == BrowseMode::Popular ?
            "No verified popular feed" : "Source request failed"};
    }
    job.done.store(true, std::memory_order_release);
}

}
int main() {
    SearchUi ui;
    if (!ui.initialize()) {
        ui.close();
        consoleInit(nullptr);
        std::printf("Ntream v0.8.1: graphics/shared font initialization failed. Press + to exit.\n");
        padConfigureInput(1, HidNpadStyleSet_NpadStandard);
        PadState fallbackPad;
        padInitializeDefault(&fallbackPad);
        while (appletMainLoop()) {
            padUpdate(&fallbackPad);
            if (padGetButtonsDown(&fallbackPad) & HidNpadButton_Plus) break;
            consoleUpdate(nullptr);
        }
        consoleExit(nullptr);
        return 1;
    }
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);
    hidInitializeTouchScreen();
    hidInitializeMouse();
    u64 mouseSample=0;
    u32 mouseButtons=0;
    int pointerX=640,pointerY=360;
    bool mouseVisible=false;
    bool touchHeld = false;
    bool sidebarStickHeld=false;
    const Result sockets = socketInitializeDefault();
    const bool networkReady = R_SUCCEEDED(sockets) && initializeHttp();
    const bool romfsReady = R_SUCCEEDED(romfsInit());
    DownloadCenter downloads(networkReady);
    personal::data.load();
    auto& profileData=personal::data;
    ChoicePanel panel;
    favorite_check::Worker favoriteCheck;
    std::string searchSource,category,searchFilter;
    bool localSearch=false;
    int restoreIndex=-1;
    auto appSettings=settings::load();
    bool settingsOpen=false, settingsSaved=true;
    downloads.setParallelDownloads(appSettings.parallelDownloads);downloads.setCloudGrid(appSettings.cloudGrid);
    auto saveSettings=[&]{
        settingsSaved=settings::save(ntream::theme::current(),appSettings);
    };
    auto toggleTheme=[&] {
        ntream::theme::setMode(ntream::theme::current()==ntream::theme::Mode::Dark ?
            ntream::theme::Mode::Light : ntream::theme::Mode::Dark);
        saveSettings();
    };
    std::vector<SearchSource> sources;
    std::vector<SourceResult> loaded;
    std::vector<std::unique_ptr<Job>> jobs;
    std::vector<GameResult> games;
    auto favoriteGames = ntream::favorites::load();
    const std::string recentPath="sdmc:/switch/Ntream/recent.json";
    auto recentGames=favorites::load(recentPath,"");
    int collectionView=0;
    bool favoritesOnly = false, favoriteSaveFailed = false;
    BrowseMode mode = BrowseMode::Latest;
    std::string query, message;
    std::size_t selected = 0, page = 1, detailSource = 0;
    bool detail = false, dirty = true, configurationReady = false;
    bool sourceFocus = false, pendingLoad = false, preferenceSaveFailed = false;
    BrowsePreferences prefs;
    theme::setMode(appSettings.mode);
    theme::applySidebarLayout(settings::compact);
    bool filterOpen = false;
    bool pageJumpOpen=false, wheelTracking=false, wheelDragged=false;
    int wheelStartY=0, wheelOffset=0;
    std::size_t wheelStartPage=1;
    std::size_t pageJumpChoice = 1;
    bool screenshotViewer = false;
    int viewerStart=-1, viewerDrag=0;
    std::size_t filterGroup = 0, filterChoice = 0;
    try { prefs = parseBrowsePreferences(readFile(BrowseConfig, 4096)); }
    catch (const std::exception&) {
        // Recover the previous preferences if interrupted during replacement.
        try { prefs = parseBrowsePreferences(readFile(std::string(BrowseConfig) + ".bak", 4096)); }
        catch (const std::exception&) {} // First launch or unreadable configuration.
    }
    try {
        std::ifstream local("sdmc:/switch/Ntream/sources.json");
        const auto path = local.good() ? "sdmc:/switch/Ntream/sources.json" : "romfs:/sources.json";
        sources = parseSources(readFile(path, 64 * 1024));
        if(!settings::defaultSource.empty())selectBrowseSource(sources,mode,settings::defaultSource,prefs);
        configurationReady = true;
    } catch (const std::exception&) {
        message = "Source configuration failed. Y retries loaded sources; restart after fixing configuration.";
    }
    auto sourceIndex = [&] {
        const auto id = resolveBrowseSource(sources, mode, prefs);
        return static_cast<std::size_t>(std::find_if(sources.begin(), sources.end(),
            [&](const auto& source) { return source.id == id; }) - sources.begin());
    };
    auto restorePosition=[&]{
        page=1;restoreIndex=-1;
        const auto pos=profileData.positions.find(resolveBrowseSource(sources,mode,prefs));
        if(pos!=profileData.positions.end()){
            page=std::clamp(pos->second.first,1u,10000u);
            restoreIndex=int(std::min(pos->second.second,999u));
        }
    };
    if(profileData.remember)restorePosition();
    auto nativeBrowse = [&] {
        const auto i=sourceIndex();
        return i<sources.size() && !siteRequestUrl(sources[i],prefs,1).empty();
    };
    auto currentFilters = [&] {
        const auto index = sourceIndex();
        return index < sources.size() ? siteFilters(sources[index], prefs) : std::vector<SiteFilter>{};
    };
    auto busy = [&] {
        return std::any_of(jobs.begin(), jobs.end(), [](const auto& job) { return !job->collected; });
    };
    bool showingPreviousPage=false;
    auto recompute = [&] {
        std::string previousSource, previousUrl;
        if (!showingPreviousPage && selected < games.size() && !games[selected].listings.empty()) {
            previousSource = games[selected].listings.front().sourceId;
            previousUrl = games[selected].listings.front().pageUrl;
        }
        showingPreviousPage=false;
        if (favoritesOnly) {
            games=collectionView==1?recentGames:favoriteGames;
            if(collectionView==3)games.erase(std::remove_if(games.begin(),games.end(),[&](const auto& g){
                for(const auto& item:g.listings){
                    auto it=profileData.categories.find(item.pageUrl);
                    if(it!=profileData.categories.end()&&it->second==category)return false;
                }
                return true;
            }),games.end());
            if(collectionView==2)games.erase(std::remove_if(games.begin(),games.end(),[](const auto& g){
                return g.listings.empty()||!library_status::lookup(listingIdentity(g.listings.front().id,g.listings.front().title)).present;
            }),games.end());
        }
        else {
            games = mode == BrowseMode::Search || !nativeBrowse() ? aggregateGames(loaded, mode, query) : siteGames(loaded);
            if(mode==BrowseMode::Search&&!searchFilter.empty()){
                if(searchFilter=="最近更新")std::stable_sort(games.begin(),games.end(),[](const auto& a,const auto& b){return a.updated>b.updated;});
                else games.erase(std::remove_if(games.begin(),games.end(),[&](const auto& g){
                    if(searchFilter=="已收藏")return !favorites::has(favoriteGames,g);
                    for(const auto& item:g.listings){
                        if(searchFilter=="来源 · "+item.sourceName)return false;
                        if(searchFilter=="支持中文"&&(item.title.find("中文")!=item.title.npos||item.title.find("汉化")!=item.title.npos))return false;
                        if(searchFilter=="已安装"||searchFilter=="有更新"){
                            auto local=library_status::lookup(listingIdentity(item.id,item.title));
                            if(local.present&&(searchFilter=="已安装"||library_status::revision(item.version)>local.version))return false;
                        }
                    }
                    return true;
                }),games.end());
            }
            if (!ntream::favorites::hydrate(favoriteGames,games)) favoriteSaveFailed=true;
        }
        const auto previous = std::find_if(games.begin(), games.end(), [&](const auto& game) {
            return std::any_of(game.listings.begin(), game.listings.end(), [&](const auto& listing) {
                return listing.sourceId == previousSource && listing.pageUrl == previousUrl;
            });
        });
        if (previous != games.end()) selected = static_cast<std::size_t>(previous - games.begin());
        if(restoreIndex>=0&&!games.empty()&&!favoritesOnly&&mode!=BrowseMode::Search){
            selected=std::size_t(restoreIndex);restoreIndex=-1;
        }
        if (selected >= games.size()) selected = games.empty() ? 0 : games.size() - 1;
        if (games.empty()) { detail = false; detailSource = 0; }
        else if (detailSource >= games[selected].listings.size()) detailSource = 0;
        dirty = true;
    };
    using Clock = std::chrono::steady_clock;
    struct CachedPage { SourceResult result; Clock::time_point saved; };
    Clock::time_point lastSidebarRatePaint{};
    std::map<std::string,CachedPage> pageCache;
    bool forceReload = false;
    auto cacheable = [](const std::string& url) { return !url.empty() && url.find("order=rand") == std::string::npos; };
    auto load = [&] {
        if (busy()) return;
        loaded.clear(); jobs.clear(); if(!showingPreviousPage) games.clear(); selected = 0; detail = false; detailSource = 0;
        if (favoritesOnly) { message.clear(); recompute(); return; }
        if (!configurationReady) {
            showingPreviousPage=false; games.clear();
            message = "Invalid sources.json. Fix it and restart.";
            dirty = true;
            return;
        }
        message.clear();
        if (!networkReady) { showingPreviousPage=false; games.clear(); message = "Network initialization failed"; dirty = true; return; }
        const bool force = forceReload; forceReload = false;
        for (const auto& source : sourcesForMode(sources, mode, prefs)) {
            if(mode==BrowseMode::Search&&localSearch&&!searchSource.empty()&&source.id!=searchSource)continue;
            auto job = std::make_unique<Job>();
            job->source = source; job->mode = mode; job->query = query; job->page = page;
            if (mode != BrowseMode::Search) job->websiteUrl = siteRequestUrl(source, prefs, page);
            if (!force && cacheable(job->websiteUrl)) {
                const auto cached = pageCache.find(job->websiteUrl);
                if (cached != pageCache.end() && Clock::now()-cached->second.saved < std::chrono::seconds(120)) {
                    loaded.push_back(cached->second.result);
                    continue;
                }
            }
            Result rc = threadCreate(&job->thread, fetch, job.get(), nullptr, 256 * 1024, 0x2c, -2);
            if (R_SUCCEEDED(rc)) {
                rc = threadStart(&job->thread);
                if (R_SUCCEEDED(rc)) job->started = true;
                else threadClose(&job->thread);
            }
            if (!job->started) {
                loaded.push_back({source, {}, "Unable to start source worker"});
                job->collected = true;
            }
            jobs.push_back(std::move(job));
        }
        if(!showingPreviousPage || !loaded.empty() || !busy()) recompute();
        dirty=true;
    };
    // At most one generation of workers runs at a time. A new selection is
    // shown immediately, but late results from the old selection are discarded.
    auto requestReload = [&](bool turningPage=false) {
        showingPreviousPage=turningPage && !games.empty();
        if (!busy()) { pendingLoad = false; load(); return; }
        pendingLoad = true;
        for (auto& job : jobs) if (!job->collected) job->cancel.store(true,std::memory_order_relaxed);
        loaded.clear(); if(!showingPreviousPage) games.clear(); selected = 0; detail = false; detailSource = 0;
        message.clear(); dirty = true;
    };
    auto toggleFavoritesView = [&] {
        collectionView=0;favoritesOnly = !favoritesOnly; sourceFocus = false; selected = 0;
        filterOpen = false; pageJumpOpen = false; detail = false; page = 1;
        if (favoritesOnly) {
            pendingLoad=false;
            for (auto& job:jobs) if (!job->collected) job->cancel.store(true,std::memory_order_relaxed);
            loaded.clear(); showingPreviousPage=false; detailSource=0; message.clear();
            recompute();
        } else {if(mode!=BrowseMode::Search)restorePosition();requestReload();}
        dirty = true;
    };
    auto toggleFavorite = [&] {
        if (selected >= games.size()) return;
        favoriteSaveFailed = !ntream::favorites::toggle(favoriteGames,games[selected]);
        message = favoriteSaveFailed ? "收藏保存失败" :
            ntream::favorites::has(favoriteGames,games[selected]) ? "已收藏" : "已取消收藏";
        dirty=true;
    };
    auto runSearch=[&](std::string term){
        if(term.empty())return;
        personal::Profile::push(profileData.searches,term);profileData.save();
        favoritesOnly=false;query=term;mode=BrowseMode::Search;page=1;sourceFocus=false;
        searchFilter.clear();requestReload();dirty=true;
    };
    auto searchPanel=[&]{
        if(mode!=BrowseMode::Search)searchSource=resolveBrowseSource(sources,mode,prefs);
        std::vector<std::string> rows={"输入游戏名称",localSearch?"范围 · 当前来源":"范围 · 全部来源","清空搜索历史"};
        rows.insert(rows.end(),profileData.searches.begin(),profileData.searches.end());
        panel.open(ChoicePanel::Search,"搜索游戏",rows,"A 选择    X 删除记录    B 返回");
    };
    auto openSearchKeyboard = [&] {
        SwkbdConfig keyboard;
        if (R_SUCCEEDED(swkbdCreate(&keyboard, 0))) {
            swkbdConfigMakePresetDefault(&keyboard);
            swkbdConfigSetGuideText(&keyboard, "Search game title or alias");
            swkbdConfigSetInitialText(&keyboard, query.c_str());
            swkbdConfigSetStringLenMax(&keyboard, 40);
            char text[129] = {};
            const auto result = swkbdShow(&keyboard, text, sizeof(text));
            swkbdClose(&keyboard);
            if (R_SUCCEEDED(result) && text[0])runSearch(text);
        } else { message = "Keyboard unavailable in this mode"; dirty = true; }
    };
    auto switchSource = [&](std::size_t index) {
        if (mode == BrowseMode::Search || index >= sources.size()) return;
        const bool changed = favoritesOnly || index != sourceIndex();
        favoritesOnly = false;
        if (!selectBrowseSource(sources, mode, sources[index].id, prefs)) return;
        preferenceSaveFailed = !saveBrowsePreferences(prefs);
        if (changed) { restorePosition(); requestReload(); }
        dirty = true;
    };
    // Compact popover: 4 columns, at most 16 options per page, sized to content.
    constexpr int filterW=800, filterCellW=190, filterCellH=46;
    // Popover anchored just below the 筛选 pill on the top bar.
    const int filterX=std::min(444, 954+52-filterW/2);
    constexpr int filterY=68;
    constexpr std::size_t filterPageSize=16;
    auto filterRows = [](std::size_t count) { return static_cast<int>((std::min<std::size_t>(16,count)+3)/4); };
    auto openFilter = [&](std::size_t group) {
        const auto filters = currentFilters();
        if (favoritesOnly || group >= filters.size() || detail || mode == BrowseMode::Search) return;
        filterOpen = true; filterGroup = group; filterChoice = siteFilterIndex(filters[group], prefs);
        dirty = true;
    };
    auto resetFilters=[&]{
        const auto filters=currentFilters();
        for(const auto& filter:filters)prefs.siteSelections.erase(filter.key);
        for(const auto& filter:currentFilters())prefs.siteSelections.erase(filter.key);
        preferenceSaveFailed=!saveBrowsePreferences(prefs);
        filterOpen=false;page=1;requestReload();dirty=true;
    };
    auto applyFilter = [&](std::size_t group, std::size_t choice) {
        const auto filters = currentFilters();
        if (group >= filters.size() || choice >= filters[group].options.size()) return;
        const bool changed = siteFilterIndex(filters[group], prefs) != choice;
        setSiteFilter(filters[group], choice, prefs);
        preferenceSaveFailed = !saveBrowsePreferences(prefs);
        filterOpen = false;
        if (changed || filters[group].options[choice].value == "rand") { page = 1; requestReload(); }
        dirty = true;
    };
    const std::string coverDirectory = "sdmc:/switch/Ntream/cover-cache";
    mkdir("sdmc:/switch", 0777);
    mkdir("sdmc:/switch/Ntream", 0777);
    mkdir(coverDirectory.c_str(), 0777);
    constexpr std::size_t memoryLimit = 72;
    std::map<std::string,Cover> cache;
    std::map<std::string,std::uint64_t> lastUsed;
    std::uint64_t accessTick = 0;
    auto remember = [&](Cover&& cover) {
        const auto url = cover.url;
        cache[url] = std::move(cover);
        lastUsed[url] = ++accessTick;
        while (cache.size() > memoryLimit) {
            auto oldest = std::min_element(lastUsed.begin(), lastUsed.end(),
                [](const auto& a, const auto& b) { return a.second < b.second; });
            cache.erase(oldest->first);
            lastUsed.erase(oldest);
        }
    };
    struct CoverJob {
        Cover cover;
        Thread thread{};
        std::atomic<bool> done{false}, cancel{false};
        const std::string* directory = nullptr;
        bool active = false;
    };
    std::array<CoverJob, 4> coverJobs{};
    auto coverWorker = [](void* context) {
        auto& job = *static_cast<CoverJob*>(context);
        try { fetchCover(job.cover, *job.directory, &job.cancel); }
        catch (...) { job.cover.error = "无法读取图片"; }
        job.done.store(true, std::memory_order_release);
    };
    downloads.useCovers(cache);
    auto scheduleCovers=[&](const std::vector<std::string>& wanted,bool gallery,const std::string& wantedCover){
        for (auto& job : coverJobs) {
            if (job.active && std::find(wanted.begin(), wanted.end(), job.cover.url) == wanted.end())
                job.cancel.store(true, std::memory_order_relaxed);
        }
        if (networkReady) for (const auto& url : wanted) {
            if (cache.count(url) || std::any_of(coverJobs.begin(), coverJobs.end(),
                [&](const auto& job) { return job.active && job.cover.url == url; })) continue;
            auto it = std::find_if(coverJobs.begin(), coverJobs.end(), [](const auto& job) { return !job.active; });
            if (it == coverJobs.end()) break;
            auto& job = *it;
            job.cover = {};
            job.cover.url = url;
            job.cover.screenshot=settings::hd && gallery && url!=wantedCover;
            job.directory = &coverDirectory;
            job.done.store(false);
            job.cancel.store(false);
            if (R_SUCCEEDED(threadCreate(&job.thread, coverWorker, &job, nullptr, 256*1024, 0x2c, -2))) {
                job.active = R_SUCCEEDED(threadStart(&job.thread));
                if (!job.active) threadClose(&job.thread);
            }
            if (!job.active) {
                job.cover.error = "图片任务启动失败";
                remember(std::move(job.cover));
                dirty = true;
            }
        }
    };
    struct CachedDetail { GameDetail data; Clock::time_point saved; };
    std::map<std::string,CachedDetail> detailCache;
    DetailJob detailJob;
    ResourceJob resourceJob;
    bool resourceStarted=false,resourceLoading=false;
    std::string detailKey;
    GameDetail detailData;
    bool detailLoading=false, detailStarted=false;
    std::size_t screenshotIndex=0;
    constexpr int shotStep=364;
    int shotOffset=0;
    bool swiping=false;
    int detailScroll=0, detailMaxScroll=0, detailTouchX=0, detailTouchY=0;
    int galleryTop=0, accountButtonTop=-1000;
    bool detailGesture=false, detailDragged=false;
    std::string accountMessage;
    LoginJob loginJob;
    bool loginOpen=false;
    int loginFocus=0;
    std::string loginCode;
    Cover loginQr;
    ShareSaveJob shareJob;
    ShareDirJob dirJob;
    SaveTarget saveTarget = SaveTargetStore::load();
    bool saveTargetFailed=false;
    bool shareActionOpen=false, shareDirOpen=false;
    std::size_t shareChoice=0, shareDirSelected=0;
    std::size_t previewDirectory=ntream::QuarkShareRoot, previewCursor=0;
    bool previewRequested=false, confirmShareSave=false;
    ntream::ShareNamePages previewNames,dirNames;
    bool& shareGrid=appSettings.shareGrid;
    constexpr FileGrid gridPreview{controls::shareFiles};
    auto shareFirstRow=[&](){return shareGrid?previewCursor/FileGrid::capacity*FileGrid::capacity:previewNames.first;};
    auto shareNextRow=[&](){return shareGrid?shareFirstRow()+FileGrid::capacity:previewNames.end;};
    auto measureName=[&](const std::string& glyph,int size){return ui.textWidth(glyph,size);};
    auto drawName=[&](const ntream::ShareNameRow& row,int x,int width,std::uint32_t color){
        int y=row.top+(row.height-4-int(row.lines.size())*(row.size+4))/2;
        for(const auto& line:row.lines){
            ui.text(x,y,line,row.size,color,width);
            y+=row.size+4;
        }
    };
    ShareSaveMode confirmedShareMode=ShareSaveMode::SaveOnly;
    int previewType=-1;
    auto previewRows=[&]{
        std::vector<std::size_t> rows;
        for(std::size_t i=0;i<shareJob.selected.size();++i)
            if(previewType<0){
                if(shareJob.preview.nodes[i].parent==previewDirectory)rows.push_back(i);
            }else{
                const auto& entry=shareJob.preview.nodes[i].entry;
                bool pkg=ntream::isGamePackageName(entry.name);
                if(!entry.directory&&(previewType==0?pkg:personal::packageKind(entry.name,pkg)==previewType))rows.push_back(i);
            }
        return rows;
    };
    auto inPreviewBranch=[&](std::size_t child,std::size_t root) {
        while(child!=ntream::QuarkShareRoot) {
            if(child==root)return true;
            child=shareJob.preview.nodes[child].parent;
        }
        return false;
    };
    std::string shareHint;
    auto previewMark=[&](std::size_t root) {
        bool any=false,all=true;
        for(std::size_t j=root;j<shareJob.selected.size();++j) if(inPreviewBranch(j,root)) {
            any=any || shareJob.selected[j];all=all && shareJob.selected[j];
        }
        return all?2:any?1:0;
    };
    auto syncParents=[&]{
        for(std::size_t i=shareJob.selected.size();i-->0;) {
            bool hasChildren=false, any=false;
            for(std::size_t j=i+1;j<shareJob.selected.size();++j) if(shareJob.preview.nodes[j].parent==i) {
                hasChildren=true;any=any||shareJob.selected[j];
            }
            if(hasChildren)shareJob.selected[i]=any;
        }
        dirty=true;
    };
    int smartMode=0;
    auto smartSelect=[&](bool invert){
        const char* labels[]={"游戏包","本体","更新","DLC","其他"};
        for(std::size_t i=0;i<shareJob.selected.size();++i){
            const auto& e=shareJob.preview.nodes[i].entry;
            if(e.directory){shareJob.selected[i]=false;continue;}
            if(invert){shareJob.selected[i]=!shareJob.selected[i];continue;}
            const bool package=ntream::isGamePackageName(e.name);
            const int type=personal::packageKind(e.name,package);
            shareJob.selected[i]=smartMode==0?package:type==smartMode;
        }
        shareHint=std::string("仅已读取文件 · ")+(invert?"反选":labels[smartMode])+" · 请核对选择";
        if(!invert)smartMode=(smartMode+1)%5;
        syncParents();
    };
    auto openSelection=[&]{
        if(shareJob.active||shareJob.selected.empty())return;
        std::vector<std::string> rows={"游戏文件","本体","更新","DLC","其他及未识别","反选已读取文件","全选分享（含文件夹）","清空选择"};
        unsigned counts[5]={};std::uint64_t sizes[5]={};bool unknown[5]={};
        for(const auto& node:shareJob.preview.nodes){
            const auto& e=node.entry;if(e.directory)continue;
            bool pkg=ntream::isGamePackageName(e.name);
            int type=personal::packageKind(e.name,pkg);
            ++counts[type];sizes[type]+=e.bytes;unknown[type]|=e.bytes==0;
            if(pkg){++counts[0];sizes[0]+=e.bytes;unknown[0]|=e.bytes==0;}
        }
        for(int i=0;i<5;++i)rows[i]+="    "+std::to_string(counts[i])+" 项   ·   "+(unknown[i]?"大小待确认":ntream::formatDownloadBytes(sizes[i]));
        panel.open(ChoicePanel::Select,"选择分享文件",rows,"A 选择    X 查看分类    仅统计已读取文件");
    };
    auto togglePreview=[&](std::size_t root) {
        shareHint.clear();
        const bool value=previewMark(root)!=2;
        for(std::size_t j=root;j<shareJob.selected.size();++j)
            if(inPreviewBranch(j,root)) shareJob.selected[j]=value;
        syncParents();
    };
    auto enterPreviewFolder=[&](std::size_t row) {
        if(row>=shareJob.preview.nodes.size() || !shareJob.preview.nodes[row].entry.directory) return;
        if(!shareJob.preview.nodes[row].expanded) {
            std::string loadError;
            auto session=downloads.quarkSession();
            const auto oldSize=shareJob.preview.nodes.size();
            if(!ntream::loadQuarkShareFolder(shareJob.preview,row,session,loadError)) {
                shareHint=loadError.empty()?"读取分享子目录失败":loadError;
                dirty=true; return;
            }
            if(shareJob.preview.nodes.size()>oldSize)
                shareJob.selected.insert(shareJob.selected.end(),shareJob.preview.nodes.size()-oldSize,shareJob.selected[row]);
        }
        previewDirectory=row;previewCursor=0;previewNames={};shareHint.clear();dirty=true;
    };
    auto resetPreview=[&] {
        previewNames={};shareHint.clear();
        previewType=-1;confirmShareSave=false;previewRequested=false;previewCursor=0;previewDirectory=ntream::QuarkShareRoot;
        shareJob.selected.clear();shareJob.preview={};
    };
    std::vector<std::string> shareLinks;
    std::vector<ntream::CloudEntry> shareDirPath, shareDirEntries;
    bool shareDirLoaded=false, shareDirHasNext=false;
    unsigned shareDirPage=1;
    // Unified touch gesture state for share dialog and cloud directory.
    TouchGesture shareTouch, cloudTouch;
    Clock::time_point downloadTouchStart{},taskPress{};
    bool taskHeld=false;
    std::string shareDirStatus;
    struct LinkRowHit { int top, bottom; std::size_t shareIndex; };
    std::vector<LinkRowHit> linkRowHits;
    auto refreshShareLinks=[&] {
        shareLinks.clear();
        if (detail && !games.empty() && detailSource < games[selected].listings.size() &&
            games[selected].listings[detailSource].sourceId == "gamer520") {
            for (const auto& link : detailData.links) {
                if (quarkShareLink(link.url).empty() || parseQuarkShareUrl(link.url).pwdId.empty()) continue;
                if (std::find(shareLinks.begin(), shareLinks.end(), link.url) == shareLinks.end())
                    shareLinks.push_back(link.url);
            }
        }
        if (shareChoice >= shareLinks.size()) shareChoice = shareLinks.empty() ? 0 : shareLinks.size()-1;
    };
    auto requestShareDir=[&](unsigned page) {
        if (dirJob.active) {
            dirJob.cancel.store(true);
            threadWaitForExit(&dirJob.thread);threadClose(&dirJob.thread);
            dirJob.active=false;
        }
        auto session=downloads.quarkSession();
        if (session.empty()) {shareDirStatus="夸克会话无效，请先扫码登录";dirty=true;return;}
        dirJob.session=std::move(session);
        dirJob.id=shareDirPath.empty()?"0":shareDirPath.back().id;
        dirJob.page=page;
        dirJob.result={};
        dirJob.cancel.store(false);dirJob.done.store(false);
        shareDirLoaded=false;shareDirPage=page;dirNames={};
        shareDirStatus="正在读取网盘目录…";
        if (R_FAILED(threadCreate(&dirJob.thread,shareDirWork,&dirJob,nullptr,256*1024,0x2c,-2))) {
            shareDirStatus="无法启动目录请求";return;
        }
        if (R_FAILED(threadStart(&dirJob.thread))) {threadClose(&dirJob.thread);shareDirStatus="无法启动目录请求";return;}
        dirJob.active=true;
        dirty=true;
    };
    auto openShareDir=[&] {
        if(downloads.quarkSessionPending()) return;
        if(downloads.quarkSession().empty()) {
            shareActionOpen=false;shareDirOpen=false;
            downloads.show(false);dirty=true;return;
        }
        shareActionOpen=false;shareDirOpen=true;
        shareDirEntries.clear();shareDirLoaded=false;shareDirHasNext=false;
        shareDirSelected=0;dirNames={};
        shareDirPath.clear();
        requestShareDir(1);
    };
    auto chooseSaveDir=[&] {
        saveTarget.fid=shareDirPath.empty()?"0":shareDirPath.back().id;
        saveTarget.name="根目录";
        for(const auto& folder : shareDirPath) saveTarget.name+=" / "+folder.name;
        saveTarget.remember=true;
        saveTargetFailed=!SaveTargetStore::store(saveTarget);
        shareDirOpen=false;shareActionOpen=true;
        message=saveTargetFailed?"保存目录已选定，但记住设置写入失败":"保存目录已设为："+saveTarget.name;
        dirty=true;
    };
    auto requestSharePreview=[&] {
        auto session=downloads.quarkSession();
        if(shareJob.active || shareChoice>=shareLinks.size() || session.empty())return;
        previewRequested=true;shareJob.previewOnly=true;shareJob.preview={};shareJob.selected.clear();previewNames={};
        shareJob.url=shareLinks[shareChoice];shareJob.session=std::move(session);
        shareJob.accountEpoch=downloads.accountGeneration();
        shareJob.cancel.store(false);shareJob.done.store(false);
        if(R_SUCCEEDED(threadCreate(&shareJob.thread,shareSaveWork,&shareJob,nullptr,256*1024,0x2c,-2))) {
            if(R_SUCCEEDED(threadStart(&shareJob.thread))) {shareJob.active=true;dirty=true;return;}
            threadClose(&shareJob.thread);
        }
        shareJob.session.clear();shareJob.preview.error="无法启动分享列表请求";dirty=true;
    };
    auto startShareSave=[&](ShareSaveMode mode) {
        if (shareJob.active || shareLinks.empty()) return;
        auto session=downloads.quarkSession();
        if (session.empty()) {
            if(downloads.quarkSessionPending()) {dirty=true;return;}
            shareActionOpen=false;shareDirOpen=false;
            message="请先在「我的网盘」扫码登录夸克";
            downloads.show(false);
            dirty=true;
            return;
        }
        if(shareJob.accountEpoch!=downloads.accountGeneration() ||
           !shareJob.preview.error.empty()){shareHint="分享列表已失效，请重新打开";dirty=true;return;}
        if(std::none_of(shareJob.selected.begin(),shareJob.selected.end(),[](bool picked){return picked;})){
            shareHint="请先按 X 勾选要保存的文件";
            dirty=true;return;
        }
        shareHint.clear();
        shareJob.previewOnly=false;
        shareJob.url=shareLinks[shareChoice];
        shareJob.session=std::move(session);
        shareJob.mode=mode;
        shareJob.targetFid=saveTarget.fid;
        shareJob.downloadFiles.clear();
        shareJob.error.clear();
        shareJob.status="正在获取分享令牌并转存…";
        shareJob.result={};
        shareJob.cancel.store(false);shareJob.done.store(false);
        bool started=R_SUCCEEDED(threadCreate(&shareJob.thread,shareSaveWork,&shareJob,nullptr,256*1024,0x2c,-2));
        if (started && R_FAILED(threadStart(&shareJob.thread))) {threadClose(&shareJob.thread);started=false;}
        if (started) shareJob.active=true;
        else {shareHint="无法启动转存任务，请重试";shareJob.status.clear();}
        dirty=true;
    };
    std::string preflight;
    auto confirmSaveOptions=[&](ShareSaveMode mode) {
        if(downloads.quarkSession().empty()) {startShareSave(mode);return;}
        if(shareJob.active || !shareJob.preview.error.empty()){shareHint=shareJob.active?"请等待当前请求完成":"请按 A 重新读取分享列表";dirty=true;return;}
        if(std::none_of(shareJob.selected.begin(),shareJob.selected.end(),[](bool picked){return picked;})){
            shareHint="请先按 X 勾选要保存的文件";
            dirty=true;return;
        }
        shareHint.clear();
        std::vector<std::pair<std::string,std::uint64_t>> files;
        bool unknown=false;
        for(std::size_t i=0;i<shareJob.selected.size();++i)if(shareJob.selected[i]){
            const auto& node=shareJob.preview.nodes[i];
            if(node.entry.directory){if(!node.expanded)unknown=true;continue;}
            if(node.parent!=ntream::QuarkShareRoot||!node.entry.bytes)unknown=true;
            if(node.parent==ntream::QuarkShareRoot)files.emplace_back(node.entry.name,node.entry.bytes);
        }
        preflight=downloads.previewDownload(files,unknown);
        confirmedShareMode=mode;
        confirmShareSave=true;
        dirty=true;
    };
    DownloadGame shareGame;
    auto openShareMenu=[&](std::size_t index) {
        saveTarget=SaveTargetStore::load();
        refreshShareLinks();
        if (shareLinks.empty() || shareJob.active) return;
        const auto& listing=games[selected].listings[detailSource];
        shareGame.pageUrl=listing.pageUrl;
        shareGame.title=games[selected].title.empty()?listing.title:games[selected].title;
        shareGame.cover=detailData.cover.empty()?listing.cover:detailData.cover;
        const auto preview=cache.find(shareGame.cover);
        if(preview!=cache.end() && !preview->second.error.empty())shareGame.cover=listing.cover;
        shareChoice=std::min(index,shareLinks.size()-1);
        downloads.restoreQuarkSession();
        // Go straight to the file picker; do not route through the
        // intermediate "夸克分享 N" list page.
        shareActionOpen=true;shareDirOpen=false;
        resetPreview();
        shareJob.error.clear();
        shareJob.status.clear();
        shareJob.result={};
        shareJob.downloadFiles.clear();
        dirty=true;
    };
    auto closeShareMenu=[&] {
        if (shareJob.active) shareJob.cancel.store(true);
        if (dirJob.active) dirJob.cancel.store(true);
        shareActionOpen=false;shareDirOpen=false;
        dirty=true;
    };
    auto closeLogin=[&] { if(loginJob.active) loginJob.cancel.store(true);loginOpen=false;loginCode.clear();loginQr={};dirty=true; };
    auto moveShot=[&](int direction) {
        const auto n=detailData.screenshots.size();
        if(n>1) {
            screenshotIndex=(screenshotIndex+(direction<0?n-1:1))%n;
            if(!swiping && !screenshotViewer) shotOffset=direction*shotStep;
            dirty=true;
        }
    };
    auto moveScroll=[&](int amount) {
        detailScroll=std::clamp(detailScroll+amount,0,detailMaxScroll);dirty=true;
    };
    std::string cachedTitle;
    int cachedTitleWidth=0, titleSize=30;
    std::vector<std::string> titleRows;
    int detailTop=116;
    auto resetDetail=[&] {
        if(detailJob.active) detailJob.cancel.store(true,std::memory_order_relaxed);
        if(resourceJob.active) resourceJob.cancel.store(true,std::memory_order_relaxed);
        if(shareJob.active) shareJob.cancel.store(true,std::memory_order_relaxed);
        if(dirJob.active) dirJob.cancel.store(true,std::memory_order_relaxed);
        shareActionOpen=false;shareDirOpen=false;
        shareLinks.clear();linkRowHits.clear();
        resourceStarted=false;resourceLoading=false;
        detailKey.clear(); detailData={}; detailLoading=false; detailStarted=false;
        screenshotIndex=0; detailScroll=0; detailMaxScroll=0; detailGesture=false;detailDragged=false; shotOffset=0; swiping=false;
        accountButtonTop=-1000;accountMessage.clear();dirty=true;
    };
    // Switch to one of the three sidebar tabs (0=游戏源 1=网盘 2=任务).
    // Used by both touch taps and the left-stick cycle, so both stay in sync
    // and the sidebar highlight always follows the visible page.
    auto switchSidebarTab=[&](int tab) {

        settingsOpen=tab==3;
        if(settingsOpen){downloads.hide();detail=false;dirty=true;return;}
        if (downloads.open()) downloads.dismissCloudMenu();
        if (tab == 0) {
            if (detail) resetDetail();
            detail = false;
            if (downloads.open()) downloads.hide();
            if (mode != BrowseMode::Latest || favoritesOnly) {
                mode = BrowseMode::Latest; favoritesOnly = false; restorePosition(); sourceFocus = false;
                requestReload();
            }
        } else if (tab == 1) {
            if (detail) resetDetail();
            detail = false;
            downloads.show(false);
        } else {
            if (detail) resetDetail();
            detail = false;
            downloads.show(true);
        }
        dirty = true;
    };
    auto browseFilterY=[&] {
        const int rows=std::max(1,static_cast<int>((sources.size()+3)/4));
        return 16+rows*48+8;
    };
    constexpr int kBrowseColumns=5;
    constexpr int kBrowseRows=4;
    constexpr int kBrowsePageSize=kBrowseColumns*kBrowseRows;
    constexpr int kBrowseGap=10;
    constexpr int kBrowseBottom=712;
    constexpr int kBrowseSidePad=0;
    auto browseGridX=[&] { return ntream::theme::contentX+kBrowseSidePad; };
    auto browseCellW=[&] { return (ntream::theme::contentW-2*kBrowseSidePad-(kBrowseColumns-1)*kBrowseGap)/kBrowseColumns; };
    auto browsePitchX=[&] { return browseCellW()+kBrowseGap; };
    auto browseGridTop=[&] { return 16+48+10; };
    auto browseCellH=[&] { return std::max(88,(kBrowseBottom-browseGridTop()-(kBrowseRows-1)*kBrowseGap)/kBrowseRows); };
    auto browsePitchY=[&] { return browseCellH()+kBrowseGap; };
    load();
    struct Update {
        Thread thread{}; bool active=false;
        std::atomic<bool> done{false},cancel{false};
        std::string result;
        release_update::Asset asset;
        bool installing=false;
    } update;
    auto checkUpdate=[](void* context){
        auto& job=*static_cast<Update*>(context);
        job.result="检查失败，请稍后再试";
        try{
            if(job.installing){
                job.result=release_update::install(job.asset,job.cancel);
                job.done.store(true,std::memory_order_release);return;
            }
            job.asset={};
            auto release=httpsGet("https://api.github.com/repos/Annihilatexv/Ntream/releases/latest",{},262144,false,&job.cancel);
            if(release.ok())job.asset=release_update::parse(release.body,Version);
            if(!job.asset.url.empty()){
                job.result="可安装 v"+job.asset.version+" · 按 A 确认";
                job.done.store(true,std::memory_order_release);return;
            }
            const auto r=httpsGet("https://api.github.com/repos/Annihilatexv/Ntream/actions/workflows/build.yml/runs?branch=main&status=success&event=push&per_page=1",{},131072,false,&job.cancel);
            if(r.ok()){
                const auto json=nlohmann::json::parse(r.body);
                auto title=json.at("workflow_runs").at(0).at("head_commit").at("message").get<std::string>();
                title=title.substr(0,title.find_first_of("\r\n"));
                const auto pos=title.rfind(" in v");
                if(pos!=title.npos){
                    const auto available=title.substr(pos+5);
                    const library_status::VersionNumber remote(available),local(Version);
                    const auto& run=json.at("workflow_runs").at(0);
                    if(remote.valid&&local.valid&&run.at("head_branch")=="main"&&run.at("conclusion")=="success"){
                        const auto number=run.at("run_number").get<unsigned>();
                        job.result=(remote.parts>local.parts?"最新构建 v"+available:remote.parts==local.parts?
                            std::string("已是最新版本"):std::string("当前版本较新"))+" · #"+std::to_string(number);
                    }
                }
            }
        }catch(...){}
        job.done.store(true,std::memory_order_release);
    };
    int settingRow=0;
    bool confirmClear=false,showLicenses=false,confirmDefaults=false;
    std::string settingsFeedback,storageReport;
    std::string updateLabel="检查更新";
    std::uint64_t cacheBytes=0;
    bool wasSettings=false;
    bool wasDownloadPage=false;
    while (appletMainLoop()) {
        for (auto& job : jobs) {
            if (job->started && !job->collected && job->done.load(std::memory_order_acquire)) {
                threadWaitForExit(&job->thread); threadClose(&job->thread);
                job->collected = true;
                if (pendingLoad || job->cancel.load(std::memory_order_relaxed)) continue;
                if (cacheable(job->websiteUrl) && job->result.error.empty()) {
                    pageCache.insert_or_assign(job->websiteUrl,CachedPage{job->result,Clock::now()});
                    if (pageCache.size()>12) {
                        const auto oldest=std::min_element(pageCache.begin(),pageCache.end(),
                            [](const auto& a,const auto& b){return a.second.saved<b.second.saved;});
                        pageCache.erase(oldest);
                    }
                }
                loaded.push_back(std::move(job->result));
                // Stable source order makes equal-rank aggregation deterministic.
                std::stable_sort(loaded.begin(), loaded.end(), [&](const auto& a, const auto& b) {
                    auto position = [&](const auto& id) {
                        return std::find_if(sources.begin(), sources.end(), [&](const auto& s) { return s.id == id; }) - sources.begin();
                    };
                    return position(a.source.id) < position(b.source.id);
                });
                recompute();
            }
        }
        if (pendingLoad && !busy()) { pendingLoad = false; load(); }
        if(loginJob.active && loginJob.done.load(std::memory_order_acquire)) {
            threadWaitForExit(&loginJob.thread);threadClose(&loginJob.thread);
            if(loginOpen && !loginJob.cancel.load()) {
                loginQr=std::move(loginJob.qr);accountMessage=loginJob.error;
                dirty=true;
            }
            loginJob.active=false;
        }
        padUpdate(&pad);
        auto buttons = padGetButtonsDown(&pad);
        HidTouchScreenState touch{};
        bool touching = hidGetTouchScreenStates(&touch, 1) > 0 && touch.count > 0;
        bool pointerChanged=false;
        if(downloads.open()){
            HidMouseState states[16]{};
            const auto count=hidGetMouseStates(states,16);
            if(touching || buttons || !count || !(states[0].attributes&HidMouseAttribute_IsConnected)){
                mouseVisible=false;
                mouseButtons=0;
                if(count) mouseSample=states[0].sampling_number;
            }else{
                int wheel=0;
                bool leftPressed=false;
                // Samples are newest first. Consume each relative movement once.
                for(std::size_t i=count;i>0;--i){
                    const auto& m=states[i-1];
                    if(m.sampling_number<=mouseSample)continue;
                    mouseSample=m.sampling_number;
                    if(m.delta_x || m.delta_y || m.buttons || m.wheel_delta_y)mouseVisible=true;
                    pointerX=std::clamp(pointerX+int(m.delta_x),0,1266);
                    pointerY=std::clamp(pointerY+int(m.delta_y),0,702);
                    wheel+=m.wheel_delta_y;
                    if((m.buttons&~mouseButtons)&HidMouseButton_Left)leftPressed=true;
                    if((m.buttons&~mouseButtons)&HidMouseButton_Right)buttons|=HidNpadButton_B;
                    mouseButtons=m.buttons;
                }
                if(mouseVisible && (leftPressed || (mouseButtons&HidMouseButton_Left))){
                    touching=true;
                    touch.touches[0].x=pointerX;
                    touch.touches[0].y=pointerY;
                }
                pointerChanged=downloads.pointer(mouseVisible?pointerX:-1,mouseVisible?pointerY:-1);
                if(wheel && !touching){
                    if(downloads.overFilters() && downloads.sidebarNavigationReady())
                        buttons|=wheel>0?HidNpadButton_L:HidNpadButton_R;
                    else buttons|=wheel>0?HidNpadButton_Up:HidNpadButton_Down;
                }
            }
            if(!mouseVisible)pointerChanged=downloads.pointer(-1,-1) || pointerChanged;
        }else{
            mouseVisible=false;mouseButtons=0;downloads.pointer(-1,-1);
        }
        bool accountTapped=false;
        const bool newTouch=touching && !touchHeld;
        const int touchX=newTouch?touch.touches[0].x:0, touchY=newTouch?touch.touches[0].y:0;
        bool coverChanged=false;
        for (auto& job : coverJobs) {
            if (!job.active || !job.done.load(std::memory_order_acquire)) continue;
            threadWaitForExit(&job.thread);
            threadClose(&job.thread);
            if (!job.cancel.load(std::memory_order_relaxed)) {
                if (job.cover.pixels.empty() && job.cover.error.empty()) job.cover.error = "图片加载失败";
                remember(std::move(job.cover));
            }
            job.active = false;
            coverChanged=dirty=true;
        }
        const bool firstDownloadFrame=downloads.sidebarIndex()==2 && !wasDownloadPage;
        wasDownloadPage=downloads.sidebarIndex()==2;
        const bool hadCompletion=downloads.completionVisible();
        const bool downloadChanged=downloads.tick() || ui.needsFrame() || coverChanged || firstDownloadFrame;
        if(downloadChanged && (hadCompletion || downloads.completionVisible() || shareActionOpen || shareDirOpen)) dirty=true;
        // Keep the sidebar speed widget live while transfers run (even on the
        // browse page, which otherwise only repaints on input).
        {
            const auto sum = downloads.progressSummary();
            const auto now = Clock::now();
            if (sum.active && now - lastSidebarRatePaint >= std::chrono::milliseconds(500)) {
                lastSidebarRatePaint = now; dirty = true;
            }
        }
        if(!detail&&!favoritesOnly&&!pendingLoad&&!busy()&&!showingPreviousPage&&mode!=BrowseMode::Search&&selected<games.size())
            profileData.positions[resolveBrowseSource(sources,mode,prefs)]={unsigned(page),unsigned(selected)};
        #include "library_actions.inc"
        const auto stick=padGetStickPos(&pad,0);
        if(std::abs(stick.y)<9000) sidebarStickHeld=false;
        const bool vertical=!sidebarStickHeld && std::abs(stick.y)>20000 && std::abs(stick.y)>std::abs(stick.x);
        if(vertical) sidebarStickHeld=true;
        const bool settingsModal=settingsOpen && (showLicenses||confirmClear||confirmDefaults);
        const bool blockChrome=settingsModal||filterOpen||pageJumpOpen||loginOpen||
            shareActionOpen||shareDirOpen||screenshotViewer||!downloads.sidebarNavigationReady();
        const bool canNavigate=!settingsModal && !detail && !filterOpen && !pageJumpOpen && !loginOpen &&
            !shareActionOpen && !shareDirOpen && downloads.sidebarNavigationReady();
        if(canNavigate && (vertical || (buttons & HidNpadButton_StickL))){
            const int direction=vertical && stick.y>0?-1:1;
            switchSidebarTab(((settingsOpen?3:downloads.sidebarIndex())+direction+4)%4);
            buttons=0;
            touchHeld = touching;
            if(downloads.open()) { downloads.draw(ui, Version); svcSleepThread(16000000); continue; }
        }
        // '-' folds/unfolds the sidebar.
        if((buttons & HidNpadButton_Minus) && !blockChrome) {
            buttons &= ~HidNpadButton_Minus;
            ntream::theme::applySidebarLayout(!ntream::theme::sidebarCollapsed);
            dirty = true;
            if(downloads.open()) { downloads.draw(ui, Version); touchHeld=touching; svcSleepThread(16000000); continue; }
        }
        if(shareActionOpen && !previewRequested && !shareJob.active) requestSharePreview();
        // Sidebar nav taps are handled here, before the downloads modal can
        // swallow input, and on the press frame (not release). This keeps a
        // cross-page tap (press on one page, release on another) from leaving
        // a stale cloudTouch/touchHeld that delivers a bogus (0,0) tap and
        // eventually makes the sidebar stop responding.
        if (newTouch && !blockChrome &&
            touchX < ntream::theme::sidebarWidth && ((touchY>=132 && touchY<346) || (touchY>=668 && touchY<716))) {
            const int tab=touchY>=668?3:std::min(2,(touchY-132)/56);
            switchSidebarTab(tab);
            touchHeld = touching;
            if (downloads.open()) { downloads.draw(ui, Version); svcSleepThread(16000000); continue; }
        }
        if(update.active && update.done.load(std::memory_order_acquire)){
            threadWaitForExit(&update.thread);threadClose(&update.thread);
            update.active=false;updateLabel=update.result;
            if(update.installing){update.asset={};update.installing=false;}
        }
        if(!settingsOpen){wasSettings=false;confirmDefaults=confirmClear=showLicenses=false;settingsFeedback.clear();}
        if(settingsOpen){
            if(!wasSettings){cacheBytes=manageCoverCache(coverDirectory,false);wasSettings=true;}
            if((confirmClear||confirmDefaults)&&newTouch){
                if(controls::settingsBack.contains(touchX,touchY))buttons|=HidNpadButton_B;
                if(controls::settingsNext.contains(touchX,touchY))buttons|=HidNpadButton_A;
            }
            if((buttons&HidNpadButton_B) && (showLicenses||confirmClear||confirmDefaults)){
                confirmDefaults=showLicenses=confirmClear=false;buttons=0;
            }
            if(buttons&HidNpadButton_Plus)break;
            if(buttons&HidNpadButton_B){switchSidebarTab(0);touchHeld=touching;continue;}
            const int x=theme::contentX+14,w=theme::contentW-28;
            if(!settingsModal){
                if((buttons&HidNpadButton_StickR)||(newTouch&&touchY<54&&touchX>x+w-250))openPreferences();
                const char* backup="sdmc:/switch/Ntream/favorites-export.json";
                if(buttons&HidNpadButton_X){
                    verboseDownloads.store(!verboseDownloads.load());
                    saveSettings();
                    settingsFeedback=verboseDownloads.load()?"详细下载日志已开启":"详细下载日志已关闭";
                }else if(buttons&HidNpadButton_Y){
                    settingsFeedback=favorites::save(favoriteGames,backup)?"已导出 favorites-export.json":"导出失败";
                }else if(buttons&HidNpadButton_ZR){
                    favorites::Collection imported;
                    std::string raw;
                    auto merged=favoriteGames;
                    bool valid=favorites::read(backup,raw)&&favorites::decode(raw,imported);
                    for(const auto& game:imported)if(!favorites::has(merged,game))merged.push_back(game);
                    if(valid && merged.size()<=favorites::Limit && favorites::save(merged)){
                        settingsFeedback="已合并收藏 "+std::to_string(merged.size()-favoriteGames.size())+" 项";
                        favoriteGames=std::move(merged);
                    }else settingsFeedback="导入失败，请检查 favorites-export.json 或收藏上限";
                }
            }
            const int positions[]={70,119,168,239,288,359,430,501,550,599};
            bool activate=buttons&HidNpadButton_A;
            if(showLicenses){
                if(activate||newTouch)showLicenses=false;
            }else{
                if(!settingsModal && (buttons&HidNpadButton_Up))settingRow=std::max(0,settingRow-1);
                if(!settingsModal && (buttons&HidNpadButton_Down))settingRow=std::min(9,settingRow+1);
                if(!settingsModal && newTouch && touchX>=x && touchX<x+w)for(int i=0;i<10;++i)
                    if(touchY>=positions[i] && touchY<positions[i]+46){settingRow=i;activate=true;}
                if(settingRow!=5)confirmClear=false;
                if(settingRow!=9)confirmDefaults=false;
                if(activate){
                    settingsFeedback.clear();
                    switch(settingRow){
                    case 0:toggleTheme();break;
                    case 1:settings::motion=!settings::motion;break;
                    case 2:settings::compact=!settings::compact;theme::applySidebarLayout(settings::compact);break;
                    case 3:{
                        auto it=std::find_if(sources.begin(),sources.end(),[](const auto& src){return src.id==settings::defaultSource;});
                        if(it==sources.end())it=sources.begin();else ++it;
                        settings::defaultSource=it==sources.end()?"":it->id;
                        break;
                    }
                    case 4:
                        settings::hd=!settings::hd;
                        for(auto& job:coverJobs)if(job.active)job.cancel.store(true);
                        cache.clear();lastUsed.clear();break;
                    case 5:
                        if(!confirmClear){openStorage();break;}
                        if(confirmClear){
                            for(auto& job:coverJobs)if(job.active)job.cancel.store(true);
                            cache.clear();lastUsed.clear();
                            const auto before=cacheBytes;
                            cacheBytes=manageCoverCache(coverDirectory,true);
                            settingsFeedback=cacheBytes?"仍有缓存未能删除，请检查 SD 卡":"已清理 "+formatDownloadBytes(before);
                        }
                        confirmClear=!confirmClear;break;
                    case 6:settings::notify=!settings::notify;break;
                    case 7:
                        if(!update.active && networkReady){
                            if(!update.asset.url.empty()){
                                panel.open(ChoicePanel::Upgrade,"安装正式版 v"+update.asset.version+"？",{"返回","下载、校验并安装新版（保留当前版本）"},"安装后从 Homebrew Menu 打开新版");
                                break;
                            }
                            update.done.store(false);
                            if(R_SUCCEEDED(threadCreate(&update.thread,checkUpdate,&update,nullptr,256*1024,0x2c,-2))){
                                update.active=R_SUCCEEDED(threadStart(&update.thread));
                                if(!update.active)threadClose(&update.thread);
                            }
                            updateLabel=update.active?"正在检查…":"无法检查更新";
                        }else if(!networkReady)updateLabel="网络不可用";
                        break;
                    case 8:showLicenses=true;break;
                    case 9:
                        if(!confirmDefaults){confirmDefaults=true;break;}
                        confirmDefaults=false;
                        if(!settings::hd){
                            for(auto& job:coverJobs)if(job.active)job.cancel.store(true);
                            cache.clear();lastUsed.clear();
                        }
                        verboseDownloads.store(false);settings::motion=settings::notify=settings::hd=true;
                        settings::defaultSource.clear();settings::compact=false;
                        appSettings={};theme::setMode(appSettings.mode);theme::applySidebarLayout(false);
                        downloads.setParallelDownloads(appSettings.parallelDownloads);downloads.setCloudGrid(appSettings.cloudGrid);
                        saveSettings();settingsFeedback="已恢复默认设置，收藏、账号和任务均已保留";break;
                    }
                    if(settingRow<7 && settingRow!=5)saveSettings();
                }
            }
            touchHeld=touching;
            ui.begin();ui.rect(0,0,1280,720,theme::backdrop);
            const char* hints[]={"↑/↓  选择","A  确认",verboseDownloads.load()?"X  关闭日志":"X  详细日志","Y  导出收藏","ZR  合并收藏","B  返回"};
            const auto sum=downloads.progressSummary();
            const SearchUi::SidebarProgress sp{true,sum.active,sum.waiting,sum.bytesPerSecond,sum.percent};
            ui.drawSidebar(3,Version,hints,6,&sp);
            const auto fg=theme::textPrimary,muted=theme::textSecondary;
            ui.text(x,10,"设置",theme::titleSize,fg,300);
            ui.button({x+w-250,6,248,46},"R3  偏好与诊断",ButtonTone::Neutral);
            std::string preferred="上次使用";
            for(const auto& src:sources)if(src.id==settings::defaultSource)preferred=src.name;
            const char* names[]={"主题","界面动效","启动时折叠侧栏","启动游戏源","高清截图","存储分析与封面缓存","下载完成提醒","Ntream  v","关于与开源许可","恢复默认设置"};
            const std::string values[]={theme::current()==theme::Mode::Dark?"深色":"浅色",settings::motion?"开启":"关闭",settings::compact?"开启":"关闭",preferred,settings::hd?"开启":"关闭",formatDownloadBytes(cacheBytes),settings::notify?"开启":"关闭",updateLabel,"查看详情","保留收藏、账号与下载任务"};
            const char* sections[]={"外观","浏览","存储与备份","下载与诊断","关于"};
            int section=0;
            for(int i=0;i<10;++i){
                int y=positions[i];
                if(i==0||i==3||i==5||i==6||i==7)ui.text(x+4,y-23,sections[section++],theme::captionSize,muted,240);
                constexpr int symbols[]={4,17,6,0,19,18,3,12,13,21};
                ui.roundRect(x,y,w,46,10,i==settingRow?theme::focus:theme::card);
                if(i==settingRow)ui.selection(3,x,y,46);
                ui.icon(x+18,y+12,22,symbols[i],i==9?theme::danger:theme::accent);
                ui.text(x+56,y+11,std::string(names[i])+(i==7?Version:""),theme::bodySize,i==9?theme::danger:fg,400);
                if(i==1||i==2||i==4||i==6)
                    ui.toggle(x+w-74,y+8,i==1?settings::motion:i==2?settings::compact:i==4?settings::hd:settings::notify);
                else ui.text(x+w-506,y+12,values[i],theme::labelSize,i==settingRow?theme::accent:muted,484,true);
                if(i==5)ui.meter(x+w-460,y+21,194,5,std::min(1.0,double(cacheBytes)/(CoverDiskSlots*CoverWidth*CoverHeight*4.0)),theme::accent);
            }
            ui.text(x+4,666,settingsSaved?settingsFeedback.empty()?"SD:/downloads/    ·    "+sdSpaceLabel():settingsFeedback:"设置保存失败，请检查 SD 卡",17,muted,w);
            if(showLicenses){
                ui.dialog({340,155,820,410});
                ui.dialogTitle(370,180,760,std::string("Ntream  v")+Version,0);
                ui.text(370,230,"Nintendo Switch    /    开源组件与致谢",18,theme::accent,760);
                const char* lines[]={"libnx   ·   FreeType   ·   libcurl   ·   zlib   ·   libwebp","nlohmann/json   ·   stb_image   ·   zstd   ·   quirc   ·   qrcodegen","switch-cloud-quark   ·   OpenCLI"};
                for(int i=0;i<3;++i)ui.text(370,280+i*39,lines[i],18,fg,760);
                ui.text(370,420,"完整许可和版权声明见构建包 third_party 目录",17,muted,760);
                ui.button({370,486,760,50},"A / B  返回设置",ButtonTone::Primary);
            }else if(confirmClear||confirmDefaults){
                ui.dialog({340,208,820,326});
                ui.dialogTitle(374,240,748,confirmClear?"清理封面缓存？":"恢复默认设置？",confirmClear?18:21,true);
                if(confirmClear)ui.filename(374,288,storageReport,16,muted,746);
                ui.text(374,318,confirmClear?"缓存大小  "+formatDownloadBytes(cacheBytes):"主题、启动项和下载并发数等将恢复为默认值。",20,fg,746);
                ui.text(374,362,confirmClear?"下次浏览时将重新加载封面，已下载的文件会保留。":"账号、收藏、下载记录及本地文件均会保留。",18,muted,746);
                ui.button(controls::settingsBack,"B  返回");
                ui.button(controls::settingsNext,confirmClear?"A  清理缓存":"A  恢复默认设置",ButtonTone::Danger);
            }
            if(!showLicenses && !confirmClear && !confirmDefaults)downloads.drawCompletion(ui);
            ui.end();dirty=true;svcSleepThread(33000000);continue;
        }
        if (downloads.open()) {
            if (buttons & HidNpadButton_Plus) break;
            if (!blockChrome && newTouch && touchX>=1210 && touchX<1266 && touchY>=10 && touchY<78) {
                toggleTheme();dirty=true;touchHeld=touching;downloads.draw(ui, Version);svcSleepThread(16000000);continue;
            }
            if(downloads.sliderTouch(newTouch,touching,touching?int(touch.touches[0].x):0,touching?int(touch.touches[0].y):0)){
                cloudTouch.end();touchHeld=touching;
                if(!touching&&appSettings.parallelDownloads!=downloads.parallelLimit()){
                    appSettings.parallelDownloads=downloads.parallelLimit();saveSettings();
                }
                downloads.draw(ui,Version,settingsSaved);svcSleepThread(16000000);continue;
            }
            if (touching && !touchHeld) {downloadTouchStart=Clock::now();downloads.beginScroll(touch.touches[0].x,touch.touches[0].y);cloudTouch.begin(touch.touches[0].x,touch.touches[0].y);}
            else if (touching && touchHeld && cloudTouch.active) {
                // Web-like: every move scrolls the directory by the finger delta.
                const int dyBefore=touch.touches[0].y-cloudTouch.lastY;
                const bool moved=cloudTouch.move(touch.touches[0].x,touch.touches[0].y);
                if(moved && dyBefore!=0) {
                    if(downloads.dragTask(-dyBefore,Clock::now()-downloadTouchStart>std::chrono::milliseconds(480))) downloads.draw(ui, Version);
                }
            }
            const bool cloudDrag=!touching && cloudTouch.active && cloudTouch.dragged;
            // A tap is a release that never developed into a swipe.
            const bool releasedTap = !touching && touchHeld && cloudTouch.active && !cloudTouch.dragged;
            const int tapX = cloudTouch.startX, tapY = cloudTouch.startY;
            if(cloudDrag)downloads.endScroll();
            if (!touching && cloudTouch.active) cloudTouch.end();
            bool longAction=false;
            if(downloads.sidebarIndex()==2&&downloads.sidebarNavigationReady()&&!touching&&!releasedTap){
                if(buttons&HidNpadButton_A){taskHeld=true;taskPress=Clock::now();buttons&=~HidNpadButton_A;}
                if(buttons)taskHeld=false;
                if(taskHeld&&!(padGetButtons(&pad)&HidNpadButton_A)){
                    taskHeld=false;buttons|=HidNpadButton_A;
                    longAction=Clock::now()-taskPress>std::chrono::milliseconds(480);
                }
            }else taskHeld=false;
            if (!cloudDrag && (buttons || releasedTap)) downloads.input(buttons,releasedTap,tapX,tapY,
                longAction||(releasedTap && Clock::now()-downloadTouchStart>std::chrono::milliseconds(480)));
            if(appSettings.cloudGrid!=downloads.cloudGridEnabled()||appSettings.parallelDownloads!=downloads.parallelLimit()){
                appSettings.cloudGrid=downloads.cloudGridEnabled();
                appSettings.parallelDownloads=downloads.parallelLimit();saveSettings();
            }
            touchHeld=touching;
            if(downloads.sidebarIndex()==2 && (buttons || releasedTap || downloadChanged))
                scheduleCovers(downloads.visibleCovers(),false,{});
            if (!downloads.open()) dirty=true;
            else if (buttons || newTouch || releasedTap || downloadChanged || cloudDrag || pointerChanged) downloads.draw(ui, Version,settingsSaved);
            svcSleepThread(16000000);
            continue;
        }
        const auto favoriteChord = HidNpadButton_L|HidNpadButton_R;
        if (!detail && !filterOpen && !loginOpen && !pageJumpOpen &&
            (padGetButtons(&pad)&favoriteChord)==favoriteChord && (buttons&favoriteChord)) {
            toggleFavoritesView(); buttons &= ~favoriteChord;
        }
        const int pageLimit=nativeBrowse()?10000:100;
        const int wheelY=browseFilterY()+40;
        const bool wheelChord=(padGetButtons(&pad)&(HidNpadButton_ZL|HidNpadButton_ZR))==(HidNpadButton_ZL|HidNpadButton_ZR) &&
            (buttons&(HidNpadButton_ZL|HidNpadButton_ZR));
        bool wheelConsumed=pageJumpOpen;
        if(!pageJumpOpen && wheelChord && !detail && !filterOpen && !loginOpen && mode!=BrowseMode::Search && !favoritesOnly){
            pageJumpChoice=page; wheelOffset=0; pageJumpOpen=true; wheelConsumed=true; buttons=0; dirty=true;
        } else if(pageJumpOpen){
            auto selectPage=[&]{
                if(page!=pageJumpChoice){page=pageJumpChoice;selected=0;sourceFocus=false;requestReload(true);}
                pageJumpOpen=false;
            };
            if(buttons&HidNpadButton_B) pageJumpOpen=false;
            else if(buttons&HidNpadButton_A) selectPage();
            else if(buttons&HidNpadButton_Up) pageJumpChoice=std::max(1,int(pageJumpChoice)-1);
            else if(buttons&HidNpadButton_Down) pageJumpChoice=std::min(pageLimit,int(pageJumpChoice)+1);
            if(newTouch){
                wheelTracking=touchX>=1010 && touchX<1230 && touchY>=wheelY && touchY<wheelY+220;
                wheelStartY=touchY;wheelStartPage=pageJumpChoice;wheelDragged=false;
                if(!wheelTracking) pageJumpOpen=false;
            } else if(touching && wheelTracking){
                const int delta=wheelStartY-int(touch.touches[0].y);
                wheelDragged|=std::abs(delta)>6;
                const int steps=(delta+(delta>=0?22:-22))/44;
                const int target=int(wheelStartPage)+steps;
                pageJumpChoice=std::clamp(target,1,pageLimit);
                wheelOffset=target==int(pageJumpChoice)?steps*44-delta:0;
            } else if(!touching && wheelTracking){
                if(!wheelDragged){
                    const int row=(wheelStartY-wheelY)/44-2;
                    if(!row) selectPage();
                    else pageJumpChoice=std::clamp(int(pageJumpChoice)+row,1,pageLimit);
                }
                wheelTracking=false;wheelOffset=0;
            }
            dirty|=buttons || touching || touchHeld;
            buttons=0;
        }
        const bool themeIconTap = !wheelConsumed && !blockChrome && newTouch && touchX>=1210 && touchX<1266 && touchY>=10 && touchY<78;
        const bool viewingShot=screenshotViewer;
        if (screenshotViewer) {
            const auto n=detailData.screenshots.size();
            if(buttons & (HidNpadButton_A|HidNpadButton_B)) {screenshotViewer=false;dirty=true;}
            else if((buttons & HidNpadButton_Left) && n) {moveShot(-1);viewerDrag=settings::motion?-380:0;dirty=true;}
            else if((buttons & HidNpadButton_Right) && n) {moveShot(1);viewerDrag=settings::motion?380:0;dirty=true;}
            else if(newTouch) {viewerStart=touchX;viewerDrag=0;}
            else if(touching && viewerStart>=0) {
                viewerDrag=int(touch.touches[0].x)-viewerStart;
                dirty=true;
            } else if(!touching && touchHeld && viewerStart>=0) {
                if(n>1 && std::abs(viewerDrag)>70){
                    const int step=viewerDrag<0?1:-1;
                    moveShot(step);viewerDrag+=1280*step;
                }
                else if(std::abs(viewerDrag)<12){
                    if(viewerStart<300 || viewerStart>980) moveShot(viewerStart<300?-1:1);
                    else screenshotViewer=false;
                }
                viewerStart=-1;if(!settings::motion||n<2)viewerDrag=0;dirty=true;
            }
            if(!screenshotViewer){viewerStart=-1;viewerDrag=0;}
            buttons=0;
        }
        if (themeIconTap) { toggleTheme(); dirty=true; }
        if (!themeIconTap && (shareActionOpen || shareDirOpen)) {
            // Continuous drag tracking: only a tap (no drag) triggers actions.
            if (touching && !touchHeld) {
                const int x=touch.touches[0].x, y=touch.touches[0].y;
                shareTouch.begin(x,y);
            } else if (touching && touchHeld && shareTouch.active) {
                shareTouch.move(touch.touches[0].x, touch.touches[0].y);
                if (!confirmShareSave && shareTouch.dragged && shareTouch.accumY!=0) {
                    const int pitch=shareActionOpen&&shareGrid?72:44;
                    const int step=shareTouch.accumY/pitch;
                    if (step!=0) {
                        shareTouch.accumY-=step*pitch;
                        if (shareDirOpen && !shareDirEntries.empty()) {
                            shareDirSelected=static_cast<std::size_t>(std::clamp(
                                static_cast<int>(shareDirSelected)+step,0,static_cast<int>(shareDirEntries.size())-1));
                            dirty=true;
                        } else if (shareActionOpen && !shareJob.active) {
                            const auto rows=previewRows();
                            if (!rows.empty()) {
                                const auto next=static_cast<std::size_t>(std::clamp(
                                    static_cast<int>(previewCursor)+step*(shareGrid?FileGrid::columns:1),0,static_cast<int>(rows.size())-1));
                                previewCursor=next;
                                dirty=true;
                            }
                        }
                    }
                }
            }
            if (!touching && shareTouch.active) {
                const bool dragged=shareTouch.dragged;
                const int x=shareTouch.startX, y=shareTouch.startY;
                shareTouch.end();
                buttons=0; // Map just this tap to the normal controller action below.
                if (!dragged) {
                    if (confirmShareSave) {
                        if(controls::shareBack.contains(x,y))buttons|=HidNpadButton_B;
                        else if(controls::shareNext.contains(x,y))buttons|=HidNpadButton_A;
                    } else if (shareDirOpen) {
                        if(x>=426 && x<994 && y>=222 && y<470 && shareDirLoaded){
                            const auto row=dirNames.hit(y);
                            if(row<dirNames.end && row<shareDirEntries.size()){
                                dirty=true;
                                shareDirSelected=row;
                                if(shareDirEntries[row].directory) {
                                    shareDirPath.push_back(shareDirEntries[row]);
                                    shareDirSelected=0;requestShareDir(1);
                                }
                            }
                        } else if (controls::folderSelect.contains(x,y) && shareDirLoaded && !dirJob.active) chooseSaveDir();
                        else if (!UiBox{400,106,620,526}.contains(x,y)) {shareDirOpen=false;shareActionOpen=true;dirty=true;}
                    } else if (shareActionOpen) {
                        if (shareJob.active) { dirty=true; } else if(controls::shareChange.contains(x,y))openShareDir();
                        else if(controls::shareAll.contains(x,y))buttons|=HidNpadButton_Y;
                        else if(controls::shareView.contains(x,y))buttons|=HidNpadButton_StickR;
                        else if(controls::shareSave.contains(x,y))buttons|=HidNpadButton_L;
                        else if(controls::shareDownload.contains(x,y))buttons|=HidNpadButton_R;
                        else if(!controls::sharePanel.contains(x,y))buttons|=HidNpadButton_B;
                        else if(!shareJob.preview.error.empty()||downloads.quarkSession().empty()){
                            if(controls::shareFiles.contains(x,y))buttons|=HidNpadButton_A;
                        }else if(controls::shareFiles.contains(x,y)){
                            const auto rows=previewRows();
                            const int slot=gridPreview.hit(x,y);
                            const auto i=shareGrid?(slot<0?rows.size():shareFirstRow()+slot):previewNames.hit(y);
                            if(i<rows.size()&&i<shareNextRow()){
                                previewCursor=i;
                                const bool check=shareGrid?(x<gridPreview.cell(slot).x+44&&y<gridPreview.cell(slot).y+44):x<262;
                                if(!check&&shareJob.preview.nodes[rows[i]].entry.directory)enterPreviewFolder(rows[i]);
                                else togglePreview(rows[i]);
                                dirty=true;
                            }
                        }else if(controls::sharePrev.contains(x,y)||controls::shareMore.contains(x,y)){
                            if(controls::sharePrev.contains(x,y)&&shareFirstRow())
                                previewCursor=shareGrid?shareFirstRow()-FileGrid::capacity:previewNames.previous;
                            else if(controls::shareMore.contains(x,y)&&shareNextRow()<previewRows().size())previewCursor=shareNextRow();
                            dirty=true;
                        }
                    }
                }
            }
        } else if (!themeIconTap && loginOpen) {
            if(touching && !touchHeld) {
                const int x=touch.touches[0].x,y=touch.touches[0].y;
                if(x>=610 && x<1060 && y>=300 && y<360) {loginFocus=0;buttons|=HidNpadButton_A;}
                else if(x>=610 && x<1060 && y>=380 && y<440) {loginFocus=1;buttons|=HidNpadButton_A;}
                else if(x<350 || x>1130 || y<150 || y>580) buttons|=HidNpadButton_B;
            }
        } else if (!themeIconTap && !viewingShot && detail && !games.empty()) {
            if(touching && !touchHeld) {
                detailTouchX=touch.touches[0].x; detailTouchY=touch.touches[0].y;
                detailGesture=true;detailDragged=false;
                if(detailTouchX>=1078 && detailTouchX<1200 && detailTouchY>=16 && detailTouchY<56) {
                    toggleFavorite(); detailGesture=false;
                }
                else if(detailTouchY>=674) {buttons|=HidNpadButton_B;detailGesture=false;}
            } else if(touching && detailGesture) {
                const int x=touch.touches[0].x, y=touch.touches[0].y;
                const int dx=x-detailTouchX,dy=y-detailTouchY;
                if(swiping || (!detailDragged && detailTouchY>=detailTop && detailTouchY>=galleryTop && detailTouchY<galleryTop+232 &&
                    std::abs(dx)>8 && std::abs(dx)>std::abs(dy))) {
                    swiping=detailDragged=true;
                    detailTouchX=x;
                    if(detailData.screenshots.size()>1) {
                        shotOffset+=dx;
                        while(shotOffset>=shotStep/2){moveShot(-1);shotOffset-=shotStep;}
                        while(shotOffset< -shotStep/2){moveShot(1);shotOffset+=shotStep;}
                        dirty=true;
                    }
                } else if(std::abs(dy)>10) {
                    moveScroll(-dy);detailTouchX=x;detailTouchY=y;detailDragged=true;
                }
            } else if(!touching && touchHeld && detailGesture) {
                swiping=false;
                if(!detailDragged && detailTouchY>=detailTop && detailTouchY>=galleryTop && detailTouchY<galleryTop+232 && !detailData.screenshots.empty()){
                    const int delta=detailTouchX-(ntream::theme::contentX+ntream::theme::contentW/2);
                    if(std::abs(delta)>shotStep/2) moveShot(delta<0?-1:1);
                    else {screenshotViewer=true;shotOffset=0;dirty=true;}
                } else if(!shareActionOpen && !shareDirOpen &&
                   !detailDragged && detailTouchY>=detailTop && detailTouchY<712 &&
                   detailTouchX>=ntream::theme::contentX+340 && detailTouchX<ntream::theme::contentRight) {
                    bool hitLink=false;
                    for(const auto& row:linkRowHits)
                        if(detailTouchY>=row.top && detailTouchY<row.bottom) {openShareMenu(row.shareIndex);hitLink=true;break;}
                    if(!hitLink && detailTouchY>=accountButtonTop && detailTouchY<accountButtonTop+40) {accountTapped=true;buttons|=HidNpadButton_A;}
                }
                detailGesture=false;
            }
        } else if (!wheelConsumed && !themeIconTap && !viewingShot && touching && !touchHeld) {
            const int x = touch.touches[0].x, y = touch.touches[0].y;
            if (filterOpen) {
                const auto filters=currentFilters();
                if (filterGroup<filters.size()) {
                    const auto count=filters[filterGroup].options.size();
                    const auto base=filterChoice/filterPageSize*filterPageSize;
                    const int rows=filterRows(count-base);
                    const int footer=filterY+68+rows*filterCellH;
                    if (x>=filterX+20 && x<filterX+filterW-20 && y>=filterY+12 && y<filterY+48) {
                        const auto group=static_cast<std::size_t>((x-filterX-20)*filters.size()/(filterW-40));
                        openFilter(group);
                    } else if (x>=filterX+20 && x<filterX+filterW-20 && y>=filterY+60 && y<filterY+60+rows*filterCellH) {
                        const auto choice=base+static_cast<std::size_t>((y-filterY-60)/filterCellH*4+(x-filterX-20)/filterCellW);
                        applyFilter(filterGroup,choice);
                    } else if (y>=footer && y<footer+40 && x>=filterX && x<filterX+filterW) {
                        if (x<filterX+180 && base>0) filterChoice=base-filterPageSize;
                        else if (x>filterX+filterW-180 && base+filterPageSize<count) filterChoice=base+filterPageSize;
                        else if(x>=filterX+180 && x<filterX+320)resetFilters();
                        else if (x>=filterX+320 && x<=filterX+filterW-180) filterOpen=false;
                        dirty=true;
                    } else if (x<filterX || x>=filterX+filterW || y<filterY || y>=footer+44) { filterOpen=false; dirty=true; }
                }
                buttons=0;
            } else if (!detail && x >= ntream::theme::contentX && x < ntream::theme::contentRight && y >= 16 && y < 56) {
                // Top row touch: source pills (cumulative widths), then
                // 搜索 / 筛选 / 页码 right-anchored.
                const int activeW=196, compactW=92, pillGap=8;
                const int searchW=96, toolGap=10, filterW=96, favW=96, pageW=118;
                const int pageX=1206-pageW, searchX2=pageX-toolGap-searchW, filterX2=searchX2-toolGap-filterW;
                const int favX2=filterX2-toolGap-favW;
                const auto current = mode == BrowseMode::Search ? sources.size() : sourceIndex();
                int px = ntream::theme::contentX;
                std::size_t hit = sources.size();
                for (std::size_t i = 0; i < sources.size(); ++i) {
                    const int w = i==current ? activeW : compactW;
                    if (x >= px && x < px+w) { hit = i; break; }
                    px += w + pillGap;
                }
                if (hit < sources.size()) {
                    if (mode == BrowseMode::Search) { mode = BrowseMode::Latest; }
                    sourceFocus = true;
                    switchSource(hit);
                } else if (x >= searchX2 && x < searchX2+searchW) {
                    // Search history and scope share the keyboard entry point.
                    searchPanel();
                    buttons = 0;
                } else if (x >= favX2 && x < favX2+favW) {
                    toggleFavoritesView();
                } else if (x >= filterX2 && x < filterX2+filterW) {
                    pageJumpOpen=false;
                    if(favoritesOnly)buttons|=HidNpadButton_X;else if(mode==BrowseMode::Search)openSearchFilters();else openFilter(0);
                } else if (!favoritesOnly && mode!=BrowseMode::Search && x >= pageX && x < pageX+pageW) {
                    pageJumpChoice=page;pageJumpOpen=true;wheelTracking=false;wheelOffset=0;dirty=true;
                }
            } else if (!detail && x >= browseGridX() && x < ntream::theme::contentRight && y >= browseGridTop() &&
                       y < browseGridTop()+kBrowseRows*browsePitchY()-kBrowseGap) {
                pageJumpOpen=false;
                const int row=(y-browseGridTop())/browsePitchY();
                const int col=(x-browseGridX())/browsePitchX();
                if(row<kBrowseRows && col<kBrowseColumns) {
                    const auto index=selected/kBrowsePageSize*kBrowsePageSize+static_cast<std::size_t>(row*kBrowseColumns+col);
                    if (index < games.size()) { sourceFocus = false; selected = index; buttons |= HidNpadButton_A; }
                }
            } else if (y >= 674 && x >= ntream::theme::contentX) {
                if (detail) buttons |= HidNpadButton_B;
                else if (x < 550) buttons |= HidNpadButton_L;
                else if (x < 820) buttons |= HidNpadButton_R;
                else buttons |= HidNpadButton_Y;
            } else if (detail && y >= 450 && y < 510 && x >= 296 && x < 900) {
                buttons |= x < 550 ? HidNpadButton_L : HidNpadButton_R;
            }
        }
        touchHeld = touching;
        if (buttons & HidNpadButton_Plus) break;
        if(loginOpen) {
            if(buttons & HidNpadButton_B) closeLogin();
            else {
                if(buttons & (HidNpadButton_Up|HidNpadButton_Down)) {loginFocus=1-loginFocus;dirty=true;}
                if(buttons & HidNpadButton_A) {
                    if(loginFocus==0) {
                        SwkbdConfig keyboard;
                        if(R_SUCCEEDED(swkbdCreate(&keyboard,0))) {
                            swkbdConfigMakePresetDefault(&keyboard);
                            swkbdConfigSetGuideText(&keyboard,"6-digit WeChat code");
                            swkbdConfigSetStringLenMax(&keyboard,6);
                            char value[16]={};
                            const auto rc=swkbdShow(&keyboard,value,sizeof(value));
                            swkbdClose(&keyboard);
                            if(R_SUCCEEDED(rc) && valid618Code(value)) loginCode=value;
                            else if(R_SUCCEEDED(rc)) {loginCode.clear();accountMessage="请输入6位数字验证码";}
                            for(volatile char* ptr=value;ptr<value+sizeof(value);++ptr) *ptr=0;
                        }
                    } else {
                        // Do not send a user's code before the real site POST
                        // action, fields and success verification are established.
                        accountMessage="登录协议待核实，验证码未发送";
                        loginCode.clear();
                    }
                    dirty=true;
                }
            }
            buttons=0;
        } else if (detail && !games.empty()) {
            if(confirmShareSave) {
                if(buttons & HidNpadButton_B) {confirmShareSave=false;shareJob.result.existingFiles.clear();shareJob.result.conflictName.clear();dirty=true;}
                else if(buttons & HidNpadButton_A) {confirmShareSave=false;
                    if(!shareJob.result.existingFiles.empty()){
                        if(downloads.enqueueCloud(shareJob.result.existingFiles,shareJob.accountEpoch,shareHint,false,true,shareGame)){
                            shareActionOpen=false;downloads.showQueuedDownloads(shareHint);
                        }
                        shareJob.result.existingFiles.clear();shareJob.result.conflictName.clear();dirty=true;
                    }else startShareSave(confirmedShareMode);}
            } else if (shareDirOpen) {
                if (buttons & HidNpadButton_B) {
                    if (dirJob.active) {dirJob.cancel.store(true);shareDirStatus="正在取消…";}
                    else if (!shareDirPath.empty()) {shareDirPath.pop_back();requestShareDir(1);}
                    else {shareDirOpen=false;shareActionOpen=true;}
                    dirty=true;
                } else if (!dirJob.active && shareDirLoaded) {
                    if(buttons&HidNpadButton_X){
                        std::vector<std::string> rows={"根目录"};
                        for(const auto& f:profileData.folders)rows.push_back(f.second);
                        panel.open(ChoicePanel::Folders,"常用转存目录",rows);
                    }else if ((buttons & HidNpadButton_Up) && shareDirSelected>0) {--shareDirSelected;dirty=true;}
                    else if ((buttons & HidNpadButton_Down) && shareDirSelected+1<shareDirEntries.size()) {++shareDirSelected;dirty=true;}
                    else if (buttons & HidNpadButton_A) {
                        if (shareDirSelected<shareDirEntries.size() && shareDirEntries[shareDirSelected].directory) {
                            shareDirPath.push_back(shareDirEntries[shareDirSelected]);
                            shareDirSelected=0;requestShareDir(1);
                        }
                    }
                    else if (buttons & HidNpadButton_Y) chooseSaveDir();
                    else if ((buttons & HidNpadButton_ZL) && shareDirPage>1) requestShareDir(shareDirPage-1);
                    else if ((buttons & HidNpadButton_ZR) && shareDirHasNext) requestShareDir(shareDirPage+1);
                }
            } else if (shareActionOpen) {
                if(buttons & HidNpadButton_B) {
                    if(shareJob.active)shareJob.cancel.store(true);
                    if(previewType>=0){previewType=-1;previewNames={};previewCursor=0;shareHint.clear();dirty=true;}
                    else if(previewDirectory!=ntream::QuarkShareRoot){
                        previewDirectory=shareJob.preview.nodes[previewDirectory].parent;previewCursor=0;previewNames={};shareHint.clear();
                        dirty=true;
                    }else closeShareMenu();
                } else if(shareJob.active){ /* Wait for the worker before changing its selection. */ } else if(buttons & HidNpadButton_ZR && shareLinks.size()>1) {
                    shareChoice=(shareChoice+1)%shareLinks.size();
                    resetPreview();
                    dirty=true;
                } else if(buttons & HidNpadButton_ZL) openShareDir();
                else if(!shareJob.active) {
                    const auto rows=previewRows();
                    if(buttons&HidNpadButton_StickRUp)smartSelect(false);
                    else if(buttons&HidNpadButton_StickRDown)smartSelect(true);
                    else if(buttons&HidNpadButton_StickR){shareGrid=!shareGrid;saveSettings();dirty=true;}
                    else if(shareGrid&&(buttons&(HidNpadButton_Up|HidNpadButton_Down|HidNpadButton_Left|HidNpadButton_Right))){
                        previewCursor=FileGrid::move(previewCursor,rows.size(),
                            buttons&HidNpadButton_Left?-1:buttons&HidNpadButton_Right?1:0,
                            buttons&HidNpadButton_Up?-1:buttons&HidNpadButton_Down?1:0);
                        dirty=true;
                    }
                    else if(buttons & HidNpadButton_L) confirmSaveOptions(ShareSaveMode::SaveOnly);
                    else if(buttons & HidNpadButton_R) confirmSaveOptions(ShareSaveMode::SaveAndDownload);
                    else if((buttons & HidNpadButton_Up) && previewCursor>0){--previewCursor;dirty=true;}
                    else if((buttons & HidNpadButton_Down) && previewCursor+1<rows.size()){++previewCursor;dirty=true;}
                    else if(buttons & HidNpadButton_Y) openSelection();
                    else if((buttons & HidNpadButton_A) && !shareJob.preview.error.empty()) requestSharePreview();
                    else if((buttons & HidNpadButton_A) && downloads.quarkSession().empty() && !downloads.quarkSessionPending())
                        startShareSave(ShareSaveMode::SaveOnly);
                    else if(previewCursor<rows.size()) {
                        const auto row=rows[previewCursor];
                        if(buttons & HidNpadButton_X) togglePreview(row);
                        else if(buttons & HidNpadButton_A) {
                            if(shareJob.preview.nodes[row].entry.directory) enterPreviewFolder(row);
                            else togglePreview(row);
                        }
                    }
                }
            } else if(buttons & HidNpadButton_B) {
                detail=false;resetDetail();if(favoritesOnly) recompute();dirty=true;
            }
            else {
                if(buttons & HidNpadButton_X) {
                    refreshShareLinks();
                    if(!shareLinks.empty()) openShareMenu(0);
                    else {message="本详情没有可转存的夸克分享链接";dirty=true;}
                }
                if(buttons & HidNpadButton_Left) moveShot(-1);
                if(buttons & HidNpadButton_Right) moveShot(1);
                if(buttons & HidNpadButton_Up) moveScroll(-80);
                if(buttons & HidNpadButton_Down) moveScroll(80);
                if(buttons & HidNpadButton_ZL) moveScroll(-440);
                if(buttons & HidNpadButton_ZR) moveScroll(440);
                const auto count=games[selected].listings.size();
                if((buttons&HidNpadButton_StickRUp)&&detailSource<count){
                    const auto& entry=games[selected].listings[detailSource];
                    auto id=listingIdentity(entry.id,entry.title);
                    auto installed=library_status::lookup(id);
                    char hex[24]{};std::snprintf(hex,sizeof(hex),"%016llX",(unsigned long long)id);
                    std::vector<std::string> rows={"来源 · "+entry.sourceName,entry.title};
                    if(!entry.version.empty())rows.push_back("来源版本 · "+entry.version);
                    if(!entry.updated.empty())rows.push_back("页面更新 · "+entry.updated);
                    if(id)rows.push_back(std::string("Title ID · ")+hex);
                    rows.push_back(installed.present?"本机 · 已安装":"本机 · 尚未确认安装状态");
                    if(installed.present&&installed.version)rows.push_back("本地更新版本 · v"+std::to_string(installed.version));
                    if(!entry.summary.empty())rows.push_back(entry.summary);
                    rows.push_back(entry.pageUrl);
                    panel.open(ChoicePanel::Info,"游戏信息",rows);
                }
                if(buttons & HidNpadButton_StickR) toggleFavorite();
                if((buttons & HidNpadButton_L) && detailSource>0) {--detailSource;resetDetail();}
                if((buttons & HidNpadButton_R) && detailSource+1<count) {++detailSource;resetDetail();}
                if(buttons & HidNpadButton_Y) {
                    if(detailSource>=count||!downloads.focusGame(games[selected].listings[detailSource].pageUrl)){
                        detailCache.erase(detailKey);resetDetail();
                    }
                }
                if(buttons & HidNpadButton_A) {
                    const bool galleryVisible=!detailData.screenshots.empty() &&
                        galleryTop+232 > detailTop && galleryTop < 712;
                    if(galleryVisible && !accountTapped){screenshotViewer=true;dirty=true;}
                    else {
                    const auto url=siteAccountPage(games[selected].listings[detailSource]);
                    if(!url.empty()) {
                        loginOpen=true;loginFocus=0;loginCode.clear();loginQr={};
                        accountMessage="正在读取原站公开登录页面…";
                        if(!loginJob.active && networkReady) {
                            loginJob.article=url;loginJob.error.clear();loginJob.qr={};
                            loginJob.cancel.store(false);loginJob.done.store(false);
                            if(R_SUCCEEDED(threadCreate(&loginJob.thread,fetchLogin,&loginJob,nullptr,256*1024,0x2c,-2))) {
                                loginJob.active=R_SUCCEEDED(threadStart(&loginJob.thread));
                                if(!loginJob.active) threadClose(&loginJob.thread);
                            }
                        }
                        if(!loginJob.active) accountMessage="登录页面暂不可读取";
                        dirty=true;
                    }
                    }
                }
                const auto held=padGetButtons(&pad);
                if(held & HidNpadButton_StickLUp) moveScroll(-12);
                if(held & HidNpadButton_StickLDown) moveScroll(12);
            }
            buttons=0;
        }
        if (filterOpen) {
            const auto filters = currentFilters();
            if (filterGroup >= filters.size()) { filterOpen = false; dirty = true; }
            else {
                const auto n = filters[filterGroup].options.size();
                if ((buttons & HidNpadButton_Left) && filterChoice>0) --filterChoice;
                if ((buttons & HidNpadButton_Right) && filterChoice+1<n) ++filterChoice;
                if ((buttons & HidNpadButton_Up) && filterChoice>=4) filterChoice-=4;
                if ((buttons & HidNpadButton_Down) && filterChoice+4<n) filterChoice+=4;
                if (buttons & HidNpadButton_L) openFilter((filterGroup+filters.size()-1)%filters.size());
                if (buttons & HidNpadButton_R) openFilter((filterGroup+1)%filters.size());
                if(buttons&HidNpadButton_Y) resetFilters();
                else if (buttons & HidNpadButton_A) applyFilter(filterGroup,filterChoice);
                else if (buttons & (HidNpadButton_B | HidNpadButton_X)) filterOpen = false;
                if (buttons) dirty = true;
            }
            buttons = 0;
        }
        if (buttons & HidNpadButton_B) {
            if (favoritesOnly && !detail) toggleFavoritesView();
            detail = false; dirty = true;
        }
        if(favoritesOnly&&(buttons&HidNpadButton_X)){openLibrary();buttons=0;}
        if ((buttons & HidNpadButton_X) && !favoritesOnly) {
            if (mode == BrowseMode::Search) {
                mode = BrowseMode::Latest; restorePosition(); sourceFocus = false; requestReload();
            } else { openFilter(0); buttons = 0; }
        }
        if (!detail && !favoritesOnly && mode != BrowseMode::Search && !sources.empty()) {
            auto index = sourceIndex();
            if (buttons & HidNpadButton_L) {
                switchSource((index + sources.size() - 1) % sources.size());
                index = sourceIndex();
            }
            if (buttons & HidNpadButton_R) switchSource((index + 1) % sources.size());
            if (!sourceFocus && (buttons & HidNpadButton_StickLUp)) {
                sourceFocus = true; dirty = true;
                buttons &= ~HidNpadButton_Up;
            }
            if (sourceFocus) {
                index = sourceIndex();
                if (buttons & HidNpadButton_Left) switchSource((index + sources.size() - 1) % sources.size());
                if (buttons & HidNpadButton_Right) switchSource((index + 1) % sources.size());
                if (buttons & (HidNpadButton_Down | HidNpadButton_A | HidNpadButton_B | HidNpadButton_StickLDown)) {
                    sourceFocus = false; dirty = true;
                }
                buttons &= ~(HidNpadButton_Left | HidNpadButton_Right | HidNpadButton_Up |
                             HidNpadButton_Down | HidNpadButton_A);
            }
        }
        {
            bool reload = false;
            bool turningPage=false;
            if (buttons & HidNpadButton_Y) {
                if(favoritesOnly)library_status::cache.clear();
                forceReload = !favoritesOnly;
                // Refresh feed and retry failures, keep good thumbnails.
                for (auto it = cache.begin(); it != cache.end();) {
                    if (!it->second.error.empty()) { lastUsed.erase(it->first); it = cache.erase(it); }
                    else ++it;
                }
                reload = true;
            }
            if ((buttons & HidNpadButton_ZR) && !detail && !favoritesOnly && !busy() && mode != BrowseMode::Search &&
                page < (nativeBrowse() ? 10000U : 100U)) { ++page; turningPage=true; selected=0; sourceFocus=false; reload = true; }
            if ((buttons & HidNpadButton_ZL) && !detail && !favoritesOnly && !busy() && mode != BrowseMode::Search && page > 1) {
                --page; turningPage=true; selected=0; sourceFocus=false; reload = true;
            }
            if (reload) requestReload(turningPage && mode!=BrowseMode::Search);
        }
        {
            if (!detail && !games.empty()) {
                const auto first=selected/kBrowsePageSize*kBrowsePageSize;
                const auto last=std::min<std::size_t>(first+kBrowsePageSize,games.size());
                if ((buttons & HidNpadButton_Right) && selected+1 < last) ++selected;
                if ((buttons & HidNpadButton_Left) && selected > first) --selected;
                if ((buttons & HidNpadButton_Down) && selected+kBrowseColumns < last) selected += kBrowseColumns;
                if ((buttons & HidNpadButton_Up) && selected >= kBrowseColumns && selected-kBrowseColumns >= first) selected -= kBrowseColumns;
                if (favoritesOnly) {
                    if ((buttons & HidNpadButton_ZL) && first>=kBrowsePageSize) selected=first-kBrowsePageSize;
                    else if ((buttons & HidNpadButton_ZR) && first+kBrowsePageSize<games.size()) selected=first+kBrowsePageSize;
                } else if (mode==BrowseMode::Search) {
                    if ((buttons & HidNpadButton_ZL) && first>=kBrowsePageSize) { selected-=kBrowsePageSize; sourceFocus=false; }
                    if ((buttons & HidNpadButton_ZR) && first+kBrowsePageSize<games.size()) { selected+=kBrowsePageSize; sourceFocus=false; }
                }
                if (buttons) dirty = true;
            }
            if (detail && !games.empty()) {
                const auto count = games[selected].listings.size();
                if ((buttons & HidNpadButton_R) && detailSource + 1 < count) { ++detailSource; dirty = true; }
                if ((buttons & HidNpadButton_L) && detailSource > 0) { --detailSource; dirty = true; }
            }
            if ((buttons & HidNpadButton_A) && !showingPreviousPage && !games.empty()) {
                if (!detail) {
                    if(profileData.history){
                    const auto& viewed=games[selected];
                    recentGames.erase(std::remove_if(recentGames.begin(),recentGames.end(),[&](const auto& g){return favorites::matches(g,viewed);}),recentGames.end());
                    recentGames.insert(recentGames.begin(),viewed);
                    if(recentGames.size()>50)recentGames.resize(50);
                    if(!favorites::save(recentGames,recentPath))message="浏览记录保存失败";
                    }
                    detail = true; detailSource = 0; resetDetail(); }
            }
        }
        if(shareJob.active && shareJob.done.load(std::memory_order_acquire)) {
            threadWaitForExit(&shareJob.thread);threadClose(&shareJob.thread);
            shareJob.active=false;
            if(shareJob.previewOnly) {
                if(!shareJob.cancel.load() && shareJob.preview.error.empty())
                    shareJob.selected.assign(shareJob.preview.nodes.size(),false);
            } else if(!shareJob.error.empty()) {
                shareHint=shareJob.error;
                if(shareActionOpen && !shareJob.result.existingFiles.empty()) confirmShareSave=true;
                message="夸克转存失败："+shareJob.error;
                shareJob.status.clear();
            } else if(!shareJob.downloadFiles.empty()) {
                std::string queueMessage;
                // Installation requires a separate explicit action in Downloads.
                if(downloads.enqueueCloud(shareJob.downloadFiles,shareJob.accountEpoch,queueMessage,false,false,shareGame)) {
                    downloads.showQueuedDownloads(queueMessage);
                    message=queueMessage;
                    shareActionOpen=false;
                } else {
                    shareJob.status="已转存，未新增下载："+queueMessage;
                    message=shareHint=shareJob.status;
                }
                shareJob.downloadFiles.clear();
            } else if(!shareJob.status.empty()) message=shareHint=shareJob.status;
            dirty=true;
        }
        if(dirJob.active && dirJob.done.load(std::memory_order_acquire)) {
            threadWaitForExit(&dirJob.thread);threadClose(&dirJob.thread);
            dirJob.active=false;
            if(!dirJob.cancel.load(std::memory_order_relaxed)){
                if(dirJob.result.ok()){
                    shareDirEntries=std::move(dirJob.result.entries);dirNames={};
                    shareDirHasNext=dirJob.result.hasNext;
                    shareDirLoaded=true;
                    if(shareDirSelected>=shareDirEntries.size())
                        shareDirSelected=shareDirEntries.empty()?0:shareDirEntries.size()-1;
                    shareDirStatus=shareDirEntries.empty()?"当前目录为空":
                        "↑/↓ 选择   A 进入文件夹   Y 选为保存目录";
                }else shareDirStatus="目录读取失败："+dirJob.result.error;
            }
            dirty=true;
        }
        if(detailJob.active && detailJob.done.load(std::memory_order_acquire)) {
            threadWaitForExit(&detailJob.thread);threadClose(&detailJob.thread);
            if(!detailJob.cancel.load(std::memory_order_relaxed) && detail &&
               detailJob.listing.pageUrl==detailKey) {
                detailData=std::move(detailJob.result); detailLoading=false;
                if(detailData.error.empty() && (detailJob.listing.sourceId!="gamer520" || detailData.resourcesComplete)) {
                    detailCache.insert_or_assign(detailKey,CachedDetail{detailData,Clock::now()});
                    if(detailCache.size()>8) {
                        const auto oldest=std::min_element(detailCache.begin(),detailCache.end(),
                            [](const auto& a,const auto& b){return a.second.saved<b.second.saved;});
                        detailCache.erase(oldest);
                    }
                }
                dirty=true;
            }
            detailJob.active=false;
        }
        if(resourceJob.active && resourceJob.done.load(std::memory_order_acquire)) {
            threadWaitForExit(&resourceJob.thread);threadClose(&resourceJob.thread);
            if(!resourceJob.cancel.load() && detail && resourceJob.key==detailKey) {
                for(auto& link:resourceJob.links) {
                    if(detailData.links.size()>=16) break;
                    if(std::none_of(detailData.links.begin(),detailData.links.end(),
                        [&](const auto& old){return old.url==link.url;})) detailData.links.push_back(std::move(link));
                }
                detailData.resourceStatus=resourceJob.status;resourceLoading=false;
                detailData.resourcesComplete=resourceJob.complete;
                // A pre-existing ordinary link is not proof of QR success.
                if(!detailData.error.empty() || !detailData.resourcesComplete) detailCache.erase(detailKey);
                else {
                    detailCache.insert_or_assign(detailKey,CachedDetail{detailData,Clock::now()});
                    if(detailCache.size()>8) {
                        const auto oldest=std::min_element(detailCache.begin(),detailCache.end(),
                            [](const auto& a,const auto& b){return a.second.saved<b.second.saved;});
                        detailCache.erase(oldest);
                    }
                }
                dirty=true;
            }
            resourceJob.active=false;
        }
        std::string wantedCover;
        if (detail && !games.empty()) {
            const auto& listing=games[selected].listings[detailSource];
            if(detailKey!=listing.pageUrl) {
                resetDetail();detailKey=listing.pageUrl;
                if(supportsSiteDetail(listing)) {
                    auto found=detailCache.find(detailKey);
                    if(found!=detailCache.end() && Clock::now()-found->second.saved<std::chrono::minutes(5)) {
                        detailData=found->second.data;detailStarted=true;
                    } else detailLoading=true;
                } else {
                    detailData.error="此来源完整详情暂未适配";detailStarted=true;
                }
            }
            if(detailLoading && !detailStarted && !detailJob.active) {
                detailStarted=true;
                if(!networkReady) {detailLoading=false;detailData.error="网络不可用";}
                else {
                    detailJob.listing=listing;detailJob.result={};detailJob.done.store(false);
                    detailJob.cancel.store(false);
                    if(R_SUCCEEDED(threadCreate(&detailJob.thread,fetchDetail,&detailJob,nullptr,256*1024,0x2c,-2))) {
                        detailJob.active=R_SUCCEEDED(threadStart(&detailJob.thread));
                        if(!detailJob.active) threadClose(&detailJob.thread);
                    }
                    if(!detailJob.active) {detailLoading=false;detailData.error="详情任务启动失败";}
                }
                dirty=true;
            }
            if(!detailLoading && !resourceStarted && !detailData.resourceImages.empty() &&
               !resourceJob.active && listing.sourceId=="gamer520") {
                resourceStarted=true;
                if(!detailData.resourcesComplete) {
                    resourceJob.key=detailKey;resourceJob.images=detailData.resourceImages;
                    resourceJob.embedded=detailData.embeddedResources;resourceJob.total=detailData.resourceCandidates;
                    resourceJob.links.clear();resourceJob.status.clear();resourceJob.complete=false;
                    resourceJob.cancel.store(false);resourceJob.done.store(false);
                    if(networkReady && R_SUCCEEDED(threadCreate(&resourceJob.thread,fetchResources,&resourceJob,nullptr,512*1024,0x2c,-2))) {
                        resourceJob.active=R_SUCCEEDED(threadStart(&resourceJob.thread));
                        if(!resourceJob.active) threadClose(&resourceJob.thread);
                    }
                    resourceLoading=resourceJob.active;
                    if(!resourceLoading) {detailData.resourceStatus="二维码任务启动失败，Y 重试";detailCache.erase(detailKey);}
                    dirty=true;
                }
            }
            wantedCover=!detailData.cover.empty()?detailData.cover:listing.cover;
            if(cache.count(wantedCover) && !cache.at(wantedCover).error.empty() && !listing.cover.empty())
                wantedCover=listing.cover;
        } else if(!detailKey.empty()) resetDetail();
        const auto firstCard = selected / kBrowsePageSize * kBrowsePageSize;
        auto bestCover = [&](const GameResult& game) {
            std::string failed;
            for (const auto& listing : game.listings) {
                if (listing.cover.empty()) continue;
                const auto it = cache.find(listing.cover);
                if (it == cache.end() || it->second.error.empty()) return listing.cover;
                if (failed.empty()) failed = listing.cover;
            }
            return failed; // show the actual error instead of "no cover"
        };
        std::vector<std::string> wanted;
        auto want = [&](const std::string& url) {
            if (!url.empty() && std::find(wanted.begin(), wanted.end(), url) == wanted.end()) {
                wanted.push_back(url);
                if (cache.count(url)) lastUsed[url] = ++accessTick;
            }
        };
        if (detail) {
            want(wantedCover);
            const auto n=detailData.screenshots.size();
            for(int k:{0,-1,1,-2,2}) if(n) want(detailData.screenshots[(screenshotIndex+2*n+k)%n]);

        }
        else if (!games.empty()) {
            // Selected card first; all visible cards ahead of next-screen prefetch.
            want(bestCover(games[selected]));
            for (auto i = firstCard; i < std::min(firstCard + kBrowsePageSize, games.size()); ++i)
                want(bestCover(games[i]));
            // Queue the next screen behind visible thumbnails so idle workers can prefetch.
            for (auto i = firstCard + kBrowsePageSize; i < std::min(firstCard + 2*kBrowsePageSize, games.size()); ++i)
                    want(bestCover(games[i]));
        }
        // Keep only the visible screenshots and their immediate neighbours in HD.
        for(auto it=cache.begin();it!=cache.end();) {
            if(it->second.screenshot && std::find(wanted.begin(),wanted.end(),it->first)==wanted.end()){
                lastUsed.erase(it->first);
                it=cache.erase(it);
            } else ++it;
        }
        scheduleCovers(wanted,detail,wantedCover);
        static auto lastSelection=selected;
        static Clock::time_point moved{};
        if(lastSelection!=selected){lastSelection=selected;moved=Clock::now();}
        auto elapsed=std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-moved).count();
        const bool animating=settings::motion && !detail && !sourceFocus && elapsed<120;
        const int focusOpacity=animating?135+int(elapsed):255;
        if (dirty) {
            ui.begin();
            const std::uint32_t white = ntream::theme::textPrimary;
            const std::uint32_t muted = ntream::theme::textSecondary;
            const std::uint32_t textSecondary = muted;
            const std::uint32_t textPrimary = white;
            const std::uint32_t textTertiary = ntream::theme::textTertiary;
            const std::uint32_t accent = ntream::theme::accent;
            const std::uint32_t mint = ntream::theme::mint;
            ui.rect(0, 0, 1280, 720, ntream::theme::backdrop);
            if (detail && !games.empty()) {
                // Blurred cover fills the entire content area right of the sidebar
                // (x=246..1280), continuous from y=0 to y=720.
                auto bgIt=cache.find(wantedCover);
                if(bgIt!=cache.end() && !bgIt->second.pixels.empty()) {
                    ui.blurredCover(ntream::theme::sidebarWidth,0,1280-ntream::theme::sidebarWidth,720,bgIt->second);
                    for(int band=0;band<90;++band)
                        ui.blendRect(theme::sidebarWidth,band*8,1280-theme::sidebarWidth,8,theme::backdrop,122+band);
                }
            }
            const int activeSidebar = downloads.sidebarIndex();
            if (detail && !games.empty()) refreshShareLinks();
            // Button hints live in the sidebar, per mode and detail state.
            const char* browseHints[] = {"ZL/ZR  翻页","ZL+ZR  选页","L/R  切源","X  筛选","Y  刷新","A  详情","L+R  收藏","R3  搜索"};
            const char* searchHints[] = {"ZL/ZR  换页","X  返回最新","Y  刷新","A  详情","右杆↑ 筛选"};
            const char* favoriteHints[] = {"ZL/ZR  换页","A  详情","B  返回","X  收藏分类","Y  检查更新"};
            const char* detailHintsShare[] = {"X  转存分享","←/→  截图","↑/↓  滚动","L/R  来源","R3  收藏","-  折叠侧栏","B  返回"};
            const char* detailHintsPlain[] = {"←/→  截图","↑/↓  滚动","L/R  来源","R3  收藏","-  折叠侧栏","B  返回"};
            const bool detailPlain=detail && shareLinks.empty() &&
                !(selected<games.size() && detailSource<games[selected].listings.size() && !siteAccountPage(games[selected].listings[detailSource]).empty());
            const char* const* hints = detail ? (detailPlain ? detailHintsPlain : detailHintsShare)
                : favoritesOnly ? favoriteHints : mode == BrowseMode::Search ? searchHints : browseHints;
            {
                SearchUi::SidebarProgress sp;
                const auto sum = downloads.progressSummary();
                sp.show = true; sp.active = sum.active; sp.waiting = sum.waiting; sp.bytesPerSecond = sum.bytesPerSecond; sp.percent=sum.percent;
                ui.drawSidebar(activeSidebar, Version, hints,
                    detail ? (detailPlain ? 6 : 7) : (favoritesOnly ? 5 : mode == BrowseMode::Search ? 5 : 8), &sp);
            }
            if(detail)ui.section(screenshotViewer?5:4);
            if(pageJumpOpen||loginOpen||shareActionOpen||shareDirOpen)ui.modal();
            // Top area: sources at the very top, theme toggle at right, then filters + page.
            if (detail) {
                const int left=ntream::theme::sidebarWidth;
                auto title=selected<games.size()?games[selected].title:std::string("游戏详情");
                if(selected<games.size() && detailSource<games[selected].listings.size()){
                    const auto& listing=games[selected].listings[detailSource];
                    if(!listing.title.empty()) title=listing.title;
                }
                const int titleX=ntream::theme::contentX+12;
                const int titleWidth=1068-titleX; // Leave room for the theme switch.
                if(title!=cachedTitle || cachedTitleWidth!=titleWidth || titleRows.empty()){
                    cachedTitle=title;
                    cachedTitleWidth=titleWidth;
                    // Wrap on UTF-8 boundaries. Shrink only if two lines cannot fit.
                    for(titleSize=30;titleSize>=20;titleSize-=2){
                        titleRows.assign(1,"");
                        int width=0;
                        for(std::size_t pos=0;pos<title.size();){
                            auto end=pos+1;
                            while(end<title.size() && (title[end]&0xc0)==0x80) ++end;
                            const auto glyph=title.substr(pos,end-pos);
                            const int advance=ui.textWidth(glyph,titleSize);
                            if(width && width+advance>titleWidth-4){
                                titleRows.emplace_back();
                                width=0;
                            }
                            titleRows.back()+=glyph;
                            width+=advance;
                            pos=end;
                        }
                        if(titleRows.size()<=2 || titleSize==20) break;
                    }
                }
                std::string meta;
                if(selected<games.size()){
                    meta=games[selected].version;
                    if(detailSource<games[selected].listings.size()){
                        const auto& item=games[selected].listings[detailSource];
                        const auto progress=downloads.gameProgress(item.pageUrl);
                        if(progress>=0)meta="Y "+downloads.gameAction(item.pageUrl)+"  "+std::to_string(progress)+"%  "+meta;
                        meta+="  ·  右杆↑ 更多信息";
                        if(const auto id=listingIdentity(item.id,item.title)){
                            const auto local=library_status::lookup(id);
                            if(local.present)meta+="  ·  已安装";
                            if(local.present&&local.version)meta+="  ·  本地 v"+std::to_string(local.version);
                            if(local.present&&library_status::revision(item.version)>local.version)meta+="  ·  可更新";
                        }
                    }
                    if(!games[selected].updated.empty()){
                        if(!meta.empty()) meta+="  ·  ";
                        meta+=games[selected].updated;
                    }
                }
                const int lineH=titleSize+6;
                const int textH=lineH*static_cast<int>(titleRows.size())+(meta.empty()?0:24);
                const int bannerH=std::max(108,textH+12);
                detailTop=bannerH+8;
                ui.blendRect(left,0,1280-left,bannerH,ntream::theme::panelAlpha,215);
                ui.rect(left,bannerH,1280-left,1,ntream::theme::separator);
                int ty=(bannerH-textH)/2;
                for(const auto& row:titleRows){
                    ui.text(titleX,ty,row,titleSize,white,titleWidth);
                    ty+=lineH;
                }
                if(!meta.empty()) ui.text(titleX,ty,meta,17,textSecondary,titleWidth);
                const bool starred=selected<games.size() && ntream::favorites::has(favoriteGames,games[selected]);
                ui.roundRect(1078,16,122,40,theme::radiusSmall,starred?ntream::theme::focus:ntream::theme::card,220);
                ui.themedIcon(1088,26,15,starred?white:ntream::theme::gold);
                ui.text(1112,24,favoriteSaveFailed?"保存失败":starred?"已收藏":"收藏",17,starred?white:ntream::theme::gold,86);
            } else if (!favoritesOnly && mode == BrowseMode::Search) {
                // Search results share the browse layout; show the active query
                // and per-source status inside the filter row instead of a
                // separate page header.
                std::string status=(localSearch?"当前来源 · ":"聚合搜索 · ")+query+(searchFilter.empty()?"":" · "+searchFilter);
                for(const auto& result:loaded)
                    status+="  ·  "+result.source.name+" "+(result.error.empty()?std::to_string(result.games.size())+" 条":"失败");
                ui.roundRect(ntream::theme::contentX, browseFilterY(), ntream::theme::contentW, 38,
                    ntream::theme::radiusSmall, ntream::theme::cardElevated, 230);
                ui.text(ntream::theme::contentX+14, browseFilterY()+6, status, 19, mint, ntream::theme::contentW-28);
            }
            // Top-right theme toggle (Phosphor moon / sun, tinted)
            if (!detail) {
                // Top row: source pills (selected expands, others compact), then
                // 筛选 / 搜索 / 页码 right-anchored, all on one line.
                const int activeW=196, compactW=92, pillGap=8;
                const int searchW=96, toolGap=10, filterW=96, favW=96, pageW=118;
                const int pageX=1206-pageW;                  // 页码 right edge, clear of theme capsule
                const int searchX2=pageX-toolGap-searchW;    // 搜索 left of 页码
                const int filterX2=searchX2-toolGap-filterW; // 筛选 left of 搜索
                const int favX2=filterX2-toolGap-favW;       // 收藏 left of 筛选
                const auto current = mode == BrowseMode::Search ? sources.size() : sourceIndex();
                int px = ntream::theme::contentX;
                for (std::size_t i = 0; i < sources.size(); ++i) {
                    const int w = i==current ? activeW : compactW;
                    const bool activeSource = !favoritesOnly && i == current;
                    if(activeSource && sourceFocus)ui.roundRect(px,14,w,44,theme::radiusSmall,theme::focus);
                    if(activeSource)ui.roundRect(px+10,54,w-20,3,1,accent);
                    ui.filename(px+10,22,sources[i].name,activeSource?20:17,activeSource?accent:muted,w-18);
                    px += w + pillGap;
                }
                // Search pill (right cluster, always visible in both modes).
                const bool searchActive = !favoritesOnly && mode == BrowseMode::Search;
                ui.roundRect(searchX2, 16, searchW, 40, ntream::theme::radiusSmall, searchActive ?
                    theme::focus : theme::card, 255);
                ui.themedIcon(searchX2+10, 26, 1, searchActive ? white : muted);
                ui.text(searchX2+36, 24, "搜索", 18, searchActive ? white : muted, 52);
                {
                    // 收藏 pill (before 筛选), opens the independent collection.
                    ui.roundRect(favX2, 16, favW, 40, ntream::theme::radiusSmall, favoritesOnly ?
                        ntream::theme::focus : ntream::theme::card, 220);
                    ui.themedIcon(favX2+10, 26, 15, favoritesOnly ? white : ntream::theme::gold);
                    ui.text(favX2+34, 24, "收藏", 18, favoritesOnly ? white : ntream::theme::gold, 52);
                    if (mode==BrowseMode::Search&&!favoritesOnly){
                        ui.button({filterX2,16,filterW,40},"筛选",ButtonTone::Neutral);
                    }else{
                    // Single 筛选 pill opens the grouped filter popover.
                    int applied=0;
                    if(!favoritesOnly)for(const auto& filter:currentFilters())if(siteFilterIndex(filter,prefs))++applied;
                    const bool filterActive = (filterOpen||applied) && !favoritesOnly;
                    ui.roundRect(filterX2, 16, filterW, 40, ntream::theme::radiusSmall, filterActive ?
                        ntream::theme::focus : ntream::theme::card, 220);
                    ui.themedIcon(filterX2+10, 26, 20, favoritesOnly ? muted : filterActive ? white : mint);
                    ui.text(filterX2+32, 24, favoritesOnly?(collectionView==1?"最近":collectionView==2?"已装":collectionView==3?"分类":"全部"):applied?"筛选 "+std::to_string(applied):"筛选", 17, favoritesOnly ? muted : filterActive ? white : mint, 52);
                    // Page indicator pill, tap to jump. M = furthest known page.
                    ui.roundRect(pageX, 16, pageW, 40, ntream::theme::radiusSmall,
                        pageJumpOpen ? ntream::theme::focus : ntream::theme::card, 220);
                    ui.text(pageX+12, 24, favoritesOnly ?
                        std::to_string(selected/kBrowsePageSize+1)+"/"+std::to_string(std::max<std::size_t>(1,(games.size()+kBrowsePageSize-1)/kBrowsePageSize))+" 页" :
                        (showingPreviousPage?"加载 ":"第 ") + std::to_string(page) + " 页", 17, mint, pageW-24);
                    }
                }
            }
            if (detail && !games.empty()) {
                const auto& game=games[selected];const auto& listing=game.listings[detailSource];
                linkRowHits.clear();
                const int top=detailTop, bottom=712, x=ntream::theme::contentX+6, w=ntream::theme::contentW-12;
                const int heroPad=14, rowH=60, rowGap=8;
                const int maxQuick=4;
                const auto panel=ntream::theme::panelAlpha;
                const auto imagePanel=ntream::theme::imageAlpha;
                const auto intro=detailLines(!detailData.introduction.empty()?detailData.introduction:
                    !listing.summary.empty()?listing.summary:
                    detailLoading?"正在读取游戏介绍…":"来源未提供可识别的游戏介绍",std::max(48,(w-50)/12));
                const bool accountAvailable=!siteAccountPage(listing).empty();
                accountButtonTop=-1000;
                const bool diagnostic=!accountAvailable && listing.sourceId=="gamer520" && !detailLoading && detailData.links.empty();
                const auto diagnosticLines=diagnostic?detailLines(detailData.resourceDiagnostics.empty()?
                    (detailData.error.empty()?"详情未返回资源诊断":detailData.error):detailData.resourceDiagnostics,88):std::vector<std::string>{};
                int quickRows=static_cast<int>(std::min<std::size_t>(detailData.links.size(),maxQuick));
                if(diagnostic) quickRows=std::max(1,std::min(3,static_cast<int>(diagnosticLines.size())));
                const int coverH = 160; // horizontal cover well
                const int galPanelH=232;
                const int rowsH=diagnostic?quickRows*24:quickRows?quickRows*(rowH+rowGap)-rowGap:28;
                const int summaryH=34;
                const int heroH=std::max(196, 2*heroPad+summaryH+rowsH+(accountAvailable?48:0));
                const int introH=static_cast<int>(intro.size())*34+32;
                const int totalH=heroH+16+36+galPanelH+20+36+introH+16;
                detailMaxScroll = std::max(0, totalH - (bottom - top));
                detailScroll = std::clamp(detailScroll, 0, detailMaxScroll);
                int y = top - detailScroll;
                ui.clipVertical(top, bottom);
                auto drawImage=[&](int xx,int yy,int ww,int hh,const std::string& url,bool contain=false) {
                    ui.roundRect(xx,yy,ww,hh,ntream::theme::radiusSmall,imagePanel);
                    const auto it=cache.find(url);
                    if(it!=cache.end() && !it->second.pixels.empty()) {
                        if(contain) ui.coverContained(xx,yy,ww,hh,ntream::theme::radiusSmall,it->second);
                        else ui.coverCropped(xx,yy,ww,hh,ntream::theme::radiusSmall,it->second);
                    } else {
                        const auto msg = url.empty()?std::string("暂无图片"):it==cache.end()?std::string("加载图片中…"):it->second.error;
                        ui.text(xx+14, yy+hh/2-11, msg, 17, muted, ww-28);
                    }
                };
                // HERO CARD: horizontal cover + status / optional account button.
                ui.roundRect(x, y, w, heroH, ntream::theme::radiusCard, panel);
                const int cw = 300, ch = std::min(coverH, heroH - 2*heroPad);
                drawImage(x+heroPad, y+(heroH-ch)/2, cw, ch, wantedCover, true);
                const int rx = x + heroPad + cw + 20, rw = w - (rx - x) - heroPad;
                const int available=heroH-(accountAvailable?48:0);
                int ry=y+(available-summaryH-rowsH)/2;
                ui.text(rx,ry,"获取游戏",18,accent,rw);
                ry+=summaryH;
                if(!diagnostic && detailData.links.empty()){
                    const auto status=detailLoading?"正在加载…":resourceLoading?"正在识别二维码…":
                        !detailData.error.empty()?detailData.error:"暂无可用资源";
                    ui.filename(rx,ry,status,16,muted,rw);
                } else if(diagnostic) {
                    for(std::size_t i=0; i<diagnosticLines.size() && i<3; ++i){ ui.text(rx, ry+6+static_cast<int>(i)*24, diagnosticLines[i], 15, muted, rw); }
                } else {
                    for(std::size_t i=0; i<detailData.links.size() && i<maxQuick; ++i) {
                        const auto& link=detailData.links[i];
                        const bool transferable = listing.sourceId=="gamer520" &&
                            !quarkShareLink(link.url).empty() && !parseQuarkShareUrl(link.url).pwdId.empty();
                        ui.roundRect(rx, ry, rw, rowH, ntream::theme::radiusSmall, ntream::theme::cardElevated);
                        const auto label=link.label.empty() || link.label.find("://")!=std::string::npos ?
                            "下载链接 "+std::to_string(i+1):link.label;
                        const bool quark=link.url.find("pan.quark.cn/")!=std::string::npos;
                        const bool baidu=link.url.find("pan.baidu.com/")!=std::string::npos;
                        ui.roundRect(rx+10,ry+12,36,36,10,theme::focus);
                        if(quark||baidu)ui.text(rx+19,ry+18,quark?"夸":"百",18,quark?accent:mint,22);
                        else ui.icon(rx+17,ry+19,22,12,muted);
                        ui.filename(rx+56,ry+6,label,theme::labelSize,white,rw-176);
                        ui.filename(rx+56,ry+31,link.url,14,muted,rw-176);
                        const int px = x + w - heroPad - 96, pw = 84, py = ry + (rowH-32)/2;
                        ui.roundRect(px, py, pw, 32, theme::radiusSmall,
                            transferable ? ntream::theme::accent : ntream::theme::card, 42);
                        ui.text(px+(transferable?10:18), py+6, transferable?"获取游戏":"仅查看", 16, transferable?mint:muted, pw);
                        if(transferable) {
                            const auto found=std::find(shareLinks.begin(), shareLinks.end(), link.url);
                            if(found!=shareLinks.end())
                                linkRowHits.push_back({ry, ry+rowH, static_cast<std::size_t>(found-shareLinks.begin())});
                        }
                        ry += rowH + rowGap;
                    }
                }
                if(accountAvailable){
                    const int ay = y + heroH - heroPad - 40;
                    accountButtonTop = ay;
                    ui.roundRect(rx, ay, rw, 40, ntream::theme::radiusSmall, ntream::theme::focus);
                    ui.text(rx+14, ay+9, "A  微信验证码登录", 17, accent, rw-28);
                }

                // SCREENSHOT GALLERY: label row + horizontal swipe viewport.
                y += heroH + 16;
                ui.text(x+12, y+4, "游戏截图", 22, white, 500);
                const auto n = detailData.screenshots.size();
                const int py = y + 36;
                galleryTop = py;
                ui.roundRect(x, py, w, galPanelH, ntream::theme::radiusCard, panel);
                if(n){
                    const int viewL=x+56, viewR=x+w-56;
                    const int thumbW=352, thumbH=198, ty=py+6;
                    ui.clipHorizontal(viewL,viewR);
                    for(int k=-2;k<=2;++k){
                        if(n==1 && k!=0) continue;
                        const int xx=x+(w-thumbW)/2+k*shotStep+shotOffset;
                        if(xx+thumbW<=viewL || xx>=viewR) continue;
                        const auto i=(screenshotIndex+2*n+k)%n;
                        if(!k)ui.roundRect(xx-3,ty-3,thumbW+6,thumbH+6,13,accent);
                        drawImage(xx,ty,thumbW,thumbH,detailData.screenshots[i],true);
                        const auto number=std::to_string(i+1);
                        const int labelX=xx+(thumbW-ui.textWidth(number,16))/2;
                        ui.text(labelX,ty+thumbH+2,number,16,k==0?accent:muted,36);
                    }
                    ui.clipHorizontal(0,1280);
                    // Arrow strips: small vertical pill with a triangle glyph.
                    ui.roundRect(x+12, ty+thumbH/2-22, 32, 44, ntream::theme::radiusPill, ntream::theme::cardElevated);
                    ui.triangleLeft(x+21, ty+thumbH/2-7, 14, accent);
                    ui.roundRect(x+w-44, ty+thumbH/2-22, 32, 44, ntream::theme::radiusPill, ntream::theme::cardElevated);
                    ui.triangleRight(x+w-35, ty+thumbH/2-7, 14, accent);
                } else {
                    ui.text(x+24, py+galPanelH/2-11,
                        detailLoading?"正在获取游戏截图…":"来源未提供可识别的截图", 21, muted, w-48);
                }

                y=py+galPanelH+20;
                ui.text(x+12, y+2, "游戏介绍", theme::headingSize, white, 600);
                y += 36;
                ui.roundRect(x, y, w, introH, ntream::theme::radiusCard, panel);
                for(std::size_t i=0; i<intro.size(); ++i)
                    if(const int lineY=y+16+static_cast<int>(i)*34;lineY<bottom&&lineY+28>top)
                        ui.text(x+22,lineY,intro[i],theme::bodySize,white,w-44);
                ui.resetClip();
                if(detailMaxScroll>0){
                    const int track=bottom-top, thumb=std::max(25, track*track/(track+detailMaxScroll));
                    ui.rect(1272, top, 8, track, imagePanel);
                    ui.roundRect(1272, top+(track-thumb)*detailScroll/detailMaxScroll, 8, thumb, 4, accent);
                }
            } else {
            const int cellW=browseCellW(), cellH=browseCellH();
            const int coverW=cellW, coverH=std::max(44,cellH-46);
            if(games.empty() && busy() && !favoritesOnly){
                for(std::size_t slot=0;slot<kBrowsePageSize;++slot){
                    const int x=browseGridX()+(slot%kBrowseColumns)*browsePitchX();
                    const int y=browseGridTop()+(slot/kBrowseColumns)*browsePitchY();
                    ui.roundRect(x,y,cellW,cellH,theme::radiusCard,theme::card);
                    ui.roundRect(x+2,y+2,cellW-4,coverH-2,theme::radiusCard,theme::cardElevated);
                    ui.roundRect(x+12,y+coverH+9,cellW*3/4,9,4,theme::separator);
                    ui.roundRect(x+12,y+coverH+26,cellW/2,7,3,theme::separator);
                }
            }
            for (auto i = firstCard; i < std::min(firstCard + kBrowsePageSize, games.size()); ++i) {
                    const int slot=static_cast<int>(i-firstCard);
                    const int x = browseGridX() + (slot%kBrowseColumns)*browsePitchX();
                    const int y = browseGridTop() + (slot/kBrowseColumns)*browsePitchY();
                    const bool focused = i == selected && !sourceFocus;
                    ui.shadowRect(x,y,cellW,cellH,ntream::theme::radiusCard);
                    if(focused)ui.roundRect(x-3,y-3,cellW+6,cellH+6,theme::radiusCard+3,accent,focusOpacity);
                    ui.roundRect(x,y,cellW,cellH,ntream::theme::radiusCard,ntream::theme::cardBorder);
                    ui.roundRect(x+1,y+1,cellW-2,cellH-2,ntream::theme::radiusCard-1,
                        focused ? ntream::theme::cardFocused : ntream::theme::card);
                    const auto& url = bestCover(games[i]);
                    auto image = cache.find(url);
                    if (image != cache.end() && !image->second.pixels.empty())
                        {
                            const int grow=focused && settings::motion?(animating?int(elapsed/55):2):0;
                            ui.coverCropped(x+2-grow,y+2-grow,coverW-4+2*grow,coverH-2+grow,theme::radiusCard,image->second);
                        }
                    else {
                        ui.coverCropped(x+2,y+2,coverW-4,coverH-2,ntream::theme::radiusCard,Cover{});
                        if(!url.empty() && image==cache.end())
                            ui.roundRect(x+2,y+2,coverW-4,coverH-2,theme::radiusCard,theme::cardElevated);
                        else{
                            ui.icon(x+coverW/2-12,y+coverH/2-24,24,19,muted);
                            ui.text(x+coverW/2-35,y+coverH/2+5,url.empty()?"暂无封面":"加载失败",16,muted,92);
                        }
                    }
                    if (ntream::favorites::has(favoriteGames,games[i])) ui.themedIcon(x+8,y+8,15,ntream::theme::gold);
                    if(!games[i].listings.empty()){
                        const auto progress=downloads.gameProgress(games[i].listings.front().pageUrl);
                        if(progress>=0&&progress<100)ui.meter(x+10,y+coverH-7,coverW-20,4,progress/100.0,theme::accent);
                        const auto id=listingIdentity(games[i].listings.front().id,games[i].listings.front().title);
                        const auto installed=library_status::lookup(id);
                        if(installed.present||progress==100){
                            bool newer=installed.present&&library_status::revision(games[i].listings.front().version)>installed.version;
                            ui.roundRect(x+coverW-38,y+8,30,28,10,theme::card);
                            ui.text(x+coverW-32,y+10,newer?"↑":installed.present?"装":"↓",17,
                                newer?RGBA8_MAXALPHA(60,151,255):installed.present?RGBA8_MAXALPHA(30,190,120):theme::accent,24);
                        }
                    }
                    const auto caption=ntream::libraryCaption(games[i].title,games[i].version);
                    const auto& title=caption.name;
                    int edge=x+coverW-7;
                    for(auto it=caption.tags.rbegin();it!=caption.tags.rend();++it){
                        const int w=ui.textWidth(*it,13)+10;
                        if(edge-w<x+7)break;
                        const int tx=edge-w,ty=y+coverH-25;
                        ui.roundRect(tx,ty,w,19,5,theme::sidebar,226);
                        ui.text(tx+5,ty+1,*it,13,theme::textPrimary,w-8);
                        edge=tx-3;
                    }
                    size_t cut=0;int labelPixels=0;
                    while(cut<title.size()){
                        auto next=cut+1;
                        while(next<title.size() && (title[next]&0xc0)==0x80)++next;
                        labelPixels+=ui.textWidth(title.substr(cut,next-cut),17);
                        if(labelPixels>cellW-20)break;
                        cut=next;
                    }
                    auto primary=title.substr(0,cut);
                    while(!primary.empty()&&primary.back()==' ')primary.pop_back();
                    while(cut<title.size()&&title[cut]==' ')++cut;
                    const auto centered=[&](const std::string& line,int top,int size){
                        const int w=ui.textWidth(line,size);
                        ui.text(x+(cellW-w)/2,top,line,size,textPrimary,cellW-20);
                    };
                    centered(primary,y+coverH+(cut==title.size()?12:3),17);
                    if(cut<title.size()){
                        const auto second=ntream::shortenFilename(title.substr(cut),cellW-20,
                            [&](std::string_view part){return ui.textWidth(std::string(part),16);});
                        centered(second,y+coverH+24,16);
                    }
                }
                if (games.empty() && (!busy() || favoritesOnly)) {
                    ui.emptyState(theme::contentX+40,240,theme::contentW-80,favoritesOnly?15:1,favoritesOnly?"暂无收藏":"暂无结果",favoritesOnly ? "打开游戏详情，点击收藏或按下右摇杆 R3" : !loaded.empty() && !loaded.front().error.empty() ?
                        loaded.front().error : page>1 ? "本页暂无结果，按 L 返回上一页" : "请检查来源状态或修改筛选");
                }
            }
            if (!detail) ui.text(ntream::theme::contentX+6, 650, preferenceSaveFailed ? "来源选择保存失败，请检查 SD 卡；本次选择仍有效" : message, 15, muted, 950);
            if (pageJumpOpen && !detail && mode != BrowseMode::Search) {
                constexpr int px=1010,pw=220;
                ui.dialog({px,wheelY,pw,220});
                ui.roundRect(px+8,wheelY+88,pw-16,44,12,ntream::theme::focus);
                ui.text(px+30,wheelY+98,"第",20,white,28);
                ui.text(px+pw-54,wheelY+98,"页",20,white,28);
                ui.clipVertical(wheelY,wheelY+220);
                for(int i=-2;i<=2;++i){
                    const int value=int(pageJumpChoice)+i;
                    if(value<1 || value>pageLimit) continue;
                    const auto label=std::to_string(value);
                    const int size=i==0?24:18;
                    ui.text(px+(pw-ui.textWidth(label,size))/2,wheelY+(i+2)*44+wheelOffset+(44-size)/2-2,label,size,i==0?accent:muted,pw);
                }
                ui.resetClip();
            }
            if (filterOpen) {
                const auto filters=currentFilters();
                if (filterGroup<filters.size()) {
                    const auto& filter=filters[filterGroup];
                    const auto count=filter.options.size(), base=filterChoice/filterPageSize*filterPageSize;
                    const int rows=filterRows(count-base), footer=filterY+68+rows*filterCellH;
                    ui.dialog({filterX,filterY,filterW,footer+44-filterY});
                    ui.rect(filterX+20,footer-5,filterW-40,1,theme::separator);
                    const int tabW=(filterW-40)/static_cast<int>(filters.size());
                    for (std::size_t i=0;i<filters.size();++i) {
                        const int x=filterX+20+static_cast<int>(i)*tabW;
                        ui.roundRect(x,filterY+12,tabW-8,36,ntream::theme::radiusSmall,i==filterGroup?ntream::theme::focus:ntream::theme::card);
                        const auto& group=filters[i];
                        const auto sel=siteFilterIndex(group,prefs);
                        ui.filename(x+12,filterY+19,group.label+(sel<group.options.size()?" · "+group.options[sel].label:""),17,i==filterGroup?accent:muted,tabW-28);
                    }
                    const auto chosenIndex=siteFilterIndex(filter,prefs);
                    for (std::size_t i=base;i<std::min(base+filterPageSize,count);++i) {
                        const auto local=i-base;
                        const int x=filterX+20+static_cast<int>(local%4)*filterCellW,
                                  y=filterY+60+static_cast<int>(local/4)*filterCellH;
                        const bool chosen=i==chosenIndex;
                        if(i==filterChoice)ui.roundRect(x,y,filterCellW-8,38,12,accent);
                        ui.roundRect(x+2,y+2,filterCellW-12,34,ntream::theme::radiusSmall,chosen?ntream::theme::focus:ntream::theme::card);
                        ui.text(x+10,y+6,filter.options[i].label,20,chosen?accent:white,filterCellW-28);
                    }
                    if (base>0) {
                        ui.themedIcon(filterX+20,footer+6,10,accent);
                        ui.text(filterX+38,footer+6,"上一组",18,accent,120);
                    }
                    if (base+filterPageSize<count) {
                        ui.text(filterX+filterW-145,footer+6,"下一组",18,accent,105);
                        ui.themedIcon(filterX+filterW-32,footer+6,10,accent);
                    }
                    ui.text(filterX+185,footer+6,"Y  清除筛选",17,accent,135);
                    ui.text(filterX+330,footer+6,"A 确定   L/R 切换   B 关闭",17,muted,290);
                }
            }
            if(loginOpen) {
                ui.dialog({352,152,776,426});
                ui.dialogTitle(378,172,700,"Switch618 微信登录",0);
                ui.roundRect(378,226,202,202,theme::radiusSmall,loginQr.pixels.empty()?theme::cardElevated:RGBA8_MAXALPHA(255,255,255));
                if(!loginQr.pixels.empty()) ui.coverImage(378+(202-loginQr.width)/2,226+(202-loginQr.height)/2,loginQr);
                else ui.text(390,308,loginJob.active?"读取二维码…":"二维码未获取",18,muted,180);
                ui.text(610,224,"微信扫码关注，回复“登录”获取验证码",19,white,450);
                ui.text(610,262,"验证码",18,muted,450);
                ui.roundRect(610,300,450,60,ntream::theme::radiusSmall,loginFocus==0?theme::accent:theme::separator);
                ui.roundRect(612,302,446,56,theme::radiusSmall,theme::cardElevated);
                ui.text(626,314,loginCode.empty()?"输入6位验证码":"******",24,white,420);
                ui.row(610,380,450,60,loginFocus==1,true);
                ui.text(626,392,"暂不支持提交验证码",19,muted,420);
                ui.filename(378,463,accountMessage,18,theme::gold,720);
                ui.text(378,510,"验证码不会上传或保存    ·    B  关闭",18,muted,700);
            }
            if(shareActionOpen || shareDirOpen) {
                const auto card=ntream::theme::card,cardAlt=ntream::theme::cardElevated;
                const auto lineColor=ntream::theme::separator;
                // Shared icons and checkbox are drawn via SearchUi::fileIcon/checkBox.
                ui.dialog(shareActionOpen&&!confirmShareSave&&!shareDirOpen?controls::sharePanel:UiBox{400,106,620,526});
                const auto session=downloads.quarkSession();
                std::size_t count=0;
                std::uint64_t bytes=0;
                bool unknown=false;
                if(!shareJob.active){
                    for(std::size_t i=0;i<shareJob.selected.size()&&i<shareJob.preview.nodes.size();++i){
                        if(!shareJob.selected[i])continue;
                        const auto& node=shareJob.preview.nodes[i];
                        if(node.entry.directory&&node.expanded)continue;
                        ++count;
                        if(node.entry.directory||!node.entry.bytes)unknown=true;
                        else bytes+=node.entry.bytes;
                    }
                }
                const auto selection=count?"已选 "+std::to_string(count)+" 项  ·  "+
                    (unknown?"大小待确认":ntream::formatDownloadBytes(bytes)):std::string("请选择文件");
                if(confirmShareSave) {
                    const bool existing=!shareJob.result.conflictName.empty();
                    ui.dialogTitle(426,124,570,existing?"网盘已有同名内容":"确认保存",existing?3:2);
                    ui.roundRect(418,222,584,124,14,theme::cardElevated);
                    ui.text(426,179,existing?"直接下载网盘副本？本地同名文件会保留。":confirmedShareMode==ShareSaveMode::SaveOnly?"仅转存至网盘":"转存到网盘并下载到 SD 卡",theme::bodySize,accent,570);
                    if(existing)ui.filename(442,243,shareJob.result.conflictName,20,white,534);
                    else ui.text(442,243,selection,20,white,534);
                    ui.filename(442,294,"保存目录  "+saveTarget.name,18,muted,534);
                    ui.text(426,385,existing?"直接下载会使用网盘中的现有文件。":
                        confirmedShareMode==ShareSaveMode::SaveOnly?"仅保存至网盘，不占用 SD 卡空间。":"转存成功后加入下载队列，完成后可手动安装。",17,muted,568);
                    if(!existing&&confirmedShareMode!=ShareSaveMode::SaveOnly){
                        const auto line=preflight.find('\n');
                        ui.filename(426,416,preflight.substr(0,line),16,muted,564);
                        if(line!=preflight.npos)ui.filename(426,446,preflight.substr(line+1),16,accent,564);
                        ui.text(426,476,"仅核对顶层文件，子目录和网盘冲突将在转存时检查",15,muted,566);
                    }
                    ui.button(controls::shareBack,"B  返回选择");
                    ui.button(controls::shareNext,existing?"A  直接下载":confirmedShareMode==ShareSaveMode::SaveOnly?"A  确认转存":"A  转存并下载",ButtonTone::Primary);
                } else if(shareDirOpen){
                    // Header section
                    ui.roundRect(414,116,592,86,ntream::theme::radiusSmall,card);
                    ui.dialogTitle(426,120,560,"选择保存目录",2);
                    ui.rect(424,160,572,1,lineColor);
                    std::string crumb;
                    for(const auto& c:shareDirPath){if(!crumb.empty())crumb+=" / ";crumb+=c.name;}
                    ui.filename(426,170,crumb.empty()?"当前位置：根目录":"当前位置："+crumb,18,white,570);
                    ui.text(426,199,"第 "+std::to_string(shareDirPage)+" 页"+(shareDirPage>1?"    ZL 上一页":"")+(shareDirHasNext?"    ZR 下一页":""),16,muted,570);
                    // List section
                    ui.roundRect(414,216,592,292,ntream::theme::radiusSmall,card);
                    if(!shareDirLoaded){
                        ui.text(426,260,dirJob.active?"正在读取网盘目录…":"目录未加载",19,muted,570);
                    } else if(shareDirEntries.empty()){
                        ui.text(426,260,"当前目录为空，可直接选为保存目录",19,muted,570);
                    } else {
                        dirNames.show(shareDirSelected,shareDirEntries.size(),222,470,540,17,47,
                            [&](std::size_t i){
                                const auto& e=shareDirEntries[i];
                                return (e.directory?"[文件夹] ":"[文件] ")+e.name;
                            },measureName);
                        for(auto i=dirNames.first;i<dirNames.end;++i){
                            const auto& item=dirNames.rows[i];
                            const bool selected=i==shareDirSelected;
                            if(selected)ui.row(416,item.top,588,item.height-4,true);
                            if(i>dirNames.first)ui.rect(426,item.top-2,564,1,theme::separator);
                            drawName(item,434,540,selected?accent:shareDirEntries[i].directory?white:muted);
                        }
                    }
                    ui.filename(426,476,shareDirStatus,17,muted,570);
                    ui.rect(424,504,572,1,lineColor);
                    ui.button(controls::folderSelect,"Y  选择当前目录",shareDirLoaded&&!dirJob.active?ButtonTone::Primary:ButtonTone::Disabled);
                    ui.text(426,580,"↑/↓ 选择   A 进入   X 常用目录   B 返回",16,muted,560);
                } else if(shareActionOpen){
                    ui.dialogTitle(212,34,275,"分享文件",2);
                    ui.text(480,42,selection,17,count?accent:muted,348,true);
                    ui.button(controls::shareAll,"Y  选择",shareJob.active||shareJob.selected.empty()?ButtonTone::Disabled:ButtonTone::Neutral);
                    ui.viewToggle(controls::shareView,shareGrid,"R3");
                    ui.roundRect(210,84,828,40,9,cardAlt);
                    ui.filename(224,93,"保存到  "+saveTarget.name,16,muted,800);
                    ui.button(controls::shareChange,"ZL  更改",ButtonTone::Neutral);
                    const bool loaded=!shareJob.active&&shareJob.preview.error.empty()&&!downloads.quarkSessionPending()&&!session.empty();
                    if(!loaded){
                        if(shareJob.active)ui.text(440,324,shareJob.previewOnly?"正在读取分享列表…":"正在转存，请稍候…",19,muted,560);
                        else if(!shareJob.preview.error.empty())ui.filename(268,324,"A 重试 · "+shareJob.preview.error,18,theme::danger,820);
                        else if(downloads.quarkSessionPending())ui.text(440,324,"正在验证夸克登录…",19,muted,560);
                        else ui.button({492,320,396,54},"A  前往我的网盘登录",ButtonTone::Primary);
                    }else{
                        const auto rows=previewRows();
                        if(!shareGrid){
                            ui.roundRect(210,134,960,440,10,card);
                            previewNames.show(previewCursor,rows.size(),134,574,722,17,40,
                                [&](std::size_t i){return shareJob.preview.nodes[rows[i]].entry.name;},measureName);
                        }
                        const auto first=shareFirstRow(),end=std::min(rows.size(),shareNextRow());
                        for(auto i=first;i<end;++i){
                            const auto row=rows[i];
                            const auto& entry=shareJob.preview.nodes[row].entry;
                            const auto mark=previewMark(row);
                            const int kind=entry.directory?0:ntream::isGamePackageName(entry.name)?1:ntream::isNroName(entry.name)?2:3;
                            const auto info=entry.directory?std::string{}:ntream::formatDownloadBytes(entry.bytes);
                            if(shareGrid){
                                ui.fileTile(gridPreview.cell(int(i-first)),entry.name,info,kind==0?2:kind==1?14:kind==2?13:12,mark,i==previewCursor);
                                continue;
                            }
                            const auto& item=previewNames.rows[i];
                            const int y=item.top,center=y+(item.height-4)/2;
                            if(i==previewCursor)ui.row(212,y,956,item.height-4,true);
                            if(i>first)ui.rect(224,y-2,932,1,theme::separator);
                            ui.shareCheckBox(224,center-10,mark,accent);
                            ui.fileIcon(262,center-12,kind,i==previewCursor);
                            drawName(item,300,722,white);
                            if(entry.directory)ui.icon(1126,center-10,19,11,muted);
                            else ui.text(1030,center-10,info,15,muted,122,true);
                        }
                        if(rows.empty())ui.text(620,342,"目录为空",18,muted,300);
                        const auto folder=previewType>=0?std::string("分类视图 · B 返回"):previewDirectory==ntream::QuarkShareRoot?std::string("分享目录"):shareJob.preview.nodes[previewDirectory].entry.name;
                        const auto source=shareLinks.size()>1?"ZR 切换 "+std::to_string(shareChoice+1)+"/"+std::to_string(shareLinks.size())+"   ·   ":std::string{};
                        if(shareHint.empty()){
                            ui.filename(216,580,source+folder+"   ·   "+std::to_string(rows.size())+" 项",15,muted,708);
                            ui.filename(216,602,shareGrid&&previewCursor<rows.size()?shareJob.preview.nodes[rows[previewCursor]].entry.name:
                                "X 勾选   A 打开   Y 分类选择   B 返回",15,white,708);
                        }
                        ui.button(controls::sharePrev,"上一页",first?ButtonTone::Neutral:ButtonTone::Disabled);
                        ui.button(controls::shareMore,"下一页",end<rows.size()?ButtonTone::Neutral:ButtonTone::Disabled);
                    }
                    if(!shareHint.empty())ui.filename(216,591,shareHint,16,theme::danger,708);
                    const bool ready=count&&loaded;
                    ui.button(controls::shareSave,"L  仅转存",ready?ButtonTone::Neutral:ButtonTone::Disabled);
                    ui.button(controls::shareDownload,"R  转存并下载",ready?ButtonTone::Primary:ButtonTone::Disabled);
                }
            }
            if(screenshotViewer && !games.empty()) {
                // Drawn in the same framebuffer pass as the page to avoid double present flicker.
                ui.blendRect(0,0,1280,720,RGBA8_MAXALPHA(8,10,16),240);
                const auto count=detailData.screenshots.size();
                const int drag=count>1?viewerDrag:0;
                for(int k=-1;k<=1 && count;++k){
                    const int left=drag+k*1280;
                    if(left<=-1280 || left>=1280) continue;
                    const auto index=(screenshotIndex+count+k)%count;
                    const auto& shot=detailData.screenshots[index];
                    const auto it=cache.find(shot);
                    if(it!=cache.end() && !it->second.pixels.empty())
                        ui.coverContained(left,0,1280,720,0,it->second);
                    else ui.text(left+400,330,it==cache.end()?"加载图片中…":it->second.error,22,white,480);
                    const auto number=std::to_string(index+1);
                    ui.roundRect(left+618,670,44,32,16,ntream::theme::card);
                    ui.text(left+640-ui.textWidth(number,18)/2,675,number,18,white,40);
                }
                ui.roundRect(28,666,252,40,12,theme::card,238);
                ui.text(44,675,"←/→ 切换    A / B 返回",17,white,220);
            }
            // Keep the fullscreen photograph free of app controls.
            if(!screenshotViewer && !ui.modalVisible()){ui.resetClip();ui.themeButton();}
            if(!screenshotViewer && !filterOpen && !shareActionOpen && !shareDirOpen &&
               !loginOpen && !pageJumpOpen)downloads.drawCompletion(ui);
            ui.end();
            dirty = animating || ui.needsFrame();
            if(screenshotViewer && viewerStart<0 && viewerDrag){
                viewerDrag=settings::motion?viewerDrag*2/3:0;dirty=true;
            }
            if(!swiping && shotOffset){
                shotOffset=settings::motion?shotOffset*3/4:0;
                dirty=true;
            }
        }
        svcSleepThread(16000000);
    }
    profileData.save();
    if(favoriteCheck.active){favoriteCheck.cancel=true;favoriteCheck.join();}
    if(update.active){update.cancel.store(true);threadWaitForExit(&update.thread);threadClose(&update.thread);}
    for (auto& job : jobs) if (!job->collected) job->cancel.store(true,std::memory_order_relaxed);
    for (auto& job : coverJobs) if (job.active) job.cancel.store(true, std::memory_order_relaxed);
    // Requests have a bounded timeout. Join every worker before freeing state or SSL.
    for (auto& job : jobs) if (job->started && !job->collected) {
        threadWaitForExit(&job->thread); threadClose(&job->thread);
    }
    for (auto& job : coverJobs) if (job.active) {
        threadWaitForExit(&job.thread); threadClose(&job.thread);
    }
    if(shareJob.active) {
        shareJob.cancel.store(true,std::memory_order_relaxed);
        threadWaitForExit(&shareJob.thread);threadClose(&shareJob.thread);
    }
    if(dirJob.active) {
        dirJob.cancel.store(true,std::memory_order_relaxed);
        threadWaitForExit(&dirJob.thread);threadClose(&dirJob.thread);
    }
    if(detailJob.active) {
        detailJob.cancel.store(true,std::memory_order_relaxed);
        threadWaitForExit(&detailJob.thread);threadClose(&detailJob.thread);
    }
    if(loginJob.active) {
        loginJob.cancel.store(true);threadWaitForExit(&loginJob.thread);threadClose(&loginJob.thread);
    }
    if(resourceJob.active) {
        resourceJob.cancel.store(true);threadWaitForExit(&resourceJob.thread);threadClose(&resourceJob.thread);
    }
    downloads.stop();
    if (romfsReady) romfsExit();
    if (networkReady) shutdownHttp();
    if (R_SUCCEEDED(sockets)) socketExit();
    return 0;
}
