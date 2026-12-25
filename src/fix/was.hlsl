// The depth buffer, with every point as far away as it was a frame ago. FSR's frame generation compares distances of two
// frames as if nothing came closer: with today's, the road that rushes by under the car counts as in front of the car, and
// the bumper is drawn on it once more. What drives along by itself keeps today's distance. FSR's antialiasing needs the same: with
// today's, it leaves faint copies of the bumper on the road.
// KIND 1, at half the size: only what moves by itself, and how far. For contact.hlsl.
sampler2D depth : register(s0);
sampler2D motion : register(s1);
float4 x : register(c0); // last frame's place in the picture, times the distance, and the distance itself,
float4 y : register(c1); // from today's: (across * distance, up * distance, distance, 1), both -1 to 1
float4 z : register(c2);
float4 lens : register(c3); // depth = x + y / distance; half the picture's size in pixels

float4 main(float2 uv : TEXCOORD0) : COLOR {
#if KIND == 1
    uv += 0.25 / lens.zw; // its middle is a corner of the full-size pixels: to the middle of one
#endif
    const float now = tex2Dlod(depth, float4(uv, 0, 0)).r;
    const float far = lens.y / min(now - lens.x, -1e-7);
    const float2 at = float2(uv.x * 2 - 1, 1 - uv.y * 2);
    const float4 p = float4(at * far, far, 1);
    const float was = dot(p, z);
    const float2 moved = tex2Dlod(motion, float4(uv, 0, 0)).rg, still = (float2(dot(p, x), dot(p, y)) / max(was, 1e-3) - at) * float2(lens.z, -lens.w);
    const float own = length(still - moved) - 1.5 - 0.03 * length(moved); // how far it went by itself, in pixels
    const bool world = was > 1e-3 && own < 0;
#if KIND == 1
    return world || moved.x > 20000 ? 30000 : float4(moved, 0, 0);
#else
    // Waves on water and lava move a little by themselves, but come closer like the rest of the world. A car that drives along
    // stays where it is. In between, by how much of the world's way it went.
    const float along = was > 1e-3 ? saturate(1.1 - 1.2 * max(own, 0) / max(length(still), 1)) : 0;
    // And what drives along counts as a little nearer than it is. FSR takes two things as one if they are almost as far away, as
    // the underside of a boat and the water next to it, and then leaves a see-through copy of the boat there. 5% is enough.
    return saturate(lens.x + lens.y / (world ? was : lerp(far * 0.95, was, along)));
#endif
}
