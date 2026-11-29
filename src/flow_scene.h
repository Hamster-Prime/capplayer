// Pair veto for frame generation only. The render loop calls this once per
// candidate *real* pair, never for duplicates, synthetic frames or passthrough.
#pragma once
#include <algorithm>
#include <cstdlib>
#include <cstdint>
#include <cstddef>

namespace cap::detail {
inline bool sceneCutBgrx(const uint8_t* a,const uint8_t* b,int width,int height){
    if(!a||!b||width<=0||height<=0)return true;
    // Stratified grid: bound CPU work to 768 pixel comparisons even for 4K.
    // Exclude the BGRX padding byte (some cards do not keep it constant).
    const int cols=std::min(32,width), rows=std::min(24,height);
    const int nx=std::min(4,cols),ny=std::min(3,rows);
    struct Region {int delta[3]{},n=0;};
    Region tiles[12]{};
    int hist[16]{},absLuma=0;
    for(int gy=0;gy<rows;++gy){
        int y=(2*gy+1)*height/(2*rows);
        for(int gx=0;gx<cols;++gx){
            int x=(2*gx+1)*width/(2*cols);
            auto i=4*(std::size_t(y)*width+x);
            const auto p=a+i,q=b+i;
            int u=(p[0]+2*p[1]+p[2])/4,v=(q[0]+2*q[1]+q[2])/4;
            ++hist[u/16];--hist[v/16];absLuma+=std::abs(u-v);
            auto& tile=tiles[(gy*ny/rows)*nx+gx*nx/cols];++tile.n;
            for(int c=0;c<3;++c)tile.delta[c]+=int(q[c])-p[c];
        }
    }
    const int n=cols*rows;
    int distance=0;for(int h:hist)distance+=std::abs(h);
    if(absLuma>42*n && distance*100>52*n)return true;
    // A palette swap or two scenes exchanging left/right halves can keep an
    // identical global luma histogram. Test *signed mean* colour change per
    // region: pixelwise differences on moving fine texture largely cancel.
    // Require a broad change (2/3 of regions); do not veto a HUD flash or a
    // small colourful object entering the shot.
    int changed=0;
    for(int j=0;j<nx*ny;++j){
        const auto& t=tiles[j];
        if(std::max({std::abs(t.delta[0]),std::abs(t.delta[1]),std::abs(t.delta[2])})>64*t.n)
            ++changed;
    }
    return changed*3>=2*nx*ny;
}
}
