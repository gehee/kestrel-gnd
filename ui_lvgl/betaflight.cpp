#include "betaflight.hpp"
#include <cmath>
#include <cstring>
#include <fstream>
#include <stdexcept>
namespace kestrel_ui {
BetaflightAtlas::BetaflightAtlas(const std::string& path) {
    std::ifstream in(path,std::ios::binary);
    if(!in)return;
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
void BetaflightAtlas::draw(lv_layer_t* layer,const std::array<uint16_t,1060>& grid,int width,int height,lv_color_t text) const {
    if(!available())return;
    // The canvas over the whole screen, each axis by its own cell count (as
    // on the VRX Pro); glyphs baked at this screen's cell height, so 1:1.
    const double scale=double(height)/(20.0*glyph_height_);
    const uint32_t scale_q8=uint32_t(std::lround(scale*256));
    const int shadow=shadow_px(height);
    // Every shadow first, so none lies over a neighbour's glyph.
    for(int pass=0;pass<2;++pass) for(int row=0;row<20;++row) {
        const int y1=row*height/20;
        for(int col=0;col<53;) {
            if(!grid[row*53+col]){++col;continue;}
            // A run: what MspOsd::draw_region made one (a letter's single
            // space kept), from its column, the pen moving by each advance.
            double pen=double(col)*width/53.0;
            for(;col<53 && grid[row*53+col];++col) {
                const unsigned glyph=grid[row*53+col];
                if(glyph>=glyphs_.size()){pen+=double(width)/53.0;continue;}
                if(glyph!=' ') {
                    lv_draw_image_dsc_t d;lv_draw_image_dsc_init(&d);d.src=&glyphs_[glyph];
                    d.scale_x=d.scale_y=scale_q8;d.pivot={0,0};
                    d.recolor_opa=LV_OPA_COVER;d.recolor=pass?text:lv_color_black();d.opa=pass?235:140;
                    const int x=int(std::lround(pen))+(pass?0:shadow),y=y1+(pass?0:shadow);
                    lv_area_t area{x,y,x+int(glyphs_[glyph].header.w)-1,y+glyph_height_-1};lv_draw_image(layer,&d,&area);
                }
                pen+=advance_q8_[glyph]/256.0*scale;
            }
        }
    }
}
}
