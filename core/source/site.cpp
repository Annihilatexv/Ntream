#include <ntream/search.hpp>
#include <ntream/share_link.hpp>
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
    if (source.id == "nsthwj") return "https://nsthwj.cn";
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
        if (i >= raw.size() || raw[i] != '=') { tag.attrs.emplace(std::move(key),""); continue; }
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
    if(base=="https://nsthwj.cn") {
        const std::string prefix="game/switch/";
        if(path.compare(0,prefix.size(),prefix)!=0 || path.size()<=prefix.size() || path.size()>prefix.size()+16) return {};
        if(!std::all_of(path.begin()+prefix.size(),path.end(),[](char c){return c>='0'&&c<='9';})) return {};
        return url;
    }
    if (path.size() <= 5 || path.substr(path.size()-5) != ".html") return {};
    if (!std::all_of(path.begin(), path.end()-5, [](char c){ return c >= '0' && c <= '9'; })) return {};
    return url;
}
std::string imageUrl(const Tag& tag, const std::string& base, int targetWidth = 280) {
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
                        (bestWidth<targetWidth && width>bestWidth) || (width>=targetWidth && bestWidth>=targetWidth && width<bestWidth))) {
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
    if(source.id=="nsthwj" && source.format==SourceFormat::NativeHtml) {
        if(page<1 || page>10000) throw std::runtime_error("Invalid website page");
        return "https://nsthwj.cn/games/switch/page/"+std::to_string(page);
    }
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
namespace {
bool hasClass(const Tag& tag, const std::string& name) {
    const auto classes=tag.get("class");
    std::size_t pos=0;
    while (pos<classes.size()) {
        while (pos<classes.size() && ws(classes[pos])) ++pos;
        const auto start=pos;
        while (pos<classes.size() && !ws(classes[pos])) ++pos;
        if (classes.compare(start,pos-start,name)==0 && pos-start==name.size()) return true;
    }
    return false;
}
bool bodyClass(const Tag& tag) {
    for (const char* key:{"entry-content","article-content","post-content","article-body","post-body","wp-block-post-content"})
        if (hasClass(tag,key)) return true;
    return false;
}
bool excluded(const Tag& tag) {
    if (tag.name=="nav" || tag.name=="aside" || tag.name=="footer" || tag.name=="form" ||
        tag.name=="button" || tag.name=="script" || tag.name=="style" || tag.name=="iframe" ||
        tag.name=="noscript" || tag.name=="template" || tag.get("aria-hidden")=="true") return true;
    for (const char* key:{"related-posts","related","comments","comment-list","advertisement","ads","post-share",
        "entry-meta","post-meta","login","paywall","hidden","vip-only","password-protected"})
        if (hasClass(tag,key)) return true;
    const auto style=lower(tag.get("style"));
    return style.find("display:none")!=std::string::npos || style.find("display: none")!=std::string::npos;
}
// HTML raw-text and escapable-raw-text elements do not contain visible
// nested markup. Match their closing tag case-insensitively and at a
// tag-name boundary, just as opening tags are normalized by parseTag.
bool rawTextTag(const std::string& name) {
    for(const char* n:{"script","style","title","textarea","iframe","noscript","xmp","noembed","noframes"})
        if(name==n) return true;
    return false;
}
std::size_t rawTextClose(const std::string& body, const std::string& name, std::size_t pos) {
    while((pos=body.find('<',pos))!=std::string::npos) {
        const auto start=pos+2;
        const auto end=start+name.size();
        if(pos+1<body.size() && body[pos+1]=='/' && end<body.size() &&
           (body[end]=='>' || body[end]=='/' || ws(body[end]))) {
            bool same=true;
            for(std::size_t i=0;i<name.size();++i)
                if(std::tolower(static_cast<unsigned char>(body[start+i]))!=name[i]) {same=false;break;}
            if(same) return pos;
        }
        ++pos;
    }
    return std::string::npos;
}
std::size_t literalCount(const std::string& body,const std::string& marker) {
    std::size_t count=0;
    for(std::size_t pos=0;(pos=body.find(marker,pos))!=std::string::npos;pos+=marker.size()) ++count;
    return count;
}
bool voidTag(const std::string& name) {
    for (const char* n:{"img","meta","link","br","hr","input","source","area","base","col","embed","param","track","wbr"})
        if (name==n) return true;
    return false;
}
bool blockTag(const std::string& name) {
    return name=="p" || name=="div" || name=="section" || name=="li" || name=="br" ||
        name=="h1" || name=="h2" || name=="h3" || name=="h4" || name=="blockquote";
}
bool downloadLabel(const std::string& text) {
    const auto s=lower(text);
    return s.find("下载")!=std::string::npos || s.find("网盘")!=std::string::npos ||
        s.find("download")!=std::string::npos || s.find("夸克")!=std::string::npos ||
        s.find("百度")!=std::string::npos || s.find("阿里云盘")!=std::string::npos;
}
bool shareUrl(const std::string& url) {
    for (const char* prefix:{"https://pan.quark.cn/s/","https://pan.baidu.com/s/","https://www.alipan.com/s/",
        "https://www.aliyundrive.com/s/","https://drive.google.com/file/d/","https://www.123pan.com/s/",
        "https://www.123684.com/s/","https://www.123865.com/s/"})
        if (url.compare(0,std::char_traits<char>::length(prefix),prefix)==0) return true;
    return false;
}
std::string cleanParagraphs(const std::string& input) {
    std::string out,line;
    auto flush=[&] {
        auto text=trim(displayText(line)); line.clear();
        if (text.empty() || (downloadLabel(text) && text.size()<40)) return;
        if (!out.empty()) out+='\n';
        out+=text;
    };
    for (char c:input) {
        if (c=='\n') flush();
        else if (c!='\r') line+=c;
    }
    flush();
    return out;
}
}
namespace {
GameDetail parse618Detail(const GameListing& listing, const std::string& body) {
    GameDetail out;
    const std::string base="https://www.switch618.com";
    out.cover=listing.cover;
    // Rendered public pages show resource/login UI BEFORE 游戏简介, then
    // screenshots and 关于这款游戏; declarations/FAQ/comments follow.
    // Scope extraction to that public section, independent of account UI.
    struct Frame { std::string name; bool blocked; };
    std::vector<Frame> stack;
    std::set<std::string> seen;
    std::string block;
    bool inPublic=false, ended=false, downloadSeen=false, headingSeen=false;
    const auto articleId=postUrl(base,listing.pageUrl);
    const auto slash=articleId.rfind('/');
    const auto id=articleId.substr(slash+1,articleId.size()-slash-6);
    const std::string galleryPrefix=base+"/wp-content/uploads/switch_org/"+id+"/";
    std::string linkedImage;
    auto addImage=[&](const std::string& url, const Tag& tag) {
        const auto low=lower(url+" "+tag.get("class")+" "+tag.get("alt"));
        if(url.empty() || url==out.cover || url==listing.cover || out.screenshots.size()>=24 ||
           low.find("qrcode")!=std::string::npos || low.find("qr-code")!=std::string::npos ||
           low.find("二维码")!=std::string::npos || low.find("avatar")!=std::string::npos ||
           low.find("placeholder")!=std::string::npos) return;
        if(seen.insert(url).second) out.screenshots.push_back(url);
    };
    auto isImageLink=[&](const std::string& url) {
        auto path=lower(url.substr(0,url.find_first_of("?#")));
        for(const char* suffix:{".webp",".jpg",".jpeg",".png",".gif",".avif"}) {
            const std::string ext=suffix;
            if(path.size()>ext.size() && path.compare(path.size()-ext.size(),ext.size(),ext)==0) return true;
        }
        return false;
    };
    auto isIntroHeading=[](const std::string& line) {
        for(const char* label:{"游戏简介","游戏介绍","游戏截图","关于这款游戏"}) {
            const std::string key=label;
            if(line==key || (line.size()<=300 && line.size()>key.size() &&
                line.compare(line.size()-key.size(),key.size(),key)==0)) return true;
            if(line==key+"：" || line==key+":") return true;
        }
        return false;
    };
    auto flush=[&] {
        const auto line=trim(displayText(block)); block.clear();
        if(line.empty() || ended) return;
        auto has=[&](const char* value) { return line.find(value)!=std::string::npos; };
        if(!inPublic) {
            if(has("资源下载") || has("下载价格")) downloadSeen=true;
            if(downloadSeen && (has("请先登录") || has("请先 登录") || has("登录后"))) out.loginRequired=true;
            if(isIntroHeading(line)) {
                inPublic=true;headingSeen=true;
            }
            return;
        }
        if(line=="声明" || line=="声明：" || line=="声明:" || has("严正声明") ||
           line=="常见问题" || line=="阅读全文" || line=="相关下载" ||
           line.compare(0,std::string("评论").size(),"评论")==0) { ended=true; return; }
        if(isIntroHeading(line)) return;
        if(line.size()>32768-out.introduction.size()) return;
        if(!out.introduction.empty() && out.introduction.size()<32768) out.introduction+='\n';
        if(line.size()<=32768-out.introduction.size()) out.introduction+=line;
    };
    auto isBoundary=[](const std::string& name) {
        return blockTag(name) || name=="h5" || name=="h6" || name=="article" ||
            name=="main" || name=="ul" || name=="ol" || name=="figure" || name=="figcaption";
    };
    for(std::size_t pos=0;pos<body.size() && !ended;) {
        const bool blocked=!stack.empty() && stack.back().blocked;
        if(body[pos]!='<') {
            const auto end=body.find('<',pos), n=(end==std::string::npos?body.size():end)-pos;
            if(!blocked && block.size()<32768) block+=body.substr(pos,std::min(n,32768-block.size()));
            pos+=n;continue;
        }
        if(body.compare(pos,4,"<!--")==0) {
            const auto end=body.find("-->",pos+4);
            if(end==std::string::npos) break;
            pos=end+3;continue;
        }
        std::size_t end=pos+1;char quote=0;
        for(;end<body.size();++end) {
            const auto ch=body[end];
            if(quote) {if(ch==quote) quote=0;}
            else if(ch=='"' || ch=='\'') quote=ch;
            else if(ch=='>' || ch=='<') break;
        }
        if(end==body.size()) break;
        if(body[end]!='>') {pos=end;continue;}
        auto tag=parseTag(std::string_view(body).substr(pos+1,end-pos-1));pos=end+1;
        if(!tag.closing && (tag.name=="script" || tag.name=="style")) {
            const auto close=body.find("</"+tag.name,pos);
            if(close==std::string::npos) break;
            pos=close;continue;
        }
        if(!tag.closing && tag.name=="meta" && lower(tag.get("property"))=="og:image") {
            const auto cover=absolute(base,tag.get("content"));
            if(!cover.empty()) out.cover=cover;
        }
        if(tag.closing) {
            if(!blocked && isBoundary(tag.name)) flush();
            if(tag.name=="a") linkedImage.clear();
            for(std::size_t i=stack.size();i>0;--i) if(stack[i-1].name==tag.name) {
                stack.resize(i-1);break;
            }
            continue;
        }
        const bool hidden=blocked || excluded(tag) || tag.attrs.count("hidden")!=0 ||
            tag.name=="head" || tag.name=="header" || hasClass(tag,"modal") ||
            hasClass(tag,"widget") || hasClass(tag,"download-box") || hasClass(tag,"sidebar");
        if(!blocked && isBoundary(tag.name)) flush();
        if(!hidden && tag.name=="a") {
            flush();
            const auto url=absolute(base,tag.get("href"));
            linkedImage=isImageLink(url)?url:std::string{};
            // The observed site gallery links are direct public image assets
            // under the current article ID. Never synthesize image URLs.
            if(!ended && !linkedImage.empty() &&
               linkedImage.compare(0,galleryPrefix.size(),galleryPrefix)==0)
                addImage(linkedImage,tag);
        }
        if(!hidden && (tag.name=="img" || tag.name=="source")) {
            flush();
            const auto url=imageUrl(tag,base,560);
            const auto selected=linkedImage.empty()?url:linkedImage;
            const bool ownGallery=selected.compare(0,galleryPrefix.size(),galleryPrefix)==0;
            if(!ended && (inPublic || ownGallery)) addImage(selected,tag);
        }
        if(!voidTag(tag.name) && !tag.name.empty() && tag.name[0]!='!' && tag.name[0]!='?') {
            if(stack.size()>=128) {out.error="详情页面嵌套过深";break;}
            stack.push_back({tag.name,hidden});
        }
    }
    flush();
    if((!headingSeen && out.screenshots.empty()) || (out.introduction.empty() && out.screenshots.empty())) {
        if(out.error.empty()) out.error="未识别到618公开简介或截图，可能需要检查页面结构";
    }
    return out;
}
}
bool valid618Code(const std::string& code) {
    return code.size()==6 && std::all_of(code.begin(),code.end(),[](char c){return c>='0' && c<='9';});
}
std::string parse618LoginQr(const std::string& body) {
    if(body.size()>4*1024*1024) return {};
    const std::string base="https://www.switch618.com";
    // Only an explicitly labelled WeChat QR from public login markup.
    // Never infer a QR from unrelated page images, and never execute scripts.
    for(std::size_t pos=0;pos<body.size();) {
        const auto start=body.find('<',pos);
        if(start==std::string::npos) break;
        if(body.compare(start,4,"<!--")==0) {
            const auto end=body.find("-->",start+4);
            if(end==std::string::npos) break;
            pos=end+3;continue;
        }
        std::size_t end=start+1;char quote=0;
        for(;end<body.size();++end) {
            const auto ch=body[end];
            if(quote) {if(ch==quote) quote=0;}
            else if(ch=='"' || ch=='\'') quote=ch;
            else if(ch=='>' || ch=='<') break;
        }
        if(end==body.size()) break;
        pos=end+1;
        if(body[end]!='>') {pos=end;continue;}
        auto tag=parseTag(std::string_view(body).substr(start+1,end-start-1));
        if(!tag.closing && (tag.name=="script" || tag.name=="style" || tag.name=="template")) {
            const auto close=body.find("</"+tag.name,pos);
            if(close==std::string::npos) break;
            pos=close;continue;
        }
        if(tag.name!="img" || tag.closing || tag.attrs.count("hidden") || tag.get("aria-hidden")=="true") continue;
        const auto url=imageUrl(tag,base,280);
        const auto label=lower(tag.get("alt")+" "+tag.get("title")+" "+tag.get("class")+" "+url);
        const bool wx=label.find("wechat")!=std::string::npos || label.find("weixin")!=std::string::npos ||
            label.find("微信公众号")!=std::string::npos || label.find("微信")!=std::string::npos;
        const bool qr=label.find("qrcode")!=std::string::npos || label.find("qr-code")!=std::string::npos ||
            label.find("二维码")!=std::string::npos || label.find("扫码")!=std::string::npos;
        if(wx && qr && url.compare(0,base.size()+1,base+"/")==0) return url;
    }
    return {};
}
std::string siteAccountPage(const GameListing& listing) {
    if(listing.sourceId!="switch618") return {};
    return postUrl("https://www.switch618.com",listing.pageUrl);
}
bool supportsSiteDetail(const GameListing& listing) {
    if(listing.sourceId=="nsthwj") return !postUrl("https://nsthwj.cn",listing.pageUrl).empty();
    return (listing.sourceId=="gamer520" && !postUrl("https://www.gamer520.com",listing.pageUrl).empty()) ||
        !siteAccountPage(listing).empty();
}
namespace {
// Public game metadata only. Resource and account areas are not interpreted
// as authorized, and no session endpoints are inferred from page scripts.
GameDetail parseNstDetail(const GameListing& listing,const std::string& body) {
    GameDetail out;
    out.cover=listing.cover;
    out.resourceStatus="资源访问需原站授权；登录接口尚未确认";
    const std::string base="https://nsthwj.cn";
    struct Frame {std::string name;bool blocked;};
    std::vector<Frame> stack;
    std::string text;
    std::set<std::string> seen;
    bool intro=false,ended=false;
    auto heading=[&](const std::string& line) {
        return line=="游戏介绍" || line=="游戏简介" || line=="关于这款游戏" || line=="游戏截图";
    };
    auto boundary=[](const std::string& name) {
        return blockTag(name) || name=="h5" || name=="h6" || name=="article" || name=="main" || name=="figure";
    };
    auto flush=[&] {
        auto line=trim(displayText(text));text.clear();
        if(line.empty() || ended) return;
        if(line.find("访问验证未能完成")!=std::string::npos || line.find("当前网络暂受访问限制")!=std::string::npos ||
           line.find("资源信息暂未开放")!=std::string::npos) {
            out.resourceStatus="原站资源未开放或要求访问验证";
            intro=false;return;
        }
        if(line=="资源获取" || line=="下载地址" || line=="资源下载") {intro=false;return;}
        if(line.find("浏览完整 Switch 游戏目录")!=std::string::npos ||
           line.find("同平台近期游戏")!=std::string::npos || line=="相关推荐") {ended=true;return;}
        if(heading(line)) {intro=true;return;}
        if(intro && line.size()<=32768-out.introduction.size()) {
            if(!out.introduction.empty() && out.introduction.size()<32768) out.introduction+='\n';
            if(line.size()<=32768-out.introduction.size()) out.introduction+=line;
        }
    };
    for(std::size_t pos=0;pos<body.size()&&!ended;) {
        const bool blocked=!stack.empty()&&stack.back().blocked;
        if(body[pos]!='<') {
            const auto end=body.find('<',pos),n=(end==std::string::npos?body.size():end)-pos;
            if(!blocked && text.size()<32768) text+=body.substr(pos,std::min(n,32768-text.size()));
            pos+=n;continue;
        }
        if(body.compare(pos,4,"<!--")==0) {
            const auto end=body.find("-->",pos+4);
            if(end==std::string::npos) break;
            pos=end+3;continue;
        }
        std::size_t end=pos+1;char quote=0;
        for(;end<body.size();++end) {
            const auto c=body[end];
            if(quote) {if(c==quote) quote=0;}
            else if(c=='"'||c=='\'') quote=c;
            else if(c=='>'||c=='<') break;
        }
        if(end==body.size()) break;
        if(body[end]!='>') {pos=end;continue;}
        auto tag=parseTag(std::string_view(body).substr(pos+1,end-pos-1));pos=end+1;
        if(!tag.closing && (tag.name=="script"||tag.name=="style"||tag.name=="template")) {
            const auto close=body.find("</"+tag.name,pos);
            if(close==std::string::npos) break;
            pos=close;continue;
        }
        if(!tag.closing && tag.name=="meta" && lower(tag.get("property"))=="og:image") {
            auto url=absolute(base,tag.get("content"));
            if(!url.empty()) out.cover=url;
        }
        if(tag.closing) {
            if(!blocked && boundary(tag.name)) flush();
            for(std::size_t i=stack.size();i>0;--i) if(stack[i-1].name==tag.name) {stack.resize(i-1);break;}
            continue;
        }
        const bool hidden=blocked||excluded(tag)||tag.attrs.count("hidden")||tag.name=="head"||tag.name=="header"||
            hasClass(tag,"sidebar")||hasClass(tag,"modal")||hasClass(tag,"resource")||hasClass(tag,"download");
        if(!blocked&&boundary(tag.name)) flush();
        if(!hidden && (tag.name=="img"||tag.name=="source")) {
            flush();
            const auto url=imageUrl(tag,base,560);
            const auto label=lower(tag.get("alt")+" "+tag.get("class")+" "+url);
            const bool safe=!url.empty() && label.find("二维码")==std::string::npos &&
                label.find("qrcode")==std::string::npos && label.find("qr-code")==std::string::npos &&
                label.find("avatar")==std::string::npos && label.find("placeholder")==std::string::npos;
            if(safe && !intro && out.cover.empty() && !listing.title.empty() && tag.get("alt").find(listing.title)!=std::string::npos)
                out.cover=url;
            else if(safe && intro && !ended && url!=out.cover && url!=listing.cover &&
                    out.screenshots.size()<24 && seen.insert(url).second) out.screenshots.push_back(url);
        }
        if(!voidTag(tag.name)&&!tag.name.empty()&&tag.name[0]!='!'&&tag.name[0]!='?') {
            if(stack.size()>=128) {out.error="详情页面嵌套过深";break;}
            stack.push_back({tag.name,hidden});
        }
    }
    flush();
    if(out.introduction.empty() && out.screenshots.empty() && out.error.empty())
        out.error="未识别到公开游戏介绍或截图";
    return out;
}
}
std::string findSecondaryDownloadUrl(const std::string& body) {
    const std::string fullPrefix = "https://www.gamer520.com/go?post_id=";
    std::size_t pos = std::string::npos;
    // Absolute URL inside a quoted href.
    for (std::size_t i = 0; (i = body.find(fullPrefix, i)) != std::string::npos; ++i) {
        if (i > 0 && (body[i - 1] == '"' || body[i - 1] == '\'')) {
            pos = i + fullPrefix.size();
            break;
        }
    }
    // Root-relative "/go?post_id=..." inside a quoted href.
    if (pos == std::string::npos) {
        for (std::size_t i = 0; (i = body.find("/go?post_id=", i)) != std::string::npos; ++i) {
            if (i > 0 && (body[i - 1] == '"' || body[i - 1] == '\'')) {
                pos = i + std::string("/go?post_id=").size();
                break;
            }
        }
    }
    if (pos == std::string::npos) return {};
    std::size_t end = pos;
    while (end < body.size() && end - pos < 10 && body[end] >= '0' && body[end] <= '9') ++end;
    if (end == pos || end >= body.size() || (body[end] != '"' && body[end] != '\'')) return {};
    return fullPrefix + body.substr(pos, end - pos);
}

std::string resolveSecondaryDownloadUrl(const std::string& body) {
    std::size_t search = 0;
    for (;;) {
        const auto pos = body.find("window.location", search);
        if (pos == std::string::npos) return {};
        std::size_t i = pos + std::string("window.location").size();
        while (i < body.size() && (body[i] == ' ' || body[i] == '\t')) ++i;
        if (i >= body.size() || body[i] != '=') { search = i; continue; }
        ++i;
        while (i < body.size() && (body[i] == ' ' || body[i] == '\t')) ++i;
        if (i >= body.size() || (body[i] != '\'' && body[i] != '"')) { search = i; continue; }
        const char quote = body[i++];
        const auto end = body.find(quote, i);
        if (end == std::string::npos || end - i > 2048) return {};
        const std::string url = body.substr(i, end - i);
        const std::string prefix = "https://520.gamers520.com/";
        if (url.compare(0, prefix.size(), prefix) != 0) { search = end; continue; }
        const auto digitsStart = prefix.size();
        auto dot = url.find(".html", digitsStart);
        if (dot == std::string::npos || dot == digitsStart || dot - digitsStart > 10 ||
            dot + 5 != url.size()) { search = end; continue; }
        for (std::size_t k = digitsStart; k < dot; ++k)
            if (url[k] < '0' || url[k] > '9') { dot = 0; break; }
        if (dot != 0) return url;
        search = end;
    }
}

GameDetail parseSiteDetail(const GameListing& listing, const std::string& body) {
    GameDetail result;
    if (!supportsSiteDetail(listing) || body.size()>4*1024*1024) {
        result.error="不支持的详情来源或响应过大"; return result;
    }
    if(listing.sourceId=="switch618") return parse618Detail(listing,body);
    if(listing.sourceId=="nsthwj") return parseNstDetail(listing,body);
    const std::string base="https://www.gamer520.com";
    // Literal counts alone are not proof of a visible DOM container: CSS,
    // comments and script text may also mention the marker.
    const auto literalMarkers=literalCount(body,"bdp-container");
    const auto literalQrBoxes=literalCount(body,"bdp-qrcode-box");
    // Prefer known article-body containers; use article as a limited fallback.
    struct Frame { std::string name; bool active=false, blocked=false, anchor=false, resource=false; };
    auto parse=[&](bool strict) {
        GameDetail out;
        std::vector<Frame> stack;
        std::set<std::string> seenImages, seenLinks;
        std::vector<std::string> structured, explicitQr, heuristic;
        std::string prose, anchorUrl, anchorText, metaDescription;
        std::size_t tags=0, excludedTags=0, outsideTags=0, scanned=0;
        std::string scanStop;
        bool inAnchor=false, downloadSection=false;
        auto qrLabel=[](const std::string& value) {
            const auto text=lower(value);
            return text.find("二维码")!=std::string::npos || text.find("扫码")!=std::string::npos ||
                text.find("qrcode")!=std::string::npos || text.find("qr-code")!=std::string::npos ||
                text.find("qr_code")!=std::string::npos;
        };
        auto resourceImage=[&](const Tag& tag, bool inResource) {
            if(inResource) ++out.resourceImageTags;
            auto url=imageUrl(tag,base,1024);
            // The observed structured QR card uses a normal src attribute.
            // Prefer that exact public image over unrelated responsive variants.
            if(inResource) {
                const auto src=absolute(base,tag.get("src"));
                if(src.compare(0,std::string("https://api.qrserver.com/v1/create-qr-code/?").size(),
                    "https://api.qrserver.com/v1/create-qr-code/?")==0) url=src;
            }
            const auto label=tag.get("alt")+" "+tag.get("title")+" "+tag.get("class");
            const auto low=lower(label+" "+url);
            const bool account=low.find("微信")!=std::string::npos || low.find("wechat")!=std::string::npos ||
                low.find("weixin")!=std::string::npos || low.find("公众号")!=std::string::npos;
            if(url.empty()) return;
            const bool marked=qrLabel(label)||qrLabel(url);
            if(inResource || marked || downloadSection) {
                auto& bucket=inResource?structured:marked?explicitQr:heuristic;
                if(!account && bucket.size()<8 &&
                   std::find(bucket.begin(),bucket.end(),url)==bucket.end()) bucket.push_back(url);
                return;
            }
            const auto shot=imageUrl(tag,base,560);
            if(!shot.empty() && out.screenshots.size()<24 && seenImages.insert(shot).second)
                out.screenshots.push_back(shot);
        };
        auto newline=[&] { if (!prose.empty() && prose.back()!='\n') prose+='\n'; };
        auto finishAnchor=[&] {
            auto label=trim(displayText(anchorText));
            if (!anchorUrl.empty() && (shareUrl(anchorUrl) || downloadLabel(label) || downloadSection) &&
                seenLinks.insert(anchorUrl).second && out.links.size()<16) {
                out.links.push_back({label.empty()?"下载地址":label.substr(0,256),anchorUrl});
            }
            inAnchor=false; anchorUrl.clear(); anchorText.clear();
        };
        std::size_t pos=0;
        for (;pos<body.size();) {
            scanned=pos;
            const bool active=!stack.empty() && stack.back().active && !stack.back().blocked;
            if (body[pos]!='<') {
                const auto end=body.find('<',pos), n=(end==std::string::npos?body.size():end)-pos;
                if (active) {
                    const auto text=body.substr(pos,std::min<std::size_t>(n,16384));
                    if (inAnchor) { if(anchorText.size()<1024) anchorText+=text.substr(0,1024-anchorText.size()); }
                    else if (prose.size()<32768) {
                        const auto clean=trim(displayText(text));
                        if ((downloadLabel(clean)||qrLabel(clean)) && clean.size()<160) downloadSection=true;
                        else if (clean.find("游戏介绍")!=std::string::npos || clean.find("游戏截图")!=std::string::npos) downloadSection=false;
                        if (!downloadSection) {
                            if (!prose.empty() && prose.back()!='\n' && !clean.empty()) prose+=' ';
                            if (prose.size()<32768) prose+=clean.substr(0,32768-prose.size());
                        }
                    }
                }
                pos+=n; continue;
            }
            if (body.compare(pos,4,"<!--")==0) {
                const auto end=body.find("-->",pos+4);
                if(end==std::string::npos) {scanStop="未闭合注释";break;}
                pos=end+3; continue;
            }
            std::size_t end=pos+1; char quote=0;
            for (;end<body.size();++end) {
                const auto ch=body[end];
                if(quote) { if(ch==quote) quote=0; }
                else if(ch=='"' || ch=='\'') quote=ch;
                else if(ch=='>' || ch=='<') break;
            }
            if(end==body.size()) {scanStop="未闭合标签";break;}
            if(body[end]!='>') {pos=end; continue;}
            auto tag=parseTag(std::string_view(body).substr(pos+1,end-pos-1)); pos=end+1;
            if(!tag.closing && rawTextTag(tag.name)) {
                const auto close=rawTextClose(body,tag.name,pos);
                if(close==std::string::npos) {scanStop="未闭合原始文本元素 "+tag.name;break;}
                pos=close; continue;
            }
            if(!tag.closing && tag.name=="meta") {
                const auto property=lower(tag.get("property")), name=lower(tag.get("name"));
                if (property=="og:image" && out.cover.empty()) out.cover=absolute(base,tag.get("content"));
                if (property=="og:description" || name=="description") metaDescription=tag.get("content");
            }
            if(tag.closing) {
                for(std::size_t i=stack.size();i>0;--i) if(stack[i-1].name==tag.name) {
                    if(active && blockTag(tag.name)) newline();
                    for(std::size_t j=i-1;j<stack.size();++j) if(stack[j].anchor && inAnchor) finishAnchor();
                    stack.resize(i-1); break;
                }
                continue;
            }
            const bool blocked=(!stack.empty() && stack.back().blocked) || excluded(tag) ||
                tag.attrs.count("hidden")!=0;
            const bool inside=(!stack.empty() && stack.back().active) || (strict?bodyClass(tag):tag.name=="article");
            const bool resourceRoot=hasClass(tag,"bdp-container");
            if(resourceRoot) {
                ++tags;
                if(blocked) ++excludedTags;
                else if(!inside) ++outsideTags;
            }
            const bool inResource=resourceRoot||(!stack.empty() && stack.back().resource);
            bool anchor=false;
            if(inside && !blocked) {
                if(resourceRoot) ++out.resourceContainers;
                if(blockTag(tag.name)) newline();
                if(tag.name=="a") {
                    if(inAnchor) finishAnchor();
                    anchorUrl=absolute(base,tag.get("href"));
                    if(anchorUrl==listing.pageUrl || anchorUrl.compare(0,base.size()+1,base+"/")==0) anchorUrl.clear();
                    anchorText.clear(); inAnchor=true; anchor=true;
                }
                if(tag.name=="img" || tag.name=="source") resourceImage(tag,inResource);
            }
            if(!voidTag(tag.name) && !tag.name.empty() && tag.name[0]!='!' && tag.name[0]!='?') {
                if(stack.size()>=128) {out.error="详情页面嵌套过深";scanStop="嵌套深度上限";break;}
                stack.push_back({tag.name,inside,blocked,anchor,inResource});
            }
        }
        if(scanStop.empty()) scanned=body.size();
        if(inAnchor) finishAnchor();
        out.resourceDiagnostics="原文标记 "+std::to_string(literalMarkers)+
            " | 原文二维码盒 "+std::to_string(literalQrBoxes)+
            " | 容器标签 "+std::to_string(tags)+
            " | 隐藏排除 "+std::to_string(excludedTags)+
            " | 正文外 "+std::to_string(outsideTags)+
            "\n扫描 "+std::to_string(scanned)+"/"+std::to_string(body.size())+
            " B | "+(scanStop.empty()?"完整":"提前结束: "+scanStop);
        if(out.resourceContainers==0) {
            if(!scanStop.empty()) out.resourceStatus="HTML 扫描提前结束，未识别资源区";
            else if(tags) out.resourceStatus="资源容器在隐藏区域或正文外";
            else if(literalMarkers) out.resourceStatus="原文含资源关键词，但没有识别到容器标签";
            else out.resourceStatus="本次响应没有已知资源区标记";
        }
        // Prefer observed resource cards; a long article or ad QR must not
        // consume all eight candidate slots before the resource block.
        for(const auto* bucket:{&structured,&explicitQr,&heuristic})
            for(const auto& url:*bucket)
                if(out.resourceImages.size()<8 && std::find(out.resourceImages.begin(),out.resourceImages.end(),url)==out.resourceImages.end())
                    out.resourceImages.push_back(url);
        out.introduction=cleanParagraphs(prose);
        if(out.introduction.empty()) out.introduction=trim(displayText(metaDescription));
        return out;
    };
    result=parse(true);
    if((result.screenshots.empty() && result.links.empty()) || result.resourceImages.empty() || result.resourceContainers==0) {
        auto fallback=parse(false);
        if(result.cover.empty()) result.cover=std::move(fallback.cover);
        if(result.introduction.empty()) result.introduction=std::move(fallback.introduction);
        if(result.screenshots.empty()) result.screenshots=std::move(fallback.screenshots);
        if(result.links.empty()) result.links=std::move(fallback.links);
        if(result.resourceImages.empty() || (result.resourceContainers==0 && fallback.resourceContainers>0)) {
            result.resourceImages=std::move(fallback.resourceImages);
            result.resourceContainers=fallback.resourceContainers;
            result.resourceImageTags=fallback.resourceImageTags;
            result.resourceDiagnostics=std::move(fallback.resourceDiagnostics);
            result.resourceStatus=std::move(fallback.resourceStatus);
        }
        if(result.error.empty()) result.error=std::move(fallback.error);
    }
    result.resourceImages.erase(std::remove_if(result.resourceImages.begin(),result.resourceImages.end(),
        [&](const auto& url){return url==result.cover || url==listing.cover;}),result.resourceImages.end());
    if(result.cover.empty()) result.cover=listing.cover;
    if(result.cover.empty() && !result.screenshots.empty()) result.cover=result.screenshots.front();
    result.screenshots.erase(std::remove_if(result.screenshots.begin(),result.screenshots.end(),
        [&](const auto& url){return url==result.cover || url==listing.cover ||
            std::find(result.resourceImages.begin(),result.resourceImages.end(),url)!=result.resourceImages.end();}),result.screenshots.end());
    result.resourceCandidates=result.resourceImages.size();
    result.resourceDiagnostics="资源区 "+std::to_string(result.resourceContainers)+
        " | 区内图片 "+std::to_string(result.resourceImageTags)+" | 候选 "+std::to_string(result.resourceCandidates)+
        "\n"+result.resourceDiagnostics;
    if(result.resourceImages.empty() && result.resourceContainers) {
        result.resourceStatus="资源区存在，但没有可读取的图片";
    }
    if(result.introduction.empty() && result.screenshots.empty() && result.links.empty() && result.resourceImages.empty() && result.error.empty())
        result.error="未识别到详情正文，可能需要访问验证";
    return result;
}
void resolveEmbeddedResources(GameDetail& detail) {
    std::vector<std::string> remaining;
    for(const auto& image:detail.resourceImages) {
        const auto url=shareFromQrServiceUrl(image);
        if(url.empty()) {remaining.push_back(image);continue;}
        const auto existing=std::find_if(detail.links.begin(),detail.links.end(),
            [&](const auto& link){return link.url==url;});
        if(existing==detail.links.end()) {
            if(detail.links.size()>=16) {remaining.push_back(image);continue;}
            detail.links.push_back({cloudShareProvider(url),url});
        }
        ++detail.embeddedResources;
    }
    detail.resourceImages=std::move(remaining);
    detail.resourcesComplete=detail.resourceCandidates>0 && detail.resourceImages.empty() &&
        detail.embeddedResources==detail.resourceCandidates;
    if(detail.resourcesComplete) detail.resourceStatus="资源 "+std::to_string(detail.embeddedResources)+"/"+
        std::to_string(detail.resourceCandidates)+" | 地址解析 "+std::to_string(detail.embeddedResources)+" | 图片识别 0";
}
std::vector<std::string> detailLines(const std::string& text, std::size_t columns) {
    std::vector<std::string> lines; std::string line; std::size_t width=0;
    columns=std::max<std::size_t>(2,columns);
    for(std::size_t i=0;i<text.size();) {
        const unsigned char c=text[i];
        if(c=='\n') {lines.push_back(line); line.clear(); width=0; ++i; continue;}
        if(c=='\r') {++i;continue;}
        const auto n=std::min<std::size_t>(text.size()-i,c<128?1:(c&0xe0)==0xc0?2:(c&0xf0)==0xe0?3:(c&0xf8)==0xf0?4:1);
        const std::size_t cell=c<128?1:2;
        if(width+cell>columns) {lines.push_back(line);line.clear();width=0;}
        line+=text.substr(i,n);width+=cell;i+=n;
    }
    if(!line.empty() || lines.empty()) lines.push_back(line);
    return lines;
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
