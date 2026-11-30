#version 330 core

uniform float iTime;
uniform vec2  iResolution;

uniform vec3  u_cameraPos;
uniform vec3  u_cameraForward;
uniform vec3  u_cameraUp;
uniform vec3  u_cameraRight;
uniform float u_cameraFovY;

uniform sampler2D depthTexture;
uniform float u_nearPlane;
uniform float u_farPlane;

// Configurable per game / weather
uniform float u_fogDensity;    // e.g. 0.0025 (flight sim), 0.008 (horror)
uniform vec3  u_fogColor;      // Horizon/mist color
uniform float u_fogBaseHeight; // Sea/ground level (e.g. -10.0)
uniform float u_fogMaxHeight;  // Ceiling height (e.g. 120.0 - taller stuff pokes out!)
uniform float u_fogStartDist;  // Keeps foreground near camera clear

in vec2 fragTexCoord;
out vec4 finalColor;

float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float noise2D(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0));
    float d = hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

float linearizeDepth(float d) {
    float z = d * 2.0 - 1.0;
    return (2.0 * u_nearPlane * u_farPlane) / (u_farPlane + u_nearPlane - z * (u_farPlane - u_nearPlane));
}

void main() {
    if (u_fogDensity <= 0.00001) {
        finalColor = vec4(0.0);
        return;
    }

    vec2 uv = gl_FragCoord.xy / iResolution.xy;
    float rawDepth = texture(depthTexture, uv).r;

    // Skip the skybox
    if (rawDepth >= 0.999999) {
        finalColor = vec4(0.0);
        return;
    }

    // Reconstruct world-space ray & exact hit position
    vec2 ndc = uv * 2.0 - 1.0;
    float aspect = iResolution.x / iResolution.y;
    float tanHalfFov = tan(u_cameraFovY * 0.5);

    vec3 viewRay = normalize(vec3(ndc.x * aspect * tanHalfFov, ndc.y * tanHalfFov, 1.0));
    vec3 rd = normalize(u_cameraRight * viewRay.x + u_cameraUp * viewRay.y + u_cameraForward * viewRay.z);

    float linearZ = linearizeDepth(rawDepth);
    float sceneDist = linearZ / max(dot(rd, u_cameraForward), 0.001);

    // Keep foreground clear
    if (sceneDist < u_fogStartDist) {
        finalColor = vec4(0.0);
        return;
    }

    // Guard ceiling height if left unset
    float fogMaxH = (u_fogMaxHeight > u_fogBaseHeight + 0.1)
                  ? u_fogMaxHeight
                  : (u_fogBaseHeight + 120.0);

    // Intersect ray with the low-altitude fog slab [u_fogBaseHeight, fogMaxH]
    float tStart = u_fogStartDist;
    float tEnd   = sceneDist;

    if (abs(rd.y) > 0.0005) {
        float tBottom = (u_fogBaseHeight - u_cameraPos.y) / rd.y;
        float tTop    = (fogMaxH         - u_cameraPos.y) / rd.y;
        float slabMin = min(tBottom, tTop);
        float slabMax = max(tBottom, tTop);

        tStart = max(tStart, slabMin);
        tEnd   = min(tEnd, slabMax);
    } else {
        // Horizontal ray: only fog if camera is inside the slab
        if (u_cameraPos.y < u_fogBaseHeight || u_cameraPos.y > fogMaxH) {
            finalColor = vec4(0.0);
            return;
        }
    }

    float distInFog = max(0.0, tEnd - tStart);
    if (distInFog <= 0.001) {
        finalColor = vec4(0.0);
        return;
    }

    // World position at the fog midpoint for rolling mist variation
    vec3 midPos = u_cameraPos + rd * ((tStart + tEnd) * 0.5);
    vec2 wind = vec2(iTime * 0.015, iTime * 0.008);
    float mist = 0.65 * noise2D(midPos.xz * 0.0018 - wind)
               + 0.35 * noise2D(midPos.xz * 0.0045 + wind * 0.7);

    // Soften the top edge of the fog blanket so hills/peaks emerge smoothly
    vec3 hitPos = u_cameraPos + rd * sceneDist;
    float heightSoftness = 1.0 - smoothstep(fogMaxH * 0.65, fogMaxH, hitPos.y);

    // Exponential thickness + scale-aware distance ramp
    float effectiveDist = distInFog * mix(0.75, 1.25, mist);
    float fogAlpha = 1.0 - exp(-effectiveDist * u_fogDensity);
    float fadeWidth = clamp(u_fogStartDist * 1.2, 35.0, 180.0);
    fogAlpha *= smoothstep(u_fogStartDist, u_fogStartDist + fadeWidth, sceneDist);
    fogAlpha *= mix(0.35, 1.0, heightSoftness);

    // Only fall back to default grey if fogColor is truly unset (prevents night fog turning white)
    vec3 fogCol = (dot(u_fogColor, u_fogColor) > 0.00001) ? u_fogColor : vec3(0.68, 0.72, 0.74);
    finalColor = vec4(fogCol, clamp(fogAlpha, 0.0, 0.96));
}
