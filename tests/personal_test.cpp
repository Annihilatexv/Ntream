#include "../app/source/personal.hpp"
#include "../core/include/ntream/identity.hpp"
#include <cassert>
#include <filesystem>
#include <chrono>
int main(){
    using namespace personal;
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
