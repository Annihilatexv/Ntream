#include <switch.h>
#include "ui.hpp"
#include <map>
#include "cover.hpp"
#include "browser.hpp"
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

namespace {
using namespace ntream;
constexpr const char* Version = "0.0.11";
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
struct Job {
    SearchSource source;
    SourceResult result;
    BrowseMode mode = BrowseMode::Latest;
    std::string query;
    std::size_t page = 1;
    Thread thread{};
    bool started = false;
    bool collected = false;
    std::atomic<bool> done{false};
};
void fetch(void* opaque) {
    auto& job = *static_cast<Job*>(opaque);
    try {
        const auto url = requestUrl(job.source, job.mode, job.query, job.page);
        const auto response = httpsGet(url, {}, 2 * 1024 * 1024);
        if (response.ok()) {
            job.result = parseListings(job.source, response.body);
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
        std::printf("Ntream v0.0.11: graphics/shared font initialization failed. Press + to exit.\n");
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
    const Result sockets = socketInitializeDefault();
    const bool networkReady = R_SUCCEEDED(sockets) && initializeHttp();
    const bool romfsReady = R_SUCCEEDED(romfsInit());
    std::vector<SearchSource> sources;
    std::vector<SourceResult> loaded;
    std::vector<std::unique_ptr<Job>> jobs;
    std::vector<GameResult> games;
    BrowseMode mode = BrowseMode::Latest;
    std::string query, message;
    std::size_t selected = 0, page = 1, detailSource = 0;
    std::string capturedShare;
    bool sharePanel = false;
    bool detail = false, dirty = true, configurationReady = false;
    try {
        std::ifstream local("sdmc:/switch/Ntream/sources.json");
        const auto path = local.good() ? "sdmc:/switch/Ntream/sources.json" : "romfs:/sources.json";
        sources = parseSources(readFile(path, 64 * 1024));
        configurationReady = true;
    } catch (const std::exception&) {
        message = "Source configuration failed. Y retries loaded sources; restart after fixing configuration.";
    }
    auto busy = [&] {
        return std::any_of(jobs.begin(), jobs.end(), [](const auto& job) { return !job->collected; });
    };
    auto recompute = [&] {
        std::string previousSource, previousUrl;
        if (selected < games.size() && !games[selected].listings.empty()) {
            previousSource = games[selected].listings.front().sourceId;
            previousUrl = games[selected].listings.front().pageUrl;
        }
        games = aggregateGames(loaded, mode, query);
        const auto previous = std::find_if(games.begin(), games.end(), [&](const auto& game) {
            return std::any_of(game.listings.begin(), game.listings.end(), [&](const auto& listing) {
                return listing.sourceId == previousSource && listing.pageUrl == previousUrl;
            });
        });
        if (previous != games.end()) selected = static_cast<std::size_t>(previous - games.begin());
        if (selected >= games.size()) selected = games.empty() ? 0 : games.size() - 1;
        if (games.empty()) { detail = false; detailSource = 0; }
        else if (detailSource >= games[selected].listings.size()) detailSource = 0;
        dirty = true;
    };
    auto load = [&] {
        if (busy()) return;
        loaded.clear(); jobs.clear(); games.clear(); selected = 0; detail = false; detailSource = 0; sharePanel = false;
        if (!configurationReady) {
            message = "Invalid sources.json. Fix it and restart.";
            dirty = true;
            return;
        }
        message = "Website APIs are candidates, not yet verified. No share-link extraction.";
        if (!networkReady) { message = "Network initialization failed"; dirty = true; return; }
        for (const auto& source : sources) {
            auto job = std::make_unique<Job>();
            job->source = source; job->mode = mode; job->query = query; job->page = page;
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
        recompute();
    };
    auto openPage = [&](const std::string& url) {
        const auto result = browseForShare(url);
        message = result.message;
        sharePanel = !result.shareUrl.empty();
        if (sharePanel) capturedShare = result.shareUrl;
        dirty = true;
    };
    std::map<std::string,Cover> cache;
    Cover cover;
    Thread coverThread{};
    std::atomic<bool> coverDone{false};
    bool fetchingCover = false;
    struct CoverWork { Cover* cover; std::atomic<bool>* done; } coverWork{&cover, &coverDone};
    load();
    while (appletMainLoop()) {
        for (auto& job : jobs) {
            if (job->started && !job->collected && job->done.load(std::memory_order_acquire)) {
                threadWaitForExit(&job->thread); threadClose(&job->thread);
                job->collected = true;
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
        padUpdate(&pad);
        const auto buttons = padGetButtonsDown(&pad);
        if (buttons & HidNpadButton_Plus) break;
        if (buttons & HidNpadButton_B) { sharePanel = false; detail = false; dirty = true; }
        if (buttons & HidNpadButton_ZL) openPage("https://www.gamer520.com/");
        else if (buttons & HidNpadButton_ZR) openPage("https://www.switch618.com/");
        if (!busy() && !sharePanel) {
            bool reload = false;
            if ((buttons & HidNpadButton_X) && mode == BrowseMode::Popular) { mode = BrowseMode::Latest; page = 1; reload = true; }
            else if (buttons & HidNpadButton_X) { mode = BrowseMode::Popular; page = 1; reload = true; }
            if (buttons & HidNpadButton_Y) reload = true;
            if ((buttons & HidNpadButton_R) && !detail && mode != BrowseMode::Popular && page < 100) { ++page; reload = true; }
            if ((buttons & HidNpadButton_L) && !detail && page > 1) { --page; reload = true; }
            if (buttons & HidNpadButton_Minus) {
                SwkbdConfig keyboard;
                if (R_SUCCEEDED(swkbdCreate(&keyboard, 0))) {
                    swkbdConfigMakePresetDefault(&keyboard);
                    swkbdConfigSetGuideText(&keyboard, "Search game title or alias");
                    swkbdConfigSetInitialText(&keyboard, query.c_str());
                    swkbdConfigSetStringLenMax(&keyboard, 40);
                    char text[129] = {};
                    const auto result = swkbdShow(&keyboard, text, sizeof(text));
                    swkbdClose(&keyboard);
                    if (R_SUCCEEDED(result) && text[0]) { query = text; mode = BrowseMode::Search; page = 1; reload = true; }
                } else { message = "Keyboard unavailable in this mode"; dirty = true; }
            }
            if (reload) load();
        }
        if (!sharePanel) {
            if (!detail && !games.empty()) {
                if ((buttons & HidNpadButton_Right) && selected+1 < games.size()) ++selected;
                if ((buttons & HidNpadButton_Left) && selected) --selected;
                if ((buttons & HidNpadButton_Down) && selected+3 < games.size()) selected += 3;
                if ((buttons & HidNpadButton_Up) && selected >= 3) selected -= 3;
                if (buttons) dirty = true;
            }
            if (detail && !games.empty()) {
                const auto count = games[selected].listings.size();
                if ((buttons & HidNpadButton_R) && detailSource + 1 < count) { ++detailSource; dirty = true; }
                if ((buttons & HidNpadButton_L) && detailSource > 0) { --detailSource; dirty = true; }
            }
            if ((buttons & HidNpadButton_A) && !games.empty()) {
                if (!detail) { detail = true; detailSource = 0; dirty = true; openPage(games[selected].listings.front().pageUrl); }
                else openPage(games[selected].listings[detailSource].pageUrl);
            }
        }
        if (fetchingCover && coverDone.load(std::memory_order_acquire)) {
            threadWaitForExit(&coverThread);
            threadClose(&coverThread);
            if (cache.size() >= 36) cache.clear();
            cache[cover.url] = std::move(cover);
            fetchingCover = false;
            dirty = true;
        }
        std::string wantedCover;
        if (detail && !sharePanel && !games.empty()) wantedCover = games[selected].listings[detailSource].cover;
        const auto firstCard = selected / 6 * 6;
        if (!detail && !sharePanel) {
            for (auto i = firstCard; i < std::min(firstCard + 6, games.size()); ++i) {
                const auto& url = games[i].listings.front().cover;
                if (!url.empty() && !cache.count(url)) { wantedCover = url; break; }
            }
        }
        if (!fetchingCover && !wantedCover.empty() && !cache.count(wantedCover)) {
            cover = {};
            cover.url = wantedCover;
            coverDone.store(false);
            auto worker = [](void* context) {
                auto& work = *static_cast<CoverWork*>(context);
                try { fetchCover(*work.cover); }
                catch (...) { work.cover->error = "无法读取图片"; }
                work.done->store(true, std::memory_order_release);
            };
            if (R_SUCCEEDED(threadCreate(&coverThread, worker, &coverWork, nullptr, 256*1024, 0x2c, -2))) {
                fetchingCover = R_SUCCEEDED(threadStart(&coverThread));
                if (!fetchingCover) threadClose(&coverThread);
            }
            if (!fetchingCover) { cover.error = "图片任务启动失败"; cache[wantedCover] = std::move(cover); }
            dirty = true;
        }
        if (dirty) {
            ui.begin();
            const auto white = RGBA8_MAXALPHA(236, 241, 252);
            const auto muted = RGBA8_MAXALPHA(153, 168, 193);
            const auto accent = RGBA8_MAXALPHA(85, 217, 179);
            ui.rect(0, 0, 246, 720, RGBA8_MAXALPHA(20, 28, 44));
            ui.text(28, 26, "Ntream", 34, white, 210);
            ui.text(30, 72, std::string("v") + Version + " / 游戏发现", 18, muted, 210);
            const char* labels[] = {"最新更新", "热门推荐", "聚合搜索"};
            const int active = mode == BrowseMode::Latest ? 0 : mode == BrowseMode::Popular ? 1 : 2;
            for (int i = 0; i < 3; ++i) {
                if (active == i) ui.rect(18, 140 + i * 66, 210, 52, RGBA8_MAXALPHA(35, 65, 72));
                ui.text(36, 150 + i * 66, labels[i], 24, active == i ? accent : muted, 190);
            }
            ui.text(28, 410, "在线来源", 20, accent, 210);
            ui.text(28, 448, "ZL  Gamer520", 20, white, 210);
            ui.text(28, 482, "ZR  Switch618", 20, white, 210);
            ui.text(28, 606, "+ 退出", 18, muted, 210);
            ui.text(280, 26, sharePanel ? "已获取夸克分享链接" : detail ? "游戏详情 / 网页入口" : labels[active], 32, white, 670);
            ui.text(280, 76, sharePanel ? "从系统网页组件的分享跳转返回" : mode == BrowseMode::Search ? "关键词  " + query :
                "方向键选择游戏，按 A 进入详情网页", 19, muted, 950);
            ui.text(1010, 34, "第 " + std::to_string(page) + " 页", 20, muted, 230);
            int row = 112;
            for (const auto& result : loaded) {
                ui.text(280, row, result.source.name + "  " + (result.error.empty() ?
                    std::to_string(result.games.size()) + " 条" : result.error), 17,
                    result.error.empty() ? accent : RGBA8_MAXALPHA(255, 180, 132), 950);
                row += 23;
                if (row > 181) break;
            }
            ui.text(280, 210, "来源 " + std::to_string(loaded.size()) + "/" + std::to_string(sources.size()) + "  /  共 " + std::to_string(games.size()) + " 项" + (busy() ? " / 正在加载来源..." : ""), 19, muted, 900);
            if (sharePanel) {
                ui.rect(274, 250, 970, 330, RGBA8_MAXALPHA(25, 35, 53));
                ui.text(296, 280, "夸克分享地址", 26, accent, 920);
                std::size_t offset = 0;
                for (int line = 0; line < 4 && offset < capturedShare.size(); ++line) {
                    auto end = std::min(offset + 72, capturedShare.size());
                    while (end > offset && end < capturedShare.size() && (static_cast<unsigned char>(capturedShare[end]) & 0xc0) == 0x80) --end;
                    ui.text(296, 330 + line * 28, capturedShare.substr(offset, end - offset), 18, white, 920);
                    offset = end;
                }
                ui.text(296, 460, "链接已返回应用，尚未解析分享文件或开始下载", 21, muted, 920);
                ui.text(296, 500, "当前仅存于内存，退出应用后清除", 20, muted, 920);
                if (offset < capturedShare.size()) ui.text(296, 540, "长链接显示已截断，完整地址保留在内存", 18, muted, 920);
                ui.text(280, 606, "B 返回列表", 21, white, 920);
            } else if (detail && !games.empty()) {
                const auto& game = games[selected];
                ui.rect(274, 250, 970, 330, RGBA8_MAXALPHA(25, 35, 53));
                ui.text(296, 270, game.title, 26, white, 920);
                ui.text(296, 320, "版本  " + game.version + "    更新  " + game.updated, 18, muted, 920);
                const auto& listing = game.listings[detailSource];
                ui.text(296, 366, "来源 " + std::to_string(detailSource + 1) + "/" + std::to_string(game.listings.size()) + "  " + listing.sourceName, 20, accent, 920);
                ui.text(296, 406, listing.pageUrl, 16, muted, 605);
                ui.text(296, 548, listing.summary, 18, white, 900);
                if (wantedCover.empty()) ui.text(935, 318, "来源未提供封面", 17, muted, 280);
                else if (!cache.count(wantedCover)) ui.text(935,318,"加载封面中",17,muted,280);
                else ui.coverImage(935,315,cache.at(wantedCover));
                ui.text(296, 466, "A 打开真实详情网页   L/R 切换来源", 22, white, 920);
                ui.text(296, 512, "在网页内操作和验证，点击夸克分享后尝试返回链接", 19, muted, 920);
                ui.text(280, 606, "人机验证兼容性须真机确认，网页会话由系统组件管理", 19, muted, 940);
            } else {
                for (auto i = firstCard; i < std::min(firstCard + 6, games.size()); ++i) {
                    int x = 274 + int((i-firstCard)%3)*324;
                    int y = 242 + int((i-firstCard)/3)*202;
                    ui.rect(x,y,312,196,i == selected ? RGBA8_MAXALPHA(36,91,86) : RGBA8_MAXALPHA(25,35,53));
                    const auto& url = games[i].listings.front().cover;
                    auto image = cache.find(url);
                    if (image != cache.end() && !image->second.pixels.empty())
                        ui.coverImage(x+16+(280-image->second.width)/2,y+4,image->second);
                    else ui.text(x+16,y+56,url.empty() ? "来源未提供封面" : image == cache.end() ? "加载封面中" : "封面加载失败",17,muted,280);
                    ui.text(x+12,y+161,games[i].title,21,white,288);
                }
                if (games.empty() && !busy()) {
                    ui.text(300, 300, "暂无结果", 28, white, 900);
                    ui.text(300, 350, mode == BrowseMode::Popular ? "来源尚未提供可验证的热门排名" : "请检查来源状态或修改关键词", 21, muted, 900);
                    ui.text(300, 392, "ZL/ZR 可直接进入真实网站", 20, muted, 900);
                }
            }
            ui.text(280, 650, message, 15, muted, 950);
            ui.text(280, 684, sharePanel ? "B 返回列表   ZL/ZR 继续浏览网站   + 退出" :
                detail ? "A 打开网页   L/R 切换来源   B 返回   ZL/ZR 打开网站   + 退出" :
                "ZL/ZR 打开网站   A 详情   X 切换推荐   - 搜索   Y 刷新   + 退出", 17, muted, 950);
            ui.end();
            dirty = false;
        }
        svcSleepThread(16000000);
    }
    // Requests have a bounded timeout. Join every worker before freeing state or SSL.
    for (auto& job : jobs) if (job->started && !job->collected) {
        threadWaitForExit(&job->thread); threadClose(&job->thread);
    }
    if (fetchingCover) { threadWaitForExit(&coverThread); threadClose(&coverThread); }
    if (romfsReady) romfsExit();
    if (networkReady) shutdownHttp();
    if (R_SUCCEEDED(sockets)) socketExit();
    return 0;
}
