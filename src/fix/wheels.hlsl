// A turning wheel as a camera sees it: every pixel the average of the places it passes on its way round the axle. See wheels.h.
#if KIND == 0 // the wheels alone, from their own models: how far away, and which
float4 row[4] : register(c0);
float4 main(float3 p : POSITION, out float far : TEXCOORD0) : POSITION {
    const float4 at = p.x * row[0] + p.y * row[1] + p.z * row[2] + row[3];
    far = at.w;
    return at;
}
#elif KIND == 1
// The distance in the scene may be of a place a part of a pixel off, and this one is kept in 11 bits. How much that may come to here
// goes with the number, as less than a half: a wheel arch may be closer to its tyre than a tyre seen along its tread is to itself.
float4 number : register(c0); // which wheel; pixels to allow for; see loose()
float4 main(float far : TEXCOORD0) : COLOR {
    const float off = 0.001 + far * 0.0015 + fwidth(far) * number.y;
    return float4(far, number.x + 0.45 * saturate(off / (0.015 + far * number.z)), 0, 1);
}
#elif KIND == 4 || KIND == 5
// The treads of a tank are still, and their pictures slide along them: down the picture, one link for all of its height. So it is the
// picture that is blurred, that way. KIND 4 over a sixteenth of the whole, KIND 5 over the whole of it, less and less to both ends:
// with a link each way nothing is left of one.
sampler2D picture : register(s0); // what is below it is what is above it
float4 how : register(c0);        // how far, each way
float4 main(float2 uv : TEXCOORD0) : COLOR {
    float4 sum = 0;
    [unroll] for (int i = 0; i < 16; i++) {
        const float k = (i - 7.5) / 8; // -1 to 1
#if KIND == 4
        sum += tex2Dlod(picture, float4(uv.x, uv.y + k * how.x / 16, 0, 0)) / 16;
#else
        sum += tex2Dlod(picture, float4(uv.x, uv.y + k * how.x, 0, 0)) * (1 - abs(k)) / 8;
#endif
    }
    return sum;
}
#else
// Done twice, KIND 2 over a short way and KIND 3 over the whole of it, in steps as long as that short way. So a few reads do for many
// places. Whatever covers a part of the wheel is left out on both sides: it doesn't change, and nothing of it gets into the wheel.
// Between spokes, and between the lugs of a tyre, there is what is behind the wheel. That does take part, since a spoke is there the next moment.
sampler2D picture : register(s0); // filtered: the scene, or what KIND 2 made of it, times how much it saw, which is its alpha
sampler2D depth : register(s1);
sampler2D wheels : register(s2); // KIND 0 and 1
float4 middle : register(c0); // of the wheel, from the camera: right, up, ahead; its radius
float4 axle : register(c1);   // towards the camera, 1 long; the farthest its side goes along it
float4 ends : register(c2);   // the wheel's two ends along it; 1 / the picture's size
float4 lens : register(c3);   // place in the picture = zero + lens.xy * (right, up) / ahead; depth = z + w / ahead
float4 zero : register(c4);   // zw: how far the distances are moved against the picture
float4 how : register(c5);    // the wheel's number; how far it is blurred each way; KIND 2: how many places; the least far its side goes
float4 side[4] : register(c6); // how far along the axle its side is, at 1/32, 3/32, ... 31/32 of the radius

float3 there(float2 uv) { return float3((uv - zero.xy) / lens.xy, 1); } // the way there, at distance 1
float farAt(float2 uv) { return lens.w / min(tex2Dlod(depth, float4(uv + zero.zw, 0, 0)).r - lens.z, -1e-7); }
float planeAt(float3 way, float along) { return (dot(middle.xyz, axle.xyz) + along) / min(dot(way, axle.xyz), -1e-4); }
float2 onWheel(float3 p) { // how far along the axle, and from it in radii
    p -= middle.xyz;
    const float a = dot(p, axle.xyz);
    return float2(a, sqrt(max(dot(p, p) - a * a, 0)) / middle.w);
}
float loose(float far) { return 0.015 + far * ends.w * 3; } // the most that a distance may be off
float nearest(float2 own) { return own.x - frac(own.y) / 0.45 * loose(own.x); } // that the scene's may be, if it is this wheel's. See KIND 1
bool isMine(float2 own) { return abs(own.y - how.x - 0.225) < 0.4; }

float sideAt(float out_) {
    const float4 r = clamp(out_ * 16 - 0.5, 0, 15) - float4(0, 1, 2, 3);
    return dot(saturate(1 - abs(r)), side[0]) + dot(saturate(1 - abs(r - 4)), side[1]) + dot(saturate(1 - abs(r - 8)), side[2]) + dot(saturate(1 - abs(r - 12)), side[3]);
}
// Where the way there meets the side of the wheel, spoke or not.
float3 onSide(float3 way) {
    float near_ = planeAt(way, axle.w + 0.001), far = planeAt(way, how.w - 0.001);
    [unroll] for (int i = 0; i < 6; i++) {
        const float half_ = (near_ + far) / 2;
        const float2 at = onWheel(way * half_);
        if (at.x > sideAt(at.y)) near_ = half_;
        else far = half_;
    }
    return way * (near_ + far) / 2;
}

struct Spot {
    float is; // 1: the wheel, 0.5: next to it or through it, with nothing in front, 0: not to be touched
    float3 p; // what turns there
    float out_;
};
Spot spot(float2 uv) {
    const float3 way = there(uv);
    const float far = farAt(uv);
    const float2 own = tex2Dlod(wheels, float4(uv, 0, 0)).xy;
    const float face = planeAt(way, ends.y), back = planeAt(way, ends.x);
    Spot s = {0, onSide(way), 0};
    s.out_ = onWheel(s.p).y;
    if (isMine(own)) {
        // What is seen between spokes is taken to be on that side as they are, or a trace of them would be left.
        // The tread, and what is in front of the spokes, are where they are.
        const float behind = (own.x - s.p.z) * length(way) / middle.w;
        const float exact = max(smoothstep(0.88, 0.95, onWheel(way * face).y), smoothstep(0.07, 0.03, behind));
        s.p = lerp(s.p, way * own.x, exact);
        s.out_ = min(onWheel(s.p).y, 0.999);
        s.is = far > nearest(own);
        const float2 cover = onWheel(way * far);
        [branch] if (!s.is && cover.y < 1 && cover.x < sideAt(cover.y) + 0.01) {
            // Something no farther out than the spokes. At the edge of one it is that spoke, which is then next to here in the wheel by itself
            // too. A wheel arch that the tyre goes into is not.
            float2 way_ = float2(ends.z, 0);
            [loop] for (int k = 0; k < 4; k++) {
                const float2 next = tex2Dlod(wheels, float4(uv + way_, 0, 0)).xy;
                s.is = max(s.is, isMine(next) && far > nearest(next) && far < 2 * next.x - nearest(next));
                way_ = float2(-way_.y / ends.w * ends.z, way_.x / ends.z * ends.w); // a quarter of the way round
            }
        }
        return s;
    }
    if (s.out_ > 0.8 || s.p.z < 0) {
        s.p = way * face;
        s.out_ = onWheel(s.p).y;
        if (s.out_ > 1 || face < 0) {
            s.p = way * back;
            s.out_ = back < 0 ? 2 : onWheel(s.p).y;
        }
    }
    // Next to a tyre, what is no farther than its other end is beside it, as an arch or the road: that stays as it is.
    s.is = s.out_ < 1 && far > (s.out_ > 0.8 ? max(s.p.z, back) : s.p.z) ? 0.5 : 0;
    return s;
}

#if KIND == 6
// How far away the wheel is where spokes pass, spoke or not: smoke behind it, which is drawn later, would show the gaps as they stand.
float4 main(float2 uv : TEXCOORD0, out float far : DEPTH) : COLOR {
    const float3 p = onSide(there(uv));
    clip(min(0.8 - onWheel(p).y, p.z - 0.01)); // a tyre has no gaps
    const float3 from = p - middle.xyz;
    const float along = dot(from, axle.xyz);
    const float3 a = from - axle.xyz * along, b = cross(axle.xyz, a);
    float2 now, step_;
    sincos(how.y / -2, now.y, now.x); // half as far as it is blurred: farther off, there is little of a spoke
    sincos(how.y / 15, step_.y, step_.x);
    float is = 0;
    [loop] for (int i = 0; i < 16; i++) {
        const float3 q = middle.xyz + axle.xyz * along + a * now.x + b * now.y;
        const float2 own = tex2Dlod(wheels, float4(zero.xy + lens.xy * q.xy / q.z, 0, 0)).xy;
        is = max(is, isMine(own) && own.x - q.z < middle.w * 0.3); // else it is the inside of the far tyre wall, through a gap
        now = float2(now.x * step_.x - now.y * step_.y, now.x * step_.y + now.y * step_.x);
    }
    clip(is - 0.5);
    far = lens.z + lens.w / p.z;
    return 0;
}
#else
float4 main(float2 uv : TEXCOORD0) : COLOR {
    const Spot s = spot(uv);
#if KIND == 2 // where something covers it too: what can be seen of it close by counts
    clip(0.9995 - s.out_);
#else // soft where something covers it, as the antialiased picture is
    float share = s.is > 0;
    const float2 right = float2(ends.z, 0), down = float2(0, ends.w);
    const float far_ = farAt(uv);
    [branch] if (any(abs(float4(farAt(uv + right), farAt(uv - right), farAt(uv + down), farAt(uv - down)) - far_) > loose(far_))) {
        share *= 2;
        float2 way_ = right;
        [loop] for (int k = 0; k < 4; k++) {
            share += spot(uv + way_).is > 0;
            way_ = float2(-way_.y / ends.w * ends.z, way_.x / ends.z * ends.w); // a quarter of the way round
        }
        share /= 6;
    }
    clip(share - 0.01);
#endif
    const float3 from = s.p - middle.xyz;
    const float along = dot(from, axle.xyz);
    const float3 a = from - axle.xyz * along, b = cross(axle.xyz, a);
    // A tyre is lit from above, and has the road on one side and the car on the other: what turns there is averaged close by.
    const float outside = smoothstep(0.8, 0.9, s.out_), arc = lerp(how.y, min(how.y, 0.8), outside);
    const float close = middle.w * lerp(1.2, 0.35, outside);
    const bool front = s.out_ < 0.8 || along > lerp(ends.y, ends.x, 0.15);
#if KIND == 2
    const float n = how.z, each = arc / 8 / n, first = (each - arc / 8) / 2;
#else
    const float n = 16, each = arc / 8, first = each / 2 - arc;
#endif
    float2 now, step_;
    sincos(first, now.y, now.x);
    sincos(each, step_.y, step_.x);
    float4 sum = 0;
    float wheel = 0; // how much of it is the wheel
    [loop] for (int i = 0; i < 32; i++) {
        if (i >= n) break;
        const float3 r = a * now.x + b * now.y, q = middle.xyz + axle.xyz * along + r;
        const float2 at = zero.xy + lens.xy * q.xy / q.z;
        const float2 own = tex2Dlod(wheels, float4(at, 0, 0)).xy;
        float weight;
        const bool mine = isMine(own);
        if (mine) weight = abs(own.x - q.z) < close; // else it is on the far side
        else weight = front || dot(r, q) < 0; // a gap, where the wheel would be seen
        float4 c = tex2Dlod(picture, float4(at, 0, 0));
#if KIND == 2
        c.a = 1;
        // Stricter than nearest(): one place less does no harm, but the body where the tyre goes into its arch would colour it.
        weight *= farAt(at) > (mine ? own.x * 0.9995 - 0.001 : q.z - loose(q.z));
#else
        weight *= 1 - abs(i - 7.5) / 8;
        wheel += mine * weight * c.a;
#endif
        sum += c * weight;
        now = float2(now.x * step_.x - now.y * step_.y, now.x * step_.y + now.y * step_.x);
    }
#if KIND == 2
    return sum / n;
#else
    clip(sum.a - 0.01);
    // Next to a tyre, only as far as its corners and lugs come by.
    return float4(sum.rgb / sum.a, share * (s.is == 1 ? 1 : lerp(1, saturate(wheel / sum.a * 4), outside)));
#endif
}
#endif
#endif
