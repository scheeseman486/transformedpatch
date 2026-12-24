// The game's exposure, one number for the whole picture, kept in the alpha of its final bloom texture.
sampler2D bloom : register(s0);
float4 main(float2 uv : TEXCOORD0) : COLOR { return tex2Dlod(bloom, float4(0.5, 0.5, 0, 0)).a; }
