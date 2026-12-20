#include <ntream/search.hpp>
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
    check(config.size() == 2 && config[0].id == "gamer520" && config[1].id == "switch618", "selected candidate sources");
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
