#version 430 core

layout(location = 0) in      vec2  in_pos;
layout(location = 1) in      vec2  in_uv;
layout(location = 2) in      vec2  in_local_pos;
layout(location = 3) flat in int   in_clipbox_index;
layout(location = 4) flat in int   in_texture_index;
layout(location = 5) flat in float in_rounding;
layout(location = 6) flat in vec4  in_color;
layout(location = 7) flat in vec2  in_half_size_px;

layout(location = 0) out vec4 out_color;

#define MAX_NESTED_CLIPBOX 256

// Inverse transform: normalized coordinates to clipbox local [-1, 1]; Inverted on CPU
struct clipbox {
    mat3x2  inverse;
    int     parent;
};

layout(std430, binding = 3) readonly buffer ClipboxesBuffer {
    clipbox clipboxes[];
};

// Slots shared by fonts and images; Length must match ENGINE_MAX_TEXTURE_SLOTS
layout(binding = 0) uniform sampler2D tex_samplers[16];

// Constant indices - indexing a sampler array with a per-instance value is undefined in GLSL 4.30
vec4 sample_slot(int slot, vec2 uv) {
    switch (slot) {
        case  0: return texture(tex_samplers[ 0], uv);
        case  1: return texture(tex_samplers[ 1], uv);
        case  2: return texture(tex_samplers[ 2], uv);
        case  3: return texture(tex_samplers[ 3], uv);
        case  4: return texture(tex_samplers[ 4], uv);
        case  5: return texture(tex_samplers[ 5], uv);
        case  6: return texture(tex_samplers[ 6], uv);
        case  7: return texture(tex_samplers[ 7], uv);
        case  8: return texture(tex_samplers[ 8], uv);
        case  9: return texture(tex_samplers[ 9], uv);
        case 10: return texture(tex_samplers[10], uv);
        case 11: return texture(tex_samplers[11], uv);
        case 12: return texture(tex_samplers[12], uv);
        case 13: return texture(tex_samplers[13], uv);
        case 14: return texture(tex_samplers[14], uv);
        case 15: return texture(tex_samplers[15], uv);
    }
    return vec4(1.0);
}

float rounded_box_sdf(vec2 p, vec2 half_size, float radius) {
    vec2 q = abs(p) - half_size + vec2(radius);
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - radius;
}

vec3 srgb_to_linear(vec3 c) {
    return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(0.04045, c));
}

void main() {
    // Clip chain
    int clip_index = in_clipbox_index;
    for (int depth = 0; clip_index >= 0 && depth < MAX_NESTED_CLIPBOX; depth++) {
        vec2 local = clipboxes[clip_index].inverse * vec3(in_pos, 1.0);
        if (any(greaterThan(abs(local), vec2(1.0)))) discard;
        clip_index = clipboxes[clip_index].parent;
    }

    // Rounded corners
    float rounding_alpha = 1.0;
    if (in_rounding > 0.0) {
        float dist = rounded_box_sdf(in_local_pos * in_half_size_px, in_half_size_px, in_rounding);
        float aa   = max(fwidth(dist), 0.0001);
        rounding_alpha = 1.0 - smoothstep(-aa, aa, dist);
        if (rounding_alpha <= 0.0) discard;
    }

    // Texture: 0 none, negative font slot + 1, positive image slot + 1
    vec4 texel = vec4(1.0);
    if (in_texture_index < 0) {
        float dist  = sample_slot(-in_texture_index - 1, in_uv).r;
        float width = fwidth(dist);
        texel = vec4(1.0, 1.0, 1.0, smoothstep(0.5 - width, 0.5 + width, dist));
    }
    else if (in_texture_index > 0) texel = sample_slot(in_texture_index - 1, in_uv);

    vec4 tint = vec4(srgb_to_linear(in_color.rgb), in_color.a);
    out_color = vec4(texel.rgb * tint.rgb, texel.a * tint.a * rounding_alpha);
}