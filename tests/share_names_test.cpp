#include "../app/source/share_names.hpp"
#include <cassert>

int main(){
    ntream::ShareNamePages compact;
    auto showCompact=[&](std::size_t focus){
        compact.show(focus,23,134,574,722,17,40,[](std::size_t i){
            return i==11?std::string(200,'x'):std::string("file.nsp");
        },[](const std::string&,int){return 9;});
    };
    showCompact(0);
    assert(compact.end==11&&compact.hit(555)==10);
    showCompact(11);
    assert(compact.first==11&&compact.rows[11].lines.size()==3);
    showCompact(22);
    assert(compact.end==23&&compact.previous==11);
    ntream::ShareNamePages pages;
    std::vector<std::string> names(5,"short.nsp");
    names.push_back(std::string(255,'X'));
    names.push_back(u8"中文文件名_very_long_filename_with_many_parts_1234567890.nsz");
    names.push_back("last.xci");
    auto show=[&](std::size_t cursor){
        pages.show(cursor,names.size(),276,496,320,18,44,
            [&](std::size_t i){return names.at(i);},
            [](const std::string& glyph,int size){return glyph.size()==1?size/2:size;});
        assert(pages.first<=cursor && cursor<pages.end);
        int bottom=276;
        for(auto i=pages.first;i<pages.end;++i){
            const auto& item=pages.rows.at(i);
            assert(item.top==bottom);
            bottom+=item.height;
            assert(bottom<=496);
            assert(pages.hit(item.top)==i && pages.hit(bottom-5)==i);
            assert(pages.hit(bottom-1)==pages.end);
            std::string full;
            for(const auto& line:item.lines) {
                assert(!line.empty() && (line.front()&0xc0)!=0x80);
                full+=line;
            }
            assert(full==names[i]);
        }
    };
    show(0);
    assert(pages.end==5);
    show(pages.end);
    assert(pages.first==5 && pages.end==6);
    show(7);
    assert(pages.previous==5 && pages.rows[6].lines.size()>1);
    show(pages.previous);
    show(0);
}
