// 性能档推荐与映射的纯逻辑测试；探测与 ini 集成见 SaturationStateTests。
#include "../src/Nocturne.Renderer/capabilities.h"

int main() {
    using capabilities::Info;
    using capabilities::Tier;
    using capabilities::Recommend;
    Info base;
    base.composition=true;
    base.transparency=true;
    base.monitors=1;
    base.refreshHz=60;
    base.pixels=4000000;
    if(Recommend(base)!=Tier::Quality) return 1;
    auto tweak=[](Info info,auto mutate) { mutate(info); return Recommend(info); };
    if(tweak(base,[](Info& i){i.composition=false;})!=Tier::Quiet) return 1;
    if(tweak(base,[](Info& i){i.transparency=false;})!=Tier::Quiet) return 1;
    if(tweak(base,[](Info& i){i.monitors=3;})!=Tier::Quiet) return 1;
    if(tweak(base,[](Info& i){i.pixels=13000000;})!=Tier::Quiet) return 1;
    if(tweak(base,[](Info& i){i.refreshHz=24;})!=Tier::Quiet) return 1;
    if(tweak(base,[](Info& i){i.monitors=2;})!=Tier::Balanced) return 1;
    if(tweak(base,[](Info& i){i.mixedDpi=true;})!=Tier::Balanced) return 1;
    if(tweak(base,[](Info& i){i.pixels=8000000;})!=Tier::Balanced) return 1;
    if(tweak(base,[](Info& i){i.refreshHz=120;i.pixels=3000000;})!=Tier::Quality) return 1;
    if(capabilities::TierRate(Tier::Quiet)!=15||capabilities::TierRate(Tier::Balanced)!=30
        ||capabilities::TierRate(Tier::Quality)!=60) return 1;
    if(capabilities::IsExplicitTier(-1)||!capabilities::IsExplicitTier(0)
        ||!capabilities::IsExplicitTier(2)||capabilities::IsExplicitTier(3)) return 1;
    return 0;
}
