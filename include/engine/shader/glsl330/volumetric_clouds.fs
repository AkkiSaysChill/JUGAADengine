#version 330 core

uniform float iTime;
uniform vec2 iResolution;       // Quarter-res dimensions
uniform vec3 u_lightDir;        // Points toward sun/moon (m_currentSkySunVector)
uniform vec3 u_sunColor;        // Shared sunlight/moonlight color (weather-dimmed)
uniform vec3 u_skyColor;
uniform vec3 u_horizonColor;
uniform int  u_isNight;         // 1 when moon is active (from DayNightCycle)
uniform float u_cloudCover;     // From DayNightCycle (0.0 - 1.0)
uniform float u_cloudFalloff;
uniform vec2 u_cloudDrift;
uniform int u_useCustomCloudDrift;
uniform float u_cloudMinY;
uniform float u_cloudMaxY;
uniform float u_cloudDensityScale;
uniform float u_cloudOpacity;

uniform vec3 u_cameraPos;
uniform vec3 u_cameraForward;
uniform vec3 u_cameraUp;
uniform vec3 u_cameraRight;
uniform float u_cameraFovY;

uniform sampler2D depthTexture;
uniform float u_nearPlane;
uniform float u_farPlane;

in vec2 fragTexCoord;
out vec4 finalColor;

const float DEFAULT_CLOUD_MIN_Y = 250.0;
const float DEFAULT_CLOUD_MAX_Y = 650.0;
const int   MAX_STEPS   = 28;   // Slight bump for cleaner 3D ridges (still safe for Intel UHD)

float getCloudMinY() {
    return (u_cloudMinY > 1.0) ? u_cloudMinY : DEFAULT_CLOUD_MIN_Y;
}

float getCloudMaxY() {
    float minY = getCloudMinY();
    return (u_cloudMaxY > minY + 10.0) ? u_cloudMaxY : max(DEFAULT_CLOUD_MAX_Y, minY + 50.0);
}

float hash31(vec3 p) {
    p = fract(p * 0.1031);
    p += dot(p, p.yzx + 33.33);
    return fract((p.x + p.y) * p.z);
}

float noise3D(vec3 x) {
    vec3 i = floor(x);
    vec3 f = fract(x);
    f = f * f * (3.0 - 2.0 * f);

    return mix(
        mix(mix(hash31(i + vec3(0,0,0)), hash31(i + vec3(1,0,0)), f.x),
            mix(hash31(i + vec3(0,1,0)), hash31(i + vec3(1,1,0)), f.x), f.y),
        mix(mix(hash31(i + vec3(0,0,1)), hash31(i + vec3(1,0,1)), f.x),
            mix(hash31(i + vec3(0,1,1)), hash31(i + vec3(1,1,1)), f.x), f.y),
        f.z
    );
}

// Sculpted cumulus density with billowy edge erosion
float sampleCloudDensity(vec3 p) {
    float minY = getCloudMinY();
    float maxY = getCloudMaxY();
    float h = clamp((p.y - minY) / (maxY - minY), 0.0, 1.0);
    // Flat bottom, rounded towering tops
    float heightMask = smoothstep(0.0, 0.16, h) * smoothstep(1.0, 0.55, h);
    if (heightMask <= 0.001) return 0.0;

    // Wind drift matched to Engine/sky
    vec3 wind = (u_useCustomCloudDrift != 0)
        ? vec3(u_cloudDrift.x, 0.0, u_cloudDrift.y)
        : vec3(iTime * 0.035, 0.0, iTime * 0.018);
    vec3 q = p * 0.0020 - wind;

    // Base cloud shape
    float base = 0.60 * noise3D(q) + 0.40 * noise3D(q * 2.15);

    float coverage = mix(0.68, 0.34, clamp(u_cloudCover, 0.0, 1.0));
    float d = smoothstep(coverage, coverage + 0.22 * max(u_cloudFalloff, 0.2), base) * heightMask;
    float densScale = (u_cloudDensityScale > 0.001) ? u_cloudDensityScale : 1.0;
    d = clamp(d * densScale, 0.0, 2.5);
    if (d <= 0.001) return 0.0;

    // High-frequency detail erosion (carves cauliflower bumps that catch sunlight)
    float detail = noise3D(q * 5.2 - wind * 1.5);
    d = clamp(d - (1.0 - detail) * 0.28 * (1.0 - min(d, 1.0)), 0.0, 2.5);

    return d;
}

float hgPhase(float cosTheta, float g) {
    float g2 = g * g;
    return (1.0 - g2) / (4.0 * 3.14159 * pow(1.0 + g2 - 2.0 * g * cosTheta, 1.5));
}

float linearizeDepth(float d) {
    float z = d * 2.0 - 1.0;
    return (2.0 * u_nearPlane * u_farPlane) / (u_farPlane + u_nearPlane - z * (u_farPlane - u_nearPlane));
}

void main() {
    vec2 uv = gl_FragCoord.xy / iResolution.xy;
    vec2 ndc = uv * 2.0 - 1.0;
    float aspect = iResolution.x / iResolution.y;
    float tanHalfFov = tan(u_cameraFovY * 0.5);

    vec3 viewRay = normalize(vec3(ndc.x * aspect * tanHalfFov, ndc.y * tanHalfFov, 1.0));
    vec3 rd = normalize(u_cameraRight * viewRay.x + u_cameraUp * viewRay.y + u_cameraForward * viewRay.z);

    float minY = getCloudMinY();
    float maxY = getCloudMaxY();

    // Safe ray-slab intersection
    bool insideCloud = (u_cameraPos.y >= minY && u_cameraPos.y <= maxY);
    float tStart = 0.0;
    float tEnd   = 4000.0;

    if (abs(rd.y) < 0.0005) {
        if (!insideCloud) {
            finalColor = vec4(0.0);
            return;
        }
    } else {
        float tMin = (minY - u_cameraPos.y) / rd.y;
        float tMax = (maxY - u_cameraPos.y) / rd.y;
        tStart = max(0.0, min(tMin, tMax));
        tEnd   = min(max(tMin, tMax), tStart + 3200.0);
    }

    float rawDepth = texture(depthTexture, uv).r;
    if (rawDepth < 0.9999) {
        float sceneDist = linearizeDepth(rawDepth) / max(dot(rd, u_cameraForward), 0.001);
        tEnd = min(tEnd, sceneDist);
    }

    tEnd = min(tEnd, 12000.0);
    if (tEnd <= tStart) {
        finalColor = vec4(0.0);
        return;
    }

    float marchDist = tEnd - tStart;
    float stepSize = max(marchDist / float(MAX_STEPS), 12.0);

    // Interleaved Gradient Noise jitter
    float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    float t = tStart + jitter * stepSize;

    vec3 sunDir = normalize(u_lightDir);
    if (length(sunDir) < 0.01) sunDir = normalize(vec3(0.3, 0.8, 0.4));
    bool isNight = (u_isNight != 0) || (sunDir.y < 0.0);
    if (sunDir.y < 0.0) sunDir = -sunDir;

    float cosTheta = dot(rd, sunDir);
    // Dual-lobe phase: strong forward silver lining + subtle back-scatter
    float phase = mix(hgPhase(cosTheta, 0.78), hgPhase(cosTheta, -0.25), 0.30);

    vec3 skyCol = (length(u_skyColor) > 0.01) ? u_skyColor : vec3(0.48, 0.65, 0.90);
    vec3 horCol = (length(u_horizonColor) > 0.01) ? u_horizonColor : vec3(0.72, 0.80, 0.88);

    // Warm sunlit highlight vs cool shadowed underside driven by DayNightCycle + WeatherSystem
    vec3 envSun = (dot(u_sunColor, u_sunColor) > 0.0001)
                      ? u_sunColor
                      : (isNight ? vec3(0.18, 0.24, 0.38)
                                 : mix(vec3(1.0, 0.55, 0.25), vec3(1.05, 1.00, 0.94), clamp(sunDir.y * 2.5, 0.0, 1.0)));
    vec3 sunCol = isNight ? envSun * 1.65 : envSun * 1.05;
    vec3 shadowBottomCol = mix(horCol, skyCol, 0.20) * (isNight ? 0.85 : 0.65);
    vec3 shadowTopCol    = mix(horCol, skyCol, 0.65) * (isNight ? 1.15 : 0.95);

    // Exponential sun-march distances: tight local crevices + big macro shadows
    const float sunDists[4] = float[4](15.0, 38.0, 85.0, 175.0);

    vec3 lightEnergy = vec3(0.0);
    float transmittance = 1.0;

    for (int i = 0; i < MAX_STEPS; i++) {
        if (t > tEnd) break;

        vec3 pos = u_cameraPos + rd * t;
        float density = sampleCloudDensity(pos);

        if (density > 0.005) {
            // 1. Exponential sun self-shadowing
            float opticalDepth = 0.0;
            for (int s = 0; s < 4; s++) {
                float dSun = sampleCloudDensity(pos + sunDir * sunDists[s]);
                opticalDepth += dSun * (s == 0 ? 0.8 : 1.0);
            }

            // 2. Multi-scattering approximation (sharp ridge + soft deep scatter)
            float directLight = exp(-opticalDepth * 1.15);
            float bouncedLight = exp(-opticalDepth * 0.28) * 0.35;
            float sunEnergy = max(directLight, bouncedLight);

            // 3. Beer-Powder effect (darkens dense crevices when looking away from sun)
            float powder = 1.0 - exp(-density * 3.5);
            float powderBlend = mix(1.0, powder, clamp(1.0 - cosTheta, 0.0, 1.0) * 0.65);

            // 4. Height-based Ambient Occlusion (dark flat undersides, bright tops)
            float h = clamp((pos.y - minY) / (maxY - minY), 0.0, 1.0);
            float heightAO = smoothstep(0.0, 0.75, h);
            vec3 ambient = mix(shadowBottomCol, shadowTopCol, heightAO);
            // Darken thick interior cores slightly for extra 3D volume
            ambient *= mix(1.0, 0.72, density);

            vec3 stepLight = ambient + sunCol * sunEnergy * powderBlend * (0.65 + phase * 1.65);
            float stepAlpha = 1.0 - exp(-density * stepSize * 0.022);

            lightEnergy += transmittance * stepLight * stepAlpha;
            transmittance *= (1.0 - stepAlpha);

            if (transmittance < 0.02) break;
        }
        t += stepSize;
    }

    // Distance aerial perspective: apply distFade equally to premultiplied RGB and alpha
    float distFade = exp(-tStart * 0.00020) * smoothstep(5500.0, 2200.0, tStart);
    float cloudOpacity = (u_cloudOpacity > 0.0 || u_useCustomCloudDrift != 0) ? clamp(u_cloudOpacity, 0.0, 1.0) : 1.0;
    float alpha = (1.0 - transmittance) * distFade * cloudOpacity;

    finalColor = vec4(lightEnergy * distFade * cloudOpacity, alpha);
}
