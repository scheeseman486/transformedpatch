// The occlusion pass turns its samples by a 3x3 pattern and the game never blurs it out.
// Averaging 3x3 pixels cancels the pattern exactly; neighbours on another surface are left out.
sampler2D ao : register(s0);
sampler2D depth : register(s2);
float4 px : register(c221); // 1 / size
float4 main(float2 uv : TEXCOORD0) : COLOR {
    float d = tex2Dlod(depth, float4(uv, 0, 0)).x, limit = abs(d) * 0.02 + 0.0001;
    float sum = tex2Dlod(ao, float4(uv, 0, 0)).x, total = 1;
    const float2 o[4] = {{1, 0}, {0, 1}, {1, 1}, {1, -1}};
    [unroll] for (int i = 0; i < 4; i++) {
        float4 a = float4(uv + o[i] * px.xy, 0, 0), b = float4(uv - o[i] * px.xy, 0, 0);
        float da = tex2Dlod(depth, a).x - d, db = tex2Dlod(depth, b).x - d;
        float slope = abs(da + db) < limit; // a flat surface seen at an angle
        float wa = max(slope, abs(da) < limit), wb = max(slope, abs(db) < limit);
        sum += tex2Dlod(ao, a).x * wa + tex2Dlod(ao, b).x * wb;
        total += wa + wb;
    }
    return float4((sum / total).xxx, 1);
}
