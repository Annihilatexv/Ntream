#pragma once
#include <cstddef>
#include <string>
#include <vector>

namespace ntream {
enum class BrowseMode { Latest, Popular, Search };
enum class SourceFormat { JsonFeed, WordPress };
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
};
BrowsePreferences parseBrowsePreferences(const std::string& body);
std::string serializeBrowsePreferences(const BrowsePreferences& prefs);
std::string resolveBrowseSource(const std::vector<SearchSource>& sources,
                                BrowseMode mode, const BrowsePreferences& prefs);
bool selectBrowseSource(const std::vector<SearchSource>& sources, BrowseMode mode,
                        const std::string& id, BrowsePreferences& prefs);
std::vector<SearchSource> sourcesForMode(const std::vector<SearchSource>& sources,
                                       BrowseMode mode, const BrowsePreferences& prefs);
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
