#version 330

in vec3 fragPosition;
in vec2 fragTexCoord;
in vec4 fragColor;
in vec3 fragNormal;

uniform sampler2D texture0;
uniform vec4 colDiffuse;
uniform vec3 lightDir;
uniform vec4 lightColor;
uniform vec3 viewPos;

uniform mat4 lightVP;
uniform sampler2D shadowMap;
uniform int shadowMapResolution;
uniform float u_shininess;
uniform float u_specularStrength;

// Unity Tri-Color Gradient Ambient
uniform vec3 u_skyColor;
uniform vec3 u_equatorColor;
uniform vec3 u_groundColor;

// Weather & Distant Fog Uniforms
uniform float u_fogDensity;
uniform vec3  u_fogColor;

// Dynamic Engine Lights (Point + Spot)
#define MAX_LIGHTS 16
struct DynamicLight {
    int   type;        // 0 = POINT, 1 = SPOT
    vec3  position;
    vec3  direction;
    vec3  color;
    float intensity;
    float radius;
    float innerCutoff;
    float outerCutoff;
};
uniform int u_lightCount;
uniform DynamicLight u_lights[MAX_LIGHTS];

out vec4 finalColor;

const float DISTANT_FOG_START = 1800.0;
const float DISTANT_FOG_END   = 9500.0;

vec3 CalculateAmbientGI(vec3 normal)
{
    float up = normal.y;
    if (up > 0.0) {
        return mix(u_equatorColor, u_skyColor, up);
    } else {
        return mix(u_equatorColor, u_groundColor, -up);
    }
}

float CalculateFresnel(vec3 normal, vec3 viewDir, float F0)
{
    float NdotV = max(dot(normal, viewDir), 0.0);
    return F0 + (1.0 - F0) * pow(1.0 - NdotV, 4.0);
}

void main()
{
    vec4 texelColor = texture(texture0, fragTexCoord) * colDiffuse * fragColor;
    vec3 normal = normalize(fragNormal);
    vec3 viewDir = normalize(viewPos - fragPosition);
    vec3 l = normalize(-lightDir);

    // 1. Direct Lambertian Diffuse
    float NdotL = max(dot(normal, l), 0.0);
    vec3 directDiffuse = lightColor.rgb * NdotL;

    // 2. Specular Blinn-Phong with Fresnel Highlight
    vec3 specular = vec3(0.0);
    if (NdotL > 0.0)
    {
        vec3 halfwayDir = normalize(l + viewDir);
        float NdotH = max(dot(normal, halfwayDir), 0.0);
        float specFactor = pow(NdotH, max(u_shininess, 1.0));
        specular = lightColor.rgb * specFactor * u_specularStrength;
    }

    // 3. Shadow Map PCF Filtering
    vec4 fragPosLightSpace = lightVP * vec4(fragPosition, 1.0);
    vec3 projCoords = fragPosLightSpace.xyz / fragPosLightSpace.w;
    projCoords = projCoords * 0.5 + 0.5;

    float shadow = 0.0;
    if (projCoords.z <= 1.0)
    {
        float bias = max(0.003 * (1.0 - NdotL), 0.0005);
        vec2 texelSize = 1.0 / vec2(float(shadowMapResolution));
        
        for (int x = -1; x <= 1; ++x)
        {
            for (int y = -1; y <= 1; ++y)
            {
                float pcfDepth = texture(shadowMap, projCoords.xy + vec2(x, y) * texelSize).r;
                shadow += (projCoords.z - bias > pcfDepth) ? 1.0 : 0.0;
            }
        }
        shadow /= 9.0;
    }

    // 4. Ambient GI & Grazing Fresnel Rim
    vec3 ambientGI = CalculateAmbientGI(normal);
    float fresnelRim = CalculateFresnel(normal, viewDir, 0.04) * (1.0 - shadow);

    // 5. Lighting Composition
    vec3 litColor = (ambientGI + (1.0 - shadow) * directDiffuse) * texelColor.rgb;
    litColor += ((1.0 - shadow) * specular) + (fresnelRim * u_skyColor * 0.2);

    // 5.5. Dynamic Engine Lights (Lantern, Flashlight, Streetlight, Bulb)
    for (int i = 0; i < u_lightCount && i < MAX_LIGHTS; i++)
    {
        vec3 toLight = u_lights[i].position - fragPosition;
        float distToLight = length(toLight);
        if (distToLight >= u_lights[i].radius) continue;

        vec3 L = toLight / max(distToLight, 0.0001);
        float diff = max(dot(normal, L) * 0.75 + 0.25, 0.0);

        float atten = clamp(1.0 - (distToLight / u_lights[i].radius), 0.0, 1.0);
        atten = atten * atten;

        float spotFactor = 1.0;
        if (u_lights[i].type == 1)
        {
            float theta = dot(L, normalize(-u_lights[i].direction));
            float eps = max(u_lights[i].innerCutoff - u_lights[i].outerCutoff, 0.001);
            spotFactor = clamp((theta - u_lights[i].outerCutoff) / eps, 0.0, 1.0);
        }

        litColor += texelColor.rgb * u_lights[i].color *
                    (diff * atten * spotFactor * u_lights[i].intensity);
    }

    // Linear-to-sRGB Gamma Correction
    vec3 finalRGB = pow(litColor, vec3(1.0 / 2.2));

    // 6. Distant Atmospheric Haze + Dynamic Weather Fog
    float dist = length(viewPos - fragPosition);
    float distantFog = smoothstep(DISTANT_FOG_START, DISTANT_FOG_END, dist) * 0.85;

    float weatherFog = 0.0;
    if (u_fogDensity > 0.00001)
    {
        weatherFog = 1.0 - exp(-pow(dist * u_fogDensity, 2.0));
    }

    float totalFog = clamp(max(distantFog, weatherFog), 0.0, 1.0);
    vec3 fogCol = (length(u_fogColor) > 0.01) ? u_fogColor : u_equatorColor;

    finalRGB = mix(finalRGB, fogCol, totalFog);

    finalColor = vec4(finalRGB, texelColor.a);
}
