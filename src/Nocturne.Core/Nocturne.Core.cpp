// 共享渲染核心：桌面后台与设置预览的唯一像素实现入口。
// 算法本体在渲染器头文件（vignette_pixels.h / vignette_curve.h）——后台直接
// 包含头文件静态编译，本文件只是把同一份实现导出为 C ABI 供 UI 通过
// P/Invoke 调用。任何算法改动必须先改渲染器头文件，而不是这里。
#include "../Nocturne.Renderer/vignette_pixels.h"

extern "C" {

struct CoreVignetteParams {
    double opacity, radius, feather, shape, cx, cy;
    int curve, tint, customTint, darkenIcons;
    unsigned char customR, customG, customB;
};

// 桌面暗角位图（预乘 BGRA）；渲染器的 Params 以字段兼容该结构。
__declspec(dllexport) void core_vignette_fill(unsigned int* pixels,int width,int height,const CoreVignetteParams* params) {
    if(!pixels||!params||width<1||height<1) return;
    vignette_pixels::Fill(pixels,width,height,*params);
}

// 预览合成：源壁纸 ⊕ 暗角（图标保护门控与桌面路径同源）。
// 返回 0 成功；参数非法返回 -1。模糊预览仍由 UI 的 PreviewBlur 负责。
__declspec(dllexport) int core_compose(const unsigned char* source,const unsigned char* icons,
    int width,int height,const CoreVignetteParams* params,unsigned char* destination) {
    if(!source||!icons||!params||!destination||width<1||height<1) return -1;
    std::vector<double> columns(width);
    for(int x=0;x<width;++x) {
        double dx=((x+.5)/width-params->cx)*2/params->shape;
        columns[x]=dx*dx;
    }
    const unsigned char red=params->customTint?params->customR:params->tint==1?14:params->tint==2?27:0;
    const unsigned char green=params->customTint?params->customG:params->tint==1?22:params->tint==2?18:0;
    const unsigned char blue=params->customTint?params->customB:params->tint==1?40:params->tint==2?16:0;
    for(int y=0;y<height;++y) {
        double dy=((y+.5)/height-params->cy)*2;
        double vertical=dy*dy;
        for(int x=0;x<width;++x) {
            double t=std::clamp((std::sqrt(columns[x]+vertical)-params->radius)/params->feather,0.0,1.0);
            double a=params->opacity*vignette_curve::Factor(static_cast<vignette_curve::Curve>(params->curve),t);
            if(icons[static_cast<size_t>(y)*width+x]!=0&&!params->darkenIcons) a=0;
            size_t i=(static_cast<size_t>(y)*width+x)*4;
            destination[i]=static_cast<unsigned char>(source[i]*(1-a)+blue*a);
            destination[i+1]=static_cast<unsigned char>(source[i+1]*(1-a)+green*a);
            destination[i+2]=static_cast<unsigned char>(source[i+2]*(1-a)+red*a);
            destination[i+3]=255;
        }
    }
    return 0;
}

}
