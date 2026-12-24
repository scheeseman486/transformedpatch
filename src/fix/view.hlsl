// Debug view of brightness: grey as usual, magenta where the picture has hit white and lost detail.
// The bar along the bottom marks the exposure, in stops from -3 to 3, with a line at each stop.
sampler2D src : register(s0);
sampler2D exposure : register(s1);
float4 size : register(c0); // screen w, h
float4 main(float2 uv : TEXCOORD0) : COLOR {
    float3 c = tex2Dlod(src, float4(uv, 0, 0)).rgb;
    float3 l = pow(dot(pow(c, 2.2), float3(0.2126, 0.7152, 0.0722)), 1 / 2.2);
    if (max(c.r, max(c.g, c.b)) > 0.998) l = float3(1, 0, 1);
    float up = (1 - uv.y) * size.y, at = uv.x * 6 - 3;
    float now = log2(max(tex2Dlod(exposure, float4(0.5, 0.5, 0, 0)).r, 1e-4));
    float3 bar = at < now ? float3(1, 0.7, 0.1) : 0.1;
    if (abs(at - round(at)) * size.x / 6 < 1) bar = 1;
    return float4(up < 12 ? bar : l, 1);
}
