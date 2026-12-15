// Small vector glyph rasterized into a Win32 ICO during the build.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <windows.h>
#include "../win/ui/brand.hpp"

#pragma pack(push,1)
struct IconEntry {
    uint8_t width,height,colors,reserved;
    uint16_t planes,depth;
    uint32_t size,offset;
};
#pragma pack(pop)

bool rounded(double x, double y, double w, double h, double r) {
    double dx = std::max(0.,std::abs(x)-w+r);
    double dy = std::max(0.,std::abs(y)-h+r);
    return dx*dx+dy*dy <= r*r;
}
bool letterA(double x, double y) {
    // Rounded strokes stay legible at 16 pixels and fractional taskbar DPI.
    x = std::abs(x);
    const double t = std::clamp(((x-.012)*.24 + (y+.30)*.60) / (.24*.24+.60*.60),0.,1.);
    const double dx=x-.012-.24*t, dy=y+.30-.60*t;
    return dx*dx+dy*dy < .054*.054 || rounded(x,y-.105,.18,.049,.024);
}

enum class Artwork { chinese, english, brand };
template<size_t N>
int writeIcon(const char* path, Artwork art, const std::array<unsigned,N>& sizes) {
    FILE* f = std::fopen(path,"wb");
    if (!f) return 1;
    const bool english = art == Artwork::english;
    uint16_t dir[3]{0,1,static_cast<uint16_t>(sizes.size())};
    std::fwrite(dir,sizeof dir,1,f);
    uint32_t offset = sizeof dir + sizes.size()*sizeof(IconEntry);
    for (auto n : sizes) {
        auto bytes = 40u+4*n*n+((n+31)/32)*4*n;
        IconEntry e{uint8_t(n),uint8_t(n),0,0,1,32,bytes,offset};
        std::fwrite(&e,sizeof e,1,f);
        offset += bytes;
    }
    for (auto n : sizes) {
        BITMAPINFOHEADER h{};
        h.biSize = sizeof h; h.biWidth=n; h.biHeight=n*2;
        h.biPlanes=1; h.biBitCount=32;
        std::fwrite(&h,sizeof h,1,f);
        // The monochrome transparency mask is stored bottom-up in DWORD-aligned rows.
        std::array<unsigned char,8192> mask{};
        const auto stride = ((n+31)/32)*4;
        for (unsigned row=0; row<n; ++row) for (unsigned col=0; col<n; ++col) {
            if (art == Artwork::brand) {
                const auto pixel = baizhi::brand::pixel((col+.5f)/n,1.f-(row+.5f)/n,1.f/n,8);
                if (!(pixel>>24)) mask[row*stride+col/8] |= 0x80u>>(col%8);
                std::fwrite(&pixel,4,1,f);
                continue;
            }
            int alpha=0, ink=0;
            for (int i=0; i<8; ++i) for (int j=0; j<8; ++j) {
                double x = (col+(i+0.5)/8)/n-0.5;
                double y = 0.5-(row+(j+0.5)/8)/n;
                if (!rounded(x,y,.49,.49,.218)) continue;
                ++alpha;
                bool chinese = (rounded(x,y+.027,.305,.197,.066) && !rounded(x,y+.027,.232,.124,.02)) ||
                               rounded(x,y,.039,.333,.039);
                if (english ? letterA(x,y) : chinese) ++ink;
            }
            auto channel = [&](int level) -> uint32_t {
                return alpha ? (255*ink + level*(alpha-ink))/alpha : 0;
            };
            uint32_t pixel = ((alpha*255+32)/64u << 24) |
                (channel(english ? 43 + 40*row/n : 12 + 24*row/n) << 16) |
                (channel(english ? 55 + 44*row/n : 90 + 56*row/n) << 8) |
                channel(english ? 80 + 45*row/n : 229 + 23*row/n);
            std::fwrite(&pixel,4,1,f);
        }
        std::fwrite(mask.data(),stride*n,1,f);
    }
    return std::fclose(f);
}

int main() {
    constexpr std::array<unsigned,5> modes{16,20,24,32,64};
    constexpr std::array<unsigned,9> sizes{16,20,24,32,40,48,64,128,256};
    return writeIcon("build/baizhi.ico",Artwork::brand,sizes) ||
           writeIcon("build/chinese.ico",Artwork::chinese,modes) ||
           writeIcon("build/english.ico",Artwork::english,modes);
}
