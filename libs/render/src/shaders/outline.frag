#version 450
// The line round what is marked in `seen`: over the pixels that are not marked and have a marked one within the
// line's width. A gap of a pixel or two, such as a closed dart, has no line.
layout(push_constant) uniform Push {
    mat4 viewProjection;
    vec4 colour;
    vec4 toLight;  // x: the line's width in pixels
    vec4 back;
} push;

layout(set = 0, binding = 0) uniform sampler2D seen;
layout(location = 0) out vec4 result;

const int ways = 16;

vec2 way(int k) {
    float angle = 6.2831853 * float(k) / float(ways);
    return vec2(cos(angle), sin(angle));
}

void main() {
    vec2 pixel = 1.0 / vec2(textureSize(seen, 0));
    vec2 here = gl_FragCoord.xy * pixel;
    if (texture(seen, here).r > 0.5) discard;
    for (int k = 0; k < ways / 2; ++k)
        if (min(texture(seen, here + way(k) * 1.5 * pixel).r, texture(seen, here - way(k) * 1.5 * pixel).r) > 0.5) discard;
    float width = push.toLight.x;
    int rings = int(ceil(width / 2.0));  // so that a thread of cloth leaves no gap to its line
    float covered = 0.0;
    for (int ring = 1; ring <= rings; ++ring)
        for (int k = 0; k < ways; ++k) covered = max(covered, texture(seen, here + way(k) * width * float(ring) / float(rings) * pixel).r);
    result = vec4(push.colour.rgb, push.colour.a * covered);
}
