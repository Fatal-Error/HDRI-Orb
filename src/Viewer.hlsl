cbuffer C : register(b0) {
    float2 center; float radius; int mode;   // mode: 0 mirror ball, 1 globe, 2 flat image
    float yaw, pitch, expo, pad0;
    float2 size; float2 pad1;                // flat image size in pixels
};
Texture2D tex : register(t0);
SamplerState smp : register(s0);

float4 vs(uint id : SV_VertexID) : SV_Position {
    return float4(id == 2 ? 3 : -1, id == 1 ? 3 : -1, 0, 1);
}
float3 display(float3 x) {  // same curve as the thumbnails, then sRGB
    x *= expo * 0.8;
    x = saturate((x * (2.51 * x + .03)) / (x * (2.43 * x + .59) + .14));
    return x <= .0031308 ? 12.92 * x : 1.055 * pow(x, 1 / 2.4) - .055;
}
float4 ps(float4 pos : SV_Position) : SV_Target {
    const float PI = 3.14159265;
    const float3 bg = 0.098;
    if (mode == 2) {
        float2 uv = (pos.xy - center) / size + .5;
        float4 c = tex.Sample(smp, uv);
        float2 e = saturate((.5 - abs(uv - .5)) * size + .5);
        float a = saturate(c.a);
        return float4(lerp(bg, display(c.rgb / max(a, 1e-4)), a * e.x * e.y), 1);
    }
    float2 n = float2(pos.x - center.x, center.y - pos.y) / radius;
    float len = length(n);
    float cover = saturate((1 - len) * radius + .5);
    n *= min(1, .9999 / max(len, 1e-6));
    float nz = sqrt(1 - dot(n, n));
    float3 d = mode == 0 ? float3(2 * nz * n, 2 * nz * nz - 1) : float3(n, nz);
    float cp = cos(pitch), sp = sin(pitch), cy = cos(yaw), sy = sin(yaw);
    d = float3(d.x, d.y * cp + d.z * sp, d.z * cp - d.y * sp);
    d = float3(d.x * cy + d.z * sy, d.y, d.z * cy - d.x * sy);
    float2 uv = float2(.5 + atan2(mode == 0 ? -d.x : d.x, d.z) / (2 * PI), acos(clamp(d.y, -1, 1)) / PI);
    float2 gx = ddx(uv), gy = ddy(uv);
    gx.x -= round(gx.x); gy.x -= round(gy.x);  // no mip seam where the panorama wraps
    float e = 1 - nz;
    float3 c = display(tex.SampleGrad(smp, uv, gx, gy).rgb);
    c *= 1 - .3 * e * e * e;
    return float4(lerp(bg, c, cover), 1);
}
