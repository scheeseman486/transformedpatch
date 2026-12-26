// The dark a car lays on the road, for frame generation: its soft shading and its shadow from the sun. Both go along with the car,
// but the road's motion vectors say they go along with the road, so a generated picture would have a hard-edged lighter strip there.
// There is no vector for it to give, so the generator never sees them: they are taken off the two real pictures, and put on the
// generated one where the car then is. See contact.cpp. Where nothing moves by itself, the factor is 1 and nothing changes.
// Flames, smoke, spray and the like have no one vector either, as the scene shows through them. They are left out in the same way:
// the generator gets the scene from before them, and the generated picture gets them drawn for its own moment (motion.cpp, particles.cpp).
#if KIND == 0 // the game's occlusion (3288e0a6), at half the size, twice: as it is, and without what moves by itself
sampler2D depth : register(s0);
sampler2D pattern : register(s1);
sampler2D distances : register(s2);
sampler2D movers : register(s3); // was.hlsl
float4 across : register(c1), up : register(c2), ahead : register(c3), offset : register(c4); // the projection
float4 back[4] : register(c5);
float4 repeat : register(c10);
float4 wide[4] : register(c11), close[4] : register(c15), wideReach : register(c20), closeReach : register(c21);

// The picture's distance there against the point's own, in radii; 1 if something that moves by itself is there
float2 look(float3 to, float reach) {
    const float3 q = to.x * across.xyw + to.y * up.xyw + to.z * ahead.xyw + offset.xyw;
    const float2 there = float2(q.x, -q.y) / q.z * 0.5 + 0.5;
    return float2((tex2Dlod(distances, float4(there, 0, 0)).x - to.z) / reach, tex2Dlod(movers, float4(there, 0, 0)).x < 20000);
}
float hides(float d) { // points in the open count against those that are hidden, so on level ground the two make nothing
    d *= d <= 0 ? 1.2 : 1;
    return d <= 1 ? d : 0;
}
float4 main(float2 uv : TEXCOORD0) : COLOR {
    const float4 p = (uv.x * 2 - 1) * back[0] + ((1 - uv.y) * 2 - 1) * back[1] + tex2Dlod(depth, float4(uv, 0, 0)).x * back[2] + back[3];
    const float3 at = p.xyz / p.w, turn = normalize(tex2Dlod(pattern, float4(uv * repeat.xy, 0, 0)).xyz * 2 - 1);
    float all = 0, still = 0;
    [unroll] for (int i = 0; i < 8; i++) {
        const float3 to = reflect(i < 4 ? close[i % 4].xyz : wide[i % 4].xyz, turn);
        const float reach = i < 4 ? closeReach[i % 4] : wideReach[i % 4];
        const float2 seen = look(at + to, reach);
        all += hides(seen.x);
        // What the ground there would do if the car weren't in the way: the reverse of what it does on the other side.
        const float2 other = look(at - to, reach);
        still += seen.y ? other.y ? 0 : hides(-other.x) : hides(seen.x);
    }
    still = tex2Dlod(movers, float4(uv, 0, 0)).x < 20000 ? all : min(still, all); // on the car itself it goes along with the car's own vectors
    return float4(1 - saturate(float2(all, still) * 0.25), 0, 1);
}
#elif KIND == 1 // aoblur.hlsl for both
sampler2D ao : register(s0);
sampler2D depth : register(s1);
float4 px : register(c0); // 1 / size
float4 main(float2 uv : TEXCOORD0) : COLOR {
    const float d = tex2Dlod(depth, float4(uv, 0, 0)).x, limit = abs(d) * 0.02 + 0.0001;
    float3 sum = float3(tex2Dlod(ao, float4(uv, 0, 0)).xy, 1);
    const float2 o[4] = {{1, 0}, {0, 1}, {1, 1}, {1, -1}};
    [unroll] for (int i = 0; i < 4; i++) {
        const float4 a = float4(uv + o[i] * px.xy, 0, 0), b = float4(uv - o[i] * px.xy, 0, 0);
        const float da = tex2Dlod(depth, a).x - d, db = tex2Dlod(depth, b).x - d;
        const float slope = abs(da + db) < limit;
        sum += float3(tex2Dlod(ao, a).xy, 1) * max(slope, abs(da) < limit) + float3(tex2Dlod(ao, b).xy, 1) * max(slope, abs(db) < limit);
    }
    return float4(sum.xy / sum.z, 0, 1);
}
#elif KIND == 2 // where the shading around here goes: with what moves nearby. Turning wheels are outvoted by the car they are on
sampler2D movers : register(s0);
float4 apart : register(c0); // two places looked at, in the picture; w: how little it takes to be outvoted
float4 main(float2 uv : TEXCOORD0) : COLOR {
    float2 mean = 0;
    [loop] for (int round = 0; round < 4; round++) {
        float3 sum = 0;
        [loop] for (int y = -4; y <= 4; y++)
            [loop] for (int x = -4; x <= 4; x++) {
                const float2 v = tex2Dlod(movers, float4(uv + float2(x, y) * apart.xy, 0, 0)).xy, off = v - mean;
                float w = (v.x < 20000) / (x * x + y * y + 0.25);
                if (round) w /= 1 + dot(off, off) * apart.w;
                sum += float3(v, 1) * w;
            }
        mean = sum.xy / max(sum.z, 1e-6);
    }
    return float4(mean, 0, 0);
}
#elif KIND == 5 // the sun's share of the light if nothing that moves by itself were in the way, before occlusion and fog, halved; 1
// on what does move by itself. Alpha: how much of it the shadows of those keep away. The first goes along with the ground, with all its
// grain and glints, the second with the caster. As one factor, the shadow took glints along, which showed as bright specks in it.
sampler2D lit : register(s0);   // filtered
sampler2D sun : register(s1);   // filtered. Without those shadows
sampler2D moving : register(s2); // KIND 6's
sampler2D motion : register(s3);
sampler2D mask : register(s4);  // KIND 7's
sampler2D movers : register(s5);
float4 px : register(c0); // half a pixel
float4 main(float2 uv : TEXCOORD0) : COLOR {
    const float4 at = float4(uv, 0, 0);
    const float2 m = tex2Dlod(mask, at).xy;
    const float away = m.x > 0.01 ? saturate(1 - m.y / m.x) : 0;
    // A shadow that goes the same way as what it falls on is best left there, by that one's vectors: what moves by itself shades
    // itself too, such as the islands in the menus. Within half a pixel it is the same way, from one and a half on it isn't.
    const float2 way = tex2Dlod(moving, at).xy - tex2Dlod(motion, at).xy;
    float3 is = 0, all = 0; // smoothed a little, as the antialiased picture is
    [unroll] for (int i = 0; i < 4; i++) {
        const float4 to = float4(uv + px.xy * float2(i % 2 * 2 - 1, i / 2 * 2 - 1), 0, 0);
        is += max(tex2Dlod(lit, to).rgb, 0);
        all += max(tex2Dlod(sun, to).rgb, 0);
    }
    const float3 share = saturate(all / max(is + all * away, 1e-6));
    return float4(tex2Dlod(movers, at).x < 20000 ? 1 : share * 0.49, away * saturate(length(way) - 0.5));
}
#elif KIND == 6 // what moves by itself, and now also its shadow, which goes along with it
sampler2D movers : register(s0);
sampler2D depth : register(s1);
sampler2D mask : register(s2);
sampler2D ways : register(s3); // was.hlsl's x, y and z for everything with a number
float4 lens : register(c0);
float4 main(float2 uv : TEXCOORD0) : COLOR {
    const float2 own = tex2Dlod(movers, float4(uv, 0, 0)).xy;
    uv += 0.25 / lens.zw;
    const float number = round(tex2Dlod(mask, float4(uv, 0, 0)).b * 255);
    if (own.x < 20000 || number < 1) return float4(own, 0, 0);
    const float far = lens.y / min(tex2Dlod(depth, float4(uv, 0, 0)).r - lens.x, -1e-7), row = (number - 0.5) / 60;
    const float2 at = float2(uv.x * 2 - 1, 1 - uv.y * 2);
    const float4 p = float4(at * far, far, 1);
    const float was = dot(p, tex2Dlod(ways, float4(row, 2.5 / 3, 0, 0)));
    const float2 to = float2(dot(p, tex2Dlod(ways, float4(row, 0.5 / 3, 0, 0))), dot(p, tex2Dlod(ways, float4(row, 1.5 / 3, 0, 0)))) / max(was, 1e-3);
    return was > 1e-3 ? float4((to - at) * float2(lens.z, -lens.w), 0, 0) : 30000;
}
#elif KIND == 7 // the shadow mask as it is without what moves by itself; beside it the one with it, and the numbers
sampler2D mask : register(s0);
float4 main(float2 uv : TEXCOORD0) : COLOR {
    const float4 m = tex2D(mask, uv);
    return float4(m.g, m.r, m.b, m.g); // the light only reads the first
}
#elif KIND == 8 // how much light occlusion leaves, where the ground can still be seen in the end. Alpha 0 where it can't: there red is
// 0 in the shadow of something that moves by itself. Water looks its own shadows up, so the mask has nothing of them.
sampler2D depth : register(s0);   // with everything solid in it
sampler2D early : register(s1);   // the distances the occlusion was made from, at half the size
sampler2D shading : register(s2);
float4 tint : register(c0); // how dark full occlusion is; 1 / the shadow map's width
float4 lens : register(c1); // depth = x + y / distance; 1 / half the size
sampler2D shadowMap : register(s3);
sampler2D marks : register(s4);
float4 maps[12] : register(c4); // the sun's, the finest first: from the view to across, down and depth
float4 tops : register(c16);    // where each starts, down
float4 view : register(c17);    // half the view's width and height at distance 1; how many maps are on top of each other; the least depth between a thing and its shadow
float shaded(float2 uv, float far) { // how much of the shadow filter's five pixels is (shadow.hlsl)
    const float4 p = float4((uv.x * 2 - 1) * view.x * far, (1 - uv.y * 2) * view.y * far, -far, 1);
    float4 at = 0; // z: its depth there; w: whether there is one. A map that isn't there is all 0, and has nothing in it
    [unroll] for (int i = 3; i >= 0; i--) {
        const float3 to = float3(dot(maps[i * 3], p), dot(maps[i * 3 + 1], p), dot(maps[i * 3 + 2], p));
        at = max(abs(to.x - 0.5), abs((to.y - tops[i]) * view.z - 0.5)) < 0.495 ? float4(to, 1) : at;
    }
    float sum = 0;
    [unroll] for (int y = -1; y <= 1; y++)
        [unroll] for (int x = -1; x <= 1; x++) {
            const float4 to = float4(at.xy + float2(x, y * view.z) * tint.w * 1.67, 0, 0);
            const float n = tex2Dlod(marks, to).a;
            sum += (n > 0.002) * (n < 0.24) * (tex2Dlod(shadowMap, to).x < at.z - view.w);
        }
    return at.w * sum / 9;
}
float4 main(float2 uv : TEXCOORD0) : COLOR {
    // Water, lava and glowing models come later and hide the ground with its shading. They are nearer than anything was. The sky is not.
    const float now = abs(lens.y / min(tex2Dlod(depth, float4(uv, 0, 0)).r - lens.x, -1e-7));
    const float2 h = lens.zw * 0.5;
    const float4 was = abs(float4(tex2Dlod(early, float4(uv + h, 0, 0)).x, tex2Dlod(early, float4(uv - h, 0, 0)).x, tex2Dlod(early, float4(uv + float2(h.x, -h.y), 0, 0)).x, tex2Dlod(early, float4(uv + float2(-h.x, h.y), 0, 0)).x));
    [branch] if (now < min(min(min(was.x, was.y), min(was.z, was.w)) * 0.98, 5000)) return float4(1 - shaded(uv, now), 1, 1, 0);
    const float2 a = tex2Dlod(shading, float4(uv, 0, 0)).xy;
    const float3 f = lerp(tint.rgb, 1, a.x * a.x) / max(lerp(tint.rgb, 1, a.y * a.y), 0.01);
    return float4(clamp(f, 0.004, 1), 1);
}
#elif KIND == 12 // the distances before water, for KIND 11. Below 0 where something that moves by itself is
sampler2D early : register(s0);
sampler2D share : register(s1); // KIND 5's
float4 size : register(c0);     // 1 / this one's
float4 main(float2 uv : TEXCOORD0) : COLOR {
    // Near things are two pixels wider than they are, as the pictures' edges are soft and not quite where the distance changes.
    float d = abs(tex2Dlod(early, float4(uv, 0, 0)).x), own = 0;
    [unroll] for (int i = 0; i < 4; i++) {
        const float2 o = (i < 2 ? float2(i * 2 - 1, 0) : float2(0, i * 2 - 5)) * size.xy;
        d = min(d, abs(tex2Dlod(early, float4(uv + o, 0, 0)).x));
        own = max(own, tex2Dlod(share, float4(uv + o / 2, 0, 0)).r);
    }
    return own > 0.5 ? -d : d;
}

#else
// Shading belongs on the scene's light, and flames and splashes in it, but the pictures are finished: exposed, bent by the game's
// brightness curve, with bloom on top, and graded. So the same is done here to the light with and without them, and the picture gets
// the difference. For the generated one the light is found by taking its colour back through all that.
float4 there : register(c0);   // the scene's light; what it was before flames and the like, and those half a frame ago; z: for tests, 1: only those, 2: what is done to water: red ours, green by the ground below, blue nothing in front; w: the second also for the last frame
float4 size : register(c2);    // 1 / the scene's; which have any shading: this frame, the last
float4 curveA : register(c3);  // see hdr_curve.hlsl. A, B, C*B, D*E
float4 curveB : register(c4);  // D*F, E/F, white, gamma
float4 bloomScale : register(c5); // w: how far faded out
float4 pivot : register(c6);   // where HDR goes straight on: input, output, slope there; how much grading
float4 peak : register(c7);    // HDR: where easing starts, the room above that, 1 / room; the scene's white in nits, 0 without HDR
sampler2D bloom : register(s6); // alpha: exposure
sampler3D grading : register(s7);

float3 finished(float3 x, float3 glow) { // light to picture. HDR: 1 = the scene's white, before easing
    const float3 y = ((x * (curveA.x * x + curveA.z) + curveA.w) / (x * (curveA.x * x + curveA.y) + curveB.x) - curveB.y) / curveB.z;
    const float3 e = pow(max(y * (1 - bloomScale.w) + glow, 0), 1 / curveB.w), g = saturate(lerp(e, tex3Dlod(grading, float4(e, 0)).rgb, pivot.w));
    if (!peak.w) return g;
    const float3 on = (x > pivot.x ? max(pivot.y + pivot.z * (x - pivot.x), y) : y) * (1 - bloomScale.w) + glow;
    const float3 seen = pow(g, 2.2), plain = pow(saturate(e), 2.2), gain = plain > 1e-4 ? min(seen / max(plain, 1e-4), 4) : 1;
    const float3 l = seen + max(pow(max(on, 0), 2.2 / curveB.w) - plain, 0) * gain;
    const float own = max(seen.r, max(seen.g, seen.b));
    return pow(seen * (own > 1e-6 ? max(l.r, max(l.g, l.b)) / own : 1), 1 / 2.2);
}
float3 straight(float3 e, float3 glow) { // and back, without the grading
    const float3 y = max((pow(max(e, 0), curveB.w) - glow) / max(1 - bloomScale.w, 0.01), 0);
    const float3 k = min(y * curveB.z + curveB.y, 0.98), a = curveA.x * (1 - k), b = curveA.z - k * curveA.y, c = curveA.w - k * curveB.x;
    return y > pivot.y ? pivot.x + (y - pivot.y) / pivot.z : max((sqrt(max(b * b - 4 * a * c, 0)) - b) / (2 * a), 0);
}
float most(float3 c) { return max(c.r, max(c.g, c.b)); }

float3 light(float3 pq) { // HDR10 to gamma 2.2, 1 = the scene's white
    const float3 e = pow(max(pq, 0), 1 / 78.84375);
    float3 n = pow(max(e - 0.8359375, 0) / (18.8515625 - 18.6875 * e), 1 / 0.1593017578125) * 10000 / peak.w;
    n = max(float3(dot(n, float3(1.660491, -0.587641, -0.072850)), dot(n, float3(-0.124550, 1.132900, -0.008349)), dot(n, float3(-0.018151, -0.100579, 1.118730))), 0);
    const float top = most(n);
    if (top > peak.x) n *= (peak.x - log(max(1 - (top - peak.x) * peak.z, 0.001)) * peak.y) / top;
    return pow(n, 1 / 2.2);
}
float3 code(float3 c) {
    float3 n = pow(max(c, 0), 2.2);
    const float top = most(n);
    if (top > peak.x) n *= (peak.x + peak.y * (1 - exp((peak.x - top) * peak.z))) / top;
    n = float3(dot(n, float3(0.627404, 0.329283, 0.043313)), dot(n, float3(0.069097, 0.919540, 0.011362)), dot(n, float3(0.016391, 0.088013, 0.895595)));
    const float3 y = pow(saturate(n * peak.w / 10000), 0.1593017578125);
    return pow((0.8359375 + 18.8515625 * y) / (1 + 18.6875 * y), 78.84375);
}
// What a picture has beyond what its light explains stays, but dims along with it.
float3 instead(float3 picture, float3 was, float3 now) { return now + (picture - was) * saturate(most(now) / max(most(was), 1e-3)); }

#if KIND == 13 // the interface onto a generated picture, see overlay.h. c7 is for its white, which isn't eased
sampler2D picture : register(s0); // the generated one, without
sampler2D screen : register(s1);  // the real one with it
sampler2D bare : register(s2);    // and without
sampler2D back : register(s3);    // our back buffer. Alpha: how much of the scene shows through
float4 main(float2 uv : TEXCOORD0) : COLOR {
    const float4 at = float4(uv, 0, 0);
    const float3 p = tex2Dlod(picture, at).rgb, s = tex2Dlod(screen, at).rgb, b = tex2Dlod(bare, at).rgb;
    const float shows = saturate(tex2Dlod(back, at).a);
    [branch] if (shows > 0.998 && all(abs(s - b) < 0.002)) return float4(p, 1);
    return float4(peak.w ? code(light(s) + (light(p) - light(b)) * shows) : s + (p - b) * shows, 1);
}
#elif KIND == 3 // off a real picture
sampler2D picture : register(s0); // it has no interface
sampler2D left : register(s1); // KIND 8's
sampler2D scene : register(s2);
sampler2D before : register(s3); // the scene without flames and the like
sampler2D share : register(s4); // KIND 5's
float4 main(float2 uv : TEXCOORD0) : COLOR {
    const float4 at = float4(uv, 0, 0);
    const float3 c = tex2Dlod(picture, at).rgb;
    if (!there.x) return float4(c, 1);
    const float4 o = size.z ? tex2Dlod(left, at) : 1, s = tex2Dlod(share, at);
    const float3 f = max(lerp(1, o.rgb, o.a) * (s.r < 0.5 ? 1 - s.rgb / 0.49 * s.a * o.a : 1), 0.004), all = min(max(tex2Dlod(scene, at).rgb, 0), 65504), solid = there.y ? min(max(tex2Dlod(before, at).rgb, 0), 65504) : all;
    [branch] if (all(f > 0.999) && all(abs(all - solid) <= all * 0.002)) return float4(c, 1);
    const float4 b = tex2Dlod(bloom, at);
    const float3 glow = b.rgb * bloomScale.rgb, to = instead(peak.w ? light(c) : c, finished(all * b.a, glow), finished(solid * b.a / f, glow));
    return float4(peak.w ? code(to) : to, 1);
}
#else // onto the generated one. KIND 10 finds what water shows, 11 where that is in the real ones, 9 how much there is to do, 14 what a car hid, and 4 does it
sampler2D picture : register(s0);
#if KIND == 11
sampler2D early : register(s1); // KIND 12's
sampler2D earlyWas : register(s2);
#endif
sampler2D left : register(s3);
sampler2D leftWas : register(s4);
sampler2D way : register(s5);
sampler2D layer : register(s8);
sampler2D before : register(s9);
sampler2D beforeWas : register(s10); // the last frame's
sampler2D motion : register(s11);
sampler2D depth : register(s12);
sampler2D share : register(s13); // KIND 5's
sampler2D shareWas : register(s14);
#if KIND == 10
sampler2D early : register(s15); // the distances before water
#elif KIND == 11
sampler2D below : register(s15); // KIND 10's
#elif KIND == 9
sampler2D below : register(s15); // KIND 11's
#else
sampler2D found : register(s15); // KIND 9's, and for 4 KIND 14's
#endif
float4 toX : register(c8); // was.hlsl's
float4 toY : register(c9);
float4 toZ : register(c10);
float4 lens : register(c11);

#if KIND == 9 || KIND == 10 || KIND == 11 || KIND == 14
float2 stood(float2 uv, float far) { // where a point of the standing world was in the last picture
    const float4 p = float4(float2(uv.x * 2 - 1, 1 - uv.y * 2) * far, far, 1);
    return float2(dot(p, toX), dot(p, toY)) / max(dot(p, toZ), 1e-3) * float2(0.5, -0.5) + 0.5;
}
float2 camera(float2 uv, float d) { return stood(uv, lens.y / min(d - lens.x, -1e-7)); }
// Where this point of the ground or the water was in the last picture. It may have left this one: then as far as the plane at the edge goes on.
float2 origin(float2 q) {
    const float2 edge = clamp(q, size.xy * 0.5, 1 - size.xy * 0.5), was = edge + tex2Dlod(motion, float4(edge, 0, 0)).xy * size.xy, beyond = (q - edge) / size.xy;
    const float far = length(beyond);
    [branch] if (far < 0.01) return was;
    const float d = tex2Dlod(depth, float4(edge, 0, 0)).x, inside = tex2Dlod(depth, float4(edge - beyond / far * 64 * size.xy, 0, 0)).x;
    return was + camera(q, d + (d - inside) * far / 64) - camera(edge, d);
}
bool within(float2 uv) { return all(uv == saturate(uv)); }
#endif

#if KIND == 10
// Clear water shows the ground below, which is further away and moves less than the surface does. Opaque water shows its foam. So both
// are tried, and the one that makes the two real pictures agree is what is seen here. Out: z: above 0 if
// the ground is seen; w: 1 if nothing stands in front of the water around here, other than what moves by itself.
// Glints are never in the same place twice and say nothing, so one point can't say much, and where neither agrees it is the ground:
// its places in the two pictures are closer together.
float2 differs(float2 q, float2 r) {
    const float2 l = float2(tex2Dlod(left, float4(q, 0, 0)).a, tex2Dlod(leftWas, float4(r, 0, 0)).a);
    const float3 z = tex2Dlod(before, float4(q, 0, 0)).rgb, a = tex2Dlod(beforeWas, float4(r, 0, 0)).rgb;
    const float3 d = abs(a - z) / (abs(a) + abs(z) + 0.02);
    return within(q) && within(r) && max(l.x, l.y) < 0.1 ? float2(min(dot(d, 1.0 / 3), 0.3), 1) : 0;
}
// Water is flat, and depth goes evenly over a flat surface. Anything in front of it is a step.
float open(float2 uv, float2 by) {
    const float4 one = float4(uv + by, 0, 0), two = float4(uv - by, 0, 0);
    const float2 own = float2(max(tex2Dlod(share, one).r, tex2Dlod(shareWas, one).r), max(tex2Dlod(share, two).r, tex2Dlod(shareWas, two).r));
    const float2 solid = float2(max(tex2Dlod(left, one).a, tex2Dlod(leftWas, one).a), max(tex2Dlod(left, two).a, tex2Dlod(leftWas, two).a));
    const float3 d = lens.x - float3(tex2Dlod(depth, one).x, tex2Dlod(depth, float4(uv, 0, 0)).x, tex2Dlod(depth, two).x);
    if (any(solid * (own < 0.5) * float2(within(one.xy), within(two.xy)) > 0.1)) return 0;
    return max(own.x, own.y) > 0.5 || !within(one.xy) || !within(two.xy) || abs(d.x + d.z - 2 * d.y) < 0.25 * abs(d.y);
}
float4 main(float2 uv : TEXCOORD0) : COLOR {
    float2 top = 0, ground = 0;
    [loop] for (int n = 0; n < 5; n++) {
        const float2 g = uv + ground, on_ = clamp(g, size.xy, 1 - size.xy);
        top += uv - (uv + top + origin(uv + top)) / 2;
        ground += uv - (g + stood(g, abs(tex2Dlod(early, float4(on_, 0, 0)).x))) / 2;
    }
    // Near the edge the surface is past it in one of the two. What is seen there is what is seen next to it.
    const float2 past = max(abs(top + uv - 0.5), abs(uv - top - 0.5)) - 0.5 + 60 * size.xy, middle = uv - max(past, 0) * (uv < 0.5 ? -1 : 1);
    float4 sum = 0;
    [loop] for (int y = -2; y < 2; y++)
        [loop] for (int x = -2; x < 2; x++) {
            const float2 at = middle + float2(x + 0.5, y + 0.5) * 36 * size.xy;
            sum += float4(differs(at + top, at - top), differs(at + ground, at - ground));
        }
    const float2 d = sum.xz / max(sum.yw, 1);
    const float seen = sum.w < 2 ? -1 : sum.y < 2 ? 1 : clamp((d.x * 1.6 + 0.004 - d.y) / (d.x + d.y + 0.01) * 4, -1, 1);
    float free = 1;
    [loop] for (int i = 0; i < 12; i++) {
        const float far = i % 4 + 1, way_ = i / 4;
        free *= open(uv, way_ < 1 ? top * far / 4 : float2(way_ < 2, way_ > 1.5) * far * 5 * size.xy);
    }
    return float4(0, 0, seen, free);
}
#elif KIND == 11
// Which point of the ground below is seen here. Near ground hides what is behind it, at another place in each picture. So this goes from
// the surface on down, a few pixels at a time, for as long as one of the two shows something further away: up to there nothing is in
// the way. Out: how far that point goes until the picture; 1: the last shows it, 2: this one, 3: both, 0.2: neither. Below 0: but the
// surface is what is seen.
float then(float2 q, float far) { return dot(float4(float2(q.x * 2 - 1, 1 - q.y * 2) * far, far, 1), toZ); } // its distance in the last picture
bool fits(sampler2D from, float2 at, float far, float slack) { // slack is in 1 / distance, as that is what goes evenly over a picture. Above 1: any will do
    const float2 o = size.xy, p = float2(o.x, -o.y);
    const float4 d = float4(tex2Dlod(from, float4(at + o, 0, 0)).x, tex2Dlod(from, float4(at - o, 0, 0)).x, tex2Dlod(from, float4(at + p, 0, 0)).x, tex2Dlod(from, float4(at - p, 0, 0)).x), t = 1 / max(abs(d), 1e-3);
    return within(at) && all(d > 0) && (slack > 1 || (1 / far > min(min(t.x, t.y), min(t.z, t.w)) * 0.97 - slack && 1 / far < max(max(t.x, t.y), max(t.z, t.w)) * 1.03 + slack));
}
float4 main(float2 uv : TEXCOORD0) : COLOR {
    const float4 g = tex2Dlod(below, float4(uv, 0, 0));
    const float2 half_ = tex2Dlod(way, float4(uv, 0, 0)).xy * size.xy * 0.5;
    [branch] if (max(tex2Dlod(left, float4(uv - half_, 0, 0)).a, tex2Dlod(leftWas, float4(uv + half_, 0, 0)).a) > 0.5) return float4(0, 0, -1, 0); // no water
    const float top = 1.1 * max(abs(tex2Dlod(depth, float4(uv, 0, 0)).x - lens.x) / abs(lens.y), 1e-5);
    float t = top, by = top / 12, best = 0;
    float2 o = 0, found = 0;
    [loop] for (int n = 0; n < 24; n++) {
        const float far = 1 / max(t, 1e-5);
        o += uv - (uv + o + stood(uv + o, far)) / 2;
        o += uv - (uv + o + stood(uv + o, far)) / 2;
        // Behind what moves by itself a picture doesn't say. Past this one's edge the ground goes on as it is there.
        const float2 q = uv + o, r = uv - o;
        const float now = tex2Dlod(early, float4(clamp(q, size.xy, 1 - size.xy), 0, 0)).x, was = within(r) && (within(q) || now < 0) ? tex2Dlod(earlyWas, float4(r, 0, 0)).x : -1;
        const float next = max(now, was * far / max(then(q, far), 1e-3)); // what the one that sees further shows
        const bool there_ = next > 0 && next < far * 1.01;
        if (there_) best = max(t, 1e-5), found = o;
        if (best > 0) by /= 2;
        // Not past what is shown here: a few pixels on may already be beside it.
        t = there_ ? t + by : next > 0 ? max(t - by, 1 / next) : t - by;
    }
    const float2 q = uv + found;
    const bool past = !within(q), now = past ? tex2Dlod(early, float4(clamp(q, size.xy, 1 - size.xy), 0, 0)).x > 0 : fits(early, q, 1 / best, top * 0.02), was = fits(earlyWas, uv - found, then(q, 1 / best), past ? 2 : top * 0.02);
    if (!best || !(now || was)) return float4(9, 9, g.z > 0 ? 0.2 : -0.2, g.w);
    return float4(found, (was ? now ? 3 : 1 : 2) * (g.z > 0 ? 1 : -1), g.w);
}
#elif KIND == 9
float apart(float3 c, float3 one, float3 two) { // from what lies between those two
    const float3 across = two - one;
    return length(c - one - across * saturate(dot(c - one, across) / max(dot(across, across), 1e-6))) / (0.05 + 0.25 * length(across));
}

// Alpha from 1: how much light is left; to 2 at the edges of what moves by itself. Alpha 0 to -1: water; how much of it is ours, and its light.
float edge(float2 there_, float2 then) {
    float4 least = 1, most_ = 0; // of the occlusion; whether it is what moves by itself
    [loop] for (int v = -1; v <= 1; v++)
        [loop] for (int u = -1; u <= 1; u++) {
            const float4 a = float4(there_ + float2(u, v) * size.xy, 0, 0), z = float4(then + float2(u, v) * size.xy, 0, 0);
            const float4 o = tex2Dlod(left, a), was = tex2Dlod(leftWas, z);
            const float4 s = float4(lerp(1, o.rgb, o.a), tex2Dlod(share, a).r > 0.5), t = float4(lerp(1, was.rgb, was.a), tex2Dlod(shareWas, z).r > 0.5);
            least = min(least, min(s, t));
            most_ = max(most_, max(s, t));
        }
    return saturate(max(most(most_.rgb - least.rgb), most_.w - least.w) * 8 - 1);
}
float4 main(float2 uv : TEXCOORD0) : COLOR {
    const float2 half_ = tex2Dlod(way, float4(uv, 0, 0)).xy * size.xy * 0.5;
    const float4 now = size.z ? tex2Dlod(left, float4(uv - half_, 0, 0)) : 1, was = size.w ? tex2Dlod(leftWas, float4(uv + half_, 0, 0)) : 1;
    const float4 dark = tex2Dlod(share, float4(uv - half_, 0, 0)), darkWas = tex2Dlod(shareWas, float4(uv + half_, 0, 0));
    const float away = (dark.a * now.a + darkWas.a * was.a) / 2; // of the sun
    const bool wet = there.w && max(now.a, was.a) < 0.5;
    float3 f = (lerp(1, now.rgb, now.a) + lerp(1, was.rgb, was.a)) / 2;
    [branch] if (!wet && away < 0.003) return float4(f, 1 + (there.w && any(f < 0.95) ? edge(uv - half_, uv + half_) : 0));

    float2 q = uv, r = uv; // where it is in this picture and in the last one
    [loop] for (int n = 0; n < 5; n++) {
        r = origin(q);
        q += uv - (q + r) / 2;
    }
    const float2 qTop = q, rTop = r;
    float free = 0;
    bool has = true, hasWas = true, neither = false; // which of the two shows it
    [branch] if (wet) {
        const float4 g = tex2Dlod(below, float4(uv, 0, 0));
        if (g.z > 0) q = uv + g.xy, r = uv - g.xy, has = g.z > 1.5, hasWas = g.z > 2.5 || abs(g.z - 1) < 0.5, neither = g.z < 0.5;
        // The soft edge of what moves by itself is the generator's.
        float own_ = 0;
        [loop] for (int j = 0; j < 4; j++) {
            const float2 o = (j < 2 ? float2(j * 6 - 3, 0) : float2(0, j * 6 - 15)) * size.xy;
            own_ = max(own_, max(tex2Dlod(share, float4(uv - half_ + o, 0, 0)).r, tex2Dlod(shareWas, float4(uv + half_ + o, 0, 0)).r));
        }
        free = saturate(g.w * 4 - 3) * (own_ < 0.5);
    }
    const float4 sr = tex2Dlod(shareWas, float4(r, 0, 0)), sq = tex2Dlod(share, float4(q, 0, 0));
    [branch] if (!wet) {
        // The sun's share of the light on this very ground. Where the car was in the way, that of the ground the shadow lay on.
        float4 sum = 0;
        if (within(r) && sr.r < 0.5) sum += float4(sr.rgb, 1);
        if (within(q) && sq.r < 0.5) sum += float4(sq.rgb, 1);
        if (!sum.w && dark.r < 0.5) sum += float4(dark.rgb, 1);
        if (!sum.w && darkWas.r < 0.5) sum += float4(darkWas.rgb, 1);
        f *= max(1 - sum.rgb / max(sum.w, 1) / 0.49 * away, 0.004);
        return float4(f, 1 + (any(f < 0.95) ? edge(uv - half_, uv + half_) : 0));
    }

    // Waves and glints don't move the way the surface does, so two pictures of water don't match. A mix of them loses contrast,
    // up to a line near the edge past which only one picture has the water. So all of it comes from one: the older, which still
    // has what the camera drives past. What is in front of water stays the generator's: there its colour is neither one's.
    // Glass and lamps are drawn as late as water is. They don't move the way the standing world does: neither as something at their
    // own place nor, like clear water, as the ground below. They and the part of the boat under water go along with the boat.
    const float2 here = uv - half_, m = tex2Dlod(motion, float4(here, 0, 0)).xy, m1 = m - (stood(here, lens.y / min(tex2Dlod(depth, float4(here, 0, 0)).x - lens.x, -1e-7)) - here) / size.xy, m2 = m + 2 * tex2Dlod(below, float4(here, 0, 0)).xy / size.xy;
    const bool mine = dark.r > 0.5 || min(dot(m1, m1), dot(m2, m2)) > 6 + 0.02 * dot(m, m), mineWas = darkWas.r > 0.5;
    // So do its shadows, on the water and on the bottom, but not what they fall on: in the shadow, water has to come from the shadow.
    const float shade = max(dark.a, 1 - now.r), shadeWas = max(darkWas.a, 1 - was.r);
    const float dim = (shade + shadeWas) / 2;
    const float3 along = tex2Dlod(beforeWas, float4(uv + half_, 0, 0)).rgb, alongNow = tex2Dlod(before, float4(uv - half_, 0, 0)).rgb;
    const float4 lr = tex2Dlod(leftWas, float4(r, 0, 0)), lq = tex2Dlod(left, float4(q, 0, 0));
    // The boat's edge is soft: not within two pixels of it.
    float2 by = float2(tex2Dlod(shareWas, float4(r - float2(0, 2) * size.xy, 0, 0)).r, tex2Dlod(share, float4(q - float2(0, 2) * size.xy, 0, 0)).r);
    by = max(by, float2(tex2Dlod(shareWas, float4(r - float2(2, 0) * size.xy, 0, 0)).r, tex2Dlod(share, float4(q - float2(2, 0) * size.xy, 0, 0)).r));
    by = max(by, float2(tex2Dlod(shareWas, float4(r + float2(2, 0) * size.xy, 0, 0)).r, tex2Dlod(share, float4(q + float2(2, 0) * size.xy, 0, 0)).r));
    const bool wetR = within(r) && lr.a < 0.1, old = wetR && hasWas && max(sr.r, by.x) < 0.5, fresh = within(q) && has && lq.a < 0.1 && max(sq.r, by.y) < 0.5;
    // Which of the two: the older. At the soft edge of a shadow, as much of each as makes this much shadow.
    const float dimR = max(sr.a, 1 - lr.r), dimQ = max(sq.a, 1 - lq.r), across = dimR - dimQ;
    const float older = old && fresh ? abs(across) > 0.1 ? saturate((dim - dimQ) / across) : 1 : old;
    const float with = mine || mineWas ? 1 : saturate(dim * 4) * (old || fresh ? saturate((dim - lerp(dimQ, dimR, older)) * 4 - 1) : 1);
    // Under the boat it may be in neither: the boat was in the way, and now it is past the edge. Then its mirror image there.
    const float2 back = clamp(q, 0, 1) * 2 - q, miss = (uv - (q + r) / 2) / size.xy;
    const float4 lb = tex2Dlod(left, float4(back, 0, 0));
    const bool mirror = lb.a < 0.1 && lb.r > 0.9;
    const float3 a = tex2Dlod(beforeWas, float4(r, 0, 0)).rgb, z = tex2Dlod(before, float4(back, 0, 0)).rgb;
    float ours = 0;
    [branch] if (with < 1 && dot(miss, miss) < 4 && (old || fresh || mirror || wetR)) {
        // The generator's colour lies between those two places, or is the one beside the boat, even if it took the boat for water.
        const float4 b = tex2Dlod(bloom, float4(uv, 0, 0));
        const float3 p = tex2Dlod(picture, float4(uv, 0, 0)).rgb, c = peak.w ? light(p) : p, glow = b.rgb * bloomScale.rgb;
        float off = apart(c, finished((within(r) ? a : z) * b.a, glow), finished((within(q) || !within(r) ? z : a) * b.a, glow));
        off = min(off, apart(c, finished(along * b.a, glow), finished(alongNow * b.a, glow)));
        // It went by the surface.
        const float3 aTop = tex2Dlod(beforeWas, float4(rTop, 0, 0)).rgb, zTop = tex2Dlod(before, float4(qTop, 0, 0)).rgb;
        off = min(off, apart(c, finished((within(rTop) ? aTop : zTop) * b.a, glow), finished((within(qTop) || !within(rTop) ? zTop : aTop) * b.a, glow)));
        ours = neither ? 0 : max(saturate(2 - off), free);
    }
    if (there.z > 1.5) return float4(max(ours, with), dot(q - qTop, q - qTop) > 0, free, -1);
    return float4(lerp(old || fresh ? lerp(z, a, older) : mirror ? z : a, (mineWas && !mine) || (mine == mineWas && shadeWas >= shade) ? along : alongNow, with), -max(ours, with));
}
#elif KIND == 14
// Ground that a car hid in one of the two real pictures. The generator only knows the car as this one shows it. While it turns, some of
// what the last one shows of it is out of sight by now, and that was left on the ground as a faint copy of the tyre's edge.
float apart(float3 c, float3 one, float3 two) { // from what lies between those two
    const float3 across = two - one;
    return length(c - one - across * saturate(dot(c - one, across) / max(dot(across, across), 1e-6))) / (0.05 + 0.25 * length(across));
}
float3 bare(float3 c, float4 l, float4 sun) { // light without the shading that goes along with things. The same as KIND 3
    return min(max(c, 0), 65504) / max(lerp(1, l.rgb, l.a) * (sun.r < 0.5 ? 1 - sun.rgb / 0.49 * sun.a * l.a : 1), 0.004);
}
bool near(sampler2D from, float2 at) { // whether something that moves by itself is there, or within two pixels
    const float2 o = 2 * size.xy;
    return max(max(tex2Dlod(from, float4(at.x - o.x, at.y, 0, 0)).r, tex2Dlod(from, float4(at.x + o.x, at.y, 0, 0)).r), max(tex2Dlod(from, float4(at.x, at.y - o.y, 0, 0)).r, tex2Dlod(from, float4(at.x, at.y + o.y, 0, 0)).r)) > 0.5;
}
float4 main(float2 uv : TEXCOORD0) : COLOR {
    const float4 at = float4(uv, 0, 0), is = tex2Dlod(found, at);
    const float2 half_ = tex2Dlod(way, at).xy * size.xy * 0.5, m = tex2Dlod(motion, at).xy * size.xy * 0.5;
    [branch] if (is.a < 0.5 || !any(half_) || near(share, uv - half_) || near(shareWas, uv + half_)) return is; // water; nothing moves here; that itself
    [branch] if (!near(shareWas, uv + m) && !near(share, uv - m) && tex2Dlod(share, at).r < 0.5) return is;
    float2 q = uv, r = uv; // where the ground is in this picture and in the last one
    [loop] for (int n = 0; n < 5; n++) {
        r = origin(q);
        q += uv - (q + r) / 2;
    }
    const float2 miss = (uv - (q + r) / 2) / size.xy;
    const float4 sq = tex2Dlod(share, float4(q, 0, 0)), sr = tex2Dlod(shareWas, float4(r, 0, 0));
    const bool now = within(q) && sq.r < 0.5 && !near(share, q), was = within(r) && sr.r < 0.5 && !near(shareWas, r);
    [branch] if (now == was || dot(miss, miss) > 0.25) return is;
    // Only one shows it. Then all of it comes from that one, if what the generator has is half ground and half the car in the other.
    const float4 b = tex2Dlod(bloom, at);
    const float3 p = tex2Dlod(picture, at).rgb, c = peak.w ? light(p) : p, glow = b.rgb * bloomScale.rgb;
    const float3 a = bare(tex2Dlod(beforeWas, float4(r, 0, 0)).rgb, tex2Dlod(leftWas, float4(r, 0, 0)), sr), z = bare(tex2Dlod(before, float4(q, 0, 0)).rgb, tex2Dlod(left, float4(q, 0, 0)), sq);
    const float3 ground = finished((now ? z : a) * b.a, glow), car = finished((now ? a : z) * b.a, glow), to = car - ground;
    if (apart(c, ground, car) > 1.5 || dot(c - ground, to) > 0.75 * dot(to, to)) return is;
    return float4((now ? z : a) * is.rgb, -1);
}
#else
float4 main(float2 uv : TEXCOORD0) : COLOR {
    const float4 at = float4(uv, 0, 0);
    const float3 p = tex2Dlod(picture, at).rgb;
    if (!there.x) return float4(p, 1);
    const float4 b = tex2Dlod(bloom, at), l = there.y ? tex2Dlod(layer, at) : float4(0, 0, 0, 1), to_ = tex2Dlod(found, at);
    const float ours = saturate(-to_.a);
    const float3 f = to_.a > 0.5 ? to_.rgb : 1;
    if (there.z > 1.5) return float4(to_.a < 0.5 ? to_.rgb : 0, 1);
    [branch] if (!ours && all(f > 0.999) && l.a > 0.999 && all(abs(l.rgb) * b.a < 1e-4)) return float4(there.z ? 0 : p, 1);
    const float3 c = peak.w ? light(p) : p, glow = b.rgb * bloomScale.rgb;
    float3 e = c;
    [unroll] for (int i = 0; i < 2; i++) e += c - finished(straight(e, glow), glow);
    float3 x = straight(e, glow);
    if (there.y) { // light beyond white, or below nothing as in the red of a blue sky, can't be seen in a picture, but it counts once something is added
        const float3 real = tex2Dlod(before, at).rgb * b.a;
        x = !peak.w && c > 0.99 ? max(x, real) : x < 0.002 ? min(x, real) : x;
    }
    const float3 had = finished(x, glow);
    x *= f;
    // At the car's edge, the generator's picture and the shadow don't agree to the pixel on what is car and what is road, which
    // left a thin line of sunlit road between the two. Nothing there is brighter or darker than in the two real pictures.
    [branch] if (to_.a > 1) {
        const float2 half_ = tex2Dlod(way, at).xy * size.xy * 0.5;
        float3 low = 1e9, high = 0;
        [loop] for (int v = -1; v <= 1; v++)
            [loop] for (int u = -1; u <= 1; u++) {
                const float3 a = tex2Dlod(before, float4(uv - half_ + float2(u, v) * size.xy, 0, 0)).rgb, z = tex2Dlod(beforeWas, float4(uv + half_ + float2(u, v) * size.xy, 0, 0)).rgb;
                low = min(low, min(a, z));
                high = max(high, max(a, z));
            }
        x = lerp(x, clamp(x, low * b.a, high * b.a), saturate(to_.a - 1));
    }
    x = lerp(x, to_.rgb * b.a, ours);
    float3 to = instead(c, had, finished(max(x * l.a + l.rgb * b.a, 0), glow));
    if (ours) to = lerp(to, finished(max(x * l.a + l.rgb * b.a, 0), glow), ours);
    if (there.z) to = finished(max(l.rgb * b.a, 0), 0);
    return float4(peak.w ? code(to) : to, 1);
}
#endif
#endif
#endif
