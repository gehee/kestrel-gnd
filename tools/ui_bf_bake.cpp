// Build-host rasterization of Betaflight's cells as every receiver draws them
// (BetaflightGlyphs::measure_cell / draw_cell), at an AR9311 screen's cell
// size, with their widths and advances. The AR9311 has no rasterizer.
//
// KBF2: "KBF2", cell w, cell h, count (512), then count x {image width,
// advance x 256}, then each image (width x h straight ARGB) in turn.
#include "msp/betaflight_glyphs.hpp"
#include <fontconfig/fontconfig.h>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <vector>
static void word(std::ostream& out,uint32_t v) {char b[]={char(v),char(v>>8),char(v>>16),char(v>>24)};out.write(b,4);}
int main(int argc,char** argv) {
 try {
    if(argc!=3 && argc!=4) throw std::runtime_error("usage: ui-bf-bake FONT OUTPUT [720|1080]");
    // The HUD's face by name, as on the VRX Pro, from the file given.
    if(!FcConfigAppFontAddFile(FcConfigGetCurrent(),reinterpret_cast<const FcChar8*>(argv[1])))
        throw std::runtime_error("Cannot read source font");
    const int height=argc==4?std::stoi(argv[3]):1080;
    if(height!=720 && height!=1080)throw std::runtime_error("Unsupported glyph profile");
    const int w=36*height/1080,h=54*height/1080;
    constexpr int count=512;
    std::vector<BetaflightGlyphs::Cell> cells(count);
    for(int glyph=0;glyph<count;++glyph) cells[glyph]=BetaflightGlyphs::measure_cell(glyph,w,h);
    std::ofstream out(argv[2],std::ios::binary);out.write("KBF2",4);word(out,w);word(out,h);word(out,count);
    for(const auto& c:cells){word(out,uint32_t(c.width));word(out,uint32_t(std::lround(c.advance*256)));}
    for(int glyph=0;glyph<count;++glyph) {
        const int cw=cells[glyph].width;
        auto* surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,cw,h);auto* cr=cairo_create(surface);
        BetaflightGlyphs::draw_cell(cr,glyph,w,h);
        cairo_surface_flush(surface);const auto* pixels=reinterpret_cast<const uint32_t*>(cairo_image_surface_get_data(surface));
        const int stride=cairo_image_surface_get_stride(surface)/4;
        // White ink, its coverage in alpha: the AR9311 draws its shadow and
        // colour from it as the VRX Pro does (BetaflightAtlas::draw).
        for(int y=0;y<h;++y) for(int x=0;x<cw;++x) {
            const uint32_t alpha=pixels[y*stride+x]>>24;
            word(out,alpha?alpha<<24|0xffffffu:0u);
        }
        cairo_destroy(cr);cairo_surface_destroy(surface);
    }
    if(!out)throw std::runtime_error("Writing glyph atlas failed");return 0;
 } catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}
}
