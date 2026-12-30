#version 450
// One pixel as ntr/gx.cpp draws it; the model is hal/gpu_raster.hlsl (shade_full, fog_apply).
layout(constant_id = 0) const int PASS = 0;     // 0 opaque  1 a translucent polygon's translucent pixels
                                                // 2 its opaque ones  3 shadow  4 depth and stencil only
layout(constant_id = 1) const int TOON = 0;     // 1 toon  2 highlight
layout(constant_id = 2) const bool SMOOTH = false;
layout(constant_id = 3) const bool FOG = false;
layout(constant_id = 4) const bool FILTER = false;  // TextureFilter 1 and 2
layout(location = 0) in vec2 i_uv;
layout(location = 1) noperspective in vec3 i_col;
layout(location = 2) flat in float i_alpha;
layout(set = 0, binding = 0) uniform Tables {
    vec4 toon[32];      // rgb 0..255, a: blend with the next one
    vec4 fogp;          // 2^shift, offset, W's scale (0: the picture goes by Z)
    vec4 fogc;          // rgb 0..255
    vec4 fogt[9];       // 34 densities
} T;
layout(set = 1, binding = 0) uniform sampler2D tex;
layout(set = 1, binding = 1) uniform sampler2D point;
layout(location = 0) out vec4 o_col;
#ifdef Z
layout(depth_unchanged) out float gl_FragDepth;
#endif

vec4 texel()
{
    vec4 p = textureLod(point, i_uv, 0.0);
    if (!FILTER) return p;
    // What is there at all stays the DS's own texel's word (gpu_raster.hlsl, ps_filt). bleed.h gave the empty texels their neighbours' colour.
    vec4 t = texture(tex, i_uv);
    return vec4(t.rgb, p.a < 0.002 || p.a > 0.998 || t.a < 0.002 ? p.a : t.a);
}

void main()
{
#ifdef Z
    gl_FragDepth = gl_FragCoord.z;      // gx_vk.c, g_frag_z
#endif
    vec4 t = texel();
    float ta = floor(t.a * 255.0 + 0.5);
    float sa = min(floor((i_alpha * ta + 127.0) / 255.0), 31.0);
    if (PASS != 3 && ta < 0.5) discard;
    if (PASS == 1 && sa > 30.5) discard;
    if (PASS == 2 && sa < 30.5) discard;
    vec3 v = i_col, e = vec3(0.0);
    if (TOON != 0) {
        float r = i_col.r * (31.0 / 255.0);
        if (SMOOTH) {
            float k = clamp(r, 0.0, 31.0);
            int i = min(int(k), 30);
            float f = k - float(i);
            e = T.toon[i].a > 0.5 ? mix(T.toon[i].rgb, T.toon[i + 1].rgb, f) : f < 0.5 ? T.toon[i].rgb : T.toon[i + 1].rgb;
        } else {
            e = T.toon[clamp(int(r + 0.5), 0, 31)].rgb;
        }
        v = TOON == 1 ? e : i_col.rrr;
    }
    vec3 c = floor(v * t.rgb + 0.5);
    if (TOON == 2) c += floor(e + 0.5);
    c = clamp(c, 0.0, 255.0);
    if (FOG) {
        float dep = T.fogp.z > 0.0 ? T.fogp.z / gl_FragCoord.w : (1.0 - gl_FragCoord.z) * 16777215.0;
        float z = floor(clamp(dep, 0.0, 16777215.0)) - T.fogp.y;
        float k = z < 0.0 ? 0.0 : min(floor(z / 4.0) * T.fogp.x / 131072.0, 32.0);
        int id = int(k);
        float d = floor(mix(T.fogt[id >> 2][id & 3], T.fogt[(id + 1) >> 2][(id + 1) & 3], k - float(id)) + 0.001);
        if (d >= 127.0) d = 128.0;
        c = floor((c * (128.0 - d) + T.fogc.rgb * d) / 128.0);
    }
    c /= 255.0;
    // alpha is the blend's weight, and that the 3D drew here at all: never quite 0 where it did
    if (PASS == 1) o_col = vec4(c, max(sa / 31.0, 1.0 / 255.0));
    else if (PASS == 3) o_col = vec4(c, ta < 0.5 ? 0.0 : max(sa / 31.0, 1.0 / 255.0));
    else o_col = vec4(c, 1.0);
}
