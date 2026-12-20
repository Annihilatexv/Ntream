#include <switch.h>
#include "ui.hpp"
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
constexpr const char* Version = "0.0.7";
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
std::string shortText(const std::string& text, std::size_t limit = 90) {
    if (text.size() <= limit) return text;
    // Cut on a UTF-8 boundary, so rendering never receives a partial character.
    auto end = limit;
    while (end && (static_cast<unsigned char>(text[end]) & 0xc0) == 0x80) --end;
    return text.substr(0, end) + "...";
}
}
int main() {
    SearchUi ui;
    if (!ui.initialize()) {
        ui.close();
        consoleInit(nullptr);
        std::printf("Ntream v0.0.7: graphics/shared font initialization failed. Press + to exit.\n");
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
    std::size_t selected = 0, page = 1;
    bool demo = false, detail = false, dirty = true, configurationReady = false;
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
        games = aggregateGames(loaded, mode, query);
        if (selected >= games.size()) selected = games.empty() ? 0 : games.size() - 1;
        dirty = true;
    };
    auto load = [&] {
        if (busy()) return;
        loaded.clear(); jobs.clear(); games.clear(); selected = 0; detail = false;
        if (demo) {
            try {
                for (const auto& id : {std::string("a"), std::string("b")}) {
                    SearchSource source{"demo-" + id, "DEMO " + id, "https://example.com/", SourceFormat::JsonFeed, "https://example.com/", true};
                    loaded.push_back(parseListings(source, readFile("romfs:/demo-" + id + ".json", 65536)));
                }
                message = "DEMO fixtures only. Not current games or working resource links.";
            } catch (const std::exception&) { message = "Demo resources unavailable"; }
            recompute();
            return;
        }
        if (!configurationReady) {
            message = "Invalid sources.json. Fix it and restart; X runs the bundled demo.";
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
        if (buttons & HidNpadButton_B) { detail = false; dirty = true; }
        if (!busy()) {
            bool reload = false;
            if (buttons & HidNpadButton_Left) { mode = BrowseMode::Latest; page = 1; reload = true; }
            if (buttons & HidNpadButton_Right) { mode = BrowseMode::Popular; page = 1; reload = true; }
            if (buttons & HidNpadButton_X) { demo = !demo; page = 1; reload = true; }
            if (buttons & HidNpadButton_Y) reload = true;
            if ((buttons & HidNpadButton_R) && !demo && mode != BrowseMode::Popular && page < 100) { ++page; reload = true; }
            if ((buttons & HidNpadButton_L) && page > 1) { --page; reload = true; }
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
        if ((buttons & HidNpadButton_Down) && selected + 1 < games.size()) { ++selected; dirty = true; }
        if ((buttons & HidNpadButton_Up) && selected > 0) { --selected; dirty = true; }
        if ((buttons & HidNpadButton_A) && !games.empty()) { detail = true; dirty = true; }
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
            ui.text(28, 410, demo ? "演示数据" : "在线来源 / 待核实", 20, accent, 210);
            ui.text(28, 448, "Gamer520", 20, white, 210);
            ui.text(28, 482, "Switch618", 20, white, 210);
            ui.text(28, 570, "X 切换演示 / 在线", 18, muted, 210);
            ui.text(28, 606, "+ 退出", 18, muted, 210);
            ui.text(280, 26, detail ? "游戏信息" : labels[active], 32, white, 670);
            ui.text(280, 76, mode == BrowseMode::Search ? "关键词  " + query :
                demo ? "虚构测试数据，不代表真实推荐或下载资源" : "网站接口待联网验证，当前为实验性接入", 19, muted, 950);
            ui.text(1010, 34, "第 " + std::to_string(page) + " 页", 20, muted, 230);
            int row = 112;
            for (const auto& result : loaded) {
                ui.text(280, row, result.source.name + "  " + (result.error.empty() ?
                    std::to_string(result.games.size()) + " 条" : result.error), 17,
                    result.error.empty() ? accent : RGBA8_MAXALPHA(255, 180, 132), 950);
                row += 23;
                if (row > 181) break;
            }
            ui.text(280, 210, "来源 " + std::to_string(loaded.size()) + "/" + std::to_string(demo ? loaded.size() : sources.size()) + "  /  共 " + std::to_string(games.size()) + " 项" + (busy() ? " / 正在加载来源..." : ""), 19, muted, 900);
            if (detail && !games.empty()) {
                const auto& game = games[selected];
                ui.rect(274, 250, 970, 330, RGBA8_MAXALPHA(25, 35, 53));
                ui.text(296, 270, game.title, 26, white, 920);
                ui.text(296, 320, "版本  " + game.version + "    更新  " + game.updated, 18, muted, 920);
                int y = 366;
                for (const auto& listing : game.listings) {
                    ui.text(296, y, listing.sourceName, 20, accent, 920);
                    ui.text(296, y + 30, listing.pageUrl, 16, muted, 920);
                    y += 70;
                    if (y > 520) break;
                }
                ui.text(280, 606, "当前仅展示信息，网盘登录和下载尚未实现", 20, muted, 940);
            } else {
                const auto first = (selected / 5) * 5;
                for (std::size_t i = first; i < std::min(first + 5, games.size()); ++i) {
                    const int y = 250 + static_cast<int>(i - first) * 72;
                    const bool focus = i == selected;
                    ui.rect(274, y, 970, 64, focus ? RGBA8_MAXALPHA(35, 65, 72) : RGBA8_MAXALPHA(25, 35, 53));
                    if (focus) ui.rect(274, y, 4, 64, accent);
                    ui.text(294, y + 6, games[i].title, 23, white, 920);
                    ui.text(294, y + 36, games[i].updated + "  /  " + std::to_string(games[i].listings.size()) + " 个来源", 16, muted, 920);
                }
                if (games.empty() && !busy()) {
                    ui.text(300, 300, "暂无结果", 28, white, 900);
                    ui.text(300, 350, mode == BrowseMode::Popular ? "来源尚未提供可验证的热门排名" : "请检查来源状态或修改关键词", 21, muted, 900);
                    ui.text(300, 392, "按 X 可使用内置演示数据测试界面和搜索", 20, muted, 900);
                }
            }
            ui.text(280, 650, shortText(message, 115), 15, muted, 950);
            ui.text(280, 684, "左右 切换推荐   - 搜索   上下 选择   A 详情   B 返回   Y 刷新   L/R 翻页", 17, muted, 950);
            ui.end();
            dirty = false;
        }
        svcSleepThread(16000000);
    }
    // Requests have a bounded timeout. Join every worker before freeing state or SSL.
    for (auto& job : jobs) if (job->started && !job->collected) {
        threadWaitForExit(&job->thread); threadClose(&job->thread);
    }
    if (romfsReady) romfsExit();
    if (networkReady) shutdownHttp();
    if (R_SUCCEEDED(sockets)) socketExit();
    return 0;
}
