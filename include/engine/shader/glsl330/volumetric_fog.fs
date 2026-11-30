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

// Shared lighting / day-night uniforms
uniform vec3  u_lightDir;        // Points toward sun/moon (m_currentSkySunVector)
uniform vec3  u_sunColor;        // Weather-dimmed sun/moon color
uniform vec3  u_horizonColor;    // Shared horizon color
uniform int   u_isNight;         // 1 when moon is active

// Configurable per game / weather
uniform float u_fogDensity;       // e.g. 0.00055 (storm), 0.00095 (dense fog)
uniform vec3  u_fogColor;         // Horizon/mist color
uniform float u_fogBaseHeight;    // Sea/ground level (e.g. -10.0)
uniform float u_fogMaxHeight;     // Ceiling height (e.g. 140.0)
uniform float u_fogHeightFalloff; // Altitude density decay above baseHeight
uniform float u_fogStartDist;     // Keeps foreground near camera clear
uniform float u_fogEndDist;       // Distant horizon fade end
uniform float u_fogSunScatter;    // Directional sun/moon forward scatter strength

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

    // Reconstruct world-space ray
    vec2 ndc = uv * 2.0 - 1.0;
    float aspect = iResolution.x / iResolution.y;
    float tanHalfFov = tan(u_cameraFovY * 0.5);

    vec3 viewRay = normalize(vec3(ndc.x * aspect * tanHalfFov, ndc.y * tanHalfFov, 1.0));
    vec3 rd = normalize(u_cameraRight * viewRay.x + u_cameraUp * viewRay.y + u_cameraForward * viewRay.z);

    // Guard ceiling height if left unset
    float fogMaxH = (u_fogMaxHeight > u_fogBaseHeight + 0.1)
                  ? u_fogMaxHeight
                  : (u_fogBaseHeight + 120.0);

    float fogAlpha = 0.0;

    if (rawDepth >= 0.999999) {
        // Deliberate sky/horizon transition using analytic slab exit (no bogus depth=farPlane fogging)
        if (u_cameraPos.y < fogMaxH && rd.y > -0.05) {
            float tExit = (rd.y > 0.001)
                        ? min((fogMaxH - u_cameraPos.y) / rd.y, u_farPlane)
                        : u_farPlane;
            float skyDistInFog = max(0.0, tExit - u_fogStartDist);
            float skySlabAlpha = 1.0 - exp(-skyDistInFog * u_fogDensity * 0.75);
            float skyDistantHaze = (u_fogEndDist > u_fogStartDist + 1.0) ? 0.85 : 0.0;
            float horizonMask = exp(-max(rd.y, 0.0) * 14.0);
            fogAlpha = max(skySlabAlpha, skyDistantHaze) * horizonMask;
        }
    } else {
        float linearZ = linearizeDepth(rawDepth);
        float sceneDist = linearZ / max(dot(rd, u_cameraForward), 0.001);

        // Keep foreground clear
        if (sceneDist < u_fogStartDist) {
            finalColor = vec4(0.0);
            return;
        }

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
            if (u_cameraPos.y < u_fogBaseHeight || u_cameraPos.y > fogMaxH) {
                tEnd = tStart;
            }
        }

        float distInFog = max(0.0, tEnd - tStart);
        float slabAlpha = 0.0;

        if (distInFog > 0.001) {
            // World position at the fog midpoint for rolling mist + altitude falloff
            vec3 midPos = u_cameraPos + rd * ((tStart + tEnd) * 0.5);
            vec2 wind = vec2(iTime * 0.015, iTime * 0.008);
            float mist = 0.65 * noise2D(midPos.xz * 0.0018 - wind)
                       + 0.35 * noise2D(midPos.xz * 0.0045 + wind * 0.7);

            float heightAboveBase = max(0.0, midPos.y - u_fogBaseHeight);
            float heightAtten = exp(-heightAboveBase * max(u_fogHeightFalloff, 0.0));

            // Soften the top edge of the fog blanket so hills/peaks emerge smoothly
            vec3 hitPos = u_cameraPos + rd * sceneDist;
            float heightSoftness = 1.0 - smoothstep(fogMaxH * 0.65, fogMaxH, hitPos.y);

            float effectiveDist = distInFog * mix(0.75, 1.25, mist) * heightAtten;
            slabAlpha = 1.0 - exp(-effectiveDist * u_fogDensity);
            float fadeWidth = clamp(u_fogStartDist * 1.2, 35.0, 180.0);
            slabAlpha *= smoothstep(u_fogStartDist, u_fogStartDist + fadeWidth, sceneDist);
            slabAlpha *= mix(0.35, 1.0, heightSoftness);
        }

        // Distant atmospheric haze (handles horizon distance fade without shadowmap.fs double-fogging)
        float distantHaze = 0.0;
        if (u_fogEndDist > u_fogStartDist + 1.0) {
            float distStart = (u_fogEndDist <= 1800.0) ? u_fogStartDist : max(u_fogStartDist, 1800.0);
            float distEnd   = max(u_fogEndDist, distStart + 1.0);
            distantHaze = smoothstep(distStart, distEnd, sceneDist) * 0.85;
        }

        fogAlpha = max(slabAlpha, distantHaze);
    }

    if (fogAlpha <= 0.0005) {
        finalColor = vec4(0.0);
        return;
    }

    // Shared fog color + directional sun/moon forward scattering
    vec3 baseFogCol = (dot(u_fogColor, u_fogColor) > 0.00001)
                    ? u_fogColor
                    : ((dot(u_horizonColor, u_horizonColor) > 0.00001) ? u_horizonColor : vec3(0.68, 0.72, 0.74));

    float sunCos = (length(u_lightDir) > 0.01) ? max(dot(rd, normalize(u_lightDir)), 0.0) : 0.0;
    float scatter = pow(sunCos, 6.0) * clamp(u_fogSunScatter, 0.0, 1.5) * ((u_isNight != 0) ? 0.35 : 1.0);
    vec3 sunTint = (dot(u_sunColor, u_sunColor) > 0.0001) ? u_sunColor : vec3(1.0, 0.90, 0.75);
    vec3 fogCol = baseFogCol + sunTint * scatter * 0.55;

    finalColor = vec4(fogCol, clamp(fogAlpha, 0.0, 0.96));
}
