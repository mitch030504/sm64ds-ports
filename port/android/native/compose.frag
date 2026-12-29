#version 450
// The picture on the screen: the 3D as sharp as the screen is, the game's 2D over it. The rule is Tango's (hal/gpu_raster.cpp, cp_combine and
// cp_fade; port_host.h, PortGpuCard): the 2D's top byte says FF in front, FE only where the 3D drew nothing,
// C0 to DF the 3D shows through: so many sixteenths of it, those of the 2D in the next byte, then its colour, 5 bits each. Anything else: the 3D.
layout(location = 0) in vec2 i_uv;
layout(set = 0, binding = 0) uniform sampler2D scene;
layout(set = 0, binding = 1) readonly buffer Over { uint px[]; } O;       // the 2D, its brightness mask (a byte each), two sheets of text
layout(push_constant) uniform Say {
    ivec4 name, chat;       // the boxes the sheets of text are drawn in; empty: none
    vec4 clear;             // what lies behind the 3D
    ivec2 size;             // of the 2D
    vec2 grow;              // screen pixels for one of its pixels
    float fade;             // 0..1 of the way to black or white
    int white, code;        // code: the mask's bit that dims the 3D where it drew, and << 8 where it did not
    int how;                // 1: the 2D is the whole picture  2: there is a mask  4, 8: no filter, a smooth one; else a sharp one
} S;
layout(location = 0) out vec4 o_col;

vec3 rgb(uint c) { return vec3(c >> 16 & 255u, c >> 8 & 255u, c & 255u) / 255.0; }
vec3 faded(vec3 c) { return S.white != 0 ? c + (1.0 - c) * S.fade : c - c * S.fade; }

// a sheet's pixel: a colour with its alpha, or alpha 0 and by how much what lies under it gets darker
vec4 text_at(uint base, ivec2 p, ivec4 box)
{
    if (p.x < box.x || p.y < box.y || p.x >= box.z || p.y >= box.w) return vec4(0.0);
    uint t = O.px[base + uint(p.y * S.size.x + p.x)], a = t >> 24;
    if (t == 0u) return vec4(0.0);
    if (a == 0u) return vec4(0.0, 0.0, 0.0, 1.0 - 1.0 / float(1u << min(t & 31u, 30u)));
    return vec4(rgb(t), 1.0) * (float(a) / 255.0);
}

vec3 one(ivec2 p, vec4 s)
{
    p = clamp(p, ivec2(0), S.size - 1);
    uint i = uint(p.y * S.size.x + p.x), all = uint(S.size.x * S.size.y), o = O.px[i], mode = o >> 24;
    if ((S.how & 1) != 0) return rgb(o);
    bool sheer = (o >> 29) == 6u;
    uint base = all + ((S.how & 2) != 0 ? (all + 3u) >> 2 : 0u);
    vec3 over = rgb(o);
    if (sheer) {
        vec4 t = text_at(base, p, S.name);
        over = min(vec3(o >> 10 & 31u, o >> 5 & 31u, o & 31u) / 31.0 * float(o >> 16 & 31u) / 16.0 + (s.rgb * (1.0 - t.a) + t.rgb) * float(mode & 31u) / 16.0, 1.0);
    }
    float own = mode == 0xFFu || sheer ? 1.0 : mode == 0xFEu ? 1.0 - s.a : 0.0;                 // how much of it is the 2D's
    vec3 back = mode == 0xFEu ? S.clear.rgb : vec3(0.0);                              // the 3D's edge is mixed with what lay behind it
    vec3 three = mode == 0xFFu || sheer ? vec3(0.0) : s.rgb - back * own, two = over * own;
    if ((S.how & 2) != 0) {
        uint m = O.px[all + (i >> 2)] >> (8u * (i & 3u)) & 255u;
        if (S.fade > 0.0) {
            float dim = mix((m & uint(S.code >> 8)) != 0u ? 1.0 : 0.0, (m & uint(S.code & 255)) != 0u ? 1.0 : 0.0, s.a);
            three = mix(three, faded(three + 0.0), dim) + (S.white != 0 ? -S.fade * own * dim : 0.0);
            if ((m & 4u) != 0u) two = faded(over) * own;
        }
    } else if (S.fade > 0.0) {
        three = S.white != 0 ? three + ((1.0 - own) - three) * S.fade : three * (1.0 - S.fade);
        two = faded(over) * own;
    }
    vec3 c = three + two;
    if (mode != 0xFFu && !sheer) { vec4 t = text_at(base, p, S.name); c = c * (1.0 - t.a) + t.rgb; }
    vec4 t = text_at(base + all, p, S.chat);
    return c * (1.0 - t.a) + t.rgb;
}

void main()
{
    vec4 s = (S.how & 1) != 0 ? vec4(0.0) : texture(scene, i_uv);
    vec2 q = i_uv * vec2(S.size) - 0.5;
    if ((S.how & 4) != 0) { o_col = vec4(one(ivec2(floor(q + 0.5)), s), 1.0); return; }
    ivec2 i = ivec2(floor(q));
    vec2 f = fract(q);
    if ((S.how & 8) == 0) f = clamp((f - 0.5) * max(S.grow, 1.0) + 0.5, 0.0, 1.0);      // only the edges between its pixels are soft, one screen pixel wide
    if (f.x * (1.0 - f.x) + f.y * (1.0 - f.y) == 0.0) { o_col = vec4(one(i + ivec2(f), s), 1.0); return; }       // inside one of its pixels, where nearly all are
    vec3 a = one(i, s), b = one(i + ivec2(1, 0), s), c = one(i + ivec2(0, 1), s), d = one(i + ivec2(1, 1), s);
    o_col = vec4(mix(mix(a, b, f.x), mix(c, d, f.x), f.y), 1.0);
}
