// Replay the README example with the exact model produced by tools/Train.ps1.
// The reference frame exposes intermediate gates hidden by the fast runtime.
// All adaptation below is in memory. No user input or personal file is read.
#include <baizhi/session.hpp>
#include "intelligence.hpp"
#include <cmath>
#include <cstdio>

int main() {
    using namespace baizhi;
    BzGru model{};
    for(int gate=0;gate<3;gate++) for(int i=0;i<BZ_D;i++) for(int j=0;j<BZ_W;j++)
        model.w[gate][i][j]=bz_value(language::gates[gate][i][j]);
    float h[BZ_D]{};
    for(wchar_t unit:std::wstring_view(L"开会。")) {
        const unsigned row=bz_symbol(unit);
        float x[BZ_D];
        for(int i=0;i<BZ_D;i++) x[i]=bz_value(language::inputs[row][i]);
        BzFrame frame{};
        bz_forward(&model,x,h,&frame);
        std::printf("U+%04X row=%u x0=%.6f prev0=%.6f z0=%.6f r0=%.6f n0=%.6f h0=%.6f\n",
                    unsigned(unit),row,x[0],h[0],frame.z[0],frame.r[0],frame.n[0],frame.h[0]);
        std::printf("mix %.7f + %.7f\n",frame.z[0]*h[0],(1.f-frame.z[0])*frame.n[0]);
        language::advance(h,unit);
        std::printf("state");
        for(int i=0;i<BZ_D;++i) {
            if(!(std::abs(h[i]-frame.h[i])<1.e-5f)) return 1;
            std::printf(" %.7f",h[i]);
        }
        std::puts("");
    }
    for(wchar_t target:std::wstring_view(L"记监")) {
        const unsigned row=bz_symbol(target);
        const auto& weights=language::targets[row];
        const float dot=bz_project(h,weights);
        std::printf("target U+%04X row=%u w0=%.6f h0*w0=%.6f dot=%.7f context=%.7f\n",
                    unsigned(target),row,bz_value(weights[0]),h[0]*bz_value(weights[0]),dot,.26f*dot);
        if(target==L'记') std::printf("offer %.7f\n",12.f+.3f*2+.55f*std::clamp(.26f*dot,-6.f,6.f));
    }
    std::fill_n(h,BZ_D,0.f);
    for(auto c:std::wstring_view(L"设计方案。")) language::advance(h,c);
    int16_t user[3][BZ_D]{};
    float scores[3]{};
    for(int step=0;step<=5;++step) {
        std::printf("feedback %d",step);
        for(int k=0;k<3;k++) {
            auto prior=.26f*bz_project(h,language::targets[bz_symbol(L"想像项"[k])]);
            scores[k]=std::clamp(prior+bz_personal(user[k],h),-6.f,6.f);
            std::printf(" %.7f",scores[k]);
        }
        const float delta=scores[2]-scores[0],rate=.7f*bz_sigmoid(-delta);
        std::printf(" delta=%.7f rate=%.9f\n",delta,rate);
        bz_adapt(user[0],h,-rate);
        bz_adapt(user[2],h,rate);
    }
}
