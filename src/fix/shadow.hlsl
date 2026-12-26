// Replaces the game's shadow lookups. Those take 4 or 8 yes/no samples turned by a random texture, with no blur
// after, which shows as grain. This averages the same area exactly: a box 5 texels wide with bilinear edges.
#if KIND == 3 // for water, which looks its shadow up itself: goes into the game's own shader, see rewriteShadow in motion_shaders.h
#define STACKED 4 // cascades on top of each other in the map
sampler2D shadowMap : register(s7);
float4 reach[3] : register(c190); // w: how far each cascade goes from its middle, squared
#else
#define STACKED round(radius.x / radius.y)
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
// Where this map is drawn: within one ball and not within the one before, see domeDrawn in fix.cpp. xyz: middle, w: radius, squared.
float4 within : register(c218);
float4 before : register(c219);
#endif
float4 map : register(c220); // cascade size, 1 / size
// For frame generation, see contact.hlsl. The shadow map's colour then holds the number of whatever moves by itself.
#if KIND != 3
bool marks : register(b14);
sampler2D marked : register(s5);
#endif

// How the shadow map's depth changes per texel along the surface being lit. Without it, flat ground under a low sun
// partly shades itself wherever the texels are large, and a line shows on the road where one map hands to the next.
// z: the depth of one texel, which covers for ground that bends within the filter. It only matters in the far maps.
float3 slope(float3 dx, float3 dy, float4 u, float4 v, float4 zz) {
    float2 size = float2(map.x, map.x * STACKED);
    float3 a = float3(dot(u.xyz, dx) * size.x, dot(v.xyz, dx) * size.y, dot(zz.xyz, dx));
    float3 b = float3(dot(u.xyz, dy) * size.x, dot(v.xyz, dy) * size.y, dot(zz.xyz, dy));
    float det = a.x * b.y - a.y * b.x;
    float2 g = float2(b.y * a.z - a.y * b.z, a.x * b.z - b.x * a.z) / (abs(det) < 1e-12 ? 1e-12 : det);
    float one = length(zz.xyz) / (length(u.xyz) * size.x), most = 10 * one, is = length(g); // ten up for one along
    return float3(is > most ? g * (most / is) : g, one);
}

float3 lit(float2 uv, float z, float3 g) { // how much light; the same without what moves; the number of what is in the way
    float stack = STACKED;
    float2 size = float2(map.x, map.x * stack), texel = float2(map.y, map.y / stack);
    float2 p = uv * size - 0.5, base = floor(p), f = p - base;
    float top = floor(uv.y * stack) * map.x; // stay inside this cascade
    float sum = 0, still = 0, number = 0;
    [unroll] for (int y = -2; y <= 3; y++)
        [unroll] for (int x = -2; x <= 3; x++) {
            float2 t = base + float2(x, y);
            t.y = clamp(t.y, top, top + map.x - 1);
            float w = (x == -2 ? 1 - f.x : x == 3 ? f.x : 1) * (y == -2 ? 1 - f.y : y == 3 ? f.y : 1);
            sum += tex2Dlod(shadowMap, float4((t + 0.5) * texel, 0, 0)).x >= z - g.z + dot(g.xy, t - p) ? w : 0;
        }
#if KIND != 3
    if (marks) {
        still = sum;
        [branch] if (sum < 24.99) {
            [loop] for (int j = -2; j <= 3; j++)
                [loop] for (int i = -2; i <= 3; i++) {
                    float2 t = base + float2(i, j);
                    t.y = clamp(t.y, top, top + map.x - 1);
                    const float4 at = float4((t + 0.5) * texel, 0, 0);
                    const float n = tex2Dlod(marked, at).a, w = (i == -2 ? 1 - f.x : i == 3 ? f.x : 1) * (j == -2 ? 1 - f.y : j == 3 ? f.y : 1);
                    if (n > 0.002 && n < 0.24 && tex2Dlod(shadowMap, at).x < z - g.z + dot(g.xy, t - p)) {
                        still += w;
                        number = n;
                    }
                }
        }
    }
#endif
    return float3(sum / 25, still / 25, number);
}

#if KIND == 3
float light(float4 at, float3 dx, float3 dy, float deep) { // deep: a cascade's width against the depth the sun's view covers
    return lit(at.xy, at.z, slope(float3(dx.xy * deep, dx.z), float3(dy.xy * deep, dy.z), float4(1 / deep, 0, 0, 0), float4(0, 1 / deep, 0, 0), float4(0, 0, 1, 0))).x;
}
// For each cascade: where in the map, the depth there, and how far from its middle, squared.
float4 main(float4 first : TEXCOORD0, float4 second : TEXCOORD1, float4 third : TEXCOORD2) : COLOR {
    const float3 ax = ddx(first.xyz), ay = ddy(first.xyz), bx = ddx(second.xyz), by = ddy(second.xyz), cx = ddx(third.xyz), cy = ddy(third.xyz);
    if (third.w >= reach[2].w) return 1;
    const float3 far = sqrt(float3(reach[0].w, reach[1].w, reach[2].w));
    const bool one = first.w < reach[0].w, two = second.w < reach[1].w;
    // The last fifth of a cascade blends into the next, as on the ground.
    const float3 left = saturate((far - sqrt(max(float3(first.w, second.w, third.w), 0))) / far * 5);
    const float4 a = one ? float4(first.xyz, left.x) : two ? float4(second.xyz, left.y) : float4(third.xyz, left.z);
    const float4 b = one ? float4(second.xyz, far.y) : float4(third.xyz, two ? far.z : 0);
    // The sun sees 8 or 12 km deep. It matters little here: water casts no shadow itself.
    const float deep = 2 / 12000.0;
    const float s = light(a, one ? ax : two ? bx : cx, one ? ay : two ? by : cy, deep * (one ? far.x : two ? far.y : far.z));
    float other = 1;
    [branch] if (a.w < 1 && b.w > 0) other = light(b, one ? bx : cx, one ? by : cy, deep * b.w);
    return lerp(other, s, a.w);
}
#else
float4 result(float3 l, float a) { return marks ? float4(l, a) : float4(l.xxx, a); }

float viewZ(float2 uv) { return depthK.y / (tex2Dlod(depthMap, float4(uv, 0, 0)).x - depthK.x); }

// The step along the surface to the next pixel, on whichever side stays on the same surface.
float3 along(float3 at, float3 ray, float3 dray, float2 uv, float2 duv) {
    float3 next = (ray + dray) * viewZ(uv + duv) - at, prev = at - (ray - dray) * viewZ(uv - duv);
    return abs(next.z) < abs(prev.z) ? next : prev;
}

float4 light(float4 pos, float bend, float3 dx, float3 dy) {
    const float b = pow(bend, bias.z) * bias.x + bias.y;
    float3 s = lit(float2(dot(nearU, pos), dot(nearV, pos)), dot(nearZ, pos) - b, slope(dx, dy, nearU, nearV, nearZ));
#if KIND == 1 // blends into the next cascade
    const float fade = saturate((depthK.z - distance(pos.xyz, centre.xyz)) / depthK.w);
    const float3 other = lit(float2(dot(farU, pos), dot(farV, pos)), dot(farZ, pos) - b, slope(dx, dy, farU, farV, farZ));
    s = float3(lerp(other.xy, s.xy, fade), s.z ? s.z : other.z);
#elif KIND == 2 // the last cascade fades out
    // The map covers a sphere. The game fades over its thin outer shell, which reads as a line across the road. Distance
    // shrinks on screen, so an even fade needs even ratios: from a quarter of the way to where the view leaves the sphere.
    const float3 d = pos.xyz / length(pos.xyz);
    const float along = dot(d, centre.xyz);
    const float end = along + sqrt(max(0, along * along - dot(centre.xyz, centre.xyz) + depthK.z * depthK.z));
    const float fade = smoothstep(0, 1, saturate(log2(max(end, 0.001) / length(pos.xyz)) / 2));
    return result(float3(lerp(1, s.xy, fade), s.z), s.x);
#endif
    return result(s, s.x);
}

// Every map is drawn over the whole screen and the stencil keeps its own part. With old DXVK (2.5.1 in Proton 9, still
// 2.6.2) the card looks at the stencil only after the shader, from 2.7.1 on before. So the filter, nearly all of the cost,
// only runs where the pixel can be kept.
float4 main(float3 screen : TEXCOORD0, float3 ray : TEXCOORD1) : COLOR {
    const float2 uv = screen.xy / screen.z * toUv.xy + toUv.zw, duvx = ddx(uv), duvy = ddy(uv);
    const float3 r = ray / -ray.z, rx = ddx(r), ry = ddy(r);
    const float z = viewZ(uv);
    const float3 n = normalize(ray);
    const float4 pos = float4(n * z / -n.z, 1);
    const float3 a = pos.xyz - within.xyz, b = pos.xyz - before.xyz;
    float4 c = 1;
    [branch] if (dot(a, a) < within.w && !(b.z < 0 && dot(b, b) < before.w))
        c = light(pos, abs(n.z), along(pos.xyz, r, rx, uv, duvx), along(pos.xyz, r, ry, uv, duvy));
    return c;
}
#endif
