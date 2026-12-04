#version 450
// A point of a triangle: from space to the picture. A surface that is sunk is
// drawn that many cm further from the eye, along its own line of sight: it
// lands on the same spot of the picture, but a surface over it nearer than that
// hides it.
layout(push_constant) uniform Push {
    mat4 viewProjection;
    vec4 colour;
    vec4 toLight;
    vec4 back;
    vec4 eyeAndSunk;
} push;

layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 0) out vec3 seenNormal;
// Drawn twice, once for its depth alone, a surface must land on the very same depths.
invariant gl_Position;

void main() {
    vec3 drawn = position;
    if (push.eyeAndSunk.w > 0.0) drawn -= normalize(push.eyeAndSunk.xyz - position) * push.eyeAndSunk.w;
    gl_Position = push.viewProjection * vec4(drawn, 1.0);
    seenNormal = normal;
}
