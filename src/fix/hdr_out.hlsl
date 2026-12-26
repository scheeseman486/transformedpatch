// HDR's last pass: the finished picture (gamma 2.2, 1.0 = the interface's white) to HDR10 or scRGB.
// KIND 0: the picture. 1: its brightness in colours. 2: average and highest brightness of 8 x 8 texels. 3: the same, of those.
// 4: the test picture for the peak. 5: a finished HDR10 picture to scRGB.
sampler2D src : register(s0);
sampler2D before : register(s1); // the picture without the interface
sampler2D panel : register(s2);  // the scale of the brightness view
float4 size : register(c0);      // source w, h, 1/w, 1/h
float4 box : register(c1);       // source texels per output pixel x, y; the interface's white in nits; the peak
float4 view : register(c2);      // scene white in nits; screen w, h; 1: scRGB
float4 place : register(c3);     // of the panel: left, top, 1/w, 1/h

// Glowing interface pieces add up: they may reach the interface's white, or what was behind them if that is brighter.
float3 texel(float2 t) {
    float4 at = float4((t + 0.5) * size.zw, 0, 0);
    return min(max(tex2Dlod(src, at).rgb, 0), max(tex2Dlod(before, at).rgb, 1));
}
float3 nits(float3 c) { return pow(c, 2.2) * box.z; }
float bright(float3 n) { return dot(n, float3(0.2126, 0.7152, 0.0722)); }

#if KIND < 2 || KIND == 4
float3 picture(float2 uv) {
    float2 lo = uv * size.xy - box.xy * 0.5;
    float2 first = floor(lo + 0.001);
    [branch] if (box.x < 1.001 && box.y < 1.001) return texel(first);
    // Exact box filter, as in box.hlsl.
    float2 hi = lo + box.xy;
    float3 sum = 0;
    float total = 0;
    for (int y = 0; y < 5; y++)
        for (int x = 0; x < 5; x++) {
            float2 t = first + float2(x, y);
            float2 c = saturate(min(hi, t + 1) - max(lo, t));
            sum += texel(t) * (c.x * c.y);
            total += c.x * c.y;
        }
    return sum / total;
}
// HDR10: Rec. 709 to Rec. 2020, then the PQ curve, and half a step of noise so that skies don't band.
// scRGB: as it is, with 1.0 for 80 nits.
float4 signal(float3 n, float2 px) {
    if (view.w) return float4(n / 80, 1);
    n = float3(dot(n, float3(0.627404, 0.329283, 0.043313)), dot(n, float3(0.069097, 0.919540, 0.011362)), dot(n, float3(0.016391, 0.088013, 0.895595)));
    float3 y = pow(saturate(n / 10000), 0.1593017578125);
    float3 pq = pow((0.8359375 + 18.8515625 * y) / (1 + 18.6875 * y), 78.84375);
    float noise = frac(52.9829189 * frac(dot(floor(px), float2(0.06711056, 0.00583715)))) - 0.5;
    return float4(pq + noise / 1023, 1);
}
#endif

#if KIND == 0
float4 main(float2 uv : TEXCOORD0) : COLOR { return signal(nits(picture(uv)), uv * view.yz); }
#elif KIND == 1
// Grey below scene white. From there to the peak in equal ratios: blue, cyan, green, yellow, orange, red. Magenta past it.
float3 heat(float n) {
    static const float3 c[6] = {{0.10, 0.35, 0.95}, {0.05, 0.75, 0.85}, {0.15, 0.80, 0.25}, {0.95, 0.90, 0.15}, {0.98, 0.55, 0.10}, {0.95, 0.12, 0.10}};
    if (n < view.x * 1.01) return pow(n / view.x, 1 / 2.2) * 0.62; // so that white in the interface isn't marked
    if (n > box.w * 1.01) return float3(1, 0, 1);
    float at = saturate(log(n / view.x) / log(max(box.w / view.x, 1.01))) * 5;
    float3 o = c[0];
    for (int i = 0; i < 5; i++) o = lerp(o, c[i + 1], saturate(at - i));
    return o;
}
float4 main(float2 uv : TEXCOORD0) : COLOR {
    float2 p = (uv * view.yz - place.xy) * place.zw;
    float3 c = heat(bright(nits(picture(uv))));
    float4 mark = tex2Dlod(panel, float4(p, 0, 0));
    if (all(p >= 0 && p < 1)) {
        if (mark.a < 0.25) mark.rgb = heat(exp(lerp(log(view.x * 0.05), log(box.w * 1.15), p.x))); // the scale itself
        c = mark.rgb;
    }
    return signal(nits(c), uv * view.yz);
}
#elif KIND == 4
float4 main(float2 uv : TEXCOORD0) : COLOR { return signal(all(abs(uv - 0.5) < 0.25) ? box.w : 10000, uv * view.yz); }
#elif KIND == 5
float4 main(float2 uv : TEXCOORD0) : COLOR {
    float3 p = pow(tex2Dlod(src, float4(uv, 0, 0)).rgb, 1 / 78.84375);
    float3 n = 10000 * pow(max(p - 0.8359375, 0) / (18.8515625 - 18.6875 * p), 1 / 0.1593017578125);
    return float4(float3(dot(n, float3(1.660491, -0.587641, -0.072850)), dot(n, float3(-0.124550, 1.132900, -0.008349)), dot(n, float3(-0.018151, -0.100579, 1.118730))) / 80, 1);
}
#else
float4 main(float2 uv : TEXCOORD0) : COLOR {
    float2 first = floor(uv * view.yz) * 8; // here view.yz is the size of what is being drawn
    float3 sum = 0; // total, highest, count
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 8; x++) {
            float2 t = first + float2(x, y);
#if KIND == 2
            float2 n = bright(nits(texel(t)));
#else
            float2 n = tex2Dlod(src, float4((t + 0.5) * size.zw, 0, 0)).rg;
#endif
            if (t.x < size.x && t.y < size.y) sum = float3(sum.x + n.x, max(sum.y, n.y), sum.z + 1);
        }
    return float4(sum.x / max(sum.z, 1), sum.y, 0, 1);
}
#endif
