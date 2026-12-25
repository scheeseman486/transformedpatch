// The scene's true light at a quarter of the size, for the game's exposure and bloom. The antialiased picture is averaged the
// way the eye sees it, and a thin lamp fifty times brighter than white would hardly glow any more.
float4 size : register(c0); // of the scene: w, h, 1/w, 1/h
float4 how : register(c1);  // how far this frame is moved, right and down, in pixels; 1: there is a history; how much a new frame counts
sampler2D scene : register(s0); // filtered

float4 quarter(sampler2D from, float2 at) { // 4 x 4 pixels, as the game does it
    return max(tex2Dlod(from, float4(at + float2(-1, -1) * size.zw, 0, 0)) + tex2Dlod(from, float4(at + float2(1, -1) * size.zw, 0, 0)) +
               tex2Dlod(from, float4(at + float2(-1, 1) * size.zw, 0, 0)) + tex2Dlod(from, float4(at + float2(1, 1) * size.zw, 0, 0)), 0) / 4;
}

#if KIND == 0
// Before the particles: this frame's, together with those before it.
sampler2D motion : register(s1);
sampler2D history : register(s2); // filtered
float4 main(float2 uv : TEXCOORD0) : COLOR {
    const float2 at = uv + how.xy * size.zw;
    const float3 now = quarter(scene, at).rgb;
    float3 low = now, high = now;
    [unroll] for (int i = 0; i < 4; i++) {
        const float3 c = quarter(scene, at + float2(i == 0 ? -4 : i == 1 ? 4 : 0, i == 2 ? -4 : i == 3 ? 4 : 0) * size.zw).rgb;
        low = min(low, c);
        high = max(high, c);
    }
    const float2 moved = tex2Dlod(motion, float4(uv, 0, 0)).rg, was = uv + moved * size.zw;
    const bool known = how.z > 0 && moved.x < 20000 && all(was > 0) && all(was < 1);
    return float4(known ? lerp(clamp(tex2Dlod(history, float4(was, 0, 0)).rgb, low, high), now, how.w) : now, 1);
}
#else
// After them, in place of the game's own quarter-size copy: what they added, on top of the true light.
sampler2D before : register(s1); // filtered. The antialiased scene without them
sampler2D light : register(s2);
float4 main(float2 uv : TEXCOORD0) : COLOR {
    const float4 all_ = quarter(scene, uv);
    return float4(max(all_.rgb - quarter(before, uv).rgb + tex2Dlod(light, float4(uv, 0, 0)).rgb, 0), all_.a);
}
#endif
