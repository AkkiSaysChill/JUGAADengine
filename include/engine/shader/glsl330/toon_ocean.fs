#version 330

in vec3 fragWorldPos;
in float fragWaveHeight;

uniform vec3 u_lightDir;   // Direction light is traveling (e.g. moonlight)
uniform vec3 u_viewPos;
uniform vec3 u_deepColor;  // e.g. vec3(0.02, 0.05, 0.10) for night
uniform vec3 u_crestColor; // e.g. vec3(0.08, 0.18, 0.28)
uniform vec3 u_foamColor;  // e.g. vec3(0.55, 0.65, 0.72)

out vec4 finalColor;

void main() {
    // 1. Flat Low-Poly Facet Normal (per triangle, zero extra vertices)
    vec3 dx = dFdx(fragWorldPos);
    vec3 dy = dFdy(fragWorldPos);
    vec3 flatNormal = normalize(cross(dx, dy));

    // 2. Stepped Toon Lighting (3 bands)
    vec3 lightDir = normalize(-u_lightDir);
    float NdotL = max(dot(flatNormal, lightDir), 0.0);
    float toonLight = floor(NdotL * 3.0) / 3.0;
    toonLight = mix(0.28, 1.0, toonLight); // Keep night shadows readable

    // 3. Height-based color blend (trough -> crest)
    float heightT = clamp((fragWaveHeight + 1.5) / 3.0, 0.0, 1.0);
    vec3 baseCol = mix(u_deepColor, u_crestColor, heightT);

    // 4. Crisp Toon Specular Glint (moonlight reflection on facets)
    vec3 viewDir = normalize(u_viewPos - fragWorldPos);
    vec3 halfDir = normalize(lightDir + viewDir);
    float spec = pow(max(dot(flatNormal, halfDir), 0.0), 32.0);
    float toonSpec = step(0.45, spec) * 0.35;

    // 5. Sharp Wave-Peak Foam
    float foam = step(1.25, fragWaveHeight) * 0.45;

    vec3 col = baseCol * toonLight + vec3(toonSpec);
    col = mix(col, u_foamColor, foam);

    finalColor = vec4(col, 1.0);
}
