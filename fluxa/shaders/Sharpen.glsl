// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL
//
// Fluxa adaptive sharpening, as a libplacebo / mpv user shader hook.
//
// Runs at the OUTPUT stage: after colour management, before dithering (libplacebo docs), so it
// works on the final picture and does not amplify dither noise.
//
// The idea is the published one behind contrast-adaptive sharpening: look at the four direct
// neighbours, work out how much room each colour channel has before it clips, and sharpen more
// where there is room and less where the local contrast is already high (this avoids halos and
// ringing around hard edges). The code is written from that description, not copied.
//
//   result = (center + neighbours * w) / (1 + 4 * w)     with w negative (a high-pass boost)
//
// `sharpness` (0..1) is set from the app (Fluxa settings, LiveState) for every frame.

//!PARAM sharpness
//!DESC Sharpening strength
//!TYPE float
//!MINIMUM 0.0
//!MAXIMUM 1.0
0.3

//!HOOK OUTPUT
//!BIND HOOKED
//!DESC Fluxa adaptive sharpen
vec4 hook()
{
    vec4 c = HOOKED_tex(HOOKED_pos);

    vec3 n = HOOKED_texOff(vec2( 0.0, -1.0)).rgb;
    vec3 s = HOOKED_texOff(vec2( 0.0,  1.0)).rgb;
    vec3 w = HOOKED_texOff(vec2(-1.0,  0.0)).rgb;
    vec3 e = HOOKED_texOff(vec2( 1.0,  0.0)).rgb;

    // Local minimum and maximum of the cross
    vec3 lo = min(min(min(n, s), min(w, e)), c.rgb);
    vec3 hi = max(max(max(n, s), max(w, e)), c.rgb);

    // Headroom: how far the local range is from clipping, relative to the brightest value.
    // Near 1 in flat or mid-tone areas (sharpen fully), near 0 at hard edges (leave alone).
    vec3 headroom = clamp(min(lo, 1.0 - hi) / max(hi, vec3(1e-4)), 0.0, 1.0);
    headroom = sqrt(headroom);

    // Weight of each neighbour: stronger as `sharpness` rises (-1/8 gentle ... -1/5 strong)
    float peak = -1.0 / mix(8.0, 5.0, clamp(sharpness, 0.0, 1.0));
    vec3 weight = headroom * peak;

    vec3 result = (c.rgb + (n + s + w + e) * weight) / (vec3(1.0) + 4.0 * weight);
    return vec4(clamp(result, 0.0, 1.0), c.a);
}
