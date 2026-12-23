// Replaces the game's shadow lookups. Those take 4 or 8 yes/no samples turned by a random texture, with no blur
// after, which shows as grain. This averages the same area exactly: a box 5 texels wide with bilinear edges.
sampler2D depthMap : register(s0);
sampler2D shadowMap : register(s2);
float4 toUv : register(c7);
float4 bias : register(c13);
float4 depthK : register(c14); // depth offset, depth scale, fade end, fade length
float4 radius : register(c15); // x / y = cascades stacked in the map
float4 nearU : register(c16);
float4 nearV : register(c17);
float4 nearZ : register(c18);
float4 farU : register(c20);
float4 farV : register(c21);
float4 farZ : register(c22);
float4 centre : register(c23);
float4 map : register(c220); // cascade size, 1 / size

// How the shadow map's depth changes per texel along the surface being lit. Without it, flat ground under a low sun
// partly shades itself wherever the texels are large, and a line shows on the road where one map hands to the next.
// z: the depth of one texel, which covers for ground that bends within the filter. It only matters in the far maps.
float3 slope(float3 dx, float3 dy, float4 u, float4 v, float4 zz) {
    float2 size = float2(map.x, map.x * round(radius.x / radius.y));
    float3 a = float3(dot(u.xyz, dx) * size.x, dot(v.xyz, dx) * size.y, dot(zz.xyz, dx));
    float3 b = float3(dot(u.xyz, dy) * size.x, dot(v.xyz, dy) * size.y, dot(zz.xyz, dy));
    float det = a.x * b.y - a.y * b.x;
    float2 g = float2(b.y * a.z - a.y * b.z, a.x * b.z - b.x * a.z) / (abs(det) < 1e-12 ? 1e-12 : det);
    float one = length(zz.xyz) / (length(u.xyz) * size.x), most = 10 * one, is = length(g); // ten up for one along
    return float3(is > most ? g * (most / is) : g, one);
}

float lit(float2 uv, float z, float3 g) {
    float stack = round(radius.x / radius.y);
    float2 size = float2(map.x, map.x * stack), texel = float2(map.y, map.y / stack);
    float2 p = uv * size - 0.5, base = floor(p), f = p - base;
    float top = floor(uv.y * stack) * map.x; // stay inside this cascade
    float sum = 0;
    [unroll] for (int y = -2; y <= 3; y++)
        [unroll] for (int x = -2; x <= 3; x++) {
            float2 t = base + float2(x, y);
            t.y = clamp(t.y, top, top + map.x - 1);
            float w = (x == -2 ? 1 - f.x : x == 3 ? f.x : 1) * (y == -2 ? 1 - f.y : y == 3 ? f.y : 1);
            sum += tex2Dlod(shadowMap, float4((t + 0.5) * texel, 0, 0)).x >= z - g.z + dot(g.xy, t - p) ? w : 0;
        }
    return sum / 25;
}

float viewZ(float2 uv) { return depthK.y / (tex2Dlod(depthMap, float4(uv, 0, 0)).x - depthK.x); }

// The step along the surface to the next pixel, on whichever side stays on the same surface.
float3 along(float3 at, float3 ray, float3 dray, float2 uv, float2 duv) {
    float3 next = (ray + dray) * viewZ(uv + duv) - at, prev = at - (ray - dray) * viewZ(uv - duv);
    return abs(next.z) < abs(prev.z) ? next : prev;
}

float4 main(float3 screen : TEXCOORD0, float3 ray : TEXCOORD1) : COLOR {
    float2 uv = screen.xy / screen.z * toUv.xy + toUv.zw;
    float z = viewZ(uv);
    float3 n = normalize(ray);
    float4 pos = float4(n * z / -n.z, 1);
    float b = pow(abs(n.z), bias.z) * bias.x + bias.y;
    float3 r = ray / -ray.z;
    float3 dx = along(pos.xyz, r, ddx(r), uv, ddx(uv)), dy = along(pos.xyz, r, ddy(r), uv, ddy(uv));
    float s = lit(float2(dot(nearU, pos), dot(nearV, pos)), dot(nearZ, pos) - b, slope(dx, dy, nearU, nearV, nearZ));
#if KIND == 1
    float fade = saturate((depthK.z - distance(pos.xyz, centre.xyz)) / depthK.w);
#elif KIND == 2
    // The map covers a sphere. The game fades over its thin outer shell, which reads as a line across the road. Distance
    // shrinks on screen, so an even fade needs even ratios: from a quarter of the way to where the view leaves the sphere.
    float3 d = pos.xyz / length(pos.xyz);
    float along = dot(d, centre.xyz);
    float end = along + sqrt(max(0, along * along - dot(centre.xyz, centre.xyz) + depthK.z * depthK.z));
    float fade = smoothstep(0, 1, saturate(log2(max(end, 0.001) / length(pos.xyz)) / 2));
#endif
#if KIND == 1 // blends into the next cascade
    return lerp(lit(float2(dot(farU, pos), dot(farV, pos)), dot(farZ, pos) - b, slope(dx, dy, farU, farV, farZ)), s, fade);
#elif KIND == 2 // the last cascade fades out
    return float4(lerp(1, s, fade).xxx, s);
#else
    return s;
#endif
}
