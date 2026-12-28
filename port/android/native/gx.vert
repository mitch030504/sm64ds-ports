#version 450
// One corner of a game triangle, where the game itself put it. Depth is reversed (nearer is larger): 1 / (256 w), or 1 - z for a picture that goes by Z.
layout(location = 0) in vec4 i_clip;
layout(location = 1) in vec2 i_uv;
layout(location = 2) in uvec4 i_col;      // rgb 0..255, a: the polygon's alpha 0..31
layout(location = 0) out vec2 o_uv;
layout(location = 1) noperspective out vec3 o_col;
layout(location = 2) flat out float o_alpha;
invariant gl_Position;                    // other players are drawn twice, the second time where the first left its depth (gx_vk.c, K_LAYER)
void main()
{
    gl_Position = i_clip;
    o_uv = i_uv;
    o_col = vec3(i_col.rgb);
    o_alpha = float(i_col.a);
}
