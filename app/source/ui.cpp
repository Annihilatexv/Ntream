#include "filename_layout.hpp"
#include "ui.hpp"
#include "theme.hpp"
#include "icons.hpp"
#include "settings.hpp"
#include "download_format.hpp"
#include <algorithm>
#include <cmath>

bool SearchUi::initialize() {
    if (R_FAILED(plInitialize(PlServiceType_User))) return false;
    plReady = true;
    if (FT_Init_FreeType(&library)) return false;
    for (const auto type : {PlSharedFontType_ChineseSimplified, PlSharedFontType_Standard,
                           PlSharedFontType_ExtChineseSimplified}) {
        PlFontData data{};
        if (R_SUCCEEDED(plGetSharedFontByType(&data, type))) {
            FT_Face face = nullptr;
            if (!FT_New_Memory_Face(library, static_cast<const FT_Byte*>(data.address), data.size, 0, &face))
                fonts.push_back(face);
        }
    }
    if (fonts.empty()) return false;
    if (R_FAILED(framebufferCreate(&framebuffer, nwindowGetDefault(), 1280, 720, PIXEL_FORMAT_RGBA_8888, 2))) return false;
    framebufferReady = true;
    return R_SUCCEEDED(framebufferMakeLinear(&framebuffer));
}
SearchUi::~SearchUi() { close(); }
void SearchUi::close() {
    if (framebufferReady) framebufferClose(&framebuffer);
    for (auto face : fonts) FT_Done_Face(face);
    if (library) FT_Done_FreeType(library);
    if (plReady) plExit();
    fonts.clear();
    library = nullptr; framebufferReady = false; plReady = false;
}
void SearchUi::begin() {
    beginOverlay();
    rect(0, 0, 1280, 720, ntream::theme::backdrop);
}
void SearchUi::beginOverlay() {
    moreFrames=hasModal=false;scene=0;
    pixels = static_cast<std::uint32_t*>(framebufferBegin(&framebuffer, &stride));
    stride /= sizeof(std::uint32_t);
    resetClip();
}
void SearchUi::clipVertical(int top,int bottom) { clipTop=std::clamp(top,0,720); clipBottom=std::clamp(bottom,clipTop,720); }
void SearchUi::clipHorizontal(int left,int right) { clipLeft=std::clamp(left,0,1280); clipRight=std::clamp(right,clipLeft,1280); }
void SearchUi::resetClip() { clipTop=0; clipBottom=720; clipLeft=0; clipRight=1280; }
void SearchUi::end() {
    using namespace ntream;
    resetClip();
    if(settings::motion && oldScene>=0){
        if(scene!=oldScene)fade=88;
        if(oldRail!=theme::sidebarWidth)railFade=124;
        if(lastModal!=hasModal)dialogFade=60;
        if(fade||dialogFade)blendRect(theme::sidebarWidth,0,1280-theme::sidebarWidth,720,theme::backdrop,std::max(fade,dialogFade));
        if(railFade)blendRect(0,0,theme::sidebarExpandedWidth,720,theme::sidebar,railFade);
        moreFrames|=fade||railFade||dialogFade;
        fade=std::max(0,fade-22);railFade=std::max(0,railFade-25);dialogFade=std::max(0,dialogFade-15);
    }else fade=railFade=dialogFade=0;
    oldScene=scene;oldRail=theme::sidebarWidth;lastModal=hasModal;
    framebufferEnd(&framebuffer);pixels=nullptr;
}
void SearchUi::dialog(UiBox b,bool dim){
    using namespace ntream::theme;
    modal();
    if(dim)blendRect(0,0,1280,720,scrimColor(),mode==Mode::Dark?160:102);
    shadowRect(b.x,b.y,b.w,b.h,18);
    roundRect(b.x,b.y,b.w,b.h,18,separator);
    roundRect(b.x+1,b.y+1,b.w-2,b.h-2,17,card);
}
void SearchUi::dialogTitle(int x,int y,int w,const std::string& label,int symbol,bool danger){
    using namespace ntream::theme;
    roundRect(x,y,36,36,11,danger?rowDanger:focus);
    icon(x+7,y+7,22,symbol,danger?ntream::theme::danger:accent);
    filename(x+48,y+2,label,24,danger?ntream::theme::danger:textPrimary,w-48);
}
void SearchUi::button(UiBox box,const std::string& label,ButtonTone tone){
    using namespace ntream::theme;
    const bool primary=tone==ButtonTone::Primary,remove=tone==ButtonTone::Danger;
    const auto bg=primary?accent:remove?rowDanger:tone==ButtonTone::Disabled?card:cardElevated;
    const auto ink=primary?backdrop:remove?danger:tone==ButtonTone::Disabled?textTertiary:textPrimary;
    const int size=box.h<42?labelSize:bodySize;
    roundRect(box.x,box.y,box.w,box.h,radiusSmall,bg);
    if(tone==ButtonTone::Disabled)roundRect(box.x,box.y,box.w,box.h,radiusSmall,separator,84);
    const int space=box.w-20;
    const int inset=std::max(10,(box.w-textWidth(label,size))/2);
    filename(box.x+inset,box.y+(box.h-size)/2-2,label,size,ink,space);
}
void SearchUi::themeButton(){
    using namespace ntream::theme;
    roundRect(1214,13,50,50,16,card);
    themedIcon(1227,26,mode==Mode::Dark?4:5,mode==Mode::Dark?accent:gold);
}
void SearchUi::row(int x,int y,int w,int h,bool selected,bool hover){
    using namespace ntream::theme;
    roundRect(x,y,w,h,radiusMedium,selected?cardFocused:hover?cardElevated:card);
    if(selected)roundRect(x,y+gap,4,h-gap*2,2,accent);
}
void SearchUi::toggle(int x,int y,bool enabled){
    using namespace ntream::theme;
    roundRect(x,y,54,30,15,enabled?accent:track);
    roundRect(x+(enabled?27:3),y+3,24,24,12,enabled?backdrop:textSecondary);
}
void SearchUi::progress(int slot,const std::string& id,int x,int y,int width,double fraction,std::uint32_t color){
    auto& bar=bars[std::clamp(slot,0,7)];
    fraction=std::clamp(fraction,0.0,1.0);
    if(!ntream::settings::motion||id!=bar.id||fraction<=bar.value||fraction>=1||
       (fraction-bar.value)*width<1)bar.value=fraction;
    else {bar.value+=(fraction-bar.value)*0.42;moreFrames=true;}
    bar.id=id;meter(x,y,width,6,bar.value,color);
}
void SearchUi::meter(int x,int y,int w,int h,double fraction,std::uint32_t color){
    roundRect(x,y,w,h,h/2,ntream::theme::track);
    const int fill=std::clamp(int(w*fraction),0,w);
    if(fill)roundRect(x,y,fill,h,std::min(h,fill)/2,color);
}
void SearchUi::emptyState(int x,int y,int width,int kind,const std::string& title,const std::string& hint){
    using namespace ntream::theme;
    roundRect(x,y,width,164,radiusCard,card);
    roundRect(x+26,y+49,66,66,20,focus);
    icon(x+41,y+64,36,kind,accent);
    text(x+114,y+46,title,headingSize,textPrimary,width-138);
    filename(x+114,y+90,hint,labelSize,textSecondary,width-138);
}
void SearchUi::selection(int id,int x,int y,int height){
    if(markerId!=id || !ntream::settings::motion || std::abs(markerY-y)>height*2)markerY=y;
    markerId=id;
    if(markerY!=y){markerY+=(y-markerY)/2;if(std::abs(y-markerY)<2)markerY=y;moreFrames=true;}
    roundRect(x,markerY+10,4,height-20,2,ntream::theme::accent);
}
void SearchUi::rect(int x, int y, int width, int height, std::uint32_t color) {
    if (!pixels) return;
    for (int row = std::max(clipTop, y); row < std::min(clipBottom, y + height); ++row)
        for (int col = std::max(clipLeft, x); col < std::min(clipRight, x + width); ++col)
            pixels[row * stride + col] = color;
}
void SearchUi::blendRect(int x, int y, int width, int height, std::uint32_t color, unsigned int alpha) {
    if (!pixels || alpha == 0) return;
    if (alpha >= 255) { rect(x,y,width,height,color); return; }
    const unsigned int inv=255-alpha;
    for (int row = std::max(clipTop, y); row < std::min(clipBottom, y + height); ++row) {
        auto* line = pixels + row*stride;
        for (int col = std::max(clipLeft, x); col < std::min(clipRight, x + width); ++col) {
            const auto old=line[col];
            std::uint32_t out=0xff000000u;
            for (unsigned int shift : {0U,8U,16U})
                out |= ((((color>>shift)&255u)*alpha + ((old>>shift)&255u)*inv)/255u) << shift;
            line[col]=out;
        }
    }
}
void SearchUi::roundRect(int x, int y, int width, int height, int radius, std::uint32_t color, unsigned int alpha) {
    if (!pixels || width <= 0 || height <= 0) return;
    radius=std::clamp(radius,0,std::min(width,height)/2);
    for (int row = std::max(clipTop, y); row < std::min(clipBottom, y + height); ++row) {
        const int dy = row - y;
        for (int col = std::max(clipLeft, x); col < std::min(clipRight, x + width); ++col) {
            const int dx = col - x;
            int cx = 0, cy = 0;
            if (dx < radius) cx = radius - dx;
            else if (col >= x + width - radius) cx = col - (x + width - radius - 1);
            if (dy < radius) cy = radius - dy;
            else if (row >= y + height - radius) cy = row - (y + height - radius - 1);
            if (cx>0 && cy>0 && cx*cx+cy*cy > radius*radius) continue;
            if (alpha>=255) pixels[row*stride+col]=color;
            else {
                const auto old=pixels[row*stride+col];
                const unsigned int inv=255-alpha;
                std::uint32_t out=0xff000000u;
                for (unsigned int shift : {0U,8U,16U})
                    out |= ((((color>>shift)&255u)*alpha + ((old>>shift)&255u)*inv)/255u) << shift;
                pixels[row*stride+col]=out;
            }
        }
    }
}
void SearchUi::shadowRect(int x, int y, int width, int height, int radius) {
    roundRect(x+2, y+5, width, height, radius, 0x000000u, ntream::theme::shadowFar);
    roundRect(x+1, y+2, width, height, radius, 0x000000u, ntream::theme::shadowNear);
}
void SearchUi::blurredCover(int x, int y, int width, int height, const Cover& cover) {
    if (!pixels || cover.pixels.empty() || cover.width<=0 || cover.height<=0) return;
    const int bw=280, bh=158; // downsampled blur buffer, upscaled to fill
    const std::string key=cover.url+":"+std::to_string(cover.width)+"x"+std::to_string(cover.height)+"/"+std::to_string(width)+"x"+std::to_string(height);
    if (blurCacheKey != key || blurCache.size() != static_cast<std::size_t>(width)*height) {
        std::vector<std::uint32_t> small(static_cast<std::size_t>(bw)*bh);
        for (int by=0;by<bh;++by) for(int bx=0;bx<bw;++bx) {
            const int sx=std::min(cover.width-1,bx*cover.width/bw);
            const int sy=std::min(cover.height-1,by*cover.height/bh);
            small[by*bw+bx]=cover.pixels[sy*cover.width+sx];
        }
        // Two-pass box blur (horizontal then vertical), radius 4.
        std::vector<std::uint32_t> temp(small.size());
        constexpr int r=4;
        for (int by=0;by<bh;++by) for(int bx=0;bx<bw;++bx) {
            unsigned int cr=0,cg=0,cb=0,n=0;
            for(int k=-r;k<=r;++k){
                const int xx=std::clamp(bx+k,0,bw-1);
                const auto p=small[by*bw+xx];cr+=p&255;cg+=(p>>8)&255;cb+=(p>>16)&255;++n;
            }
            temp[by*bw+bx]=(cr/n)|((cg/n)<<8)|((cb/n)<<16)|0xff000000u;
        }
        for (int by=0;by<bh;++by) for(int bx=0;bx<bw;++bx) {
            unsigned int cr=0,cg=0,cb=0,n=0;
            for(int k=-r;k<=r;++k){
                const int yy=std::clamp(by+k,0,bh-1);
                const auto p=temp[yy*bw+bx];cr+=p&255;cg+=(p>>8)&255;cb+=(p>>16)&255;++n;
            }
            small[by*bw+bx]=(cr/n)|((cg/n)<<8)|((cb/n)<<16)|0xff000000u;
        }
        blurCache.resize(static_cast<std::size_t>(width)*height);
        for(int row=y;row<y+height;++row){
            const int fy=(row-y)*(bh-1)*256/std::max(1,height-1);
            const int sy=fy>>8, wy=fy&255;
            auto* line=blurCache.data()+(row-y)*width;
            for (int col = x; col < x+width; ++col) {
                const int fx=(col-x)*(bw-1)*256/std::max(1,width-1);
                const int sx=fx>>8, wx=fx&255, nx=std::min(bw-1,sx+1), ny=std::min(bh-1,sy+1);
                const auto a=small[sy*bw+sx], b=small[sy*bw+nx];
                const auto c=small[ny*bw+sx], d=small[ny*bw+nx];
                unsigned color=0xff000000u;
                for(int shift:{0,8,16}){
                    const unsigned upper=((a>>shift)&255)*(256-wx)+((b>>shift)&255)*wx;
                    const unsigned lower=((c>>shift)&255)*(256-wx)+((d>>shift)&255)*wx;
                    color|=((upper*(256-wy)+lower*wy)>>16)<<shift;
                }
                line[col-x]=color;
            }
        }
        blurCacheKey=key;
    }
    const int left=std::max(x,clipLeft),right=std::min(x+width,clipRight);
    if(left>=right) return;
    for(int row=std::max(y,clipTop);row<std::min(y+height,clipBottom);++row)
        std::copy_n(blurCache.data()+(row-y)*width+left-x,right-left,pixels+row*stride+left);
}
void SearchUi::text(int x, int y, const std::string& value, int size, std::uint32_t color, int maxWidth, bool alignRight) {
    layoutText(x,y,value,size,color,maxWidth,alignRight,false,0);
}

void SearchUi::filename(int x, int y, std::string_view value, int size, std::uint32_t color, int width) {
    const auto measure=[&](std::string_view part) {
        return layoutText(0,0,part,size,0,0,false,true,0);
    };
    text(x,y,ntream::shortenFilename(value,width,measure),size,color,width);
}

bool SearchUi::scrollingFilename(int x, int y, std::string_view value, int size,
                                 std::uint32_t color, int width, std::int64_t elapsedMs) {
    const int overflow=layoutText(0,0,value,size,0,0,false,true,0)-width;
    layoutText(x,y,value,size,color,width,false,false,ntream::filenameScrollOffset(overflow,elapsedMs));
    return overflow>0;
}

void SearchUi::coverImageScaled(int x, int y, int width, int height, const Cover& cover) {
    if (!pixels || cover.width<=0 || cover.height<=0 ||
        cover.pixels.size()!=static_cast<std::size_t>(cover.width)*cover.height) return;
    for (int row = std::max(clipTop, y); row < std::min(clipBottom, y + height); ++row) {
        const int sy = (row-y)*cover.height/height;
        for (int col = std::max(clipLeft, x); col < std::min(clipRight, x + width); ++col) {
            const int sx = (col-x)*cover.width/width;
            pixels[row*stride+col] = cover.pixels[sy*cover.width+sx];
        }
    }
}

void SearchUi::coverRounded(int x, int y, int width, int height, int radius, const Cover& cover) {
    roundRect(x,y,width,height,radius,ntream::theme::imageAlpha);
    if(!pixels || cover.width<=0 || cover.height<=0 ||
        cover.pixels.size()!=static_cast<std::size_t>(cover.width)*cover.height) return;
    for(int row=std::max(clipTop,y);row<std::min(clipBottom,y+height);++row){
        const int dy=row-y;
        for(int col=std::max(clipLeft,x);col<std::min(clipRight,x+width);++col){
            const int dx=col-x;
            int cx=0,cy=0;
            if(dx<radius)cx=radius-dx; else if(col>=x+width-radius)cx=col-(x+width-radius-1);
            if(dy<radius)cy=radius-dy; else if(row>=y+height-radius)cy=row-(y+height-radius-1);
            if(cx>0&&cy>0&&cx*cx+cy*cy>radius*radius)continue;
            const int sy=dy*cover.height/height, sx=dx*cover.width/width;
            pixels[row*stride+col]=cover.pixels[sy*cover.width+sx];
        }
    }
}

void SearchUi::coverCropped(int x, int y, int width, int height, int radius, const Cover& cover) {
    roundRect(x,y,width,height,radius,ntream::theme::imageAlpha);
    if(!pixels || cover.width<=0 || cover.height<=0 ||
        cover.pixels.size()!=static_cast<std::size_t>(cover.width)*cover.height) return;
    // Center-crop the source to the box aspect so screenshots are never squashed.
    const double srcAR=static_cast<double>(cover.width)/cover.height;
    const double boxAR=static_cast<double>(width)/height;
    int cropW=cover.width, cropH=cover.height;
    if(srcAR>boxAR) cropW=static_cast<int>(cover.height*boxAR);
    else cropH=static_cast<int>(cover.width/boxAR);
    const int offX=(cover.width-cropW)/2, offY=(cover.height-cropH)/2;
    for(int row=std::max(clipTop,y);row<std::min(clipBottom,y+height);++row){
        const int dy=row-y;
        for(int col=std::max(clipLeft,x);col<std::min(clipRight,x+width);++col){
            const int dx=col-x;
            int cx=0,cy=0;
            if(dx<radius)cx=radius-dx; else if(col>=x+width-radius)cx=col-(x+width-radius-1);
            if(dy<radius)cy=radius-dy; else if(row>=y+height-radius)cy=row-(y+height-radius-1);
            if(cx>0&&cy>0&&cx*cx+cy*cy>radius*radius)continue;
            const int sy=offY+dy*cropH/height, sx=offX+dx*cropW/width;
            pixels[row*stride+col]=cover.pixels[sy*cover.width+sx];
        }
    }
}

void SearchUi::coverStretchTop(int x, int y, int width, int height, int radius, const Cover& cover) {
    roundRect(x,y,width,height,radius,ntream::theme::imageAlpha);
    if(!pixels || cover.width<=0 || cover.height<=0 ||
        cover.pixels.size()!=static_cast<std::size_t>(cover.width)*cover.height) return;
    // Stretch-fill the whole cover; round only the top corners so the bottom
    // edge stays square where it meets the title strip.
    for(int row=std::max(clipTop,y);row<std::min(clipBottom,y+height);++row){
        const int dy=row-y;
        for(int col=std::max(clipLeft,x);col<std::min(clipRight,x+width);++col){
            const int dx=col-x;
            int cx=0,cy=0;
            if(dx<radius)cx=radius-dx; else if(col>=x+width-radius)cx=col-(x+width-radius-1);
            if(dy<radius)cy=radius-dy;
            if(cx>0&&cy>0&&cx*cx+cy*cy>radius*radius)continue;
            const int sy=dy*cover.height/height, sx=dx*cover.width/width;
            pixels[row*stride+col]=cover.pixels[sy*cover.width+sx];
        }
    }
}

void SearchUi::coverContained(int x, int y, int width, int height, int radius, const Cover& cover) {
    roundRect(x,y,width,height,radius,ntream::theme::imageAlpha);
    if(!pixels || cover.width<=0 || cover.height<=0 ||
        cover.pixels.size()!=static_cast<std::size_t>(cover.width)*cover.height) return;
    // Scale-to-fit (letterbox): whole cover, centered, aspect preserved.
    const double srcAR=static_cast<double>(cover.width)/cover.height;
    const double boxAR=static_cast<double>(width)/height;
    int dw=width, dh=height;
    if(srcAR>boxAR) dh=static_cast<int>(width/srcAR);
    else dw=static_cast<int>(height*srcAR);
    const int offX=(width-dw)/2, offY=(height-dh)/2;
    for(int row=std::max(clipTop,y);row<std::min(clipBottom,y+height);++row){
        const int dy=row-y;
        for(int col=std::max(clipLeft,x);col<std::min(clipRight,x+width);++col){
            const int dx=col-x;
            int cx=0,cy=0;
            if(dx<radius)cx=radius-dx; else if(col>=x+width-radius)cx=col-(x+width-radius-1);
            if(dy<radius)cy=radius-dy; else if(row>=y+height-radius)cy=row-(y+height-radius-1);
            if(cx>0&&cy>0&&cx*cx+cy*cy>radius*radius)continue;
            const int ix=dx-offX, iy=dy-offY;
            if(ix<0||ix>=dw||iy<0||iy>=dh)continue;
            const int sy=iy*cover.height/dh, sx=ix*cover.width/dw;
            pixels[row*stride+col]=cover.pixels[sy*cover.width+sx];
        }
    }
}

void SearchUi::viewToggle(UiBox box,bool grid,const char* shortcut){
    using namespace ntream::theme;
    roundRect(box.x,box.y,box.w,box.h,10,focus);
    const int x=box.x+13,y=box.y+box.h/2-9;
    if(grid){
        for(int i=0;i<3;++i)rect(x,y+i*7,19,3,accent);
    }else{
        for(int i=0;i<4;++i)roundRect(x+i%2*10,y+i/2*10,8,8,2,accent);
    }
    text(x+28,y-2,std::string(shortcut)+(grid?"  列表":"  图标"),16,accent,box.w-45);
}

void SearchUi::fileTile(UiBox b,const std::string& name,const std::string& info,int glyph,int mark,bool focused,bool hover){
    using namespace ntream::theme;
    const int cx=b.x+b.w/2;
    roundRect(b.x,b.y,b.w,b.h,10,focused?accent:hover?cardElevated:card);
    if(focused)roundRect(b.x+2,b.y+2,b.w-4,b.h-4,8,focus);
    if(mark>=0)shareCheckBox(b.x+10,b.y+10,mark,accent);
    icon(cx-16,b.y+6,32,glyph,glyph==2?gold:accent);
    const int w=b.w-16;
    auto measure=[&](std::string_view s){return layoutText(0,0,s,15,0,0,false,true,0);};
    auto line=[&](const std::string& s,int y){text(cx-measure(s)/2,y,s,15,mark>0?accent:textPrimary,w);};
    const int offset=info.empty()?10:0;
    if(measure(name)<=w)line(name,b.y+49+offset);
    else{
        std::size_t cut=0;
        int pixels=0;
        while(cut<name.size()){
            auto end=cut+1;
            while(end<name.size()&&(name[end]&0xc0)==0x80)++end;
            pixels+=measure(std::string_view(name).substr(cut,end-cut));
            if(pixels>w)break;
            cut=end;
        }
        line(name.substr(0,cut),b.y+38+offset);
        line(ntream::shortenFilename(std::string_view(name).substr(cut),w,measure),b.y+57+offset);
    }
    if(!info.empty())text(cx-std::min(w,textWidth(info,14))/2,b.y+80,info,14,textSecondary,w);
}

void SearchUi::fileIcon(int x, int y, int kind, bool focused) {
    (void)focused;
    icon(x, y, 24, kind==0?2:kind==1?14:kind==2?13:12, kind==0?ntream::theme::gold:ntream::theme::textSecondary);
}

void SearchUi::shareCheckBox(int x, int y, int mark, std::uint32_t accent) {
    if(mark==2){
        checkBox(x,y,20,true,accent);
        return;
    }
    roundRect(x,y,20,20,6,mark==1?accent:ntream::theme::textSecondary);
    roundRect(x+2,y+2,16,16,4,ntream::theme::card);
    if(mark==1)roundRect(x+5,y+9,10,2,1,accent);
}

void SearchUi::checkBox(int x, int y, int size, bool checked, std::uint32_t accent) {
    if(!checked){
        roundRect(x,y,size,size,5,ntream::theme::textTertiary);
        roundRect(x+2,y+2,size-4,size-4,4,ntream::theme::card);return;
    }
    roundRect(x,y,size,size,5,accent);
    icon(x+std::max(0,(size-20)/2),y+std::max(0,(size-20)/2),20,7,
        ntream::theme::mode==ntream::theme::Mode::Dark?RGBA8_MAXALPHA(8,18,34):RGBA8_MAXALPHA(255,255,255));
}

void SearchUi::triangleDown(int x, int y, int size, std::uint32_t color) {
    for (int row = 0; row < size; ++row) {
        const int half = size * (size - 1 - row) / (2 * size) + 1;
        rect(x + size/2 - half, y + row, half*2, 1, color);
    }
}
void SearchUi::triangleLeft(int x, int y, int size, std::uint32_t color) {
    for (int col = 0; col < size; ++col) {
        const int half = size * col / (2 * size) + 1;
        rect(x + col, y + size/2 - half, 1, half*2, color);
    }
}
void SearchUi::triangleRight(int x, int y, int size, std::uint32_t color) {
    for (int col = 0; col < size; ++col) {
        const int half = size * (size - 1 - col) / (2 * size) + 1;
        rect(x + col, y + size/2 - half, 1, half*2, color);
    }
}

void SearchUi::icon(int x, int y, int size, int kind, std::uint32_t color) {
    if(!pixels || size<=0) return;
    const char* data=nullptr;
    switch(kind){
        case 0: data=ntream::icons::gamecontroller; break;
        case 1: data=ntream::icons::magnifyingglass; break;
        case 2: data=ntream::icons::folder; break;
        case 3: data=ntream::icons::downloadsimple; break;
        case 4: data=ntream::icons::moon; break;
        case 5: data=ntream::icons::sun; break;
        case 6: data=ntream::icons::gear; break;
        case 7: data=ntream::icons::check; break;
        case 8: data=ntream::icons::x; break;
        case 9: data=ntream::icons::caretdown; break;
        case 10: data=ntream::icons::caretleft; break;
        case 11: data=ntream::icons::caretright; break;
        case 12: data=ntream::icons::file; break;
        case 13: data=ntream::icons::package; break;
        case 14: data=ntream::icons::archive; break;
        case 15: data=ntream::icons::star; break;
        case 16: data=ntream::icons::dotsthreehorizontal; break;
        case 17: data=ntream::icons::play; break;
        case 18: data=ntream::icons::trashsimple; break;
        case 19: data=ntream::icons::image; break;
        case 20: data=ntream::icons::funnel; break;
        case 21: data=ntream::icons::arrowleft; break;
        case 22: data=ntream::icons::arrowright; break;
        case 23: data=ntream::icons::power; break;
        default: data=ntream::icons::folder; break;
    }
    const int S=ntream::icons::Size;
    for(int row=std::max(clipTop,y);row<std::min(clipBottom,y+size);++row){
        const int sy=std::min(S-1,(row-y)*S/size);
        auto* line=pixels+row*stride;
        for(int col=std::max(clipLeft,x);col<std::min(clipRight,x+size);++col){
            const int sx=std::min(S-1,(col-x)*S/size);
            const char ch=data[sy*S+sx];
            const int v=(ch>='0'&&ch<='9')?ch-'0':(ch>='a'&&ch<='f')?ch-'a'+10:0;
            const unsigned int alpha=static_cast<unsigned int>(v*17);
            if(!alpha) continue;
            const auto old=line[col];
            const unsigned int inv=255-alpha;
            std::uint32_t out=0xff000000u;
            for(unsigned int sh:{0U,8U,16U})
                out|=((((color>>sh)&255u)*alpha+((old>>sh)&255u)*inv)/255u)<<sh;
            line[col]=out;
        }
    }
}

int SearchUi::labelWidth(const std::string& value, int size) {
    return layoutText(0,0,value,size,0,0,false,true,0);
}

int SearchUi::textWidth(const std::string& value, int size) {
    return labelWidth(value, size);
}

// Draws one rounded key cap with centered label text.
// Returns the x position after the rendered hint (caps + label).
int SearchUi::hintRow(int x, int y, const std::string& hint) {
    if(!pixels) return x;
    const auto cap=ntream::theme::card, capBorder=ntream::theme::separator,
        capText=ntream::theme::textSecondary, labelColor=ntream::theme::textSecondary;
    int pen=x;
    std::size_t i=0;
    auto drawCap=[&](const std::string& label,int w,int h){
        roundRect(pen,y+4,w,h,6,cap,235);
        rect(pen,y+4,w,1,capBorder);
        rect(pen,y+h+3,w,1,capBorder);
        rect(pen,y+4,1,h,capBorder);
        rect(pen+w-1,y+4,1,h,capBorder);
        text(pen+(w-labelWidth(label,13))/2,y+4+(h-13)/2-1,label,13,capText,w);
        pen+=w+4;
    };
    auto match=[&](const char* token){
        const auto len=std::char_traits<char>::length(token);
        if(hint.compare(i,len,token)==0){ i+=len; return true; }
        return false;
    };
    bool drewCap=false;
    for(;;){
        if(match("L/R ")){ drawCap("L",22,22); drawCap("R",22,22); drewCap=true; }
        // L+R: draw L and R caps with the '+' outside the boxes.
        else if(match("L+R ")){ drawCap("L",22,22); text(pen,y+9,"+",15,capText,12); pen+=14; drawCap("R",22,22); drewCap=true; }
        // L- : draw L cap with '-' outside the box.
        else if(match("L- ")){ drawCap("L",22,22); text(pen,y+9,"-",15,capText,12); pen+=14; drewCap=true; }
        else if(match("ZL+ZR ")){ drawCap("ZL",26,22); text(pen,y+9,"+",15,capText,12); pen+=14; drawCap("ZR",26,22); drewCap=true; }
        else if(match("ZL/ZR ")){ drawCap("ZL",26,22); drawCap("ZR",26,22); drewCap=true; }
        else if(match("←/→ ")){ drawCap("←",22,22); drawCap("→",22,22); drewCap=true; }
        else if(match("↑/↓ ")){ drawCap("↑",22,22); drawCap("↓",22,22); drewCap=true; }
        else if(match("R3 ")){ drawCap("R3",28,22); drewCap=true; }
        else if(match("L ")){ drawCap("L",22,22); drewCap=true; }
        else if(match("R ")){ drawCap("R",22,22); drewCap=true; }
        else if(match("ZL ")){ drawCap("ZL",26,22); drewCap=true; }
        else if(match("ZR ")){ drawCap("ZR",26,22); drewCap=true; }
        else if(match("← ")){ drawCap("←",22,22); drewCap=true; }
        else if(match("→ ")){ drawCap("→",22,22); drewCap=true; }
        else if(match("↑ ")){ drawCap("↑",22,22); drewCap=true; }
        else if(match("↓ ")){ drawCap("↓",22,22); drewCap=true; }
        else if(match("X ")){ drawCap("X",22,22); drewCap=true; }
        else if(match("Y ")){ drawCap("Y",22,22); drewCap=true; }
        else if(match("A ")){ drawCap("A",22,22); drewCap=true; }
        else if(match("B ")){ drawCap("B",22,22); drewCap=true; }
        else if(match("- ")){ drawCap("-",22,22); drewCap=true; }
        else if(match("+  ")){ drawCap("+",22,22); drewCap=true; }
        else break;
    }
    while(i<hint.size() && hint[i]==' ') ++i;
    if(i<hint.size()){
        const auto label=hint.substr(i);
        if(drewCap) { text(pen,y+9,label,15,labelColor,labelWidth(label,15)); pen+=labelWidth(label,15); }
        else { text(pen+2,y+9,label,15,labelColor,labelWidth(label,15)); pen+=2+labelWidth(label,15); }
    }
    return pen;
}

void SearchUi::drawSidebar(int activeIndex, const std::string& version,
                           const char* const* hints, std::size_t hintCount,
                           const SidebarProgress* progressPtr) {
    const SidebarProgress progress = progressPtr ? *progressPtr : SidebarProgress{};
    scene=activeIndex;
    const bool collapsed = ntream::theme::sidebarCollapsed;
    const int w = ntream::theme::sidebarWidth;
    const int pad = ntream::theme::pad;
    rect(0,0,w-1,720,ntream::theme::sidebar);
    rect(w-1,0,1,720,ntream::theme::separator);
    // Header: rounded-square app mark + wordmark + subtitle, all w-relative.
    // Expanded: mark left-aligned, wordmark to its right. Collapsed: centered mark.
    const int markSize = collapsed ? 44 : 40;
    const int markX = collapsed ? (w - markSize)/2 : pad;
    roundRect(markX, 20, markSize, markSize, ntream::theme::radiusSmall, ntream::theme::accent);
    roundRect(markX+6, 26, markSize-12, markSize-12, ntream::theme::radiusSmall-2, RGBA8_MAXALPHA(255,255,255),235);
    text(markX + (collapsed?14:12), 30, "N", collapsed?22:26, ntream::theme::accent, markSize-12);
    if(!collapsed){
        text(pad+48, 26, "Ntream", 26, ntream::theme::textPrimary, w-pad-48-8);
        (void)version;
    }
    // Download progress is shown inline inside the "下载任务" nav item, only
    // while there are active or queued tasks. No separate card, no empty text.
    const bool hasProgress = progress.show && (progress.active || progress.waiting);
    const char* labels[]={"游戏库","我的网盘","下载管理","设置"};
    const int kinds[]={0,2,3,16};
    for(int i=0;i<4;++i){
        const int y=i==3?668:132+i*56; const bool active=i==activeIndex;
        if(collapsed){
            if(active){ roundRect(6,y, w-12, 48, ntream::theme::radiusMedium, ntream::theme::accent, 48); rect(6,y+12,4,24,ntream::theme::accent); }
            icon((w-30)/2, y+10, 30, kinds[i], active?ntream::theme::accent:ntream::theme::textSecondary);
            if (i==2 && hasProgress)
                text(6, y+34, std::to_string(progress.active), 12, ntream::theme::accent, w-12, true);
            continue;
        }
        if(active || (i==2 && hasProgress)){ roundRect(pad-4, y, w-2*pad+8, i==2 && hasProgress?102:48, ntream::theme::radiusMedium, active?ntream::theme::focus:ntream::theme::card,255); if(active)rect(pad-4,y+12,4,24,ntream::theme::accent); }
        icon(pad+8, y+10, 28, kinds[i], active?ntream::theme::accent:ntream::theme::textSecondary);
        if (i==2 && hasProgress) {
            text(pad+44,y+11,labels[i],20,active?ntream::theme::accent:ntream::theme::textSecondary,w-pad-52);
            const int inner=w-2*pad-16;
            const auto rate=ntream::formatDownloadBytes(progress.bytesPerSecond)+"/s";
            text(pad+8,286,rate,textWidth(rate,18)>inner?14:18,ntream::theme::accent,inner);
            const auto counts="下载 "+std::to_string(progress.active)+"   排队 "+std::to_string(progress.waiting);
            text(pad+8,310,counts,13,ntream::theme::textSecondary,inner);
            roundRect(pad+8,333,inner,4,2,ntream::theme::track);
            if(progress.percent)roundRect(pad+8,333,inner*static_cast<int>(progress.percent)/100,4,2,ntream::theme::accent);
        } else {
            text(pad+44, y+11, labels[i], 20, active?ntream::theme::accent:ntream::theme::textSecondary, w-pad-44-8);
        }
    }
    if(collapsed) return;
    const int hintCardH=static_cast<int>(hintCount+1)*28+12;
    const int hintTop=658-hintCardH;
    roundRect(pad,hintTop,w-2*pad,hintCardH,ntream::theme::radiusCard,ntream::theme::card);
    for(std::size_t i=0;hints && i<hintCount;++i)
        hintRow(pad+8,hintTop+6+static_cast<int>(i)*28,hints[i]);
    hintRow(pad+8,hintTop+6+static_cast<int>(hintCount)*28,"+  退出");
}
void SearchUi::themedIcon(int x, int y, int kind, std::uint32_t color) {
    icon(x, y, ntream::icons::Size, kind, color);
}

int SearchUi::layoutText(int x, int y, std::string_view value, int size, std::uint32_t color,
                         int maxWidth, bool alignRight, bool measure, int scroll) {
    if (fonts.empty() || (!measure && (!pixels || y+size+8<clipTop || y>=clipBottom))) return 0;
    for (auto face : fonts) FT_Set_Pixel_Sizes(face, 0, size);
    const int right = measure ? 1000000 : std::min(clipRight, x + maxWidth);
    auto layout = [&](int pen, bool draw) {
        for (std::size_t i = 0; i < value.size();) {
            auto first = static_cast<unsigned char>(value[i++]);
            unsigned long cp = first;
            int extra = 0;
            if ((first & 0xe0) == 0xc0) { cp = first & 31; extra = 1; }
            else if ((first & 0xf0) == 0xe0) { cp = first & 15; extra = 2; }
            else if ((first & 0xf8) == 0xf0) { cp = first & 7; extra = 3; }
            else if (first >= 0x80) cp = '?';
            for (int n = 0; n < extra; ++n) {
                if (i >= value.size() || (static_cast<unsigned char>(value[i]) & 0xc0) != 0x80) { cp = '?'; break; }
                cp = (cp << 6) | (static_cast<unsigned char>(value[i++]) & 63);
            }
            FT_Face selected = fonts.front();
            bool hasGlyph = false;
            for (auto face : fonts) if (FT_Get_Char_Index(face, cp)) { selected = face; hasGlyph = true; break; }
            // Switch shared fonts lack emoji/symbol glyphs; skipping keeps the
            // layout clean instead of drawing the font's .notdef replacement box.
            if (!hasGlyph && cp >= 0x2000 && !(cp >= 0x2018 && cp <= 0x201f) &&
                !(cp >= 0x2e80 && cp <= 0x9fff) && !(cp >= 0x3000 && cp <= 0x30ff) &&
                !(cp >= 0x3400 && cp <= 0x4dbf) && !(cp >= 0xf900 && cp <= 0xfaff) &&
                !(cp >= 0xff00 && cp <= 0xffef)) continue;
            if (FT_Load_Char(selected, cp, draw ? FT_LOAD_RENDER : FT_LOAD_DEFAULT)) continue;
            const auto glyph = selected->glyph;
            const auto advance = static_cast<int>(glyph->advance.x >> 6);
            if (pen + advance > right) break;
            if (!draw) {pen += advance;continue;}
            const auto& bitmap = glyph->bitmap;
            const int left = pen + glyph->bitmap_left;
            const int top = y + size - glyph->bitmap_top;
            if (bitmap.pixel_mode == FT_PIXEL_MODE_GRAY) {
                for (unsigned int row = 0; row < bitmap.rows; ++row) {
                    for (unsigned int col = 0; col < bitmap.width; ++col) {
                        const int xx = left + static_cast<int>(col), yy = top + static_cast<int>(row);
                        if (xx < std::max(x,clipLeft) || xx >= right || yy < clipTop || yy >= clipBottom) continue;
                        const int pitch = bitmap.pitch;
                        const auto index = pitch >= 0 ? row * pitch + col : (bitmap.rows - 1 - row) * (-pitch) + col;
                        const unsigned int alpha = bitmap.buffer[index];
                        if (!alpha) continue;
                        const auto old = pixels[yy * stride + xx];
                        std::uint32_t blended = 0xff000000;
                        for (unsigned int shift : {0U, 8U, 16U}) {
                            const auto channel = (((color >> shift) & 255) * alpha + ((old >> shift) & 255) * (255 - alpha)) / 255;
                            blended |= channel << shift;
                        }
                        pixels[yy * stride + xx] = blended;
                    }
                }
            }
            pen += advance;
        }
        return pen;
    };
    if (measure) return layout(x, false)-x;
    const int pen = alignRight ? right - (layout(x, false) - x) : x-scroll;
    return layout(pen, true)-pen;
}

void SearchUi::coverImage(int x, int y, const Cover& cover) {
    if (!pixels || x < 0 || x + cover.width > 1280 || cover.width<=0 || cover.height<=0 ||
        cover.pixels.size()!=static_cast<std::size_t>(cover.width)*cover.height) return;
    for (int row = std::max(0,clipTop-y); row < std::min(cover.height,clipBottom-y); ++row)
        std::copy_n(cover.pixels.data() + row * cover.width, cover.width, pixels + (y + row) * stride + x);
}
