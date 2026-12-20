#include <ntream/search.hpp>
#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <string_view>
#include <stdexcept>

namespace ntream {
namespace {
std::string origin(const SearchSource& source) {
    if (source.id == "gamer520") return "https://www.gamer520.com";
    if (source.id == "switch618") return "https://www.switch618.com";
    return {};
}
std::string value(const SiteFilter& filter, const BrowsePreferences& prefs) {
    return filter.options.at(siteFilterIndex(filter, prefs)).value;
}
bool ws(char c) { return std::isspace(static_cast<unsigned char>(c)); }
std::string lower(std::string_view text) {
    std::string out(text);
    for (auto& c : out) if (static_cast<unsigned char>(c) < 128)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}
std::string trim(std::string text) {
    const auto a = text.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    return text.substr(a, text.find_last_not_of(" \t\r\n") - a + 1);
}
struct Tag {
    std::string name;
    bool closing = false;
    std::map<std::string, std::string> attrs;
    std::string get(const std::string& key) const {
        const auto it = attrs.find(key);
        return it == attrs.end() ? std::string{} : it->second;
    }
};
Tag parseTag(std::string_view raw) {
    Tag tag;
    std::size_t i = 0;
    if (i < raw.size() && raw[i] == '/') { tag.closing = true; ++i; }
    const auto first = i;
    while (i < raw.size() && !ws(raw[i]) && raw[i] != '/') ++i;
    tag.name = lower(raw.substr(first, i - first));
    while (i < raw.size()) {
        while (i < raw.size() && (ws(raw[i]) || raw[i] == '/')) ++i;
        const auto a = i;
        while (i < raw.size() && !ws(raw[i]) && raw[i] != '=' && raw[i] != '/') ++i;
        if (i == a) { ++i; continue; }
        auto key = lower(raw.substr(a, i - a));
        while (i < raw.size() && ws(raw[i])) ++i;
        if (i >= raw.size() || raw[i] != '=') continue;
        ++i;
        while (i < raw.size() && ws(raw[i])) ++i;
        if (i >= raw.size()) break;
        const char quote = raw[i] == '"' || raw[i] == '\'' ? raw[i++] : 0;
        const auto b = i;
        while (i < raw.size() && (quote ? raw[i] != quote : !ws(raw[i]))) ++i;
        if (i - b <= 4096) tag.attrs.emplace(std::move(key), displayText(std::string(raw.substr(b, i-b))));
        if (quote && i < raw.size()) ++i;
    }
    return tag;
}
std::string absolute(const std::string& base, std::string url) {
    url = trim(std::move(url));
    if (url.compare(0, 2, "//") == 0) url = "https:" + url;
    else if (!url.empty() && url.front() == '/') url = base + url;
    if (url.compare(0, 8, "https://") != 0 || url.size() > 2048 ||
        url.find_first_of(" \r\n\t") != std::string::npos || url.find('\0') != std::string::npos) return {};
    return url;
}
std::string postUrl(const std::string& base, const std::string& href) {
    auto url = absolute(base, href);
    if (url.compare(0, base.size()+1, base + "/") != 0) return {};
    const auto end = url.find_first_of("?#");
    if (end != std::string::npos) url.resize(end);
    const auto path = url.substr(base.size()+1);
    if (path.size() <= 5 || path.substr(path.size()-5) != ".html") return {};
    if (!std::all_of(path.begin(), path.end()-5, [](char c){ return c >= '0' && c <= '9'; })) return {};
    return url;
}
std::string imageUrl(const Tag& tag, const std::string& base) {
    for (const char* key : {"data-srcset","srcset"}) {
        const auto list=tag.get(key);
        std::string best; int bestWidth=0;
        std::size_t start=0;
        while (start<list.size()) {
            const auto end=list.find(',',start);
            auto part=trim(list.substr(start,end==std::string::npos?std::string::npos:end-start));
            const auto space=part.find_last_of(" \t");
            if (space!=std::string::npos && part.back()=='w') {
                const auto widthText=part.substr(space+1,part.size()-space-2);
                if (!widthText.empty() && widthText.size()<=5 && std::all_of(widthText.begin(),widthText.end(),[](char c){return c>='0'&&c<='9';})) {
                    const int width=std::stoi(widthText);
                    auto url=absolute(base,trim(part.substr(0,space)));
                    if (!url.empty() && width>0 && (best.empty() ||
                        (bestWidth<280 && width>bestWidth) || (width>=280 && bestWidth>=280 && width<bestWidth))) {
                        best=std::move(url); bestWidth=width;
                    }
                }
            }
            if (end==std::string::npos) break;
            start=end+1;
        }
        if (!best.empty()) return best;
    }
    for (const char* key : {"data-original", "data-src", "data-lazy-src", "data-lazy", "src"}) {
        auto url = absolute(base, tag.get(key));
        const auto low = lower(url);
        if (!url.empty() && low.find("placeholder") == std::string::npos &&
            low.find("loading.") == std::string::npos && low.find(".svg") == std::string::npos) return url;
    }
    return {};
}
}
std::size_t siteFilterIndex(const SiteFilter& filter, const BrowsePreferences& prefs) {
    const auto it = prefs.siteSelections.find(filter.key);
    if (it != prefs.siteSelections.end())
        for (std::size_t i=0; i<filter.options.size(); ++i)
            if (filter.options[i].value == it->second) return i;
    return 0;
}
bool setSiteFilter(const SiteFilter& filter, std::size_t option, BrowsePreferences& prefs) {
    if (option >= filter.options.size()) return false;
    prefs.siteSelections[filter.key] = filter.options[option].value;
    return true;
}
std::vector<SiteFilter> siteFilters(const SearchSource& source, const BrowsePreferences& prefs) {
    if (source.id == "gamer520") {
        SiteFilter section{"gamer520.section", "栏目", {{"gameswitch","Switch游戏"},{"yzb","移植N"}}};
        return {section, {"gamer520." + value(section,prefs) + ".order", "排序",
            {{"date","发布日期"},{"modified","修改时间"},{"comment_count","评论数量"},{"rand","随机"},{"hot","热度"}}}};
    }
    if (source.id == "switch618") return {
        {"switch618.category","分类",{{"","全部"},{"365","A级"},{"366","B级"},{"367","C级"},
         {"4","S+级"},{"364","S级"},{"442","合集整合"},{"372","未定级"},{"402","置顶"}}},
        {"switch618.tag","标签",{{"","全部"},{"14","动作冒险"},{"15","角色扮演"},{"17","射击游戏"},
         {"320","格斗类"},{"317","魔改+原版"},{"11","模拟经营"},{"318","策略游戏"},
         {"321","魔改"},{"68","休闲益智"},{"72","即时战略"},{"101","体育运动"},
         {"92","赛车竞速"},{"322","街机格斗"},{"319","第一方"},{"323","其他游戏"}}}
    };
    return {};
}
std::string siteRequestUrl(const SearchSource& source, const BrowsePreferences& prefs, std::size_t page) {
    const auto filters = siteFilters(source,prefs);
    if (filters.empty()) return {};
    if (page < 1 || page > 10000) throw std::runtime_error("Invalid website page");
    const bool gamer = source.id == "gamer520";
    std::string url = origin(source) + "/" + (gamer ? value(filters[0],prefs) : "switch");
    if (page > 1) url += "/page/" + std::to_string(page);
    if (gamer) return url + "?order=" + value(filters[1],prefs);
    const auto category = value(filters[0],prefs), tag = value(filters[1],prefs);
    if (!category.empty()) url += "?c2=" + category;
    if (!tag.empty()) url += (category.empty() ? "?t=" : "&t=") + tag;
    return url;
}
SourceResult parseSiteListings(const SearchSource& source, const std::string& body) {
    SourceResult result{source,{},{}};
    const auto base = origin(source);
    if (base.empty() || body.size() > 4*1024*1024) {
        result.error = "网页格式或大小不支持"; return result;
    }
    // Only metadata on linked numeric article headings (h2/h3) is collected.
    // No scripts, account data, or download links are processed.
    std::set<std::string> seen;
    std::map<std::string,std::string> images;
    std::string link, titleLink, title, heading;
    for (std::size_t pos=0; pos<body.size();) {
        if (body[pos] != '<') {
            const auto end = body.find('<',pos);
            const auto count = (end == std::string::npos ? body.size() : end)-pos;
            if (!heading.empty() && !link.empty() && titleLink == link && title.size() < 2048)
                title += body.substr(pos,std::min<std::size_t>(count,2048-title.size()));
            pos += count; continue;
        }
        if (body.compare(pos,4,"<!--")==0) {
            const auto end=body.find("-->",pos+4);
            if (end==std::string::npos) break;
            pos=end+3; continue;
        }
        std::size_t end=pos+1;
        char quote=0;
        for (; end<body.size(); ++end) {
            const char ch=body[end];
            if (quote) { if (ch==quote) quote=0; }
            else if (ch=='"' || ch=='\'') quote=ch;
            else if (ch=='>') break;
            else if (ch=='<') break;
        }
        if (end==body.size()) break;
        if (body[end]!='>') { pos=end; continue; }
        auto tag=parseTag(std::string_view(body).substr(pos+1,end-pos-1));
        pos=end+1;
        if (!tag.closing && (tag.name=="script" || tag.name=="style")) {
            // Skip raw text up to the closing tag instead of parsing JS strings.
            const auto close=body.find("</"+tag.name,pos);
            if (close==std::string::npos) break;
            pos=close; continue;
        }
        if (!tag.closing && (tag.name=="h2" || tag.name=="h3")) {
            heading=tag.name; titleLink=link; title.clear();
        } else if (!tag.closing && tag.name=="a") {
            link=postUrl(base,tag.get("href"));
            if (!heading.empty() && !link.empty()) {
                titleLink=link;
                title.clear();
            }
        } else if (tag.closing && tag.name=="a") link.clear();
        else if (!tag.closing && tag.name=="img" && !link.empty()) {
            auto url=imageUrl(tag,base);
            if (!url.empty()) images.emplace(link,std::move(url));
        } else if (tag.closing && tag.name==heading && !heading.empty()) {
            auto text=trim(displayText(title));
            if (!titleLink.empty() && !text.empty() && seen.insert(titleLink).second && result.games.size()<200) {
                GameListing game;
                game.title=std::move(text); game.pageUrl=titleLink; game.sourceId=source.id; game.sourceName=source.name;
                result.games.push_back(std::move(game));
            }
            heading.clear(); titleLink.clear(); title.clear();
        }
    }
    for (auto& game : result.games) {
        auto it=images.find(game.pageUrl);
        if (it!=images.end()) game.cover=it->second;
    }
    if (result.games.empty()) result.error="网页没有可识别条目（无结果、访问验证或页面结构变化）";
    return result;
}
std::vector<GameResult> siteGames(const std::vector<SourceResult>& sources) {
    std::vector<GameResult> games;
    for (const auto& source : sources) if (source.error.empty())
        for (const auto& game : source.games) {
            if (games.size()>=200) return games;
            games.push_back({game.title,game.version,game.updated,{game}});
        }
    return games;
}
}
