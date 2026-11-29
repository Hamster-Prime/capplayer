// Vertex/pixel entry points, concatenated with generated weights.inl.
R"shader(
cbuffer Video : register(b0) {
    float4 size;       // zw = source dimensions, xy = reciprocal
    float4 clipPx;     // active left,top,width,height in source pixels
    float4 outputView; // presented rect in back buffer pixels
    float4 controls;   // brightness,contrast,gamma,SR strength
    float4 phase;      // phase, integer sampler, pass resolution.x,.y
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
float4 display(float4 pos,bool learned) {
    float2 q=(pos.xy-outputView.xy)/outputView.zw;
    if(any(q<0)||any(q>1))return float4(0,0,0,1);
    float2 px=clamp(clipPx.xy+q*clipPx.zw,clipPx.xy+.5,clipPx.xy+clipPx.zw-.5);
    // Integer pixel-art mode uses nearest samples on the *active* lattice:
    // LR for direct, predicted 2x grid for SR (whose residual assumes a
    // bilinear base). Do not add a bilinear residual to point-sampled LR.
    if(phase.y>.5 && learned)
        px=clamp((floor(px*2.)+.5)*.5,clipPx.xy+.5,clipPx.xy+clipPx.zw-.5);
    float2 uv=px*size.xy;
    float3 c;
    if(phase.y>.5 && !learned)c=B.SampleLevel(pt,uv,0).rgb;
    else c=B.SampleLevel(lin,uv,0).rgb;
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
float4 plainPS(float4 pos:SV_Position):SV_Target {return display(pos,false);}
float4 showPS(float4 pos:SV_Position):SV_Target {return display(pos,true);}
)shader"
