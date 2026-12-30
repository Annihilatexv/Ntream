#include <ntream/identity.hpp>
#include <ntream/search.hpp>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <stdexcept>
#include <tuple>

namespace ntream {
namespace {
using Json = nlohmann::json;
std::string fold(const std::string& text) {
    std::string result;
    bool space = false;
    for (unsigned char c : text) {
        if (c < 128 && std::isspace(c)) { space = !result.empty(); continue; }
        if (space) result += ' ';
        space = false;
        result += c < 128 ? static_cast<char>(std::tolower(c)) : static_cast<char>(c);
    }
    return result;
}
bool https(const std::string& url) {
    return url.compare(0, 8, "https://") == 0 && url.size() > 8 &&
           url.size() <= 2048 && url.find_first_of("\r\n\t ") == std::string::npos &&
           url.find('\0') == std::string::npos;
}
std::string field(const Json& obj, const char* key, std::size_t limit = 512) {
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_string()) return {};
    auto text = it->get<std::string>();
    if (text.size() > limit) return {};
    return text;
}
void appendCodepoint(std::string& out, unsigned long cp) {
    if (cp < 32 || cp == 127 || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) return;
    if (cp < 0x80) out += static_cast<char>(cp);
    else if (cp < 0x800) {
        out += static_cast<char>(0xc0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 63));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xe0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 63));
        out += static_cast<char>(0x80 | (cp & 63));
    } else {
        out += static_cast<char>(0xf0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 63));
        out += static_cast<char>(0x80 | ((cp >> 6) & 63));
        out += static_cast<char>(0x80 | (cp & 63));
    }
}
bool date(const std::string& value) {
    if (value.size() != 10 || value[4] != '-' || value[7] != '-') return false;
    for (std::size_t i = 0; i < 10; ++i)
        if (i != 4 && i != 7 && (value[i] < '0' || value[i] > '9')) return false;
    const int year = std::stoi(value.substr(0, 4));
    const int month = std::stoi(value.substr(5, 2));
    const int day = std::stoi(value.substr(8, 2));
    if (year < 1970 || month < 1 || month > 12) return false;
    const int days[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    return day >= 1 && day <= days[month - 1] + (month == 2 && leap ? 1 : 0);
}
int score(const GameListing& game, const std::string& query) {
    if (query.empty()) return 1;
    auto match = [&](const std::string& text) {
        const auto normalized = fold(text);
        if (normalized == query) return 4;
        if (normalized.compare(0, query.size(), query) == 0) return 3;
        return normalized.find(query) != std::string::npos ? 2 : 0;
    };
    int result = match(game.title);
    for (const auto& alias : game.aliases) result = std::max(result, match(alias));
    return result;
}
}
std::string displayText(const std::string& value) {
    std::string result;
    bool tag = false;
    for (std::size_t i = 0; i < value.size(); ++i) {
        const auto c = static_cast<unsigned char>(value[i]);
        if (c == '<') { tag = true; continue; }
        if (tag) { if (c == '>') tag = false; continue; }
        if (c == '&') {
            const auto end = value.find(';', i + 1);
            if (end != std::string::npos && end - i <= 12) {
                const auto entity = value.substr(i + 1, end - i - 1);
                static const std::map<std::string, std::string> named = {
                    {"amp", "&"}, {"quot", "\""}, {"apos", "'"},
                    {"lt", "<"}, {"gt", ">"}, {"nbsp", " "}};
                const auto found = named.find(entity);
                if (found != named.end()) { result += found->second; i = end; continue; }
                if (entity.size() > 1 && entity[0] == '#') {
                    try {
                        const bool hex = entity.size() > 2 && (entity[1] == 'x' || entity[1] == 'X');
                        std::size_t used = 0;
                        const auto digits = entity.substr(hex ? 2 : 1);
                        const auto cp = std::stoul(digits, &used, hex ? 16 : 10);
                        if (used == digits.size()) { appendCodepoint(result, cp); i = end; continue; }
                    } catch (const std::exception&) {}
                }
            }
        }
        if (c >= 32 && c != 127) result += static_cast<char>(c);
        else if (c == '\n' || c == '\r' || c == '\t') result += ' ';
    }
    return result;
}
BrowsePreferences parseBrowsePreferences(const std::string& body) {
    if (body.size() > 4096) return {};
    const auto root = Json::parse(body, nullptr, false);
    if (!root.is_object() || !root.contains("schema") || root["schema"] != 1) return {};
    BrowsePreferences prefs{field(root, "latest_source_id", 128), field(root, "popular_source_id", 128), {}};
    if (root.contains("site_selections") && root["site_selections"].is_object()) {
        const auto& values = root["site_selections"];
        for (auto it = values.begin(); it != values.end() && prefs.siteSelections.size() < 64; ++it)
            if (it.key().size() <= 128 && it.value().is_string() &&
                it.value().get_ref<const std::string&>().size() <= 128)
                prefs.siteSelections[it.key()] = it.value().get<std::string>();
    }
    return prefs;
}
std::string serializeBrowsePreferences(const BrowsePreferences& prefs) {
    return Json{{"schema", 1}, {"latest_source_id", prefs.latestSourceId},
                {"popular_source_id", prefs.popularSourceId}, {"site_selections", prefs.siteSelections}}.dump(2) + "\n";
}
std::string resolveBrowseSource(const std::vector<SearchSource>& sources,
                                BrowseMode mode, const BrowsePreferences& prefs) {
    if (mode == BrowseMode::Search || sources.empty()) return {};
    const auto& id = mode == BrowseMode::Latest ? prefs.latestSourceId : prefs.popularSourceId;
    const auto it = std::find_if(sources.begin(), sources.end(), [&](const auto& source) {
        return source.id == id;
    });
    return it == sources.end() ? sources.front().id : it->id;
}
bool selectBrowseSource(const std::vector<SearchSource>& sources, BrowseMode mode,
                        const std::string& id, BrowsePreferences& prefs) {
    if (mode == BrowseMode::Search ||
        std::none_of(sources.begin(), sources.end(), [&](const auto& source) { return source.id == id; }))
        return false;
    (mode == BrowseMode::Latest ? prefs.latestSourceId : prefs.popularSourceId) = id;
    return true;
}
std::vector<SearchSource> sourcesForMode(const std::vector<SearchSource>& sources,
                                       BrowseMode mode, const BrowsePreferences& prefs) {
    if (mode == BrowseMode::Search) {
        std::vector<SearchSource> supported;
        for(const auto& source:sources) if(source.format!=SourceFormat::NativeHtml) supported.push_back(source);
        return supported;
    }
    const auto id = resolveBrowseSource(sources, mode, prefs);
    for (const auto& source : sources) if (source.id == id) return {source};
    return {};
}
std::string encodeQuery(const std::string& value) {
    static const char hex[] = "0123456789ABCDEF";
    std::string result;
    for (unsigned char c : value) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') result += c;
        else { result += '%'; result += hex[c >> 4]; result += hex[c & 15]; }
    }
    return result;
}
std::string requestUrl(const SearchSource& source, BrowseMode mode,
                       const std::string& query, std::size_t page) {
    if (query.size() > 128 || page < 1 || page > 100) throw std::runtime_error("Invalid search request");
    const auto endpoint = mode == BrowseMode::Popular ? source.popularEndpoint : source.endpoint;
    if (!https(endpoint)) throw std::runtime_error(mode == BrowseMode::Popular ?
        "No verified popular feed" : "Invalid source endpoint");
    if (source.format == SourceFormat::NativeHtml) throw std::runtime_error("No verified search feed");
    if (source.format == SourceFormat::JsonFeed) return endpoint;
    auto url = endpoint + (endpoint.find('?') == std::string::npos ? "?" : "&");
    url += "_embed=wp%3Afeaturedmedia&per_page=20&page=" + std::to_string(page);
    // Popular endpoints must supply their own ranking, never reorder by date.
    if (mode != BrowseMode::Popular) url += "&orderby=date&order=desc";
    if (mode == BrowseMode::Search) url += "&search=" + encodeQuery(query);
    return url;
}
SourceResult parseListings(const SearchSource& source, const std::string& body) {
    SourceResult result{source, {}, {}};
    try {
        if (body.size() > 2 * 1024 * 1024) throw std::runtime_error("Feed exceeds 2 MiB");
        const auto root = Json::parse(body, [](int depth, Json::parse_event_t, Json&) {
            if (depth > 32) throw std::runtime_error("JSON nesting exceeds limit");
            return true;
        });
        const Json* items = &root;
        if (source.format == SourceFormat::JsonFeed) {
            if (!root.is_object() || root.value("schema", 0) != 1 || !root.contains("games"))
                throw std::runtime_error("Unsupported feed schema");
            items = &root.at("games");
        }
        if (!items->is_array() || items->size() > 1000) throw std::runtime_error("Invalid game list");
        for (const auto& item : *items) {
            if (!item.is_object()) continue;
            GameListing game;
            game.sourceId = source.id;
            game.sourceName = source.name;
            if (source.format == SourceFormat::WordPress) {
                if (item.contains("title") && item["title"].is_object())
                    game.title = displayText(field(item["title"], "rendered"));
                game.pageUrl = field(item, "link", 2048);
                if (item.contains("excerpt") && item["excerpt"].is_object())
                    game.summary = displayText(field(item["excerpt"], "rendered", 32768));
                game.updated = field(item, "modified", 32).substr(0, 10);
                if (item.contains("_embedded") && item["_embedded"].is_object()) {
                    const auto media = item["_embedded"].find("wp:featuredmedia");
                    if (media != item["_embedded"].end() && media->is_array() && !media->empty() && (*media)[0].is_object())
                        game.cover = field((*media)[0], "source_url", 2048);
                }
                if (!game.cover.empty() && item.contains("_embedded")) {
                    const auto& media = item["_embedded"]["wp:featuredmedia"][0];
                    if (media.contains("media_details") && media["media_details"].contains("sizes")) {
                        const auto& sizes = media["media_details"]["sizes"];
                        for (const char* key : {"medium", "medium_large", "thumbnail"}) {
                            if (!sizes.contains(key) || !sizes[key].is_object()) continue;
                            auto url = field(sizes[key], "source_url", 2048);
                            if (https(url)) { game.cover = url; break; }
                        }
                    }
                }
                if (item.contains("content") && item["content"].is_object()) {
                    auto html = field(item["content"], "rendered", 512 * 1024);
                    if (game.summary.empty()) game.summary = displayText(html);
                    if (game.cover.empty()) {
                        // Lazy-loading attributes on article images often hold the actual cover.
                        std::size_t pos = 0;
                        while ((pos = html.find("<img", pos)) != std::string::npos) {
                            auto end = html.find('>', pos);
                            if (end == std::string::npos) break;
                            const auto tag = html.substr(pos, end - pos);
                            pos = end + 1;
                            for (const char* attr : {"data-original", "data-src", "data-lazy-src", "src"}) {
                                auto at = tag.find(std::string(" ") + attr + "=");
                                if (at == std::string::npos) continue;
                                at += std::string(attr).size() + 2;
                                if (at >= tag.size() || (tag[at] != 34 && tag[at] != 39)) continue;
                                auto stop = tag.find(tag[at], at + 1);
                                if (stop == std::string::npos) continue;
                                auto url = displayText(tag.substr(at + 1, stop - at - 1));
                                if (url.compare(0, 2, "//") == 0) url = "https:" + url;
                                else if (!url.empty() && url.front() == '/' && https(game.pageUrl))
                                    url = game.pageUrl.substr(0,game.pageUrl.find('/',8)) + url;
                                if (https(url)) { game.cover = url; break; }
                            }
                            if (!game.cover.empty()) break;
                        }
                    }
                }
            } else {
                game.id = field(item, "game_id", 128);
                game.title = displayText(field(item, "title"));
                game.version = displayText(field(item, "version", 64));
                game.pageUrl = field(item, "url", 2048);
                game.cover = field(item, "cover", 2048);
                game.updated = field(item, "updated_at", 10);
                if (item.contains("popular_rank") && item["popular_rank"].is_number_integer()) {
                    const auto rank = item["popular_rank"].get<long long>();
                    if (rank > 0 && rank <= 1000000) game.popularRank = static_cast<int>(rank);
                }
                if (item.contains("aliases") && item["aliases"].is_array())
                    for (const auto& alias : item["aliases"])
                        if (alias.is_string() && game.aliases.size() < 16 && alias.get_ref<const std::string&>().size() <= 512)
                            game.aliases.push_back(displayText(alias.get<std::string>()));
            }
            if (fold(game.title).empty() || !https(game.pageUrl)) continue;
            if (!https(game.cover)) game.cover.clear();
            if (!date(game.updated)) game.updated.clear();
            result.games.push_back(std::move(game));
        }
        if (result.games.empty() && !items->empty()) result.error = "Feed has no valid game entries";
    } catch (const std::exception&) {
        result.games.clear();
        result.error = "Invalid or unsupported source response";
    }
    return result;
}
std::vector<GameResult> aggregateGames(const std::vector<SourceResult>& sources,
                                      BrowseMode mode, const std::string& query, std::size_t limit) {
    const auto normalized = fold(query);
    if (query.size() > 128 || (mode == BrowseMode::Search && normalized.empty())) return {};
    struct Candidate { GameListing game; int relevance; std::size_t round; std::size_t source; };
    std::vector<Candidate> candidates;
    for (std::size_t s = 0; s < sources.size(); ++s) {
        if (!sources[s].error.empty()) continue;
        std::vector<GameListing> games;
        for (const auto& game : sources[s].games)
            if ((mode != BrowseMode::Popular || game.popularRank > 0) &&
                (mode != BrowseMode::Search || score(game, normalized) > 0)) games.push_back(game);
        if (mode == BrowseMode::Popular)
            std::stable_sort(games.begin(), games.end(), [](const auto& a, const auto& b) { return a.popularRank < b.popularRank; });
        for (std::size_t i = 0; i < games.size(); ++i)
            candidates.push_back({games[i], score(games[i], normalized), i, s});
    }
    std::stable_sort(candidates.begin(), candidates.end(), [&](const auto& a, const auto& b) {
        if (mode == BrowseMode::Search && a.relevance != b.relevance) return a.relevance > b.relevance;
        if (mode == BrowseMode::Popular) return std::tie(a.round, a.source) < std::tie(b.round, b.source);
        return a.game.updated > b.game.updated;
    });
    std::vector<GameResult> result;
    std::map<std::string, std::size_t> positions;
    for (const auto& candidate : candidates) {
        const auto& game = candidate.game;
        const auto identity=listingIdentity(game.id,game.title);
        const auto key = mode==BrowseMode::Search && identity ? "application:"+std::to_string(identity) :
            (game.id.empty() ? "title:" + fold(game.title) : "id:" + game.id) + "\n" + fold(game.version);
        const auto found = positions.find(key);
        if (found == positions.end()) {
            if (result.size() >= std::min<std::size_t>(limit, 200)) continue;
            positions[key] = result.size();
            result.push_back({game.title, game.version, game.updated, {game}});
        } else {
            auto& merged = result[found->second];
            const bool duplicate = std::any_of(merged.listings.begin(), merged.listings.end(), [&](const auto& old) {
                return old.sourceId == game.sourceId && old.pageUrl == game.pageUrl;
            });
            if (!duplicate) merged.listings.push_back(game);
            merged.updated = std::max(merged.updated, game.updated);
        }
    }
    return result;
}
std::vector<SearchSource> parseSources(const std::string& body) {
    if (body.size() > 64 * 1024) throw std::runtime_error("Source configuration too large");
    const auto root = Json::parse(body, [](int depth, Json::parse_event_t, Json&) {
            if (depth > 32) throw std::runtime_error("JSON nesting exceeds limit");
            return true;
        });
    if (!root.is_object() || root.value("schema", 0) != 1 || !root.contains("sources") || !root["sources"].is_array() || root["sources"].size() > 8)
        throw std::runtime_error("Invalid source configuration");
    std::vector<SearchSource> result;
    std::set<std::string> ids;
    for (const auto& item : root["sources"]) {
        SearchSource source;
        if (!item.is_object()) throw std::runtime_error("Invalid source");
        source.id = field(item, "id", 64);
        source.name = displayText(field(item, "name", 64));
        source.endpoint = field(item, "endpoint", 2048);
        source.popularEndpoint = field(item, "popular_endpoint", 2048);
        const auto format = field(item, "format", 32);
        if (format != "json" && format != "wordpress" && format != "native_html") throw std::runtime_error("Unsupported source format");
        if(format=="native_html" && (source.id!="nsthwj" || source.endpoint!="https://nsthwj.cn/games/switch/page/1"))
            throw std::runtime_error("Unsupported native adapter");
        source.format = format == "native_html" ? SourceFormat::NativeHtml :
            format == "wordpress" ? SourceFormat::WordPress : SourceFormat::JsonFeed;
        source.demo = item.value("demo", false);
        if (source.id.empty() || source.name.empty() || !ids.insert(source.id).second || !https(source.endpoint) ||
            (!source.popularEndpoint.empty() && !https(source.popularEndpoint))) throw std::runtime_error("Invalid source");
        result.push_back(std::move(source));
    }
    return result;
}
}
