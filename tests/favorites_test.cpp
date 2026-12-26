#include "../app/source/favorites.hpp"
#include <cassert>
#include <filesystem>
#include <iostream>
#include <unistd.h>

int main(){
    namespace f=ntream::favorites;
    const auto base=std::filesystem::temp_directory_path()/("ntream-fav-test-"+std::to_string(getpid()));
    std::filesystem::create_directory(base);
    const auto path=(base/"favorites.json").string(), legacy=(base/"favorites.txt").string();
    auto game=[](std::string title,std::string source,std::string url) {
        ntream::GameListing l; l.title=title;l.sourceId=source;l.pageUrl=url;
        l.cover="https://example.org/cover";l.summary="中文\nsummary";
        ntream::GameResult g;g.title=title;g.listings.push_back(l);return g;
    };
    const auto a=game("游戏 A","one","https://example.org/a");
    const auto b=game("游戏 B","two","https://example.org/b");
    auto saved=f::load(path,legacy);
    assert(saved.empty());
    assert(f::toggle(saved,a,path));
    assert(f::toggle(saved,b,path));
    auto restored=f::load(path,legacy);
    assert(restored.size()==2 && restored.front().title==b.title && f::has(restored,a));
    assert(restored.front().listings.front().sourceId=="two");
    assert(restored.front().listings.front().summary=="中文\nsummary");
    auto merged=b;merged.listings.insert(merged.listings.begin(),a.listings.front());
    assert(f::toggle(restored,merged,path) && restored.empty());
    assert(f::load(path,legacy).empty());
    assert(!f::toggle(restored,a,(base/"missing"/"x").string()) && restored.empty());
    std::filesystem::remove(path);
    {std::ofstream l(legacy); l<<a.listings.front().pageUrl<<"\n";}
    restored=f::load(path,legacy);
    assert(restored.size()==1 && restored[0].listings[0].sourceId.empty());
    assert(f::hydrate(restored,{a},path));
    assert(f::load(path,legacy)[0].title==a.title);
    assert(f::toggle(restored,a,path) && f::load(path,legacy).empty());
    std::filesystem::remove_all(base);
    std::cout<<"favorites persistence tests passed\n";
}
