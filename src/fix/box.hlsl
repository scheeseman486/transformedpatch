// Exact box filter: averages every source texel under the output pixel, weighted by coverage.
sampler2D src : register(s0);
float4 size : register(c0); // source w, h, 1/w, 1/h
float4 step_ : register(c1); // source texels per output pixel x, y
float4 main(float2 uv : TEXCOORD0) : COLOR {
    float2 lo = uv * size.xy - step_.xy * 0.5;
    float2 hi = lo + step_.xy;
    float2 first = floor(lo + 0.001);
    float3 sum = 0;
    float total = 0;
    for (int y = 0; y < 5; y++)
        for (int x = 0; x < 5; x++) {
            float2 t = first + float2(x, y);
            float2 c = saturate(min(hi, t + 1) - max(lo, t));
            float w = c.x * c.y;
            sum += tex2Dlod(src, float4((t + 0.5) * size.zw, 0, 0)).rgb * w;
            total += w;
        }
    return float4(sum / total, 1);
}
