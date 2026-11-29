// Vertex/pixel entry points, concatenated with generated weights.inl.
R"shader(
cbuffer Video : register(b0) {
    float4 size;       // zw = source dimensions, xy = reciprocal
    float4 clipPx;     // active left,top,width,height in source pixels
    float4 outputView; // presented rect in back buffer pixels
    float4 controls;   // brightness,contrast,gamma,SR strength
    float4 phase;      // phase, display sampler mode (0 linear, 1 integer, 2 native, 3 reduction), pass width,height
}
Texture2D<float4> A : register(t0); // previous frame
Texture2D<float4> B : register(t1); // current frame, or synthesized frame
Texture2D<float4> M : register(t2); // forward.xy, backward.zw (source pixels)
Texture2D<float4> R : register(t3); // learned 2x luma residuals
SamplerState lin : register(s0);
SamplerState pt : register(s1);

float4 vs(uint i:SV_VertexID):SV_Position {
    float2 p=float2((i<<1)&2,i&2);
    return float4(p*float2(2,-2)+float2(-1,1),0,1);
}
float residual(int2 hi){
    hi=clamp(hi,int2(clipPx.xy)*2,int2(clipPx.xy+clipPx.zw)*2-1);
    return R.Load(int3(hi/2,0))[(hi.x&1)+2*(hi.y&1)];
}
// Integrate the actual source footprint, not just its centre. This avoids
// marching stripes / moire on high-frequency edges at fractional shrink ratios.
float3 reduced(float2 center,float2 footprint) {
    float2 extent=max(footprint,float2(1.,1.));
    float2 lo=max(center-.5*extent,clipPx.xy),hi=min(center+.5*extent,clipPx.xy+clipPx.zw);
    if(all(extent<=8.)) {
        int2 begin=int2(floor(lo)),end=int2(ceil(hi));
        float3 sum=0.;
        [loop] for(int y=begin.y;y<end.y;++y){
            float wy=min(hi.y,y+1.)-max(lo.y,float(y));
            [loop] for(int x=begin.x;x<end.x;++x){
                float wx=min(hi.x,x+1.)-max(lo.x,float(x));
                sum+=B.Load(int3(x,y,0)).rgb*(wx*wy);
            }
        }
        return sum/((hi.x-lo.x)*(hi.y-lo.y));
    }
    // Extremely small windows: cap the cost per output pixel. Integrate a
    // stratified grid of bilinear taps, never sampling outside the crop.
    float3 sum=0.;
    [loop] for(int v=0;v<8;++v) [loop] for(int u=0;u<8;++u){
        float2 at=lerp(lo,hi,(float2(u,v)+.5)/8.);
        at=clamp(at,clipPx.xy+.5,clipPx.xy+clipPx.zw-.5);
        sum+=B.SampleLevel(lin,at*size.xy,0).rgb;
    }
    return sum/64.;
}
// A deliberately conservative, selectable edge smoother.  Capture cards often
// deliver a hard one-pixel staircase for diagonal UI/text edges; a small
// diagonal-only blend makes those transitions less jagged without replacing
// the native path with a general blur.  The default mode never enters this
// function, so pixel-perfect 1:1 output remains available.
float edgeLum(float3 x){return dot(x,float3(.2126,.7152,.0722));}
float3 aaTap(int2 p) {
    return B.Load(int3(clamp(p,int2(clipPx.xy),int2(clipPx.xy+clipPx.zw)-1),0)).rgb;
}
float3 edgeSmooth(int2 p) {
    float3 c=aaTap(p),n=aaTap(p+int2(0,-1)),s=aaTap(p+int2(0,1));
    float3 w=aaTap(p+int2(-1,0)),e=aaTap(p+int2(1,0));
    float lc=edgeLum(c);
    float4 d=float4(edgeLum(w),edgeLum(e),edgeLum(n),edgeLum(s))-lc;
    int dx=abs(d.x)>abs(d.y)?-1:1,dy=abs(d.z)>abs(d.w)?-1:1;
    float acrossX=dx<0?d.x:d.y,acrossY=dy<0?d.z:d.w;
    float contrast=max(abs(acrossX),abs(acrossY));
    if(contrast<0.06 || acrossX*acrossY<=0 || abs(acrossX-acrossY)>.20*contrast)return c;
    // A diagonal step has *one* unlike neighbour on each axis; reject flat
    // areas, straight H/V edges, checkerboards, thin strokes and soft ramps.
    if(max(abs(dx<0?d.y:d.x),abs(dy<0?d.w:d.z))>.20*contrast)return c;
    float tailA=edgeLum(aaTap(p+int2(dx,-dy))),tailB=edgeLum(aaTap(p+int2(-dx,dy)));
    // A lone 90-degree UI corner has both tangents on the other plateau.
    if(min(abs(tailA-lc),abs(tailB-lc))>.20*contrast)return c;
    float acrossCorner=edgeLum(aaTap(p+int2(dx,dy)));
    if(abs(acrossCorner-(lc+acrossX))>.20*contrast)return c;
    // Reconstruct fractional coverage, rather than sharpening/softening
    // the whole image.  At 45 degrees a centred half-pixel staircase cuts
    // one 1/8-pixel triangle from each of the two boundary texels.
    return lerp(c,((dx<0?w:e)+(dy<0?n:s))*.5,.125);
}
float4 display(float4 pos,bool learned,bool smoothEdges) {
    float2 q=(pos.xy-outputView.xy)/outputView.zw;
    if(any(q<0)||any(q>=1))return float4(0,0,0,1);
    float2 center=clipPx.xy+q*clipPx.zw;
    float2 px=clamp(center,clipPx.xy+.5,clipPx.xy+clipPx.zw-.5);
    if(phase.y==1. && learned)
        px=clamp((floor(px*2.)+.5)*.5,clipPx.xy+.5,clipPx.xy+clipPx.zw-.5);
    float3 c;
    if(phase.y==2.) {
        // No normalized UV conversion and no filtering at 1:1.
        int2 src=int2(pos.xy)-int2(outputView.xy)+int2(clipPx.xy);
        c=smoothEdges?edgeSmooth(src):B.Load(int3(src,0)).rgb;
    } else if(phase.y==3.)c=reduced(center,clipPx.zw/outputView.zw);
    else if(phase.y==1. && !learned)c=B.SampleLevel(pt,px*size.xy,0).rgb;
    else c=B.SampleLevel(lin,px*size.xy,0).rgb;
    if(learned) {
        float2 hp=px*2.-.5,f=frac(hp);int2 h=int2(floor(hp));
        float a=lerp(residual(h),residual(h+int2(1,0)),f.x);
        float b=lerp(residual(h+int2(0,1)),residual(h+int2(1,1)),f.x);
        c+=lerp(a,b,f.y)*controls.w;
    }
    c=saturate((c-.5)*controls.y+.5+controls.x);
    if(controls.z!=1.)c=pow(c,1./controls.z);
    return float4(c,1);
}
float4 plainPS(float4 pos:SV_Position):SV_Target {return display(pos,false,false);}
float4 aaPS(float4 pos:SV_Position):SV_Target {return display(pos,false,true);}
float4 showPS(float4 pos:SV_Position):SV_Target {return display(pos,true,false);}
)shader"
