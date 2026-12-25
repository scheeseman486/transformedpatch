// The distances of a scene that was drawn smaller, for what is still to be drawn on it at full size (scaled.cpp).
// Between points of one surface the depth buffer is linear, so there it's exact. At an edge, whichever side has more of the
// pixel wins: in between there is nothing.
sampler2D depth : register(s0);
float4 x : register(c0); // how far the camera was moved, in shares of the picture; the size of what is read

void main(float2 uv : TEXCOORD0, out float4 colour : COLOR, out float z : DEPTH) {
    const float2 at = (uv + x.xy) * x.zw - 0.5, f = frac(at), first = (floor(at) + 0.5) / x.zw, step = 1 / x.zw;
    const float4 d = float4(tex2Dlod(depth, float4(first, 0, 0)).r, tex2Dlod(depth, float4(first + float2(step.x, 0), 0, 0)).r,
                            tex2Dlod(depth, float4(first + float2(0, step.y), 0, 0)).r, tex2Dlod(depth, float4(first + step, 0, 0)).r);
    const float4 share = float4((1 - f.x) * (1 - f.y), f.x * (1 - f.y), (1 - f.x) * f.y, f.x * f.y);
    const float2 ends = float2(min(min(d.x, d.y), min(d.z, d.w)), max(max(d.x, d.y), max(d.z, d.w)));
    // Flat, if the two diagonals agree on the middle.
    const float bend = abs(d.x + d.w - d.y - d.z), range = ends.y - ends.x;
    const float4 near = d < (ends.x + ends.y) / 2;
    const float shareNear = dot(share, near);
    const float4 side = shareNear >= 0.5 ? near : 1 - near;
    colour = 0;
    z = bend <= range * 0.25 ? dot(d, share) : dot(d, share * side) / max(dot(share, side), 1e-4);
}
