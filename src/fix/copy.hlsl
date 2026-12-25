// In place of FXAA where the picture is smooth already.
sampler2D src : register(s0);
float4 main(float2 uv : TEXCOORD0) : COLOR { return tex2D(src, uv); }
