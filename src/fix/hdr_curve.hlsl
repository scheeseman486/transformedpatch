// The game's final composite (989f22ac), carried on past white for HDR. Up to the pivot it is the game's own picture. Above
// it the brightness curve goes straight on instead of bending over, then eases into the screen's peak.
// Only the brightness: the colour stays the game's own. Its channels reach white one after the other, which is what gives
// flames and sparks their white cores and lets what is behind them show through.
// Out: gamma 2.2 with 1.0 = the interface's white. Alpha: the game's own brightness, where FXAA looks for edges.
sampler2D scene : register(s0);
sampler2D bloom : register(s1); // alpha: exposure
sampler3D grading : register(s3);
float4 curve : register(c37);     // C*B, D*E, D*F, E/F
float4 bloomScale : register(c38);
float4 gradingMix : register(c42); // w
float4 curveAB : register(c43);
float4 curveWhite : register(c44); // z
float4 control : register(c45);    // w: gamma
float4 range : register(c48);      // z: how far faded out
float4 pivot : register(c216);     // input, output and slope there; w: scene white / interface white
float4 peak : register(c217);      // in scene whites: where easing starts, the room above that, 1 / room
float4 main(float2 uv : TEXCOORD0) : COLOR {
    float4 glow = tex2D(bloom, uv);
    float3 x = min(max(tex2D(scene, uv).rgb, 0), 65504) * glow.a;
    float3 y = ((x * (curveAB.x * x + curve.x) + curve.y) / (x * (curveAB.x * x + curveAB.y) + curve.z) - curve.w) / (0.001 + curveWhite.z);
    float3 on = x > pivot.x ? max(pivot.y + pivot.z * (x - pivot.x), y) : y;
    float3 game = y * (1 - range.z) + bloomScale.rgb * glow.rgb, more = on * (1 - range.z) + bloomScale.rgb * glow.rgb;

    float3 e = pow(max(game, 0), 1 / control.w);
    float3 graded = saturate(lerp(e, tex3D(grading, e).rgb, gradingMix.w));
    // The grading table ends at white: what it does to each channel there goes on above as a gain.
    float3 seen = pow(graded, 2.2), plain = pow(saturate(e), 2.2);
    float3 gain = plain > 1e-4 ? min(seen / max(plain, 1e-4), 4) : 1;
    float3 light = seen + max(pow(max(more, 0), 2.2 / control.w) - plain, 0) * gain;

    float top = max(light.r, max(light.g, light.b)), own = max(seen.r, max(seen.g, seen.b));
    if (top > peak.x) top = peak.x + peak.y * (1 - exp((peak.x - top) * peak.z));
    return float4(pow(seen * (own > 1e-6 ? top / own : 1) * pivot.w, 1 / 2.2), sqrt(dot(graded, float3(0.299, 0.587, 0.114))));
}
