#include "../app/source/ui_controls.hpp"
#include <cassert>
#include <initializer_list>
#include <iostream>

static void checkPair(UiBox left, UiBox right) {
    assert(left.x+left.w<right.x && left.y==right.y && left.h==right.h);
    for(int y=left.y-1;y<=left.y+left.h;++y){
        for(int x=left.x-1;x<=right.x+right.w;++x){
            const bool a=left.contains(x,y), b=right.contains(x,y);
            assert(!(a && b));
            if(x>=left.x+left.w && x<right.x)assert(!a && !b);
            if(y<left.y || y>=left.y+left.h)assert(!a && !b);
        }
    }
    assert(left.contains(left.x,left.y));
    assert(right.contains(right.x+right.w-1,right.y+right.h-1));
}
int main(){
    using namespace controls;
    checkPair(shareBack,shareNext);
    checkPair(shareSave,shareDownload);
    checkPair(shareAll,shareView);
    checkPair(sharePrev,shareMore);
    for(auto bounds:{shareFiles,UiBox{188,202,1080,440},UiBox{78,202,1190,440}}){
        FileGrid grid{bounds};
        for(int i=0;i<FileGrid::capacity;++i){
            const auto c=grid.cell(i);
            assert(grid.hit(c.x,c.y)==i);
            assert(grid.hit(c.x+c.w-1,c.y+c.h-1)==i);
            assert(grid.hit(c.x+c.w,c.y)==-1);
        }
        assert(grid.hit(bounds.x,bounds.y+bounds.h)==-1);
    }
    assert(FileGrid::move(19,21,0,1)==20);
    assert(FileGrid::move(20,21,0,-1)==15);
    assert(FileGrid::move(4,21,1,0)==4);
    assert(FileGrid::move(0,0,1,0)==0);
    for(std::size_t n=1;n<=100;++n)for(std::size_t i=0;i<n;++i)
        for(int d:{-1,1}){
            assert(FileGrid::move(i,n,d,0)<n);
            assert(FileGrid::move(i,n,0,d)<n);
        }
    checkPair(downloadBack,downloadNext);
    checkPair(cloudBack,cloudNext);
    checkPair(settingsBack,settingsNext);
    for(int i=0;i<5;++i){
        const auto b=batchButton(i);
        assert(batchHit(b.x,b.y)==i && batchHit(b.x+b.w,b.y)==-1);
        assert(batchHit(b.x,b.y+b.h)==-1);
    }
    for(std::size_t n=0;n<=31;++n){
        for(std::size_t index=0;index<=n;++index){
            for(int y=220;y<=470;++y){
                auto got=shareIndex(index,n,426,y);
                const auto row=shareFirst(index)+(y>=224?(y-224)/48:0);
                if(y<224||y>=464||(y-224)%48>=42||row>=n)assert(got==n);
                else assert(got==row);
                assert(shareIndex(index,n,994,y)==n);
            }
        }
    }
    assert(shareIndex(6,9,500,225)==5 && shareIndex(6,9,500,420)==9);
    TouchGesture gesture;
    for(int dx:{-12,0,12})for(int dy:{-12,0,12}){
        gesture.begin(800,540);
        const bool drag=dx||dy;
        assert(gesture.move(800+dx,540+dy)==drag);
        assert(gesture.move(800,540)==drag);
        gesture.end();assert(!gesture.active&&!gesture.dragged);
    }
    std::cout<<"UI hit regions, page offsets and drag cancellation passed\n";
}
