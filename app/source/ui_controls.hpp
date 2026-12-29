#pragma once
#include <cstdlib>
#include <cstddef>

struct UiBox {
    int x,y,w,h;
    constexpr bool contains(int px,int py) const {
        return px>=x && px<x+w && py>=y && py<y+h;
    }
};
struct FileGrid {
    UiBox bounds;
    static constexpr int columns=5,pitch=110,capacity=20;
    constexpr UiBox cell(int i)const{
        const int w=bounds.w/columns;
        return {bounds.x+i%columns*w+3,bounds.y+i/columns*pitch+3,w-6,pitch-6};
    }
    constexpr int hit(int x,int y)const{
        if(!bounds.contains(x,y))return -1;
        const int col=(x-bounds.x)/(bounds.w/columns);
        const int i=(y-bounds.y)/pitch*columns+col;
        return col<columns&&cell(i).contains(x,y)?i:-1;
    }
    static constexpr std::size_t move(std::size_t i,std::size_t count,int dx,int dy){
        if(i>=count)return 0;
        if(dy<0)return i>=columns?i-columns:i;
        if(dy>0&&i/columns+1<=(count-1)/columns)return i+columns<count?i+columns:count-1;
        if(dx<0&&i%columns)return i-1;
        if(dx>0&&i%columns<columns-1&&i+1<count)return i+1;
        return i;
    }
};
enum class ButtonTone { Neutral, Primary, Danger, Disabled };
namespace controls {
inline constexpr UiBox shareBack{426,520,274,50},shareNext{720,520,274,50},
    folderSelect{426,520,568,50},shareChange{1048,84,122,40},shareAll{846,30,158,44},
    sharePanel{190,16,1000,688},shareFiles{210,134,960,440},shareView{1014,30,156,44},
    shareSave{210,634,470,50},shareDownload{700,634,470,50},
    sharePrev{934,580,112,42},shareMore{1058,580,112,42},
    downloadBack{440,476,310,56},downloadNext{770,476,330,56},
    inspectionBack{440,476,660,56},detailsBack{444,510,680,48},
    cloudBack{490,490,222,54},cloudNext{724,490,336,54},cloudDetails{490,490,570,54},
    settingsBack{374,454,300,48},settingsNext{692,454,430,48};
}

constexpr int kTouchThreshold = 10;
struct TouchGesture {
    bool active=false, dragged=false;
    int startX=0, startY=0, lastX=0, lastY=0;
    int accumY=0;
    void begin(int x,int y){active=true;dragged=false;startX=lastX=x;startY=lastY=y;accumY=0;}
    bool move(int x,int y){
        if(!active)return false;
        const int dy=y-lastY;
        lastX=x;lastY=y;
        if(!dragged && (std::abs(y-startY)>=kTouchThreshold || std::abs(x-startX)>=kTouchThreshold))
            dragged=true;
        if(dragged)accumY+=dy;
        return dragged;
    }
    void end(){active=false;dragged=false;accumY=0;}
};

namespace controls {
constexpr std::size_t shareFirst(std::size_t selected){return selected/5*5;}
constexpr std::size_t shareIndex(std::size_t selected,std::size_t count,int x,int y){
    if(!UiBox{426,224,568,240}.contains(x,y)||(y-224)%48>=42)return count;
    const auto index=shareFirst(selected)+std::size_t((y-224)/48);
    return index<count?index:count;
}
constexpr UiBox batchButton(int i){return {580+136*i,654,130,46};}
constexpr int batchHit(int x,int y){
    for(int i=0;i<5;++i)if(batchButton(i).contains(x,y))return i;
    return -1;
}
}
