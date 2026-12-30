// Copyright 2022-2024 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#version 450 core
#extension GL_ARB_separate_shader_objects : enable

layout (location = 0) in vec2 frag_tex_coord;
layout (location = 0) out vec4 color;

layout (push_constant, std140) uniform DrawInfo {
    mat4 modelview_matrix;
    vec4 i_resolution;
    vec4 o_resolution;
    int screen_id_l;
    int screen_id_r;
    int layer;
    int reverse_interlaced;
    vec4 cashew_mask; // Cashew 3DS: elipse (centro uv, raios uv) dos botões integrados; raio 0 = sem máscara
};

layout (set = 0, binding = 0) uniform sampler2D screen_textures[3];

vec4 GetScreen(int screen_id) {
#ifdef ARRAY_DYNAMIC_INDEX
    return texture(screen_textures[screen_id], frag_tex_coord);
#else
    switch (screen_id) {
    case 0:
        return texture(screen_textures[0], frag_tex_coord);
    case 1:
        return texture(screen_textures[1], frag_tex_coord);
    case 2:
        return texture(screen_textures[2], frag_tex_coord);
    }
#endif
}

void main() {
    if (cashew_mask.z != 0.0) {
        vec2 d = abs(frag_tex_coord - cashew_mask.xy) / abs(cashew_mask.zw);
        // Rotated UVs: y runs along the long axis of a move button.
        if (cashew_mask.z < 0.0)
            d.y = max(0.0, (d.y - 0.64) / 0.36);
        if (dot(d, d) > 1.0) {
            discard;
        }
    }
    color = GetScreen(screen_id_l);
}
