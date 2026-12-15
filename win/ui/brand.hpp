#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

// Same artwork at every DPI, from the floating handle to the installer icon.
namespace baizhi::brand {
using Color = std::uint32_t;
struct Point { float x, y; };

inline float edge(Point a, Point b, Point p) {
    return (b.x-a.x)*(p.y-a.y) - (b.y-a.y)*(p.x-a.x);
}
inline bool triangle(Point a, Point b, Point c, Point p) {
    return edge(a,b,p)>=0 && edge(b,c,p)>=0 && edge(c,a,p)>=0;
}
inline Color blend(Color a, Color b, float amount) {
    const auto t = static_cast<unsigned>(std::clamp(amount,0.f,1.f)*256.f);
    auto part = [&](Color mask) {
        return (((a & mask)*(256-t) + (b & mask)*t) >> 8) & mask;
    };
    return 0xff000000u | part(0xff00ff) | part(0x00ff00);
}
inline Color sample(Point p) {
    const float dx = std::max(0.f, std::abs(p.x-.5f)-.258f);
    const float dy = std::max(0.f, std::abs(p.y-.5f)-.258f);
    if (dx*dx+dy*dy > .232f*.232f) return 0;

    constexpr Point nose{.841f,.160f}, left{.110f,.442f}, fold{.348f,.548f};
    constexpr Point tail{.409f,.793f}, ridge{.458f,.597f}, right{.676f,.827f};
    if (triangle(nose,fold,left,p)) return 0xffffffff;
    if (triangle(nose,right,ridge,p))
        return blend(0xffffff,0xe2f0ff,(p.y-.42f)*2.5f);
    if (triangle(nose,tail,fold,p))
        return blend(0xc5e6ff,0x79baff,(p.y-.28f)*1.9f);
    if (triangle(tail,ridge,{.56f,.681f},p)) return 0xff5293ed;
    const float t = .35f*p.x+.65f*p.y;
    return t<.5f ? blend(0x359aff,0x125efa,t*2) : blend(0x125efa,0x1a38cc,t*2-1);
}

// Pixel centre and width in unit-square coordinates. Straight-alpha ARGB.
inline Color pixel(float x, float y, float width, unsigned samples) {
    unsigned r=0, g=0, b=0, n=0;
    for (unsigned j=0;j<samples;++j) for (unsigned i=0;i<samples;++i) {
        const auto color = sample({x+((i+.5f)/samples-.5f)*width,
                                   y+((j+.5f)/samples-.5f)*width});
        if (!color) continue;
        r += (color>>16)&255;
        g += (color>>8)&255;
        b += color&255;
        ++n;
    }
    if (!n) return 0;
    const auto count = samples*samples;
    return ((n*255+count/2)/count << 24) | ((r/n)<<16) | ((g/n)<<8) | (b/n);
}
} // namespace baizhi::brand
