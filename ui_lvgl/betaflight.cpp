#include "betaflight.hpp"
#include "argb_blend.h"
#include "asset_file.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <new>
#include <stdexcept>
namespace kestrel_ui {
BetaflightAtlas::BetaflightAtlas(const std::string& path) {
    const auto file=open_asset(path);
    if(!file)return;
    std::istream& in=*file;
    uint8_t header[16]{};
    auto word=[](const uint8_t* p){return unsigned(p[0])|unsigned(p[1])<<8|unsigned(p[2])<<16|unsigned(p[3])<<24;};
    if(!in.read(reinterpret_cast<char*>(header),16) || std::memcmp(header,"KBF2",4) || word(header+12)!=512 ||
       !((word(header+4)==36 && word(header+8)==54) || (word(header+4)==24 && word(header+8)==36)))
        throw std::runtime_error("Invalid Betaflight glyph atlas");
    glyph_width_=int(word(header+4));glyph_height_=int(word(header+8));
    std::vector<uint8_t> table(512*8);
    if(!in.read(reinterpret_cast<char*>(table.data()),table.size()))throw std::runtime_error("Truncated Betaflight glyph atlas");
    std::array<int,512> widths{};size_t total=0;
    for(int i=0;i<512;++i) {
        widths[i]=int(word(&table[i*8]));advance_q8_[i]=int(word(&table[i*8+4]));
        if(widths[i]<1 || widths[i]>4*glyph_width_)throw std::runtime_error("Invalid Betaflight glyph atlas");
        total+=size_t(widths[i])*glyph_height_;
    }
    pixels_.resize(total);
    if(!in.read(reinterpret_cast<char*>(pixels_.data()),pixels_.size()*4) || in.peek()!=std::char_traits<char>::eof())
        throw std::runtime_error("Truncated Betaflight glyph atlas");
    size_t at=0;
    for(size_t i=0;i<glyphs_.size();++i) {
        auto& g=glyphs_[i];g.header.magic=LV_IMAGE_HEADER_MAGIC;g.header.cf=LV_COLOR_FORMAT_ARGB8888;
        g.header.w=widths[i];g.header.h=glyph_height_;g.header.stride=widths[i]*4;
        g.data_size=widths[i]*glyph_height_*4;g.data=reinterpret_cast<const uint8_t*>(pixels_.data()+at);
        at+=size_t(widths[i])*glyph_height_;
    }
}
const BetaflightAtlas::Baked& BetaflightAtlas::baked(unsigned glyph,lv_color_t text,int height) {
    if(!lv_color_eq(text,baked_text_) || height!=baked_height_) {
        for(auto& b:baked_) b=Baked{};
        baked_text_=text;baked_height_=height;
    }
    auto& b=baked_[glyph];
    if(!b.pixels.empty())return b;
    // Drawn by LVGL as each glyph used to be drawn on screen, shadow then
    // glyph, but onto a clear image of its own.
    const int shadow=shadow_px(height);
    const int w=int(glyphs_[glyph].header.w);
    auto* buf=lv_draw_buf_create(w+shadow,glyph_height_+shadow,LV_COLOR_FORMAT_ARGB8888,0);
    if(!buf)throw std::bad_alloc();
    lv_draw_buf_clear(buf,nullptr);
    lv_layer_t layer{};
    layer.draw_buf=buf;layer.color_format=LV_COLOR_FORMAT_ARGB8888;
    layer.buf_area=layer._clip_area=layer.phy_clip_area={0,0,w+shadow-1,glyph_height_+shadow-1};
    const uint32_t scale_q8=uint32_t(std::lround(double(height)/(20.0*glyph_height_)*256));
    for(int pass=0;pass<2;++pass) {
        lv_draw_image_dsc_t d;lv_draw_image_dsc_init(&d);d.src=&glyphs_[glyph];
        d.scale_x=d.scale_y=scale_q8;d.pivot={0,0};
        d.recolor_opa=LV_OPA_COVER;d.recolor=pass?text:lv_color_black();d.opa=pass?235:140;
        const int at=pass?0:shadow;
        lv_area_t area{at,at,at+w-1,at+glyph_height_-1};lv_draw_image(&layer,&d,&area);
    }
    while(layer.draw_task_head) {
        lv_draw_dispatch_wait_for_request();
        if(!lv_draw_dispatch_layer(nullptr,&layer)) {lv_draw_wait_for_finish();lv_draw_dispatch_request();}
    }
    b.w=w+shadow;b.h=glyph_height_+shadow;b.pixels.resize(size_t(b.w)*b.h);
    for(int y=0;y<b.h;++y) std::memcpy(&b.pixels[size_t(y)*b.w],buf->data+size_t(y)*buf->header.stride,size_t(b.w)*4);
    lv_draw_buf_destroy(buf);
    return b;
}
BetaflightOsd::BetaflightOsd(const std::string& atlas,int width,int height) : atlas_(atlas),width_(width),height_(height) {}
BetaflightOsd::Row BetaflightOsd::place(const Grid& grid,int row) const {
    // The canvas over the whole screen, each axis by its own cell count (as
    // on the VRX Pro); glyphs baked at this screen's cell height, so 1:1.
    const double scale=double(height_)/(20.0*atlas_.glyph_height());
    const int shadow=BetaflightAtlas::shadow_px(height_);
    Row at{};
    for(int col=0;col<53;) {
        if(!grid[row*53+col]){++col;continue;}
        // A run: what MspOsd::draw_region made one (a letter's single
        // space kept), from its column, the pen moving by each advance.
        double pen=double(col)*width_/53.0;
        for(;col<53 && grid[row*53+col];++col) {
            const unsigned glyph=grid[row*53+col];
            if(glyph>=512){pen+=double(width_)/53.0;continue;}
            at[col].x=int(std::lround(pen));
            if(glyph!=' ')at[col].x2=at[col].x+atlas_.width(glyph)+shadow-1;
            pen+=atlas_.advance(glyph,scale);
        }
    }
    return at;
}
void BetaflightOsd::paint(int row,const Grid& grid,const Row& at,int x1,int x2) {
    auto& band=bands_[row];
    const int stride=band.x2-band.x1+1,h=band_height();
    for(int y=0;y<h;++y) std::fill_n(&band.pixels[size_t(y)*stride+(x1-band.x1)],x2-x1+1,0u);
    // Left to right, each glyph over its neighbours' shadows, as before.
    for(int col=0;col<53;++col) {
        const auto& p=at[col];
        if(p.x2<p.x || p.x2<x1 || p.x>x2)continue;
        const auto& g=atlas_.baked(grid[row*53+col],text_,height_);
        const int from=std::max(x1,p.x),to=std::min(x2,p.x+g.w-1);
        for(int y=0;y<std::min(h,g.h);++y) {
            uint32_t* d=&band.pixels[size_t(y)*stride+(from-band.x1)];
            const uint32_t* s=&g.pixels[size_t(y)*g.w+(from-p.x)];
            for(int k=0;k<=to-from;++k) d[k]=kestrel_argb_mix(s[k],d[k]);
        }
    }
}
void BetaflightOsd::invalidate(lv_obj_t* object,int row,int x1,int x2) const {
    lv_area_t area{std::max(0,x1),top(row),std::min(width_-1,x2),std::min(height_-1,top(row)+band_height()-1)};
    if(area.x1<=area.x2 && area.y1<=area.y2) lv_obj_invalidate_area(object,&area);
}
void BetaflightOsd::update(lv_obj_t* object,const Grid& grid,bool visible,lv_color_t text) {
    if(!available())return;
    static const Grid none{};
    const Grid& next=visible?grid:none;
    const bool recolour=!lv_color_eq(text,text_);
    text_=text;visible_=visible;
    if(!recolour && next==grid_)return;
    for(int row=0;row<20;++row) {
        auto& band=bands_[row];
        const auto old=place(grid_,row),now=place(next,row);
        // The cells whose pixels change: another glyph, or the same moved
        // along by a letter before it in its run (or all, in a new colour).
        std::vector<std::pair<int,int>> dirty;
        int x1=width_,x2=-1;
        for(int col=0;col<53;++col) {
            const int i=row*53+col;
            if(now[col].x2>=now[col].x){x1=std::min(x1,now[col].x);x2=std::max(x2,now[col].x2);}
            if(!recolour && grid_[i]==next[i] && old[col].x==now[col].x)continue;
            for(const auto& p:{old[col],now[col]}) if(p.x2>=p.x) dirty.push_back({p.x,p.x2});
        }
        if(dirty.empty())continue;
        if(x2<x1 || band.pixels.empty() || x1<band.x1 || x2>band.x2) {
            // Empty now, or wider than its band: the row's band made anew.
            for(const auto& s:band.spans) invalidate(object,row,s.x1,s.x2);
            if(!band.pixels.empty())lv_image_cache_drop(&band.image);
            band=Band{};
            if(x2<x1)continue;
            band.x1=x1;band.x2=x2;band.pixels.assign(size_t(x2-x1+1)*band_height(),0u);
            auto& image=band.image;image.header.magic=LV_IMAGE_HEADER_MAGIC;image.header.cf=LV_COLOR_FORMAT_ARGB8888;
            image.header.w=x2-x1+1;image.header.h=band_height();image.header.stride=(x2-x1+1)*4;
            image.data_size=band.pixels.size()*4;image.data=reinterpret_cast<const uint8_t*>(band.pixels.data());
            dirty.clear();
            for(const auto& p:now) if(p.x2>=p.x) dirty.push_back({p.x,p.x2});
        }
        // Each changed stretch cleared and drawn again, and repainted.
        std::sort(dirty.begin(),dirty.end());
        std::vector<std::pair<int,int>> merged;
        for(const auto& d:dirty) {
            if(!merged.empty() && d.first<=merged.back().second+1) merged.back().second=std::max(merged.back().second,d.second);
            else merged.push_back(d);
        }
        for(const auto& [a,b]:merged) {paint(row,next,now,a,b);invalidate(object,row,a,b);}
        // Where the screen takes it from: the glyphs' extents, merged.
        band.spans.clear();
        std::vector<std::pair<int,int>> spans;
        for(const auto& p:now) if(p.x2>=p.x) spans.push_back({p.x,p.x2});
        std::sort(spans.begin(),spans.end());
        for(const auto& [a,b]:spans) {
            if(!band.spans.empty() && a<=band.spans.back().x2+1) band.spans.back().x2=std::max(band.spans.back().x2,int32_t(b));
            else band.spans.push_back({a,0,b,0});
        }
        lv_image_cache_drop(&band.image);
    }
    grid_=next;
}
void BetaflightOsd::draw(lv_layer_t* layer) const {
    if(!visible_)return;
    // A row's band over the one above, as its glyphs lie over that row's
    // shadows; each band only where it has glyphs.
    const lv_area_t clip=layer->_clip_area;
    for(int row=0;row<20;++row) {
        const auto& band=bands_[row];
        if(band.pixels.empty())continue;
        lv_draw_image_dsc_t d;lv_draw_image_dsc_init(&d);d.src=&band.image;
        const lv_area_t area{band.x1,top(row),band.x2,top(row)+band_height()-1};
        for(const auto& s:band.spans) {
            const lv_area_t box{std::max(s.x1,clip.x1),std::max(area.y1,clip.y1),std::min(s.x2,clip.x2),std::min(area.y2,clip.y2)};
            if(box.x1>box.x2 || box.y1>box.y2)continue;
            layer->_clip_area=box;lv_draw_image(layer,&d,&area);
        }
    }
    layer->_clip_area=clip;
}
}
