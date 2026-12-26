#pragma once
#include <algorithm>
#include <string>
#include <vector>

namespace ntream {
struct ShareNameRow {
    std::vector<std::string> lines;
    int top, height, size;
};

// Cache pages on demand. Both painting and hit testing use the same rows.
struct ShareNamePages {
    std::vector<ShareNameRow> rows;
    std::vector<std::size_t> starts{0};
    std::size_t first=0, end=0, previous=0;

    std::size_t hit(int y) const {
        for(auto i=first;i<end;++i)
            if(y>=rows[i].top && y<rows[i].top+rows[i].height-4) return i;
        return end;
    }

    template<class Label, class Measure>
    void show(std::size_t cursor,std::size_t count,int top,int bottom,int width,int size,
              int minHeight,Label label,Measure measure) {
        while(rows.size()<count && starts.back()<=cursor) {
            const auto text=label(rows.size());
            ShareNameRow row{{},top,0,size};
            for(;;--row.size) {
                row.lines.assign(1,"");
                int used=0;
                for(std::size_t pos=0;pos<text.size();) {
                    auto next=pos+1;
                    while(next<text.size() && (text[next]&0xc0)==0x80) ++next;
                    const auto glyph=text.substr(pos,next-pos);
                    const int advance=measure(glyph,row.size);
                    if(used+advance>width && used) {
                        row.lines.emplace_back();
                        used=0;
                    }
                    row.lines.back()+=glyph;
                    used+=advance;
                    pos=next;
                }
                row.height=std::max(minHeight,14+int(row.lines.size())*(row.size+4));
                if(row.height<=bottom-top || row.size==1) break;
            }
            if(!rows.empty()) {
                const int y=rows.back().top+rows.back().height;
                if(y+row.height>bottom) starts.push_back(rows.size());
                else row.top=y;
            }
            rows.push_back(std::move(row));
        }
        const auto next=std::upper_bound(starts.begin(),starts.end(),cursor);
        first=next[-1];
        previous=first?next[-2]:0;
        end=next==starts.end()?rows.size():*next;
    }
};
}
