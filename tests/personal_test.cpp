#include "../app/source/personal.hpp"
#include "../core/include/ntream/identity.hpp"
#include <cassert>
#include "../app/source/history_records.hpp"
#include "../app/source/release_update.hpp"
#include "../app/source/favorite_check.hpp"
#include <filesystem>
#include <chrono>
int main(){
    using namespace personal;
    auto entries=nlohmann::json::array();
    for(int i=0;i<1024;++i)entries.push_back({{"state",i%3?"complete":"waiting"},{"order",i}});
    auto doc=history_records::pack(entries,"",0);
    assert(doc.at("completed").size()==682&&doc.at("tasks").size()==342);
    auto broken=doc;broken["completed"][0]["slot"]=0;
    assert(!history_records::unpack(broken));
    assert(history_records::unpack(doc));
    for(int i=0;i<1024;++i)assert(doc["tasks"][i]["order"]==i);
    nlohmann::json old={{"schema",1},{"tasks",entries}};
    assert(history_records::unpack(old));
    nlohmann::json asset={{"name","Ntream.nro"},{"state","uploaded"},{"size",5000000},
        {"browser_download_url","https://github.com/Annihilatexv/Ntream/releases/download/v0.9.1/Ntream.nro"},
        {"digest","sha256:"+std::string(64,'a')}};
    nlohmann::json release={{"tag_name","v0.9.1"},{"draft",false},{"prerelease",false},{"assets",nlohmann::json::array({asset})}};
    assert(release_update::parse(release.dump(),"0.8.0").version=="0.9.1");
    assert(release_update::parse(release.dump(),"0.9.2").url.empty());
    release["assets"][0]["digest"]=nullptr;
    assert(release_update::parse(release.dump(),"0.8.0").url.empty());
    release["assets"][0]=asset;
    release["assets"][0]["browser_download_url"]="https://example.org/Ntream.nro";
    assert(release_update::parse(release.dump(),"0.8.0").url.empty());
    ntream::GameListing item;
    item.title="Example v1.0.1";
    assert(favorite_check::compare(item,"Example v1.1.0").find("新版本")!=std::string::npos);
    assert(favorite_check::compare(item,"Example v1.0.0").find("新版本")==std::string::npos);
    assert(favorite_check::version("v1.0.0 v2.0.0").empty());
    assert(favorite_check::pageTitle("<title>abc</title>")=="abc");
    assert(packageKind("NieR [Base].nsp",true)==1);
    assert(packageKind("NieR [Update].nsp",true)==2);
    assert(packageKind("NieR [DLC1].nsp",true)==3);
    assert(packageKind("NieR [DLC1].jpg",false)==4);
    assert(packageKind("[Base] [DLC1].nsp",true)==4);
    assert(ntream::listingIdentity("post","Game [0100123456789000]")==0x0100123456789000ULL);
    assert(!ntream::listingIdentity("0100123456789000","[010012345678A000]"));
    assert(!ntream::listingIdentity("post","[0100123456789800]"));
    Profile p;
    p.path=(std::filesystem::temp_directory_path()/("ntream-library-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".json")).string();
    for(int i=0;i<300;++i)Profile::push(p.searches,std::to_string(i));
    Profile::push(p.searches,"290");
    assert(p.searches.size()==12&&p.searches.front()=="290");
    p.positions["a"]={28,7};p.folders.emplace_back("123","Switch");
    p.categories["https://example.com/game"]="已通关";
    assert(p.save());
    Profile q;q.path=p.path;q.load();
    assert(q.categories==p.categories&&q.positions==p.positions&&q.folders==p.folders);
    q.remember=false;assert(q.save());
    Profile r;r.path=p.path;r.load();assert(r.positions.empty()&&!r.remember);
    std::ofstream(p.path)<<"broken";
    r.load();assert(r.recovered&&r.positions==p.positions);assert(r.save());
    std::filesystem::remove(p.path);std::filesystem::remove(p.path+".bak");
}
