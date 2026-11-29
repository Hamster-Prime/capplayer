R"shader(
float luminance(float3 c){return dot(c,float3(.2126,.7152,.0722));}
float lum(Texture2D<float4> tex,float2 p) {
    return luminance(tex.SampleLevel(lin,p*size.xy,0).rgb);
}
// Bidirectional block motion from a coarse grid followed by local refinement.
// Same five texture reads per candidate as luma SAD, but take the absolute
// difference BEFORE reducing RGB. Isoluminant sprites otherwise have no
// searchable edges. Neutral ramps keep their original cost/penalty ratio.
struct FlowPatch {float3 l;float3 r;float3 u;float3 d;float3 c;};
FlowPatch readPatch(Texture2D<float4> tex,float2 p,float spacing){
    float2 x=float2(spacing,0),y=x.yx;
    FlowPatch s;
    s.l=tex.SampleLevel(lin,(p-x)*size.xy,0).rgb;
    s.r=tex.SampleLevel(lin,(p+x)*size.xy,0).rgb;
    s.u=tex.SampleLevel(lin,(p-y)*size.xy,0).rgb;
    s.d=tex.SampleLevel(lin,(p+y)*size.xy,0).rgb;
    s.c=tex.SampleLevel(lin,p*size.xy,0).rgb;
    return s;
}
float colourError(float3 delta){return dot(delta,float3(.30,.45,.25));}
float sad(Texture2D<float4> to,float2 p,float2 v,float spacing,FlowPatch ref){
    FlowPatch s=readPatch(to,p+v,spacing);
    return colourError(abs(s.l-ref.l)+abs(s.r-ref.r)+abs(s.u-ref.u)+abs(s.d-ref.d)+abs(s.c-ref.c));
}
float2 estimate(Texture2D<float4> from,Texture2D<float4> to,float2 p,
                float2 seed,float stepSize,float spacing) {
    FlowPatch taps=readPatch(from,p,spacing);
    float2 best=seed;
    float cost=sad(to,p,seed,spacing,taps);
    [loop] for(int iteration=0;iteration<3;iteration++){
        float2 base=best;
        [loop] for(int dy=-1;dy<=1;dy++){
            [loop] for(int dx=-1;dx<=1;dx++){
                if(dx==0 && dy==0)continue;
                float2 v=base+float2(dx,dy)*stepSize;
                float c=sad(to,p,v,spacing,taps)+length(v-seed)*.001;
                if(c<cost){best=v;cost=c;}
            }
        }
        stepSize*=.5;
    }
    return best;
}
float2 searchGrid(Texture2D<float4> from,Texture2D<float4> to,float2 p){
    float spacing=7.;
    FlowPatch taps=readPatch(from,p,spacing);
    float2 best=0;
    float cost=sad(to,p,0,spacing,taps);
    // Evaluate the whole coarse grid to avoid early greedy decisions on
    // repeated texture. At 1 vector/32x32 pixels this stage stays bounded.
    [loop] for(int dy=-4;dy<=4;dy++){
        [loop] for(int dx=-4;dx<=4;dx++){
            float2 v=float2(dx,dy)*4.;
            float c=sad(to,p,v,spacing,taps)+length(v)*.00035;
            if(c<cost){best=v;cost=c;}
        }
    }
    return best;
}
float4 coarsePS(float4 pos:SV_Position):SV_Target{
    float2 p=pos.xy*size.zw/phase.zw;
    return float4(searchGrid(A,B,p),searchGrid(B,A,p));
}
float4 finePS(float4 pos:SV_Position):SV_Target{
    float2 uv=pos.xy/phase.zw,p=uv*size.zw;
    float4 seed=M.SampleLevel(pt,uv,0);
    return float4(estimate(A,B,p,seed.xy,3.,2.),estimate(B,A,p,seed.zw,3.,2.));
}
float4 synthPS(float4 pos:SV_Position):SV_Target {
    float2 uv=pos.xy*size.xy;
    float t=phase.x;
    float4 v=M.SampleLevel(lin,uv,0);
    float3 realA=A.SampleLevel(lin,uv,0).rgb,realB=B.SampleLevel(lin,uv,0).rgb;
    // Preserve a stationary HUD patch even if the surrounding 12px grid is
    // moving. Check a neighbourhood, not a single coincident pixel on a pan.
    float3 pixelDelta=abs(realA-realB);
    if(max(max(pixelDelta.r,pixelDelta.g),pixelDelta.b)<1./255.){
        float2 dx=float2(2.*size.x,0),dy=float2(0,2.*size.y);
        float3 nearDelta=abs(A.SampleLevel(lin,uv+dx,0).rgb-B.SampleLevel(lin,uv+dx,0).rgb)
                        +abs(A.SampleLevel(lin,uv+dy,0).rgb-B.SampleLevel(lin,uv+dy,0).rgb);
        if(max(max(nearDelta.r,nearDelta.g),nearDelta.b)<1./255.)
            return float4(lerp(realA,realB,t),1);
    }
    float2 va=M.SampleLevel(lin,uv-t*v.xy*size.xy,0).xy;
    float2 vb=M.SampleLevel(lin,uv-(1-t)*v.zw*size.xy,0).zw;
    float2 pa=uv-t*va*size.xy,pb=uv-(1-t)*vb*size.xy;
    float3 ca=A.SampleLevel(lin,pa,0).rgb,cb=B.SampleLevel(lin,pb,0).rgb;
    float2 ma=pa+va*size.xy,mb=pb+vb*size.xy;
    float3 deltaA=ca-B.SampleLevel(lin,ma,0).rgb,deltaB=cb-A.SampleLevel(lin,mb,0).rgb;
    // Preserve the luma features FlowFuse was trained on; independently
    // reject a warp when its correspondence matches only in luma.
    float ea=abs(luminance(deltaA)),eb=abs(luminance(deltaB));
    float qa=saturate(length(va+M.SampleLevel(lin,ma,0).zw)/16.);
    float qb=saturate(length(vb+M.SampleLevel(lin,mb,0).xy)/16.);
    // Keep the learned blend continuous to the exact real endpoints.
    float blend=saturate(t+4.*t*(1.-t)*(flowFuse(t,ea,eb,qa,qb)-t));
    // When neither direction reprojects well (occlusion, repeated texture),
    // reduce the displacement itself; changing only the blend weight leaves
    // an unreliable block wobbling between two already-warped locations.
    float qualityA=(1.-smoothstep(.045,.18,max(ea,colourError(abs(deltaA)))))*(1.-smoothstep(.12,.55,qa));
    float qualityB=(1.-smoothstep(.045,.18,max(eb,colourError(abs(deltaB)))))*(1.-smoothstep(.12,.55,qb));
    ca=lerp(realA,ca,qualityA);
    cb=lerp(realB,cb,qualityB);
    return float4(lerp(ca,cb,blend),1);
}
float4 resPS(float4 pos:SV_Position):SV_Target {
    float v[9];
    v[0]=lum(B,pos.xy+float2(-1,-1));v[1]=lum(B,pos.xy+float2(0,-1));v[2]=lum(B,pos.xy+float2(1,-1));
    v[3]=lum(B,pos.xy+float2(-1, 0));v[4]=lum(B,pos.xy);             v[5]=lum(B,pos.xy+float2(1, 0));
    v[6]=lum(B,pos.xy+float2(-1, 1));v[7]=lum(B,pos.xy+float2(0, 1));v[8]=lum(B,pos.xy+float2(1, 1));
    return clamp(edgeNet(v),-.35,.35);
}
)shader"
