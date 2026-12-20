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
