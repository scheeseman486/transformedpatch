// The game's interface shaders, clamped to what an 8-bit screen would have clamped for them.
sampler2D picture : register(s0);
#if KIND == 0
float4 main(float4 c : COLOR0, float2 uv : TEXCOORD0) : COLOR { return saturate(tex2D(picture, uv) * c); }
#else
float4 main(float4 c : COLOR0) : COLOR { return saturate(c); }
#endif
