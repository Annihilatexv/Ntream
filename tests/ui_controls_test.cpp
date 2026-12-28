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
