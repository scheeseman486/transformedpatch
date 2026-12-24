// The game's screen portal (144ff81b), the swirl and flash of a timed teleport, for HDR. The game cuts its result off at
// white, which here is the interface's. This is the game's own result for its own picture, times what is above white there.
sampler2D swirl : register(s0);
sampler2D picture : register(s1);
float4 strength : register(c64);     // x
float4 flash : register(c65);        // rgb; w: how much of it
float4 fromCentre : register(c66);   // the swirl at the near and far end; where those are
float4 downScreen : register(c67);
float4 pivot : register(c216);       // w: scene white / interface white, as in hdr_curve.hlsl
float share(float4 p, float at) { return lerp(p.x, p.y, smoothstep(p.z, p.w, at)); }
float4 main(float2 uv : TEXCOORD0, float2 swirlUv : TEXCOORD1) : COLOR {
    float2 off = (tex2D(swirl, swirlUv).wy * 2 - 1) * strength.x;
    float amount = saturate(min(share(downScreen, uv.y), share(fromCentre, length(uv * 2 - 1))));
    float white = pow(pivot.w, 1 / 2.2);
    float3 c = lerp(tex2D(picture, uv).rgb, tex2D(picture, saturate(uv + off)).rgb, amount) / white;
    float over = max(max(c.r, max(c.g, c.b)), 1);
    return float4(saturate(c / over + flash.rgb * flash.w) * over * white, 1);
}
