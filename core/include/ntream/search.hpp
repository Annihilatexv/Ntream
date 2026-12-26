#pragma once
#include <cstddef>
#include <map>
#include <string>
#include <vector>

namespace ntream {
enum class BrowseMode { Latest, Popular, Search };
enum class SourceFormat { JsonFeed, WordPress, NativeHtml };
struct SearchSource {
    std::string id;
    std::string name;
    std::string endpoint;
    SourceFormat format = SourceFormat::JsonFeed;
    // A dedicated, source-ranked feed. Never infer popularity from recency.
    std::string popularEndpoint;
    bool demo = false;
};
struct GameListing {
    std::string id;
    std::string title;
    std::vector<std::string> aliases;
    std::string version;
    std::string updated;
    std::string cover;
    std::string pageUrl;
    std::string sourceId;
    std::string sourceName;
    std::string summary;
    int popularRank = 0; // 1 is highest, 0 means unavailable, source-local.
};
struct SourceResult {
    SearchSource source;
    std::vector<GameListing> games;
    std::string error;
};
struct GameResult {
    std::string title;
    std::string version;
    std::string updated;
    // Preserve all variants and provenance when merging duplicate listings.
    std::vector<GameListing> listings;
};
// Source IDs, not list indexes, survive source reordering and renaming.
struct BrowsePreferences {
    std::string latestSourceId;
    std::string popularSourceId;
    std::map<std::string, std::string> siteSelections;
};
BrowsePreferences parseBrowsePreferences(const std::string& body);
std::string serializeBrowsePreferences(const BrowsePreferences& prefs);
std::string resolveBrowseSource(const std::vector<SearchSource>& sources,
                                BrowseMode mode, const BrowsePreferences& prefs);
bool selectBrowseSource(const std::vector<SearchSource>& sources, BrowseMode mode,
                        const std::string& id, BrowsePreferences& prefs);
std::vector<SearchSource> sourcesForMode(const std::vector<SearchSource>& sources,
                                       BrowseMode mode, const BrowsePreferences& prefs);
struct SiteOption { std::string value, label; };
struct SiteFilter { std::string key, label; std::vector<SiteOption> options; };
std::vector<SiteFilter> siteFilters(const SearchSource& source, const BrowsePreferences& prefs);
std::size_t siteFilterIndex(const SiteFilter& filter, const BrowsePreferences& prefs);
bool setSiteFilter(const SiteFilter& filter, std::size_t option, BrowsePreferences& prefs);
// Empty URL means a custom source continues using its configured feed.
std::string siteRequestUrl(const SearchSource& source, const BrowsePreferences& prefs, std::size_t page);
SourceResult parseSiteListings(const SearchSource& source, const std::string& body);
struct DetailLink { std::string label, url; };
struct GameDetail {
    std::string cover, introduction, error;
    std::vector<std::string> screenshots;
    std::vector<DetailLink> links;
    std::vector<std::string> resourceImages;
    std::string resourceStatus, resourceDiagnostics;
    std::size_t resourceContainers=0, resourceImageTags=0, resourceCandidates=0, embeddedResources=0;
    // Independent of ordinary links: only true when all QR candidates resolved.
    bool resourcesComplete = false;
    bool loginRequired = false;
};
bool supportsSiteDetail(const GameListing& listing);
// Public QR image only; no inferred authentication endpoint.
std::string parse618LoginQr(const std::string& body);
bool valid618Code(const std::string& code);
// Verified same-origin article identity; native account UI only.
std::string siteAccountPage(const GameListing& listing);
GameDetail parseSiteDetail(const GameListing& listing, const std::string& body);
// Gamer520 secondary download page: sidebar "/go?post_id=<digits>" entry, and
// the "window.location='https://520.gamers520.com/<id>.html'" JS redirect body.
std::string findSecondaryDownloadUrl(const std::string& body);
std::string resolveSecondaryDownloadUrl(const std::string& body);
// Resolve recognized public QR generator payloads without additional I/O.
// Remaining image candidates are passed to the ordinary QR worker.
void resolveEmbeddedResources(GameDetail& detail);
// UTF-8-safe approximate wrap for the native detail text area.
std::vector<std::string> detailLines(const std::string& text, std::size_t columns);
std::vector<GameResult> siteGames(const std::vector<SourceResult>& sources);
std::string encodeQuery(const std::string& value);
std::string requestUrl(const SearchSource& source, BrowseMode mode,
                       const std::string& query, std::size_t page = 1);
SourceResult parseListings(const SearchSource& source, const std::string& body);
std::vector<GameResult> aggregateGames(const std::vector<SourceResult>& sources,
                                      BrowseMode mode, const std::string& query,
                                      std::size_t limit = 100);
std::vector<SearchSource> parseSources(const std::string& body);
// Removes markup, decodes common/numeric entities, strips console controls.
std::string displayText(const std::string& value);
}
