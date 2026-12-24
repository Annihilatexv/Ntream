#include "filename_layout.hpp"
#include "ui.hpp"
#include "theme.hpp"
#include "icons.hpp"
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
    pixels = static_cast<std::uint32_t*>(framebufferBegin(&framebuffer, &stride));
    stride /= sizeof(std::uint32_t);
    resetClip();
}
void SearchUi::clipVertical(int top,int bottom) { clipTop=std::clamp(top,0,720); clipBottom=std::clamp(bottom,clipTop,720); }
void SearchUi::resetClip() { clipTop=0; clipBottom=720; }
void SearchUi::end() { framebufferEnd(&framebuffer); pixels = nullptr; }
void SearchUi::rect(int x, int y, int width, int height, std::uint32_t color) {
    if (!pixels) return;
    for (int row = std::max(clipTop, y); row < std::min(clipBottom, y + height); ++row)
        for (int col = std::max(0, x); col < std::min(1280, x + width); ++col)
            pixels[row * stride + col] = color;
}
void SearchUi::blendRect(int x, int y, int width, int height, std::uint32_t color, unsigned int alpha) {
    if (!pixels || alpha == 0) return;
    if (alpha >= 255) { rect(x,y,width,height,color); return; }
    const unsigned int inv=255-alpha;
    for (int row = std::max(clipTop, y); row < std::min(clipBottom, y + height); ++row) {
        auto* line = pixels + row*stride;
        for (int col = std::max(0, x); col < std::min(1280, x + width); ++col) {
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
        for (int col = std::max(0, x); col < std::min(1280, x + width); ++col) {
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
    const int bw=160, bh=90; // downsampled blur buffer, upscaled to fill
    const std::string key=cover.url+":"+std::to_string(cover.width)+"x"+std::to_string(cover.height);
    if (blurCacheKey != key || blurCache.size() != static_cast<std::size_t>(bw)*bh) {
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
        blurCache=std::move(small);blurCacheKey=key;
    }
    for (int row = std::max(clipTop, y); row < std::min(clipBottom, y + height); ++row) {
        const int sy=(row-y)*bh/height;
        auto* line = pixels + row*stride;
        for (int col = std::max(0, x); col < std::min(1280, x + width); ++col) {
            const int sx=(col-x)*bw/width;
            line[col]=blurCache[sy*bw+sx];
        }
    }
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
        for (int col = std::max(0, x); col < std::min(1280, x + width); ++col) {
            const int sx = (col-x)*cover.width/width;
            pixels[row*stride+col] = cover.pixels[sy*cover.width+sx];
        }
    }
}

void SearchUi::fileIcon(int x, int y, int kind, bool focused) {
    if(kind==0){
        const auto gold=RGBA8_MAXALPHA(224,184,93);
        rect(x+1,y+3,10,4,gold);
        rect(x,y+6,22,15,gold);
        rect(x+2,y+8,18,11,RGBA8_MAXALPHA(244,206,116));
    }else if(kind==1){
        const auto body=RGBA8_MAXALPHA(85,217,179);
        rect(x+2,y+1,18,21,body);
        rect(x+5,y+3,12,10,RGBA8_MAXALPHA(22,52,54));
        rect(x+4,y+16,14,3,RGBA8_MAXALPHA(214,246,238));
    }else if(kind==2){
        rect(x+2,y+3,18,18,RGBA8_MAXALPHA(102,176,255));
        rect(x+5,y+6,12,12,ntream::theme::backdrop);
    }else{
        const auto paper=RGBA8_MAXALPHA(128,148,178);
        rect(x+3,y+1,14,22,paper);
        rect(x+5,y+5,10,2,ntream::theme::backdrop);
        rect(x+5,y+10,10,2,ntream::theme::backdrop);
        rect(x+5,y+15,7,2,ntream::theme::backdrop);
    }
}

void SearchUi::checkBox(int x, int y, int size, bool checked, std::uint32_t accent) {
    if(!checked)return;
    rect(x,y,size,size,accent);
    const auto ink=ntream::theme::mode==ntream::theme::Mode::Dark ?
        RGBA8_MAXALPHA(12,26,30) : RGBA8_MAXALPHA(255,255,255);
    rect(x+3,y+size/2-1,3,2,ink);
    rect(x+4,y+size/2+1,3,3,ink);
    rect(x+6,y+size/2,3,3,ink);
    rect(x+8,y+size/2-2,3,3,ink);
    rect(x+10,y+size/2-4,3,3,ink);
    rect(x+11,y+size/2-5,3,3,ink);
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

void SearchUi::themedIcon(int x, int y, int kind, std::uint32_t color) {
    if(!pixels)return;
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
        default: data=ntream::icons::star; break;
    }
    const int S=ntream::icons::Size;
    // icons.hpp stores one hex digit (4-bit alpha) per pixel: 24 rows x 24 chars
    // concatenated into a single string literal. No two-pixel packing.
    auto alphaAt=[&](int px,int py)->unsigned int{
        const char c=data[py*S+px];
        const int v=(c>='0'&&c<='9')?c-'0':(c>='a'&&c<='f')?c-'a'+10:0;
        return static_cast<unsigned int>(v*17);
    };
    for(int row=std::max(clipTop,y);row<std::min(clipBottom,y+S);++row){
        const int sy=row-y;
        auto* line=pixels+row*stride;
        for(int col=std::max(0,x);col<std::min(1280,x+S);++col){
            const unsigned int a=alphaAt(col-x,sy);
            if(!a)continue;
            const auto old=line[col];
            const unsigned int inv=255-a;
            std::uint32_t out=0xff000000u;
            for(unsigned int sh:{0U,8U,16U})
                out|=((((color>>sh)&255u)*a+((old>>sh)&255u)*inv)/255u)<<sh;
            line[col]=out;
        }
    }
}

void SearchUi::iosIcon(int x, int y, int size, int kind, std::uint32_t color) {
    // Apple HIG / SF Symbols style: 24x24 grid, uniform 2px stroke, optical padding.
    // Every glyph is drawn from primitives (no background-colored cutouts, no font glyphs).
    const int s=size;
    const int cx=s/2, cy=s/2;
    auto strokeCircle=[&](int px,int py,int radius,int weight){
        for(int row=-radius-1;row<=radius+1;++row)for(int col=-radius-1;col<=radius+1;++col){
            const int d=col*col+row*row;
            const int lo=(radius-weight)*(radius-weight), hi=(radius+1)*(radius+1);
            if(d>=lo && d<=hi) rect(x+px+col,y+py+row,1,1,color);
        }
    };
    if(kind==4){ // moon.crescent: true pixel cancellation, works on glass backgrounds
        const int R=s/2-3, r=R-2, ox=R/2+2, oy=-R/3;
        for(int row=-R-1;row<=R+1;++row)for(int col=-R-1;col<=R+1;++col){
            const int d1=col*col+row*row, d2=(col-ox)*(col-ox)+(row-oy)*(row-oy);
            if(d1<=R*R && d2>r*r) rect(x+cx+col,y+cy+row,1,1,color);
        }
        // small star accent
        rect(x+s-5,y+4,2,2,color);rect(x+s-6,y+5,4,1,color);rect(x+s-4,y+3,1,4,color);
    }else if(kind==5){ // sun.max with 8 round rays
        strokeCircle(cx,cy,4,2);
        for(int i=0;i<8;++i){
            const double ang=i*3.14159265/4;
            const int rx=cx+int(std::cos(ang)*(s/2-2)), ry=cy+int(std::sin(ang)*(s/2-2));
            rect(x+rx-1,y+ry-1,2,2,color);
        }
    }else if(kind==1){ // magnifyingglass
        strokeCircle(cx-2,cy-2,5,2);
        for(int k=0;k<6;++k) rect(x+cx+2+k,y+cy+2+k,2,2,color);
    }else if(kind==2){ // folder
        rect(x+2,y+5,8,2,color);
        roundRect(x+2,y+7,s-4,s-10,3,color);
    }else if(kind==3){ // square.and.arrow.down (optically centered)
        rect(x+cx-1,y+3,2,9,color);
        triangleDown(x+cx-4,y+10,8,color);
        roundRect(x+3,y+s-6,s-6,3,2,color);
    }else if(kind==6){ // gearshape
        strokeCircle(cx,cy,4,2);
        for(int i=0;i<8;++i){
            const double a=i*3.14159265/4;
            rect(x+cx+int(std::cos(a)*7)-1,y+cy+int(std::sin(a)*7)-1,2,2,color);
        }
    }else if(kind==7){ // checkmark
        rect(x+3,y+cy,3,2,color);rect(x+5,y+cy+2,3,2,color);
        rect(x+7,y+cy-1,3,2,color);rect(x+9,y+cy-3,3,2,color);
        rect(x+11,y+cy-5,3,2,color);rect(x+13,y+cy-7,3,2,color);
    }else if(kind==8){ // xmark
        for(int k=0;k<9;++k){rect(x+5+k,y+5+k,2,2,color);rect(x+13-k,y+5+k,2,2,color);}
    }else{ // 0 gamecontroller
        roundRect(x+2,y+6,s-4,12,5,color);
        rect(x+6,y+cy-1,5,2,ntream::theme::card);
        rect(x+8,y+cy-3,2,6,ntream::theme::card);
        rect(x+s-8,y+cy-2,2,2,ntream::theme::card);
        rect(x+s-5,y+cy,2,2,ntream::theme::card);
    }
}

int SearchUi::layoutText(int x, int y, std::string_view value, int size, std::uint32_t color,
                         int maxWidth, bool alignRight, bool measure, int scroll) {
    if (fonts.empty() || (!measure && (!pixels || y+size+8<clipTop || y>=clipBottom))) return 0;
    for (auto face : fonts) FT_Set_Pixel_Sizes(face, 0, size);
    const int right = measure ? 1000000 : std::min(1280, x + maxWidth);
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
            for (auto face : fonts) if (FT_Get_Char_Index(face, cp)) { selected = face; break; }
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
                        if (xx < x || xx >= right || yy < clipTop || yy >= clipBottom) continue;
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
