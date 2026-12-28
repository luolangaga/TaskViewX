Texture2D image : register(t0);
SamplerState linearClamp : register(s0);
cbuffer Frame : register(b0) {
    float4 box;
    float2 target;
    float radius;
    float opacity;
    float top;
    float bottom;
    float bend;
    float unused;
};
float4 vs(uint id:SV_VertexID) : SV_Position {
    return float4(id == 1 ? 3 : -1, id == 2 ? -3 : 1, 0, 1);
}
float4 ps(float4 pixel:SV_Position) : SV_Target {
    float y0 = lerp(box.y,target.y,top);
    float y1 = lerp(box.w,target.y,bottom);
    float v = (pixel.y-y0)/max(y1-y0,0.001);
    float k = lerp(top,1,bend*smoothstep(0,1,v));
    float2 sides = lerp(box.xz,target.x + float2(-radius,radius),k);
    float u = (pixel.x-sides.x)/(sides.y-sides.x);
    float2 uv = float2(u,v);
    float2 coverage = saturate(0.5 + min(uv,1-uv)/max(fwidth(uv),0.000001));
    float2 gradX=ddx(uv),gradY=ddy(uv);
    [branch] if (coverage.x*coverage.y <= 0) return 0;
    return image.SampleGrad(linearClamp,uv,gradX,gradY)*opacity*coverage.x*coverage.y;
}
