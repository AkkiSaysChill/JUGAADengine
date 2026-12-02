#version 330

in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec3 vertexNormal;
in vec4 vertexColor;

uniform mat4 mvp;
uniform mat4 matModel;
uniform mat4 matNormal;

// Engine-wide vegetation wind uniforms (opt-in via u_windEnabled)
uniform int u_windEnabled;
uniform vec2 u_windDir;
uniform float u_windTime;
uniform float u_windStrength;
uniform float u_windSpeed;
uniform float u_windTurbulence;
uniform float u_windGust;
uniform vec4 u_windProfile; // x=refHeight, y=bendScale, z=leafFlutter, w=grassMode
uniform int u_windUseVertexMask;
uniform vec3 u_windBaseOffset;

out vec3 fragPosition;
out vec2 fragTexCoord;
out vec4 fragColor;
out vec3 fragNormal;

vec3 ComputeVegetationWindDisplacement(vec3 localPos)
{
    if (u_windEnabled == 0 || u_windStrength <= 0.0001) {
        return vec3(0.0);
    }

    vec2 dir = (dot(u_windDir, u_windDir) > 0.0001) ? normalize(u_windDir) : vec2(1.0, 0.0);
    vec2 crossDir = vec2(-dir.y, dir.x);

    float refH = max(u_windProfile.x, 0.25);
    float bendScale = max(u_windProfile.y, 0.0);
    float leafScale = max(u_windProfile.z, 0.0);
    bool grassMode = (u_windProfile.w > 0.5);

    float localH = max(0.0, localPos.y - u_windBaseOffset.y);
    float hNorm = clamp(localH / refH, 0.0, 1.4);

    // Ground root remains firmly anchored to prevent whole-object translation
    float groundAnchor = smoothstep(0.02, 0.14, hNorm);
    if (u_windUseVertexMask != 0) {
        groundAnchor *= clamp(vertexColor.r, 0.0, 1.0);
    }
    if (groundAnchor <= 0.0001) {
        return vec3(0.0);
    }

    // Instance world origin anchors per-tree spatial phase variation
    vec3 worldOrigin = vec3(matModel[3][0], matModel[3][1], matModel[3][2]);
    float objPhase = dot(worldOrigin.xz, vec2(0.173, 0.291));
    float vtxPhase = dot(localPos, vec3(1.65, 2.15, 1.95));

    float radialXZ = length(localPos.xz - u_windBaseOffset.xz);
    float radialFactor = clamp(radialXZ / max(refH * 0.22, 0.35), 0.0, 1.0);

    // Smooth nonlinear bend curve: trunks stay stiff near ground while crowns & grass tops flex
    float bendCurve = grassMode ? pow(hNorm, 1.60) : pow(hNorm, 1.90);
    float trunkMask = bendCurve * groundAnchor;

    float tipMask = grassMode
        ? smoothstep(0.12, 0.95, hNorm)
        : clamp(smoothstep(0.28, 0.92, hNorm) * mix(0.25, 1.0, radialFactor), 0.0, 1.0);

    // Bounded directional bend with gentle periodic sway + gusts
    float rawBend = u_windStrength * bendScale * refH;
    // Soft saturation prevents extreme gale winds from stretching trees like rubber
    float maxLean = refH * (grassMode ? 0.42 : 0.16);
    float bendAmp = maxLean * (rawBend / (maxLean + rawBend + 0.0001));

    float windSway = 0.62
        + 0.26 * sin(u_windTime * 1.45 + objPhase)
        + 0.12 * cos(u_windTime * 2.30 + objPhase * 1.61);
    float crossSway = sin(u_windTime * 1.85 + objPhase * 2.13)
        * (0.14 + 0.28 * u_windTurbulence);

    // Branch / leaf multi-harmonic flutter driven by turbulence & wind speed
    float flutterRate = 3.8 + u_windSpeed * 0.65;
    float flutterA = sin(u_windTime * flutterRate + objPhase + vtxPhase);
    float flutterB = cos(u_windTime * (flutterRate * 1.57) + objPhase * 0.73 - vtxPhase * 1.25);
    float flutterAmp = u_windStrength * leafScale * (0.045 + 0.085 * u_windTurbulence + 0.04 * u_windGust);
    float maxFlutter = refH * (grassMode ? 0.14 : 0.055);
    flutterAmp = min(flutterAmp, maxFlutter);

    vec2 worldXZ = (dir * windSway + crossDir * crossSway) * (trunkMask * bendAmp)
                 + (dir * (flutterA * 0.65) + crossDir * (flutterB * 0.65)) * (tipMask * flutterAmp);

    // Subtle arc-length vertical droop keeps bending believable instead of elongating
    float horizMagSq = dot(worldXZ, worldXZ);
    float droopY = -min(horizMagSq / max(refH * 2.4, 1.0), refH * 0.07) * groundAnchor;
    float leafLiftY = (flutterA * flutterB) * tipMask * flutterAmp * 0.22;

    vec3 worldDisp = vec3(worldXZ.x, droopY + leafLiftY, worldXZ.y);

    // Convert world-space displacement into model-local space so rotated trees bend in true u_windDir
    vec3 colLenSq = vec3(
        max(dot(matModel[0].xyz, matModel[0].xyz), 0.0001),
        max(dot(matModel[1].xyz, matModel[1].xyz), 0.0001),
        max(dot(matModel[2].xyz, matModel[2].xyz), 0.0001)
    );
    return (transpose(mat3(matModel)) * worldDisp) / colLenSq;
}

void main()
{
    vec3 displacedLocal = vertexPosition + ComputeVegetationWindDisplacement(vertexPosition);

    fragPosition = vec3(matModel * vec4(displacedLocal, 1.0));
    fragTexCoord = vertexTexCoord;
    fragColor = vertexColor;
    fragNormal = normalize(vec3(matNormal * vec4(vertexNormal, 1.0)));

    gl_Position = mvp * vec4(displacedLocal, 1.0);
}
