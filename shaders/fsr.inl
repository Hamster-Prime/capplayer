// Appends to the official GPUOpen FSR1 FP32 header, which declares these callbacks.
R"shader(
// Gather order: lower left, lower right, upper right, upper left. Clamp
// each tap (not just the centre) so removed bars never leak into the image.
float4 cropSample(int2 at) {
    return B.Load(int3(clamp(at,int2(clipPx.xy),int2(clipPx.xy+clipPx.zw)-1),0));
}
float4 cropGather(float2 uv,int channel) {
    int2 p=int2(round(uv*size.zw))-1;
    return float4(cropSample(p+int2(0,1))[channel],cropSample(p+1)[channel],
                  cropSample(p+int2(1,0))[channel],cropSample(p)[channel]);
}
float4 FsrEasuRF(float2 p){return cropGather(p,0);}
float4 FsrEasuGF(float2 p){return cropGather(p,1);}
float4 FsrEasuBF(float2 p){return cropGather(p,2);}

bool outsideView(float2 p){return any(p<outputView.xy)||any(p>=outputView.xy+outputView.zw);}
float4 easuPS(float4 p:SV_Position):SV_Target {
    if(outsideView(p.xy))return float4(0,0,0,1);
    uint4 c0,c1,c2,c3;
    float2 offset=clipPx.xy-outputView.xy*(clipPx.zw/outputView.zw);
    FsrEasuConOffset(c0,c1,c2,c3,clipPx.z,clipPx.w,size.z,size.w,
                     outputView.z,outputView.w,offset.x,offset.y);
    float3 rgb;
    FsrEasuF(rgb,uint2(p.xy),c0,c1,c2,c3);
    return float4(rgb,1);
}
// RCAS receives the intermediate texture in back-buffer coordinates. Do not
// sharpen against a black letterbox or an out-of-bounds zero texel.
float4 FsrRcasLoadF(int2 p){
    int2 lo=max(0,int2(ceil(outputView.xy-.5)));
    int2 hi=min(int2(phase.zw),int2(ceil(outputView.xy+outputView.zw-.5)))-1;
    return B.Load(int3(clamp(p,lo,hi),0));
}
void FsrRcasInputF(inout float r,inout float g,inout float b){}
float4 rcasPS(float4 p:SV_Position):SV_Target {
    if(outsideView(p.xy))return float4(0,0,0,1);
    uint4 c; FsrRcasCon(c,1.); // one stop below maximum sharpening
    float3 rgb; FsrRcasF(rgb.r,rgb.g,rgb.b,uint2(p.xy),c);
    rgb=saturate((rgb-.5)*controls.y+.5+controls.x);
    if(controls.z!=1.)rgb=pow(rgb,1./controls.z);
    return float4(rgb,1);
}
)shader"
