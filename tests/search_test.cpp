#include <ntream/search.hpp>
#include "../app/source/library_caption.hpp"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

using namespace ntream;
int main() {
    int failures = 0, checks = 0;
    auto check = [&](bool condition, const char* name) {
        ++checks;
        std::cout << (condition ? "PASS " : "FAIL ") << name << '\n';
        if (!condition) ++failures;
    };
    {
        const auto card=libraryCaption("星海物语 曙光|日版中文|本体+16.0.2升补+273DLC|NSZ|原版|","v16.0.2");
        check(card.name=="星海物语 曙光" && card.tags==std::vector<std::string>{
            "原版","中文","273 DLC"},"card separates title and deduplicates badges");
        const auto bilingual=libraryCaption("【官方中文】雨夜（序章）｜本体＋v2.1｜NSP","");
        check(bilingual.name=="雨夜（序章）"&&bilingual.tags==std::vector<std::string>{"中文"},"card preserves subtitle and handles wide separators");
        check(libraryCaption("Project 2 + Echo [Encore]","").name=="Project 2 + Echo [Encore]","card retains meaningful punctuation");
        check(libraryCaption("Example [NSP]","").name=="Example","card strips format suffix");
        check(libraryCaption("星河|别名|","").tags.empty(),"card avoids unrecognized alias badges");
    }
    check(libraryCaption("星海|PC移植版|汉化|含dlc|DLC|NSP","v1.2").tags==
          std::vector<std::string>{"移植","中文","DLC"},"compact port badges");
    check(libraryCaption("星海|日版|NSZ|本体+更新补丁|无DLC","v3.0").tags.empty(),"no inferred language or extra badges");
    check(libraryCaption("星海|英文|原版","").tags==std::vector<std::string>{"原版","英文"},"language and edition order");
    for(const auto& title:{"星海|12个DLC","星海|DLC×12","星海|含12 dlc|DLC","星海|DLC x 12"})
        check(libraryCaption(title,"").tags==std::vector<std::string>{"12 DLC"},"explicit DLC counts");
    check(libraryCaption("星海|0DLC","").tags.empty(),"zero DLC count");
    auto read = [](const std::string& path) {
        std::ifstream file(path);
        if (!file) throw std::runtime_error("Missing fixture");
        return std::string(std::istreambuf_iterator<char>(file), {});
    };
    SearchSource a{"a", "Source A", "https://example.com/feed.json", SourceFormat::JsonFeed, "https://example.com/hot.json", true};
    SearchSource b{"b", "Source B", "https://example.org/feed.json", SourceFormat::JsonFeed, "https://example.org/hot.json", true};
    const auto sourceA = parseListings(a, read("tests/fixtures/demo-a.json"));
    const auto sourceB = parseListings(b, read("tests/fixtures/demo-b.json"));
    check(sourceA.error.empty() && sourceA.games.size() == 2, "parse first feed");
    check(sourceB.error.empty() && sourceB.games.size() == 2, "parse second feed");
    auto latest = aggregateGames({sourceA, sourceB}, BrowseMode::Latest, "");
    check(latest.size() == 3 && latest[0].title == "Demo Puzzle" && latest[0].updated == "2026-01-04", "latest order and cross-source deduplication");
    check(latest[0].listings.size() == 2, "retain provenance for duplicate game");
    auto hot = aggregateGames({sourceA, sourceB}, BrowseMode::Popular, "");
    check(hot.size() == 3 && hot[0].title == "Demo Racing" && hot[1].title == "Demo Puzzle", "round-robin source-local hot rankings");
    auto found = aggregateGames({sourceA, sourceB}, BrowseMode::Search, "  DEMO puzzle  ");
    check(found.size() == 1 && found[0].listings.size() == 2, "case insensitive search and trimmed input");
    check(aggregateGames({sourceA, sourceB}, BrowseMode::Search, "演示拼图").size() == 1, "Chinese alias search");
    check(aggregateGames({sourceA}, BrowseMode::Search, "missing").empty(), "no matches");
    check(aggregateGames({sourceA}, BrowseMode::Search, " ").empty(), "empty search is not all games");
    check(aggregateGames({sourceA}, BrowseMode::Latest, "", 1).size() == 1, "result limit");
    check(aggregateGames({sourceA}, BrowseMode::Latest, "", 0).empty(), "zero limit");
    auto failed = sourceB; failed.error = "offline";
    check(aggregateGames({sourceA, failed}, BrowseMode::Latest, "").size() == 2, "one failed source does not hide successful source");
    const std::vector<SearchSource> choices{a, b};
    BrowsePreferences prefs;
    check(resolveBrowseSource(choices, BrowseMode::Latest, prefs) == "a" &&
          resolveBrowseSource(choices, BrowseMode::Popular, prefs) == "a", "first launch defaults independently");
    check(selectBrowseSource(choices, BrowseMode::Latest, "b", prefs) &&
          resolveBrowseSource(choices, BrowseMode::Popular, prefs) == "a", "latest selection does not change popular");
    check(selectBrowseSource(choices, BrowseMode::Popular, "a", prefs), "select popular independently");
    const auto restored = parseBrowsePreferences(serializeBrowsePreferences(prefs));
    check(restored.latestSourceId == "b" && restored.popularSourceId == "a", "restore both selections from persisted JSON");
    check(resolveBrowseSource({b, a}, BrowseMode::Popular, restored) == "a", "source reorder preserves ID");
    check(resolveBrowseSource({a}, BrowseMode::Latest, restored) == "a", "removed source defaults safely");
    check(resolveBrowseSource({}, BrowseMode::Latest, restored).empty(), "empty source configuration");
    check(parseBrowsePreferences("{broken").latestSourceId.empty(), "invalid preferences fall back");
    const auto partial = parseBrowsePreferences(R"json({"schema":1,"latest_source_id":42,"popular_source_id":"b"})json");
    check(partial.latestSourceId.empty() && partial.popularSourceId == "b", "bad preference field isolated");
    check(!selectBrowseSource(choices, BrowseMode::Latest, "missing", prefs) &&
          !selectBrowseSource(choices, BrowseMode::Search, "a", prefs) && prefs.latestSourceId == "b", "reject invalid ID and search preference");
    const auto latestTargets = sourcesForMode(choices, BrowseMode::Latest, restored);
    const auto popularTargets = sourcesForMode(choices, BrowseMode::Popular, restored);
    check(latestTargets.size() == 1 && latestTargets.front().id == "b" &&
          popularTargets.size() == 1 && popularTargets.front().id == "a", "only request selected browse source");
    check(sourcesForMode(choices, BrowseMode::Search, restored).size() == 2, "search remains multi-source");
    const auto singleLatest = aggregateGames({sourceB}, BrowseMode::Latest, "");
    check(singleLatest.size() == 2 && singleLatest.front().listings.size() == 1 &&
          singleLatest.front().listings.front().sourceId == "b", "latest cards contain only selected source");
    const auto singleHot = aggregateGames({sourceA}, BrowseMode::Popular, "");
    check(singleHot.size() == 2 && singleHot.front().listings.front().sourceId == "a", "popular cards contain only selected source");
    const auto noRanking = parseListings(a, R"json({"schema":1,"games":[{"title":"Unknown heat","url":"https://example.com/game"}]})json");
    check(aggregateGames({noRanking}, BrowseMode::Popular, "").empty(), "do not fabricate popularity");
    const auto versions = parseListings(a, R"json({"schema":1,"games":[{"title":"A","version":"base","url":"https://example.com/base"},{"title":"A","version":"dlc","url":"https://example.com/dlc"}]})json");
    check(aggregateGames({versions}, BrowseMode::Latest, "").size() == 2, "retain different versions");
    check(!parseListings(a, "<html>challenge</html>").error.empty(), "reject HTML challenge as feed");
    check(!parseListings(a, R"json({"schema":99,"games":[]})json").error.empty(), "reject unknown schema");
    check(!parseListings(a, R"json({"schema":1,"games":"wrong"})json").error.empty(), "reject invalid games type");
    check(parseListings(a, R"json({"schema":1,"games":[]})json").error.empty(), "valid empty feed");
    check(parseListings(a, R"json({"schema":1,"games":[{"title":"Unsafe","url":"javascript:alert(1)"}]})json").games.empty(), "reject unsafe links");
    const auto invalidDate = parseListings(a, R"json({"schema":1,"games":[{"title":"Bad date","url":"https://example.com/","updated_at":"2025-02-29"}]})json");
    check(invalidDate.games.size() == 1 && invalidDate.games[0].updated.empty(), "invalid calendar date is not ranked as recent");
    const auto leapDate = parseListings(a, R"json({"schema":1,"games":[{"title":"Leap","url":"https://example.com/","updated_at":"2024-02-29"}]})json");
    check(leapDate.games[0].updated == "2024-02-29", "valid leap date");
    SearchSource wp{"wp", "WordPress", "https://example.com/wp-json/wp/v2/posts", SourceFormat::WordPress, "", false};
    auto wordpress = parseListings(wp, R"json([{"title":{"rendered":"<b>Demo</b> &amp; Puzzle"},"link":"https://example.com/post","modified":"2026-01-05T09:00:00","_embedded":{"wp:featuredmedia":[{"source_url":"https://example.com/cover.png"}]}}])json");
    check(wordpress.error.empty() && wordpress.games.size() == 1 && wordpress.games[0].title == "Demo & Puzzle" && wordpress.games[0].cover == "https://example.com/cover.png", "standard WordPress adapter");
    check(encodeQuery("塞尔达 & Mario") == "%E5%A1%9E%E5%B0%94%E8%BE%BE%20%26%20Mario", "UTF-8 query percent encoding");
    const auto url = requestUrl(wp, BrowseMode::Search, "A&B", 2);
    check(url.find("page=2") != std::string::npos && url.find("search=A%26B") != std::string::npos, "search pagination and escaped parameter");
    bool rejected = false;
    try { requestUrl(wp, BrowseMode::Popular, ""); } catch (...) { rejected = true; }
    check(rejected, "missing popular endpoint produces error");
    check(requestUrl(a, BrowseMode::Popular, "") == a.popularEndpoint, "select separate popular feed");
    auto inlineImage = parseListings(wp, R"json([{"title":{"rendered":"Game"},"link":"https://example.com/game","content":{"rendered":"<img data-src='/images/game.jpg' src='data:placeholder'>"}}])json");
    check(inlineImage.games.size() == 1 && inlineImage.games.front().cover == "https://example.com/images/game.jpg", "article lazy cover resolves on source site");
    check(url.find("_embed=wp%3Afeaturedmedia") != std::string::npos, "request featured media relation");
    const auto config = parseSources(read("resources/sources.json"));
    BrowsePreferences sitePrefs;
    auto g = siteFilters(config[0],sitePrefs);
    check(g.size()==2 && siteRequestUrl(config[0],sitePrefs,1)=="https://www.gamer520.com/gameswitch?order=date", "Gamer520 native sections");
    setSiteFilter(g[1],4,sitePrefs);
    setSiteFilter(g[0],1,sitePrefs);
    g=siteFilters(config[0],sitePrefs);
    check(siteRequestUrl(config[0],sitePrefs,2)=="https://www.gamer520.com/yzb/page/2?order=date", "port section independent sort");
    setSiteFilter(g[1],1,sitePrefs);
    setSiteFilter(g[0],0,sitePrefs);
    check(siteRequestUrl(config[0],sitePrefs,1)=="https://www.gamer520.com/gameswitch?order=hot", "restore section sort");
    auto s=siteFilters(config[1],sitePrefs);
    setSiteFilter(s[0],1,sitePrefs); setSiteFilter(s[1],1,sitePrefs);
    check(siteRequestUrl(config[1],sitePrefs,3)=="https://www.switch618.com/switch/page/3?c2=365&t=14", "618 combined filters and pagination");
    const auto restoredSite=parseBrowsePreferences(serializeBrowsePreferences(sitePrefs));
    check(siteRequestUrl(config[1],restoredSite,1)=="https://www.switch618.com/switch?c2=365&t=14", "persist native filters");
    check(siteRequestUrl(a,sitePrefs,1).empty(), "custom feed keeps adapter");
    const auto html=parseSiteListings(config[0], R"html(<html><script>var x='<h2><a href="/999.html">Fake</a></h2>';</script>
    <article><a href="/12.html"><img src="data:image/gif" data-src="//cdn.example.com/first.jpg"></a><h2 class="entry-title"><a href="/12.html">B &amp; game</a></h2></article>
    <article><h3><a href="https://www.gamer520.com/9.html"><span>A game</span></a></h3><a href="/9.html"><img src="/images/a.png"></a></article>
    <h2><a href="https://elsewhere.example/8.html">External</a></h2><h3><a href="/gameswitch">Category</a></h3>
    <h2><a href="/12.html">Duplicate</a></h2></html>)html");
    check(html.error.empty() && html.games.size()==2 && html.games[0].title=="B & game" && html.games[0].cover=="https://cdn.example.com/first.jpg" && html.games[1].cover=="https://www.gamer520.com/images/a.png", "website heading and cover metadata");
    const auto thumb=parseSiteListings(config[1],R"html(<article><a href="/12.html"><img src="/full.png" data-srcset="/small.webp 160w, /medium.webp 320w, /large.webp 1200w"></a><h3><a href="/12.html">Demo</a></h3></article>)html");
    check(thumb.games.size()==1 && thumb.games[0].cover=="https://www.switch618.com/medium.webp","select card-sized responsive image");
    const auto nstSources=parseSources(R"json({"schema":1,"sources":[{"id":"nsthwj","name":"NS头号玩家","format":"native_html","endpoint":"https://nsthwj.cn/games/switch/page/1"}]})json");
    check(nstSources.size()==1 && nstSources[0].format==SourceFormat::NativeHtml,"native HTML source registration");
    check(siteRequestUrl(nstSources[0],{},2)=="https://nsthwj.cn/games/switch/page/2","NST public catalog pagination");
    check(siteFilters(nstSources[0],{}).empty() && sourcesForMode(nstSources,BrowseMode::Search,{}).empty(),"no invented filters or search endpoint");
    const auto nst=parseSiteListings(nstSources[0],R"html(<main><h1>Switch 游戏历史目录</h1>
      <a href="/game/switch/123"><img src="https://example.invalid/cover.jpg"></a>
      <h3><a href="/game/switch/123">示例游戏 A</a></h3>
      <h3><a href="/game/switch/124">示例游戏 B</a></h3>
      <h3><a href="/game/pc/125">非 Switch</a></h3>
      <h3><a href="https://nsthwj.cn.evil.example/game/switch/126">伪造来源</a></h3>
      <h3><a href="/game/switch/123">重复</a></h3></main>)html");
    check(nst.error.empty() && nst.games.size()==2 && nst.games[0].title=="示例游戏 A" &&
        nst.games[0].cover=="https://example.invalid/cover.jpg","NST ordered metadata and same-origin paths");
    check(!parseSiteListings(nstSources[0],"<html>challenge</html>").error.empty(),"NST challenge is not a list");
    if(!nst.games.empty()) {
        const auto d=parseSiteDetail(nst.games.front(),R"html(<html><head><meta property="og:image" content="https://example.invalid/cover.jpg"></head><body>
        <h1>示例游戏 A</h1><h2>资源获取</h2><p>访问验证未能完成</p>
        <h2>游戏介绍</h2><p>公开介绍内容</p><img src="/shot.jpg">
        <div hidden><img src="/private.jpg"></div><h2>浏览完整 Switch 游戏目录</h2><p>无关内容</p></body></html>)html");
        check(d.error.empty() && d.introduction=="公开介绍内容" && d.screenshots.size()==1 &&
            d.links.empty() && d.resourceImages.empty() && !d.resourceStatus.empty(),"NST public detail and separated access status");
    }
    GameListing detailListing;
    detailListing.sourceId="gamer520";detailListing.pageUrl="https://www.gamer520.com/12.html";
    detailListing.cover="https://www.gamer520.com/cover.webp";
    const auto detail=parseSiteDetail(detailListing,R"html(<html><head><meta property="og:image" content="/cover.webp"></head><body>
    <nav><a href="https://example.com/download">下载</a></nav>
    <article><div class="entry-content"><h2>游戏介绍</h2><p>测试 &amp; 介绍</p><p>第二段</p>
    <h2>游戏截图</h2><img src="/cover.webp"><img data-src="/shot1.webp"><img src="/shot2.jpg">
    <img src="/shot2.jpg"><script>var a='<img src="/fake.png">';</script>
    <div hidden><a href="https://example.com/private">下载地址</a></div>
    <h2>下载地址</h2><p><a href="https://example.com/public">公开下载</a></p>
    </div><aside><img src="/ads.jpg"></aside></article></body></html>)html");
    check(detail.error.empty() && detail.cover==detailListing.cover && detail.screenshots.size()==2 &&
          detail.screenshots[0]=="https://www.gamer520.com/shot1.webp","detail cover and ordered distinct screenshots");
    check(detail.introduction.find("测试 & 介绍")!=std::string::npos &&
          detail.introduction.find("第二段")!=std::string::npos,"detail intro paragraphs");
    check(detail.links.size()==1 && detail.links[0].url=="https://example.com/public","detail visible links only");
    const auto qrDetail=parseSiteDetail(detailListing,R"html(<article><div class="entry-content">
    <h2>游戏截图</h2><img src="/shot.jpg"><h2>网盘下载</h2><p>扫码保存</p>
    <img data-src="/resource.png" alt="夸克网盘二维码"><img src="/resource.png" alt="二维码">
    <img src="/wx.png" alt="微信公众号二维码"><div hidden><img src="/private.png" alt="二维码"></div>
    <h2>游戏介绍</h2><p>公开说明</p></div></article>)html");
    check(qrDetail.resourceImages.size()==1 && qrDetail.resourceImages[0]=="https://www.gamer520.com/resource.png","visible resource QR candidates");
    // Synthetic secondary-page entry tests (no real post/share IDs).
    const std::string syntheticPrimary =
        "<aside><a href=\"https://www.gamer520.com/go?post_id=999999\" class=\"go-downblank\">立即下载</a></aside>";
    check(findSecondaryDownloadUrl(syntheticPrimary)=="https://www.gamer520.com/go?post_id=999999",
          "gamer520 secondary /go?post_id entry");
    check(findSecondaryDownloadUrl("<div>no link</div>").empty(), "no false positive on non-redirect page");
    check(findSecondaryDownloadUrl("<a href=\"https://evil.example.com/go?post_id=123\">x</a>").empty(),
          "reject non-gamer520 /go host");
    const std::string syntheticGo =
        "<script type='text/javascript'>window.location='https://520.gamers520.com/99999.html';</script>";
    check(resolveSecondaryDownloadUrl(syntheticGo)=="https://520.gamers520.com/99999.html",
          "resolve window.location to 520.gamers520.com");
    check(resolveSecondaryDownloadUrl("<script>window.location='https://evil.example.com/1.html'</script>").empty(),
          "reject open redirect to non-520 host");
    // Secondary page body (synthetic Quark share ID) parsed under the primary
    // listing URL must yield a QR candidate whose embedded share resolves.
    const auto secDetail = parseSiteDetail(detailListing, R"html(<div class="entry-content"><div class="bdp-container">
      <div class="bdp-grid"><div class="bdp-card bdp-quark"><div class="bdp-card-title">夸克网盘扫码</div>
      <div class="bdp-qrcode-box"><img src="https://api.qrserver.com/v1/create-qr-code/?size=150x150&#038;data=https%3A%2F%2Fpan.quark.cn%2Fs%2FSECONDARYTEST123" alt="夸克网盘二维码"></div>
      </div></div></div></div>)html");
    check(secDetail.resourceContainers==1 && secDetail.resourceImages.size()==1,
          "secondary page bdp-container candidate extracted");
    GameDetail secMerged;
    secMerged.links=detail.links;
    secMerged.resourceImages=secDetail.resourceImages;
    secMerged.resourceCandidates=secMerged.resourceImages.size();
    resolveEmbeddedResources(secMerged);
    check(std::any_of(secMerged.links.begin(), secMerged.links.end(), [](const DetailLink& l){
              return l.url=="https://pan.quark.cn/s/SECONDARYTEST123";
          }), "secondary qrserver entity URL resolves to embedded quark share");
    check(qrDetail.screenshots.size()==1 && qrDetail.screenshots[0]=="https://www.gamer520.com/shot.jpg","resource images separated from gallery");
    // Reconstructed from the redacted 2026-12-21 desktop DOM report.
    // All share IDs and query values are synthetic; no live resources.
    const auto observedShape=parseSiteDetail(detailListing,R"html(<article class="article-content"><div class="entry-content u-text-format u-clearfix">
      <div class="bdp-container"><div class="bdp-grid">
        <div class="bdp-card bdp-quark"><div class="bdp-card-title">夸克网盘扫码</div><div class="bdp-qrcode-box">
          <img decoding="async" src="https://api.qrserver.com/v1/create-qr-code/?size=150x150&#038;data=https%3A%2F%2Fpan.quark.cn%2Fs%2FNTREAMTESTONLY" alt="夸克网盘二维码">
        </div></div>
        <div class="bdp-card bdp-baidu"><div class="bdp-card-title">百度网盘扫码</div><div class="bdp-qrcode-box">
          <img decoding="async" src="https://api.qrserver.com/v1/create-qr-code/?size=150x150&amp;data=https%3A%2F%2Fpan.baidu.com%2Fs%2Ffixture%3Fpwd%3DTEST" alt="百度网盘二维码">
        </div></div>
      </div></div></div></article>)html");
    check(observedShape.resourceImages.size()==2 &&
          observedShape.resourceImages[0]=="https://api.qrserver.com/v1/create-qr-code/?size=150x150&data=https%3A%2F%2Fpan.quark.cn%2Fs%2FNTREAMTESTONLY" &&
          observedShape.resourceImages[1].find("&data=")!=std::string::npos &&
          observedShape.screenshots.empty(),"observed QR HTML shape and entity decoding with synthetic payload");
    auto resolvedShape=observedShape;
    resolveEmbeddedResources(resolvedShape);
    check(resolvedShape.resourcesComplete && resolvedShape.resourceImages.empty() &&
        resolvedShape.embeddedResources==2 && resolvedShape.resourceCandidates==2 &&
        resolvedShape.links.size()==2 &&
        resolvedShape.links[0].url=="https://pan.quark.cn/s/NTREAMTESTONLY" &&
        resolvedShape.links[1].url=="https://pan.baidu.com/s/fixture?pwd=TEST",
        "one-pass HTML to synthetic shares without image networking");
    std::string crowded="<article class=\"article-content\"><div class=\"entry-content\"><p>下载</p>";
    for(int i=0;i<12;++i) crowded+="<img src=\"/decorative"+std::to_string(i)+".png\">";
    crowded+=R"html(<div class="bdp-container"><div class="bdp-qrcode-box">
      <img src="https://api.qrserver.com/v1/create-qr-code/?size=150x150&#038;data=https%3A%2F%2Fpan.quark.cn%2Fs%2FNTREAMTESTONLY" alt="二维码">
    </div><div hidden><img src="/hidden.png"></div></div></div></article>)html";
    auto prioritized=parseSiteDetail(detailListing,crowded);
    check(prioritized.resourceContainers==1 && prioritized.resourceImageTags==1 &&
        !prioritized.resourceImages.empty() &&
        prioritized.resourceImages.front().find("api.qrserver.com")!=std::string::npos,"structured visible QR before heuristic candidates");
    resolveEmbeddedResources(prioritized);
    check(prioritized.embeddedResources==1 && prioritized.links.size()==1 && !prioritized.resourcesComplete,
        "partial result available before ordinary image jobs");
    const auto noQr=parseSiteDetail(detailListing,"<article class=\"article-content\"><p>公开介绍</p><div class=\"bdp-container\"></div></article>");
    check(noQr.resourceContainers==1 && noQr.resourceCandidates==0 &&
        !noQr.resourceStatus.empty() && !noQr.resourcesComplete,"zero candidate diagnostic");
    const auto rawCase=parseSiteDetail(detailListing,R"html(<HTML><HEAD>
    <SCRIPT>let text = '</script-template><div class="bdp-container"><img src="/fake.png">';</SCRIPT>
    <STYLE>.bdp-container { color: white; }</STYLE></HEAD><BODY>
    <article class="article-content"><div class="entry-content">
    <noscript><script>unclosed inside inactive text</noscript>
    <textarea><div class="bdp-container"><img src="/inactive.png"></textarea>
    <div class="bdp-container"><img src="/test-qr.png" alt="测试二维码"></div>
    </div></article></BODY></HTML>)html");
    check(rawCase.resourceContainers==1 && rawCase.resourceImageTags==1 &&
        rawCase.resourceImages.size()==1 && rawCase.resourceImages.front()=="https://www.gamer520.com/test-qr.png" &&
        rawCase.resourceDiagnostics.find("完整")!=std::string::npos,
        "raw-text end tags case insensitive, exact boundary, inactive markup ignored");
    const auto absent=parseSiteDetail(detailListing,"<article><p>公开介绍</p></article>");
    check(absent.resourceStatus=="本次响应没有已知资源区标记" &&
        absent.resourceDiagnostics.find("原文标记 0")!=std::string::npos,"absent marker distinct from parse failure");
    const auto cssOnly=parseSiteDetail(detailListing,"<style>.bdp-container{color:red}</style><article><p>公开介绍</p></article>");
    check(cssOnly.resourceStatus=="原文含资源关键词，但没有识别到容器标签" &&
        cssOnly.resourceContainers==0,"CSS marker is not visible DOM");
    const auto hiddenOnly=parseSiteDetail(detailListing,"<article><div hidden><div class=\"bdp-container\"><img src=\"/hidden.png\"></div></div></article>");
    check(hiddenOnly.resourceStatus=="资源容器在隐藏区域或正文外" && hiddenOnly.resourceImages.empty() &&
        hiddenOnly.resourceDiagnostics.find("隐藏排除 1")!=std::string::npos,"hidden containers diagnosed but not recovered");
    const auto broken=parseSiteDetail(detailListing,"<article><p>公开介绍</p><script>unterminated");
    check(broken.resourceStatus=="HTML 扫描提前结束，未识别资源区" &&
        broken.resourceDiagnostics.find("未闭合原始文本元素 script")!=std::string::npos,"truncated markup diagnostic");
    check(!parseSiteDetail(detailListing,"<html>challenge</html>").error.empty(),"reject detail challenge");
    GameListing listing618;
    listing618.sourceId="switch618";listing618.pageUrl="https://www.switch618.com/123.html";
    listing618.cover="https://example.com/cover.webp";
    const auto data618=parseSiteDetail(listing618,R"html(<html><head><meta property="og:image" content="https://example.com/cover.webp"></head><body>
    <header><img src="/logo.png"></header><div><p>资源下载</p><p>下载价格免费</p><p>请先登录</p>
    <img src="/qrcode.png"><a href="https://example.com/private">下载</a></div>
    <div class="theme-unknown"><h3><span>《示例游戏》的游戏</span><span>简介</span></h3><p>
    <a href="https://cdn.example.com/screen1.jpg"><img data-src="https://cdn.example.com/screen1.jpg"></a>
    <img data-srcset="https://cdn.example.com/screen2-small.webp 280w, https://cdn.example.com/screen2.webp 640w">
    <img src="https://cdn.example.com/screen1.jpg"><img src="https://example.com/cover.webp"></p>
    <h4>关于这款游戏</h4><p>这是公开的游戏介绍。</p><p>支持多人合作 &amp; 探索。</p>
    <div hidden><img src="/hidden.png"><p>隐藏正文</p></div>
    <p>声明：</p><p>不应进入游戏介绍的站点声明。</p><img src="/footer.png"></div>
    <aside>常见问题</aside></body></html>)html");
    check(supportsSiteDetail(listing618) && siteAccountPage(listing618)==listing618.pageUrl,"618 detail dispatch and official account origin");
    check(data618.error.empty() && data618.loginRequired && data618.links.empty(),"618 login gate independent from public content");
    check(data618.screenshots.size()==2 && data618.screenshots[0]=="https://cdn.example.com/screen1.jpg" &&
          data618.screenshots[1]=="https://cdn.example.com/screen2.webp","618 public screenshots, exclude QR and duplicates");
    check(data618.introduction.find("这是公开的游戏介绍")!=std::string::npos &&
          data618.introduction.find("支持多人合作 & 探索")!=std::string::npos &&
          data618.introduction.find("站点声明")==std::string::npos &&
          data618.introduction.find("隐藏正文")==std::string::npos,"618 public intro and footer boundaries");
    const auto linked618=parseSiteDetail(listing618,R"html(<article>
    <p><a href="/wp-content/uploads/switch_org/123/123_i3.webp"><img src="/placeholder.png"></a></p>
    <h3>《示例》的游戏简介</h3>
    <a href="/wp-content/uploads/switch_org/123/123_i4.webp">图片</a>
    <img data-src="/wp-content/uploads/switch_org/123/123_i5.webp">
    <h4>关于这款游戏</h4><p>公开内容</p><p>阅读全文</p>
    <img src="/wp-content/uploads/switch_org/123/irrelevant.webp"></article>)html");
    check(linked618.error.empty() && linked618.screenshots.size()==3 &&
          linked618.screenshots[0]=="https://www.switch618.com/wp-content/uploads/switch_org/123/123_i3.webp" &&
          linked618.screenshots[1]=="https://www.switch618.com/wp-content/uploads/switch_org/123/123_i4.webp","618 named heading and linked article images");
    check(parse618LoginQr(R"html(<img src="/advertisement.png"><img alt="微信公众号二维码" src="/wx.png">)html")==
          "https://www.switch618.com/wx.png","recognize explicitly labelled native login QR");
    check(parse618LoginQr(R"html(<img alt="微信二维码" src="https://untrusted.example/qr.png">)html").empty(),"reject unrelated QR origin");
    check(valid618Code("123456") && !valid618Code("12345") && !valid618Code("12345a"),"validate native verification input");
    listing618.pageUrl="https://www.switch618.com.evil.example/123.html";
    check(!supportsSiteDetail(listing618) && siteAccountPage(listing618).empty(),"reject forged 618 account origin");
    const auto wrapped=detailLines("中文ABC\n第二行",4);
    check(wrapped.size()==4 && wrapped[0]=="中文" && wrapped[1]=="ABC" && wrapped[2]=="第二" && wrapped[3]=="行","UTF-8 detail wrap");
    const auto ordered=siteGames({html});
    check(ordered.size()==2 && ordered[0].title=="B & game" && ordered[1].title=="A game", "keep native page order");
    check(!parseSiteListings(config[1],"<html>challenge</html>").error.empty(), "website challenge is not data");
    check(config.size() == 3 && config[0].id == "gamer520" && config[1].id == "switch618" && config[2].id == "nsthwj", "selected candidate sources");
    rejected = false;
    try { parseSources(R"json({"schema":1,"sources":[{"id":"x","name":"x","endpoint":"http://example.com/","format":"json"}]})json"); } catch (...) { rejected = true; }
    check(rejected, "reject insecure source configuration");
    rejected = false;
    try { parseSources(R"json({"schema":1,"sources":[{"id":"x","name":"x","endpoint":"https://example.com/","format":"json"},{"id":"x","name":"x","endpoint":"https://example.org/","format":"json"}]})json"); } catch (...) { rejected = true; }
    check(rejected, "reject duplicate source ids");
    check(displayText("<b>Title</b>&#x4E2D;&#25991;&#27;\x1b") == "Title中文", "decode Unicode and strip terminal controls");
    const auto deep = std::string(40, '[') + "0" + std::string(40, ']');
    check(!parseListings(a, deep).error.empty(), "reject excessively nested JSON");
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
