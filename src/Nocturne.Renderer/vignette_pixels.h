#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include "vignette_curve.h"

namespace vignette_pixels {
namespace detail {
// 曲线在循环外选定并特化：热路径每次迭代只有一次乘法链，不留下逐像素分支。
template<class Parameters, class Factor>
void FillWith(uint32_t* pixels,int width,int height,const Parameters& p,Factor factor) {
    std::vector<double> columns(width);
    for(int x=0;x<width;++x) {
        double dx=((x+.5)/width-p.cx)*2/p.shape;
        columns[x]=dx*dx;
    }
    const unsigned char red=p.customTint?p.customR:p.tint==1?14:p.tint==2?27:0;
    const unsigned char green=p.customTint?p.customG:p.tint==1?22:p.tint==2?18:0;
    const unsigned char blue=p.customTint?p.customB:p.tint==1?40:p.tint==2?16:0;
    for(int y=0;y<height;++y) {
        double dy=((y+.5)/height-p.cy)*2;
        double vertical=dy*dy;
        for(int x=0;x<width;++x) {
            double t=std::clamp((std::sqrt(columns[x]+vertical)-p.radius)/p.feather,0.0,1.0);
            double a=p.opacity*factor(t);
            uint32_t alpha=static_cast<unsigned char>(std::lround(255*a));
            if(!p.customTint&&p.tint==0) *pixels++=alpha<<24;
            else {
                uint32_t b=static_cast<unsigned char>(std::lround(blue*a));
                uint32_t g=static_cast<unsigned char>(std::lround(green*a));
                uint32_t r=static_cast<unsigned char>(std::lround(red*a));
                *pixels++=b|(g<<8)|(r<<16)|(alpha<<24);
            }
        }
    }
}
}

// Temporary O(width) scratch only. Preserve the original double expressions,
// smoothstep, rounding and premultiplied BGRA; no reduced-resolution mask.
template<class Parameters>
void Fill(uint32_t* pixels,int width,int height,const Parameters& p) {
    if(!pixels||width<1||height<1) return;
    const double gaussianDenominator=1-std::exp(-vignette_curve::kK);
    const double exponentialDenominator=std::exp(vignette_curve::kK)-1;
    switch(p.curve) {
    case vignette_curve::Linear:
        detail::FillWith(pixels,width,height,p,[](double t){return t;}); break;
    case vignette_curve::Cosine:
        detail::FillWith(pixels,width,height,p,[](double t){return (1-std::cos(3.14159265358979323846*t))/2;}); break;
    case vignette_curve::Gaussian:
        detail::FillWith(pixels,width,height,p,[gaussianDenominator](double t){return (1-std::exp(-vignette_curve::kK*t*t))/gaussianDenominator;}); break;
    case vignette_curve::Exponential:
        detail::FillWith(pixels,width,height,p,[exponentialDenominator](double t){return (std::exp(vignette_curve::kK*t)-1)/exponentialDenominator;}); break;
    default:
        detail::FillWith(pixels,width,height,p,[](double t){return t*t*(3-2*t);}); break;
    }
}
}
