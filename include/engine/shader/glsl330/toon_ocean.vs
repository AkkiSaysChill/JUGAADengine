#version 330

in vec3 vertexPosition;
in vec2 vertexTexCoord;

uniform mat4 mvp;
uniform mat4 matModel;
uniform float u_time;

out vec3 fragWorldPos;
out float fragWaveHeight;

// Keep this math identical to ToonOcean::GetWaveHeight() in C++
float getWaveHeight(vec2 p, float t) {
    float w1 = sin(p.x * 0.08 + t * 1.4) * 0.75;
    float w2 = cos(p.y * 0.06 - t * 1.1) * 0.65;
    float w3 = sin((p.x + p.y) * 0.14 + t * 2.1) * 0.30;
    return w1 + w2 + w3;
}

void main() {
    vec4 worldPos = matModel * vec4(vertexPosition, 1.0);
    float h = getWaveHeight(worldPos.xz, u_time);
    worldPos.y += h;

    fragWorldPos = worldPos.xyz;
    fragWaveHeight = h;

    // Transform displaced local position to clip space
    vec3 displacedLocal = vertexPosition + vec3(0.0, h, 0.0);
    gl_Position = mvp * vec4(displacedLocal, 1.0);
}
