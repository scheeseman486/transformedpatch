// Debug view of the motion vectors. The colour is the direction, the brightness how far: 1 pixel is dark, 64 is full.
// White: there was no last position. Black: no motion.
sampler2D motion : register(s0);
float4 main(float2 uv : TEXCOORD0) : COLOR {
    float2 m = tex2Dlod(motion, float4(uv, 0, 0)).xy;
    float far = length(m);
    if (far > 20000) return 1;
    if (far < 0.01) return float4(0, 0, 0, 1);
    float a = atan2(m.y, m.x);
    float3 c = 0.5 + 0.5 * cos(a - float3(0, 2.0944, 4.1888));
    return float4(c * saturate(0.15 + 0.85 * log2(1 + far) / 6), 1);
}
