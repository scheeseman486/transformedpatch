// Puts this frame together with the ones before it. The camera sits a part of a pixel elsewhere every time (`how.xy`:
// how far this frame's picture is moved, in pixels), so over a few frames each pixel gets samples from all over itself.
sampler2D scene : register(s0);    // linear light, any brightness
sampler2D motion : register(s1);   // pixels, to where it was; 30000: nowhere
sampler2D depth : register(s2);    // 0 near
sampler2D history : register(s3);  // filtered. The result of the last frame
sampler2D exposure : register(s4);
float4 size : register(c0);        // w, h, 1/w, 1/h
float4 white : register(c2);       // how much brighter than the scene's middle the screen can still show, roughly
float4 how : register(c1);         // how far, right and down; 1: there is a history; the least a new frame counts

// All averages are made of what the screen will show, roughly, and channel by channel, as the game's own curve works: else a
// lamp far brighter than white has jagged edges, and coloured ones. For what that costs in light, see temporal_light.hlsl.
float3 shown(float3 c, float e) { c = max(c, 0) * e; return c / (1 + c / white.x); }
float3 light(float3 c, float e) { c = max(c, 0); return c / (max(1 - c / white.x, 1e-3) * e); }
// Brightness apart from colour, so that the limits below fit closely.
float3 apart(float3 c) { return float3(dot(c, float3(0.25, 0.5, 0.25)), dot(c, float3(0.5, 0, -0.5)), dot(c, float3(-0.25, 0.5, -0.25))); }
float3 together(float3 c) { float t = c.x - c.z; return float3(t + c.y, c.x + c.z, t - c.y); }

float4 main(float2 uv : TEXCOORD0) : COLOR {
    const float e = max(tex2Dlod(exposure, float4(0.5, 0.5, 0, 0)).r, 1e-3);

    // The new frame at the middle of this pixel, from the samples around it, each where it really was taken.
    float3 sum = 0, squares = 0, now = 0, low = 1e9, high = -1e9;
    float weights = 0, alpha = 0;
    for (int y = -1; y <= 1; y++)
        for (int x = -1; x <= 1; x++) {
            const float4 s = tex2Dlod(scene, float4(uv + float2(x, y) * size.zw, 0, 0));
            const float3 c = apart(shown(s.rgb, e));
            const float2 off = float2(x, y) - how.xy;
            const float w = exp(-2.29 * dot(off, off));
            now += c * w;
            weights += w;
            sum += c;
            squares += c * c;
            low = min(low, c);
            high = max(high, c);
            if (x == 0 && y == 0) alpha = s.a;
        }
    now /= weights;

    // Edges move with the nearer thing: its outline is what needs smoothing.
    float2 at = uv;
    float nearest = tex2Dlod(depth, float4(uv, 0, 0)).r;
    [unroll] for (int i = 0; i < 4; i++) {
        const float2 there = uv + float2(i % 2 ? 1 : -1, i / 2 ? 1 : -1) * size.zw;
        const float d = tex2Dlod(depth, float4(there, 0, 0)).r;
        if (d < nearest) { nearest = d; at = there; }
    }
    const float2 moved = tex2Dlod(motion, float4(at, 0, 0)).rg;
    const float2 was = uv * size.xy + moved;
    const bool known = how.z > 0 && moved.x < 20000 && all(was > 0) && all(was < size.xy);

    // The result of the last frame there, by Catmull-Rom: plain filtering would blur a little more every frame.
    const float2 middle = floor(was - 0.5) + 0.5, f = was - middle;
    const float2 w0 = f * (-0.5 + f * (1 - 0.5 * f)), w3 = f * f * (-0.5 + 0.5 * f);
    const float2 w1 = 1 + f * f * (-2.5 + 1.5 * f), w2 = f * (0.5 + f * (2 - 1.5 * f)), w12 = w1 + w2;
    const float2 t0 = (middle - 1) * size.zw, t3 = (middle + 2) * size.zw, t12 = (middle + w2 / w12) * size.zw;
    float4 old = 0;
    old += float4(shown(tex2Dlod(history, float4(t12.x, t0.y, 0, 0)).rgb, e), 1) * (w12.x * w0.y);
    old += float4(shown(tex2Dlod(history, float4(t0.x, t12.y, 0, 0)).rgb, e), 1) * (w0.x * w12.y);
    old += float4(shown(tex2Dlod(history, float4(t12, 0, 0)).rgb, e), 1) * (w12.x * w12.y);
    old += float4(shown(tex2Dlod(history, float4(t3.x, t12.y, 0, 0)).rgb, e), 1) * (w3.x * w12.y);
    old += float4(shown(tex2Dlod(history, float4(t12.x, t3.y, 0, 0)).rgb, e), 1) * (w12.x * w3.y);
    float3 before = apart(max(old.rgb / old.a, 0));

    // What it can't have been, going by its surroundings now, is something else that was there: pull it back.
    const float3 mean = sum / 9, spread = sqrt(max(squares / 9 - mean * mean, 0)) * 1.25;
    low = max(low, mean - spread);
    high = min(high, mean + spread);
    const float3 centre = (low + high) / 2, half_ = (high - low) / 2 + 1e-4, away = before - centre;
    const float3 over = abs(away / half_);
    before = centre + away / max(1, max(over.x, max(over.y, over.z)));

    // Where old and new agree, the new frame counts less: what is left between them is only the camera's shift, which would shimmer.
    const float differs = abs(now.x - before.x) / max(max(now.x, before.x), 0.1), agree = (1 - differs) * (1 - differs);
    const float3 result = known ? lerp(before, now, lerp(how.w, how.w * 0.4, agree)) : now;
    return float4(light(together(result), e), alpha);
}
