#include "engine/Renderer.h"
#include "engine/DrawableComponent.h"
#include "engine/GameObjectManager.h"
#include "engine/LightComponent.h"
#include "engine/Profiler.h"
#include "engine/asset_loader.hpp"
#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <string>
#include <unordered_map>

RenderTexture2D LoadShadowmapRenderTexture(int width, int height);
Image GenImageWhiteNoise(int width, int height);

static void ApplyCustomFrustum(const Camera &camera, float nearPlane,
                               float farPlane) {
  rlMatrixMode(RL_PROJECTION);
  rlLoadIdentity();
  double aspect = (double)GetScreenWidth() / (double)GetScreenHeight();
  double top = nearPlane * tan(camera.fovy * 0.5 * DEG2RAD);
  double right = top * aspect;
  rlFrustum(-right, right, -top, top, nearPlane, farPlane);
  rlMatrixMode(RL_MODELVIEW);
}

static void ApplyOrthoFrustum(float halfWidth, float halfHeight,
                              float nearPlane, float farPlane) {
  rlMatrixMode(RL_PROJECTION);
  rlLoadIdentity();
  rlOrtho(-halfWidth, halfWidth, -halfHeight, halfHeight, nearPlane, farPlane);
  rlMatrixMode(RL_MODELVIEW);
}

struct LightingLocations {
  int lightDir = -1;
  int lightColor = -1;
  int skyColor = -1;
  int equatorColor = -1;
  int groundColor = -1;
  int lightCount = -1;
  int lightVP = -1;
  int shadowMap = -1;
  int shadowMapResolution = -1;
  int fogDensity = -1;
  int fogColor = -1;
  int skipDistantFog = -1;
  int viewPos = -1;
  int shininess = -1;
  int specStrength = -1;
  struct {
    int type = -1;
    int position = -1;
    int direction = -1;
    int color = -1;
    int intensity = -1;
    int radius = -1;
    int innerCutoff = -1;
    int outerCutoff = -1;
  } lights[16];
};

static LightingLocations s_defaultLitLocs;
static std::unordered_map<unsigned int, LightingLocations> s_specializedLocsCache;

struct SkyShaderLocations {
  int iTime = -1;
  int iResolution = -1;
  int iChannel0 = -1;
  int u_lightDir = -1;
  int u_skyColor = -1;
  int u_horizonColor = -1;
  int u_cloudCover = -1;
  int u_cloudFalloff = -1;
  int u_cameraPos = -1;
  int u_cameraForward = -1;
  int u_cameraUp = -1;
  int u_cameraRight = -1;
  int u_cameraFovY = -1;
  int u_isNight = -1;
  int u_render2DClouds = -1;
  int u_fogDensity = -1;
  int u_cloudDrift = -1;
  int u_useCustomCloudDrift = -1;
  int u_cloudOpacity = -1;
};

struct CloudShaderLocations {
  int iTime = -1;
  int iResolution = -1;
  int u_lightDir = -1;
  int u_sunColor = -1;
  int u_skyColor = -1;
  int u_horizonColor = -1;
  int u_isNight = -1;
  int u_cloudCover = -1;
  int u_cloudFalloff = -1;
  int u_cameraPos = -1;
  int u_cameraForward = -1;
  int u_cameraUp = -1;
  int u_cameraRight = -1;
  int u_cameraFovY = -1;
  int u_nearPlane = -1;
  int u_farPlane = -1;
  int depthTexture = -1;
  int u_cloudDrift = -1;
  int u_useCustomCloudDrift = -1;
  int u_cloudMinY = -1;
  int u_cloudMaxY = -1;
  int u_cloudDensityScale = -1;
  int u_cloudOpacity = -1;
};

struct WindShaderLocations {
  int u_windEnabled = -1;
  int u_windDir = -1;
  int u_windTime = -1;
  int u_windStrength = -1;
  int u_windSpeed = -1;
  int u_windTurbulence = -1;
  int u_windGust = -1;
  int u_windProfile = -1;
  int u_windUseVertexMask = -1;
  int u_windBaseOffset = -1;
};

struct FogShaderLocations {
  int iTime = -1;
  int iResolution = -1;
  int u_lightDir = -1;
  int u_sunColor = -1;
  int u_horizonColor = -1;
  int u_isNight = -1;
  int u_cameraPos = -1;
  int u_cameraForward = -1;
  int u_cameraUp = -1;
  int u_cameraRight = -1;
  int u_cameraFovY = -1;
  int u_nearPlane = -1;
  int u_farPlane = -1;
  int u_fogDensity = -1;
  int u_fogColor = -1;
  int u_fogBaseHeight = -1;
  int u_fogMaxHeight = -1;
  int u_fogHeightFalloff = -1;
  int u_fogStartDist = -1;
  int u_fogEndDist = -1;
  int u_fogSunScatter = -1;
  int depthTexture = -1;
};

static SkyShaderLocations s_skyLocs;
static CloudShaderLocations s_cloudLocs;
static FogShaderLocations s_fogLocs;
static LightingLocations s_vegetationLitLocs;
static WindShaderLocations s_vegWindLocs;
static WindShaderLocations s_vegDepthWindLocs;

static void CacheWindLocations(Shader shader, WindShaderLocations &locs) {
  locs.u_windEnabled = GetShaderLocation(shader, "u_windEnabled");
  locs.u_windDir = GetShaderLocation(shader, "u_windDir");
  locs.u_windTime = GetShaderLocation(shader, "u_windTime");
  locs.u_windStrength = GetShaderLocation(shader, "u_windStrength");
  locs.u_windSpeed = GetShaderLocation(shader, "u_windSpeed");
  locs.u_windTurbulence = GetShaderLocation(shader, "u_windTurbulence");
  locs.u_windGust = GetShaderLocation(shader, "u_windGust");
  locs.u_windProfile = GetShaderLocation(shader, "u_windProfile");
  locs.u_windUseVertexMask = GetShaderLocation(shader, "u_windUseVertexMask");
  locs.u_windBaseOffset = GetShaderLocation(shader, "u_windBaseOffset");
}

static void UploadWindFrameUniforms(Shader shader,
                                    const WindShaderLocations &locs,
                                    const WindUniformData &data,
                                    const float profileVec[4]) {
  if (shader.id == 0)
    return;
  int enabled = data.enabled ? 1 : 0;
  if (locs.u_windEnabled != -1)
    SetShaderValue(shader, locs.u_windEnabled, &enabled, SHADER_UNIFORM_INT);
  if (locs.u_windDir != -1) {
    float dir[2] = {data.directionXZ.x, data.directionXZ.y};
    SetShaderValue(shader, locs.u_windDir, dir, SHADER_UNIFORM_VEC2);
  }
  if (locs.u_windTime != -1)
    SetShaderValue(shader, locs.u_windTime, &data.animationTime,
                   SHADER_UNIFORM_FLOAT);
  if (locs.u_windStrength != -1)
    SetShaderValue(shader, locs.u_windStrength, &data.strength,
                   SHADER_UNIFORM_FLOAT);
  if (locs.u_windSpeed != -1)
    SetShaderValue(shader, locs.u_windSpeed, &data.speed, SHADER_UNIFORM_FLOAT);
  if (locs.u_windTurbulence != -1)
    SetShaderValue(shader, locs.u_windTurbulence, &data.turbulence,
                   SHADER_UNIFORM_FLOAT);
  if (locs.u_windGust != -1)
    SetShaderValue(shader, locs.u_windGust, &data.gust, SHADER_UNIFORM_FLOAT);
  if (locs.u_windProfile != -1)
    SetShaderValue(shader, locs.u_windProfile, profileVec, SHADER_UNIFORM_VEC4);
  int maskFlag = 0;
  if (locs.u_windUseVertexMask != -1)
    SetShaderValue(shader, locs.u_windUseVertexMask, &maskFlag,
                   SHADER_UNIFORM_INT);
  if (locs.u_windBaseOffset != -1) {
    float zeroOff[3] = {0.0f, 0.0f, 0.0f};
    SetShaderValue(shader, locs.u_windBaseOffset, zeroOff, SHADER_UNIFORM_VEC3);
  }
}

static void CacheSkyLocations(Shader shader, SkyShaderLocations &locs) {
  locs.iTime = GetShaderLocation(shader, "iTime");
  locs.iResolution = GetShaderLocation(shader, "iResolution");
  locs.iChannel0 = GetShaderLocation(shader, "iChannel0");
  locs.u_lightDir = GetShaderLocation(shader, "u_lightDir");
  locs.u_skyColor = GetShaderLocation(shader, "u_skyColor");
  locs.u_horizonColor = GetShaderLocation(shader, "u_horizonColor");
  locs.u_cloudCover = GetShaderLocation(shader, "u_cloudCover");
  locs.u_cloudFalloff = GetShaderLocation(shader, "u_cloudFalloff");
  locs.u_cameraPos = GetShaderLocation(shader, "u_cameraPos");
  locs.u_cameraForward = GetShaderLocation(shader, "u_cameraForward");
  locs.u_cameraUp = GetShaderLocation(shader, "u_cameraUp");
  locs.u_cameraRight = GetShaderLocation(shader, "u_cameraRight");
  locs.u_cameraFovY = GetShaderLocation(shader, "u_cameraFovY");
  locs.u_isNight = GetShaderLocation(shader, "u_isNight");
  locs.u_render2DClouds = GetShaderLocation(shader, "u_render2DClouds");
  locs.u_fogDensity = GetShaderLocation(shader, "u_fogDensity");
  locs.u_cloudDrift = GetShaderLocation(shader, "u_cloudDrift");
  locs.u_useCustomCloudDrift =
      GetShaderLocation(shader, "u_useCustomCloudDrift");
  locs.u_cloudOpacity = GetShaderLocation(shader, "u_cloudOpacity");
}

static void CacheCloudLocations(Shader shader, CloudShaderLocations &locs) {
  locs.iTime = GetShaderLocation(shader, "iTime");
  locs.iResolution = GetShaderLocation(shader, "iResolution");
  locs.u_lightDir = GetShaderLocation(shader, "u_lightDir");
  locs.u_sunColor = GetShaderLocation(shader, "u_sunColor");
  locs.u_skyColor = GetShaderLocation(shader, "u_skyColor");
  locs.u_horizonColor = GetShaderLocation(shader, "u_horizonColor");
  locs.u_isNight = GetShaderLocation(shader, "u_isNight");
  locs.u_cloudCover = GetShaderLocation(shader, "u_cloudCover");
  locs.u_cloudFalloff = GetShaderLocation(shader, "u_cloudFalloff");
  locs.u_cameraPos = GetShaderLocation(shader, "u_cameraPos");
  locs.u_cameraForward = GetShaderLocation(shader, "u_cameraForward");
  locs.u_cameraUp = GetShaderLocation(shader, "u_cameraUp");
  locs.u_cameraRight = GetShaderLocation(shader, "u_cameraRight");
  locs.u_cameraFovY = GetShaderLocation(shader, "u_cameraFovY");
  locs.u_nearPlane = GetShaderLocation(shader, "u_nearPlane");
  locs.u_farPlane = GetShaderLocation(shader, "u_farPlane");
  locs.depthTexture = GetShaderLocation(shader, "depthTexture");
  locs.u_cloudDrift = GetShaderLocation(shader, "u_cloudDrift");
  locs.u_useCustomCloudDrift =
      GetShaderLocation(shader, "u_useCustomCloudDrift");
  locs.u_cloudMinY = GetShaderLocation(shader, "u_cloudMinY");
  locs.u_cloudMaxY = GetShaderLocation(shader, "u_cloudMaxY");
  locs.u_cloudDensityScale = GetShaderLocation(shader, "u_cloudDensityScale");
  locs.u_cloudOpacity = GetShaderLocation(shader, "u_cloudOpacity");
}

static void CacheFogLocations(Shader shader, FogShaderLocations &locs) {
  locs.iTime = GetShaderLocation(shader, "iTime");
  locs.iResolution = GetShaderLocation(shader, "iResolution");
  locs.u_lightDir = GetShaderLocation(shader, "u_lightDir");
  locs.u_sunColor = GetShaderLocation(shader, "u_sunColor");
  locs.u_horizonColor = GetShaderLocation(shader, "u_horizonColor");
  locs.u_isNight = GetShaderLocation(shader, "u_isNight");
  locs.u_cameraPos = GetShaderLocation(shader, "u_cameraPos");
  locs.u_cameraForward = GetShaderLocation(shader, "u_cameraForward");
  locs.u_cameraUp = GetShaderLocation(shader, "u_cameraUp");
  locs.u_cameraRight = GetShaderLocation(shader, "u_cameraRight");
  locs.u_cameraFovY = GetShaderLocation(shader, "u_cameraFovY");
  locs.u_nearPlane = GetShaderLocation(shader, "u_nearPlane");
  locs.u_farPlane = GetShaderLocation(shader, "u_farPlane");
  locs.u_fogDensity = GetShaderLocation(shader, "u_fogDensity");
  locs.u_fogColor = GetShaderLocation(shader, "u_fogColor");
  locs.u_fogBaseHeight = GetShaderLocation(shader, "u_fogBaseHeight");
  locs.u_fogMaxHeight = GetShaderLocation(shader, "u_fogMaxHeight");
  locs.u_fogHeightFalloff = GetShaderLocation(shader, "u_fogHeightFalloff");
  locs.u_fogStartDist = GetShaderLocation(shader, "u_fogStartDist");
  locs.u_fogEndDist = GetShaderLocation(shader, "u_fogEndDist");
  locs.u_fogSunScatter = GetShaderLocation(shader, "u_fogSunScatter");
  locs.depthTexture = GetShaderLocation(shader, "depthTexture");
}

static void CacheLightingLocations(Shader shader, LightingLocations &locs) {
  locs.lightDir = GetShaderLocation(shader, "lightDir");
  locs.lightColor = GetShaderLocation(shader, "lightColor");
  locs.skyColor = GetShaderLocation(shader, "u_skyColor");
  locs.equatorColor = GetShaderLocation(shader, "u_equatorColor");
  locs.groundColor = GetShaderLocation(shader, "u_groundColor");
  locs.lightCount = GetShaderLocation(shader, "u_lightCount");
  locs.lightVP = GetShaderLocation(shader, "lightVP");
  locs.shadowMap = GetShaderLocation(shader, "shadowMap");
  locs.shadowMapResolution = GetShaderLocation(shader, "shadowMapResolution");
  locs.fogDensity = GetShaderLocation(shader, "u_fogDensity");
  locs.fogColor = GetShaderLocation(shader, "u_fogColor");
  locs.skipDistantFog = GetShaderLocation(shader, "u_skipDistantFog");
  locs.viewPos = GetShaderLocation(shader, "viewPos");
  locs.shininess = GetShaderLocation(shader, "u_shininess");
  locs.specStrength = GetShaderLocation(shader, "u_specularStrength");

  for (int i = 0; i < 16; i++) {
    std::string base = "u_lights[" + std::to_string(i) + "].";
    locs.lights[i].type = GetShaderLocation(shader, (base + "type").c_str());
    locs.lights[i].position =
        GetShaderLocation(shader, (base + "position").c_str());
    locs.lights[i].direction =
        GetShaderLocation(shader, (base + "direction").c_str());
    locs.lights[i].color = GetShaderLocation(shader, (base + "color").c_str());
    locs.lights[i].intensity =
        GetShaderLocation(shader, (base + "intensity").c_str());
    locs.lights[i].radius = GetShaderLocation(shader, (base + "radius").c_str());
    locs.lights[i].innerCutoff =
        GetShaderLocation(shader, (base + "innerCutoff").c_str());
    locs.lights[i].outerCutoff =
        GetShaderLocation(shader, (base + "outerCutoff").c_str());
  }
}

static void ApplyLightingWithLocations(Shader shader,
                                       const LightingLocations &locs,
                                       const FrameLightingData &data,
                                       unsigned int shadowMapDepthId,
                                       int shadowMapResolution,
                                       bool uploadShadowMapResolution = true) {
  if (locs.lightDir != -1) {
    SetShaderValue(shader, locs.lightDir, &data.sunDir, SHADER_UNIFORM_VEC3);
  }
  if (locs.lightColor != -1) {
    Vector4 sunCol = {data.sunColor.x, data.sunColor.y, data.sunColor.z, 1.0f};
    SetShaderValue(shader, locs.lightColor, &sunCol, SHADER_UNIFORM_VEC4);
  }
  if (locs.skyColor != -1) {
    SetShaderValue(shader, locs.skyColor, &data.skyColor, SHADER_UNIFORM_VEC3);
  }
  if (locs.equatorColor != -1) {
    SetShaderValue(shader, locs.equatorColor, &data.equatorColor,
                   SHADER_UNIFORM_VEC3);
  }
  if (locs.groundColor != -1) {
    SetShaderValue(shader, locs.groundColor, &data.groundColor,
                   SHADER_UNIFORM_VEC3);
  }
  if (locs.lightVP != -1) {
    SetShaderValueMatrix(shader, locs.lightVP, data.lightViewProj);
  }
  if (locs.viewPos != -1) {
    SetShaderValue(shader, locs.viewPos, &data.viewPos, SHADER_UNIFORM_VEC3);
  }
  if (locs.shininess != -1) {
    SetShaderValue(shader, locs.shininess, &data.shininess,
                   SHADER_UNIFORM_FLOAT);
  }
  if (locs.specStrength != -1) {
    SetShaderValue(shader, locs.specStrength, &data.specularStrength,
                   SHADER_UNIFORM_FLOAT);
  }
  if (uploadShadowMapResolution && locs.shadowMapResolution != -1) {
    SetShaderValue(shader, locs.shadowMapResolution, &shadowMapResolution,
                   SHADER_UNIFORM_INT);
  }
  if (locs.shadowMap != -1 && shadowMapDepthId > 0) {
    int shadowSlot = 10;
    rlActiveTextureSlot(shadowSlot);
    rlEnableTexture(shadowMapDepthId);
    rlActiveTextureSlot(0);
    SetShaderValue(shader, locs.shadowMap, &shadowSlot, SHADER_UNIFORM_INT);
  }
  if (locs.fogDensity != -1) {
    SetShaderValue(shader, locs.fogDensity, &data.fogDensity,
                   SHADER_UNIFORM_FLOAT);
  }
  if (locs.fogColor != -1) {
    SetShaderValue(shader, locs.fogColor, &data.fogColor, SHADER_UNIFORM_VEC3);
  }
  if (locs.lightCount != -1) {
    SetShaderValue(shader, locs.lightCount, &data.lightCount,
                   SHADER_UNIFORM_INT);
  }

  for (int i = 0; i < data.lightCount && i < 16; i++) {
    if (locs.lights[i].type != -1) {
      SetShaderValue(shader, locs.lights[i].type, &data.lights[i].type,
                     SHADER_UNIFORM_INT);
    }
    if (locs.lights[i].position != -1) {
      SetShaderValue(shader, locs.lights[i].position, &data.lights[i].position,
                     SHADER_UNIFORM_VEC3);
    }
    if (locs.lights[i].direction != -1) {
      SetShaderValue(shader, locs.lights[i].direction,
                     &data.lights[i].direction, SHADER_UNIFORM_VEC3);
    }
    if (locs.lights[i].color != -1) {
      SetShaderValue(shader, locs.lights[i].color, &data.lights[i].color,
                     SHADER_UNIFORM_VEC3);
    }
    if (locs.lights[i].intensity != -1) {
      SetShaderValue(shader, locs.lights[i].intensity,
                     &data.lights[i].intensity, SHADER_UNIFORM_FLOAT);
    }
    if (locs.lights[i].radius != -1) {
      SetShaderValue(shader, locs.lights[i].radius, &data.lights[i].radius,
                     SHADER_UNIFORM_FLOAT);
    }
    if (locs.lights[i].innerCutoff != -1) {
      SetShaderValue(shader, locs.lights[i].innerCutoff,
                     &data.lights[i].innerCutoff, SHADER_UNIFORM_FLOAT);
    }
    if (locs.lights[i].outerCutoff != -1) {
      SetShaderValue(shader, locs.lights[i].outerCutoff,
                     &data.lights[i].outerCutoff, SHADER_UNIFORM_FLOAT);
    }
  }
}

void Renderer::SetEnvironmentLighting(Vector3 sunColor, Vector3 skyColor,
                                      Vector3 equatorColor,
                                      Vector3 groundColor) {
  SetEnvironmentLighting(sunColor, skyColor, equatorColor, groundColor,
                         equatorColor, false);
}

void Renderer::SetEnvironmentLighting(Vector3 sunColor, Vector3 skyColor,
                                      Vector3 equatorColor,
                                      Vector3 groundColor, Vector3 horizonColor,
                                      bool isNight) {
  m_envSunColor = sunColor;
  m_envSkyColor = skyColor;
  m_envEquatorColor = equatorColor;
  m_envGroundColor = groundColor;
  m_envHorizonColor = horizonColor;
  m_envIsNight = isNight;
}

void Renderer::SetSkyFogDensity(float fogDensity) {
  m_envSkyFogDensity = fogDensity;
}

void Renderer::GatherLightingData(GameObjectManager &scene, Vector3 lightDir,
                                  Matrix lightVP, Vector3 viewPos,
                                  float shininess, float specularStrength,
                                  FrameLightingData &outData) {
  outData.sunDir = lightDir;
  outData.sunColor = m_envSunColor;
  outData.skyColor = m_envSkyColor;
  outData.equatorColor = m_envEquatorColor;
  outData.groundColor = m_envGroundColor;
  outData.lightViewProj = lightVP;
  outData.viewPos = viewPos;
  outData.shininess = shininess;
  outData.specularStrength = specularStrength;

  outData.fogDensity = Fog.density;
  outData.fogColor = Fog.color;

  const auto gatherStart = Profiler::Clock::now();

  m_lightingStats = LightingFrameStats{};
  m_lightingStats.maxSupportedLights = kMaxGatheredLights;
  m_lightingStats.shadowMapResolution = m_shadowMapResolution;

  int count = 0;
  float time = (float)GetTime();

  for (const auto &obj : scene.GetGameObjects()) {
    if (!obj)
      continue;
    auto lightComp = obj->GetComponent<LightComponent>();
    if (!lightComp)
      continue;

    m_lightingStats.lightComponentCount++;

    for (const auto &light : lightComp->lights) {
      m_lightingStats.totalLightSources++;
      if (light.type == LightType::SPOT) {
        m_lightingStats.spotLightSources++;
      } else {
        m_lightingStats.pointLightSources++;
      }

      if (!light.enabled) {
        m_lightingStats.disabledLightSources++;
        continue;
      }

      m_lightingStats.enabledLightSources++;
      if (count >= kMaxGatheredLights) {
        m_lightingStats.skippedOverLimitLights++;
        continue;
      }

      outData.lights[count].type = (int)light.type;
      outData.lights[count].position = light.GetWorldPosition(obj.get());
      outData.lights[count].direction = light.GetWorldDirection(obj.get());
      outData.lights[count].color = light.color;
      outData.lights[count].intensity = light.GetCurrentIntensity(time);
      outData.lights[count].radius = light.radius;
      outData.lights[count].innerCutoff = light.innerCutoff;
      outData.lights[count].outerCutoff = light.outerCutoff;

      count++;
    }
  }
  outData.lightCount = count;
  m_lightingStats.gatheredLights = count;
  m_lightingStats.gatherCpuMs = std::chrono::duration<double, std::milli>(
                                    Profiler::Clock::now() - gatherStart)
                                    .count();

  if (Profiler::Get().IsEnabled()) {
    Profiler::Get().RecordLightingGather(
        m_lightingStats.gatherCpuMs, m_lightingStats.totalLightSources,
        m_lightingStats.enabledLightSources, m_lightingStats.gatheredLights,
        m_lightingStats.skippedOverLimitLights);
  }
}

void Renderer::ApplySharedLightingToShader(Shader shader,
                                           const FrameLightingData &data) {
  if (shader.id == 0)
    return;

  if (shader.id == m_defaultLitShader.id && s_defaultLitLocs.lightDir != -1) {
    ApplyLightingWithLocations(shader, s_defaultLitLocs, data,
                               m_shadowMap.depth.id, m_shadowMapResolution,
                               false);
    return;
  }

  if (shader.id == m_vegetationShader.id && s_vegetationLitLocs.lightDir != -1) {
    ApplyLightingWithLocations(shader, s_vegetationLitLocs, data,
                               m_shadowMap.depth.id, m_shadowMapResolution,
                               true);
    return;
  }

  auto it = s_specializedLocsCache.find(shader.id);
  if (it == s_specializedLocsCache.end()) {
    LightingLocations cached;
    CacheLightingLocations(shader, cached);
    it = s_specializedLocsCache.emplace(shader.id, cached).first;
  }

  ApplyLightingWithLocations(shader, it->second, data, m_shadowMap.depth.id,
                             m_shadowMapResolution);
}

static Matrix ComputeModelWorldTransform(const Model &model,
                                         const GameObject *owner) {
  Vector3 axis;
  float angle;
  QuaternionToAxisAngle(owner->rotation, &axis, &angle);

  Matrix matScale = MatrixScale(owner->scale.x, owner->scale.y, owner->scale.z);
  Matrix matRotation = MatrixRotate(axis, (angle * RAD2DEG) * DEG2RAD);
  Matrix matTranslation =
      MatrixTranslate(owner->position.x, owner->position.y, owner->position.z);
  Matrix matTransform =
      MatrixMultiply(MatrixMultiply(matScale, matRotation), matTranslation);
  return MatrixMultiply(model.transform, matTransform);
}

static bool IsValidOwnedShader(const Shader &shader) {
  return shader.id > 0 && shader.id != rlGetShaderIdDefault() &&
         shader.locs != nullptr;
}

static Shader LoadShaderFromAssets(AssetPacking::AssetLoader &assetLoader,
                                    const char *vsAssetPath,
                                    const char *fsAssetPath,
                                    const char *shaderLabel, bool required) {
  const int logLevel = required ? LOG_ERROR : LOG_WARNING;

  std::vector<char> vsData;
  if (vsAssetPath != nullptr) {
    vsData = assetLoader.getAssetData(vsAssetPath);
    if (vsData.empty()) {
      TRACELOG(logLevel, "RENDERER: Missing vertex shader '%s' for %s",
               vsAssetPath, shaderLabel);
      return {0};
    }
    vsData.push_back('\0');
  }

  std::vector<char> fsData;
  if (fsAssetPath != nullptr) {
    fsData = assetLoader.getAssetData(fsAssetPath);
    if (fsData.empty()) {
      TRACELOG(logLevel, "RENDERER: Missing fragment shader '%s' for %s",
               fsAssetPath, shaderLabel);
      return {0};
    }
    fsData.push_back('\0');
  }

  Shader shader = LoadShaderFromMemory(vsAssetPath ? vsData.data() : nullptr,
                                       fsAssetPath ? fsData.data() : nullptr);
  if (!IsValidOwnedShader(shader)) {
    TRACELOG(logLevel, "RENDERER: Failed to load/compile %s shader (%s, %s)",
             shaderLabel, vsAssetPath ? vsAssetPath : "<default>",
             fsAssetPath ? fsAssetPath : "<none>");
    if (shader.id > 0 && shader.id != rlGetShaderIdDefault()) {
      UnloadShader(shader);
    }
    return {0};
  }

  return shader;
}

void Renderer::DrawDrawableWithShader(DrawableComponent *drawable,
                                      Shader shader) {
  if (!drawable || shader.id == 0 || shader.locs == nullptr)
    return;

  GameObject *owner = drawable->GetOwner();
  if (!owner)
    return;

  const Model &model = drawable->GetModel();
  if (model.meshCount <= 0 || !model.meshes || !model.materials)
    return;

  Matrix worldTransform = ComputeModelWorldTransform(model, owner);

  for (int i = 0; i < model.meshCount; ++i) {
    int matIdx = model.meshMaterial ? model.meshMaterial[i] : 0;
    Material tempMat = model.materials[matIdx];
    tempMat.shader = shader;
    DrawMesh(model.meshes[i], tempMat, worldTransform);
  }
}

void Renderer::DrawDrawableWithPolicy(
    DrawableComponent *drawable, const FrameLightingData &lightingData,
    std::vector<unsigned int> &appliedShaders) {
  if (!drawable)
    return;

  GameObject *owner = drawable->GetOwner();
  if (!owner)
    return;

  const Model &model = drawable->GetModel();
  if (model.meshCount <= 0 || !model.meshes || !model.materials)
    return;

  Matrix worldTransform = ComputeModelWorldTransform(model, owner);

  const ShadingPolicy policy = drawable->GetShadingPolicy();

  for (int i = 0; i < model.meshCount; ++i) {
    int matIdx = model.meshMaterial ? model.meshMaterial[i] : 0;
    Material tempMat = model.materials[matIdx];

    if (policy == ShadingPolicy::DEFAULT_LIT) {
      if (!IsValidOwnedShader(m_defaultLitShader))
        continue;
      tempMat.shader = m_defaultLitShader;
    } else if (policy == ShadingPolicy::UNLIT) {
      if (!IsValidOwnedShader(m_unlitShader))
        continue;
      tempMat.shader = m_unlitShader;
    } else if (policy == ShadingPolicy::SPECIALIZED) {
      if (tempMat.shader.id == 0 || tempMat.shader.locs == nullptr)
        continue;
      if (tempMat.shader.id != m_defaultLitShader.id &&
          tempMat.shader.id != m_unlitShader.id &&
          std::find(appliedShaders.begin(), appliedShaders.end(),
                    tempMat.shader.id) == appliedShaders.end()) {
        ApplySharedLightingToShader(tempMat.shader, lightingData);
        appliedShaders.push_back(tempMat.shader.id);
      }
    }

    if (tempMat.shader.id == 0 || tempMat.shader.locs == nullptr)
      continue;

    DrawMesh(model.meshes[i], tempMat, worldTransform);
  }
}

static bool IsValidColorRenderTarget(const RenderTexture2D &target) {
  return target.id > 0 && target.texture.id > 0 && target.texture.width > 0 &&
         target.texture.height > 0 && target.depth.id > 0;
}

static bool IsValidDepthRenderTarget(const RenderTexture2D &target) {
  return target.id > 0 && target.depth.id > 0 && target.depth.width > 0 &&
         target.depth.height > 0;
}

static void UnloadRenderTargetSafe(RenderTexture2D &target) {
  if (target.id > 0) {
    // UnloadRenderTexture deletes target.texture.id (if > 0), queries & deletes
    // any attached GL_DEPTH_ATTACHMENT (texture or renderbuffer), and deletes
    // target.id.
    UnloadRenderTexture(target);
  } else if (target.texture.id > 0) {
    rlUnloadTexture(target.texture.id);
  }
  target = {0};
}

static RenderTexture2D LoadValidatedColorRenderTexture(int width, int height,
                                                       const char *label) {
  if (width <= 0 || height <= 0) {
    TRACELOG(LOG_ERROR, "FBO: Invalid dimensions (%dx%d) for %s", width, height,
             label);
    return {0};
  }

  RenderTexture2D target = LoadRenderTexture(width, height);
  if (target.id == 0 || !IsTextureValid(target.texture) ||
      target.depth.id == 0 || !rlFramebufferComplete(target.id)) {
    TRACELOG(LOG_ERROR,
             "FBO: %s [ID %u] (%dx%d) failed allocation or completeness check",
             label, target.id, width, height);
    UnloadRenderTargetSafe(target);
    return {0};
  }

  return target;
}

RenderTexture2D LoadDepthRenderTexture(int width, int height) {
  if (width <= 0 || height <= 0) {
    TRACELOG(LOG_ERROR, "FBO: Invalid dimensions (%dx%d) for Main Target",
             width, height);
    return {0};
  }

  RenderTexture2D target = {0};
  target.id = rlLoadFramebuffer();
  if (target.id == 0) {
    TRACELOG(LOG_ERROR,
             "FBO: Failed to create framebuffer object for Main Target");
    return {0};
  }

  rlEnableFramebuffer(target.id);

  // 1. Color Texture
  target.texture.id =
      rlLoadTexture(0, width, height, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8, 1);
  if (target.texture.id == 0) {
    TRACELOG(LOG_ERROR,
             "FBO: Failed to allocate color texture (%dx%d) for Main Target",
             width, height);
    rlDisableFramebuffer();
    UnloadRenderTargetSafe(target);
    return {0};
  }
  target.texture.width = width;
  target.texture.height = height;
  target.texture.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
  target.texture.mipmaps = 1;
  rlFramebufferAttach(target.id, target.texture.id,
                      RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);

  // 2. Depth Texture
  target.depth.id = rlLoadTextureDepth(width, height, false);
  if (target.depth.id == 0) {
    TRACELOG(LOG_ERROR,
             "FBO: Failed to allocate depth texture (%dx%d) for Main Target",
             width, height);
    rlDisableFramebuffer();
    UnloadRenderTargetSafe(target);
    return {0};
  }
  target.depth.width = width;
  target.depth.height = height;
  target.depth.format = 19; // DEPTH_COMPONENT_24
  target.depth.mipmaps = 1;
  rlFramebufferAttach(target.id, target.depth.id, RL_ATTACHMENT_DEPTH,
                      RL_ATTACHMENT_TEXTURE2D, 0);

  if (!rlFramebufferComplete(target.id)) {
    TRACELOG(LOG_ERROR,
             "FBO: Main Target [ID %u] (%dx%d) failed completeness check",
             target.id, width, height);
    rlDisableFramebuffer();
    UnloadRenderTargetSafe(target);
    return {0};
  }

  TRACELOG(LOG_INFO, "FBO: Main Target created with readable Depth Texture");
  rlDisableFramebuffer();
  return target;
}

Renderer::Renderer(int screenWidth, int screenHeight,
                   AssetPacking::AssetLoader &assetLoader) {
  m_shadowShader =
      LoadShaderFromAssets(assetLoader, "glsl330/shadowmap.vs",
                           "glsl330/shadowmap.fs", "m_shadowShader", true);

  m_reflectionTarget = LoadValidatedColorRenderTexture(
      screenWidth, screenHeight, "Reflection Target");

  if (IsValidOwnedShader(m_shadowShader)) {
    m_shadowShader.locs[SHADER_LOC_VECTOR_VIEW] =
        GetShaderLocation(m_shadowShader, "viewPos");

    // Non-owning alias: m_shadowShader owns the underlying GPU shader program
    m_defaultLitShader = m_shadowShader;
    CacheLightingLocations(m_defaultLitShader, s_defaultLitLocs);

    int shadowMapResolution = m_shadowMapResolution;
    SetShaderValue(m_shadowShader,
                   GetShaderLocation(m_shadowShader, "shadowMapResolution"),
                   &shadowMapResolution, SHADER_UNIFORM_INT);
    int zeroWind = 0;
    if (int loc = GetShaderLocation(m_shadowShader, "u_windEnabled");
        loc != -1) {
      SetShaderValue(m_shadowShader, loc, &zeroWind, SHADER_UNIFORM_INT);
    }
  } else {
    m_defaultLitShader = {0};
    s_defaultLitLocs = {};
  }

  m_unlitShader =
      LoadShaderFromAssets(assetLoader, "glsl330/base.vs", "glsl330/base.fs",
                           "m_unlitShader", false);

  m_shadowDepthShader = LoadShaderFromAssets(
      assetLoader, "glsl330/shadow_depth.vs", "glsl330/shadow_depth.fs",
      "m_shadowDepthShader", false);
  if (IsValidOwnedShader(m_shadowDepthShader)) {
    int zeroWind = 0;
    if (int loc = GetShaderLocation(m_shadowDepthShader, "u_windEnabled");
        loc != -1) {
      SetShaderValue(m_shadowDepthShader, loc, &zeroWind, SHADER_UNIFORM_INT);
    }
  }

  m_vegetationShader = LoadShaderFromAssets(
      assetLoader, "glsl330/shadowmap.vs", "glsl330/shadowmap.fs",
      "m_vegetationShader", false);
  if (IsValidOwnedShader(m_vegetationShader)) {
    m_vegetationShader.locs[SHADER_LOC_VECTOR_VIEW] =
        GetShaderLocation(m_vegetationShader, "viewPos");
    CacheLightingLocations(m_vegetationShader, s_vegetationLitLocs);
    CacheWindLocations(m_vegetationShader, s_vegWindLocs);
    int shadowMapResolution = m_shadowMapResolution;
    if (s_vegetationLitLocs.shadowMapResolution != -1) {
      SetShaderValue(m_vegetationShader,
                     s_vegetationLitLocs.shadowMapResolution,
                     &shadowMapResolution, SHADER_UNIFORM_INT);
    }
  } else {
    s_vegetationLitLocs = {};
    s_vegWindLocs = {};
  }

  m_vegetationDepthShader = LoadShaderFromAssets(
      assetLoader, "glsl330/shadow_depth.vs", "glsl330/shadow_depth.fs",
      "m_vegetationDepthShader", false);
  if (IsValidOwnedShader(m_vegetationDepthShader)) {
    CacheWindLocations(m_vegetationDepthShader, s_vegDepthWindLocs);
  } else {
    s_vegDepthWindLocs = {};
  }

  m_fogShader = LoadShaderFromAssets(
      assetLoader, nullptr, "glsl330/volumetric_fog.fs", "m_fogShader", false);
  if (IsValidOwnedShader(m_fogShader)) {
    CacheFogLocations(m_fogShader, s_fogLocs);
  } else {
    s_fogLocs = {};
  }

  m_cloudShader =
      LoadShaderFromAssets(assetLoader, nullptr, "glsl330/volumetric_clouds.fs",
                           "m_cloudShader", false);
  if (IsValidOwnedShader(m_cloudShader)) {
    CacheCloudLocations(m_cloudShader, s_cloudLocs);
  } else {
    s_cloudLocs = {};
  }

  m_cloudTarget = LoadValidatedColorRenderTexture(
      std::max(1, screenWidth / 4), std::max(1, screenHeight / 4),
      "Volumetric Cloud Target");
  if (IsValidColorRenderTarget(m_cloudTarget)) {
    SetTextureFilter(m_cloudTarget.texture,
                     TEXTURE_FILTER_BILINEAR); // Smooth upscale
  }

  m_shadowMap = LoadShadowmapRenderTexture(m_shadowMapResolution,
                                           m_shadowMapResolution);

  Image noiseImage = GenImageWhiteNoise(64, 64);
  m_noiseTexture = LoadTextureFromImage(noiseImage);
  UnloadImage(noiseImage);
  if (m_noiseTexture.id > 0) {
    SetTextureWrap(m_noiseTexture, TEXTURE_WRAP_REPEAT);
  } else {
    TRACELOG(LOG_WARNING, "RENDERER: Failed to create procedural noise texture");
  }

  m_skyShader = LoadShaderFromAssets(assetLoader, nullptr, "sky/sky.fs",
                                     "m_skyShader", true);
  if (IsValidOwnedShader(m_skyShader)) {
    CacheSkyLocations(m_skyShader, s_skyLocs);
  } else {
    s_skyLocs = {};
  }

  m_target = LoadDepthRenderTexture(screenWidth, screenHeight);
  m_fogTarget =
      LoadValidatedColorRenderTexture(screenWidth, screenHeight, "Fog Target");
}

Renderer::~Renderer() {
  Shader *ownedShaders[] = {&m_shadowShader,          &m_unlitShader,
                            &m_shadowDepthShader,     &m_vegetationShader,
                            &m_vegetationDepthShader, &m_fogShader,
                            &m_cloudShader,           &m_skyShader};
  unsigned int unloadedIds[8] = {0};
  int unloadedCount = 0;

  for (Shader *shaderPtr : ownedShaders) {
    if (IsValidOwnedShader(*shaderPtr)) {
      const unsigned int id = shaderPtr->id;
      bool alreadyUnloaded = false;
      for (int j = 0; j < unloadedCount; j++) {
        if (unloadedIds[j] == id) {
          alreadyUnloaded = true;
          break;
        }
      }
      if (!alreadyUnloaded) {
        UnloadShader(*shaderPtr);
        unloadedIds[unloadedCount++] = id;
      }
    }
    *shaderPtr = {0};
  }
  // m_defaultLitShader is a non-owning alias to m_shadowShader
  m_defaultLitShader = {0};

  s_defaultLitLocs = {};
  s_vegetationLitLocs = {};
  s_vegWindLocs = {};
  s_vegDepthWindLocs = {};
  s_skyLocs = {};
  s_cloudLocs = {};
  s_fogLocs = {};
  s_specializedLocsCache.clear();
  m_postProLocsCache.clear();
  m_appliedSpecializedShaders.clear();

  UnloadRenderTargetSafe(m_shadowMap);
  if (m_noiseTexture.id > 0) {
    UnloadTexture(m_noiseTexture);
    m_noiseTexture = {0};
  }
  UnloadRenderTargetSafe(m_target);
  UnloadRenderTargetSafe(m_reflectionTarget);
  UnloadRenderTargetSafe(m_cloudTarget);
  UnloadRenderTargetSafe(m_fogTarget);
  UnloadRenderTargetSafe(m_previewTarget);

  if (IsValidOwnedShader(m_depthVisShader)) {
    UnloadShader(m_depthVisShader);
    m_depthVisShader = {0};
  }
  if (IsValidOwnedShader(m_normalVisShader)) {
    UnloadShader(m_normalVisShader);
    m_normalVisShader = {0};
  }
}

void Renderer::ResetDebugModes() {
  WireframeMode = false;
  ShowBoundingBoxes = false;
  DebugView = DebugViewMode::None;
  FogManualOverride = false;
}

Shader &Renderer::GetVegetationShader() {
  return IsValidOwnedShader(m_vegetationShader) ? m_vegetationShader
                                                : m_defaultLitShader;
}

Shader &Renderer::GetVegetationShadowDepthShader() {
  return IsValidOwnedShader(m_vegetationDepthShader) ? m_vegetationDepthShader
                                                     : m_shadowDepthShader;
}

bool Renderer::IsVegetationShaderLoaded() const {
  return IsValidOwnedShader(m_vegetationShader);
}

void Renderer::SetWindUniformData(const WindUniformData &data) {
  m_windData = data;
}

void Renderer::BeginVegetationCategory(VegetationWindCategory category,
                                       bool inShadowPass, float customHeight,
                                       bool hasVertexColorMask) {
  Shader &targetShader =
      inShadowPass ? m_vegetationDepthShader : m_vegetationShader;
  if (!IsValidOwnedShader(targetShader)) {
    return;
  }
  const WindShaderLocations &locs =
      inShadowPass ? s_vegDepthWindLocs : s_vegWindLocs;

  const int catIdx = static_cast<int>(category);
  const int maskVal =
      (hasVertexColorMask && VegetationWind.useVertexMaskWhenAvailable) ? 1 : 0;

  int &cachedCat =
      inShadowPass ? m_cachedVegCategoryDepth : m_cachedVegCategoryMain;
  int &cachedMask = inShadowPass ? m_cachedVegMaskDepth : m_cachedVegMaskMain;

  if (category != VegetationWindCategory::Custom && cachedCat == catIdx &&
      cachedMask == maskVal) {
    return;
  }

  float refH = VegetationWind.treeRefHeight;
  float bend = VegetationWind.treeBend;
  float flutter = VegetationWind.treeFlutter;
  float grassFlag = 0.0f;

  switch (category) {
  case VegetationWindCategory::Bush:
    refH = VegetationWind.bushRefHeight;
    bend = VegetationWind.bushBend;
    flutter = VegetationWind.bushFlutter;
    grassFlag = 0.0f;
    break;
  case VegetationWindCategory::Grass:
    refH = VegetationWind.grassRefHeight;
    bend = VegetationWind.grassBend;
    flutter = VegetationWind.grassFlutter;
    grassFlag = 1.0f;
    break;
  case VegetationWindCategory::Custom:
    refH = (customHeight > 0.25f) ? customHeight : VegetationWind.treeRefHeight;
    bend = VegetationWind.treeBend;
    flutter = VegetationWind.treeFlutter;
    grassFlag = (refH <= 4.5f) ? 1.0f : 0.0f;
    break;
  case VegetationWindCategory::Tree:
  default:
    break;
  }

  const float profileVec[4] = {
      refH, bend * VegetationWind.globalBendMultiplier,
      flutter * VegetationWind.globalFlutterMultiplier, grassFlag};

  if (locs.u_windProfile != -1) {
    SetShaderValue(targetShader, locs.u_windProfile, profileVec,
                   SHADER_UNIFORM_VEC4);
  }
  if (locs.u_windUseVertexMask != -1 && cachedMask != maskVal) {
    SetShaderValue(targetShader, locs.u_windUseVertexMask, &maskVal,
                   SHADER_UNIFORM_INT);
  }

  cachedCat = catIdx;
  cachedMask = maskVal;
}

void Renderer::RecordVegetationDraw(uint64_t triangleCount) {
  m_vegDrawCallsFrame++;
  m_vegTrianglesFrame += triangleCount;
}

void Renderer::AdvanceCloudDrift(float deltaTime) {
  const float dt = std::clamp(deltaTime, 0.0f, 0.25f);
  Vector2 dir = Clouds.followWorldWind ? m_windData.directionXZ
                                       : Clouds.manualDirectionXZ;
  const float lenSq = dir.x * dir.x + dir.y * dir.y;
  if (lenSq > 1.0e-6f) {
    const float invLen = 1.0f / sqrtf(lenSq);
    dir.x *= invLen;
    dir.y *= invLen;
  } else {
    dir = {0.894f, 0.447f};
  }

  float windSpeedMult = Clouds.followWorldWind
                            ? (m_windData.enabled
                                   ? std::max(0.0f, m_windData.speed * 0.025f)
                                   : 0.0f)
                            : 0.039f;
  const float speed = windSpeedMult * Clouds.speedMultiplier;
  m_cloudDriftOffset.x += dir.x * speed * dt;
  m_cloudDriftOffset.y += dir.y * speed * dt;
  if (fabsf(m_cloudDriftOffset.x) > 10000.0f) {
    m_cloudDriftOffset.x = fmodf(m_cloudDriftOffset.x, 1000.0f);
  }
  if (fabsf(m_cloudDriftOffset.y) > 10000.0f) {
    m_cloudDriftOffset.y = fmodf(m_cloudDriftOffset.y, 1000.0f);
  }
}

bool Renderer::SetCloudQualityDivisor(int divisor) {
  if (divisor != 2 && divisor != 4 && divisor != 8) {
    return false;
  }
  Clouds.resolutionDivisor = divisor;
  const int safeW = std::max(1, GetScreenWidth());
  const int safeH = std::max(1, GetScreenHeight());
  const int cloudW = std::max(1, safeW / divisor);
  const int cloudH = std::max(1, safeH / divisor);

  if (IsValidColorRenderTarget(m_cloudTarget) &&
      m_cloudTarget.texture.width == cloudW &&
      m_cloudTarget.texture.height == cloudH) {
    return true;
  }

  RenderTexture2D newCloudTarget = LoadValidatedColorRenderTexture(
      cloudW, cloudH, "Volumetric Cloud Target (quality change)");
  if (!IsValidColorRenderTarget(newCloudTarget)) {
    return false;
  }
  SetTextureFilter(newCloudTarget.texture, TEXTURE_FILTER_BILINEAR);
  UnloadRenderTargetSafe(m_cloudTarget);
  m_cloudTarget = newCloudTarget;
  return true;
}

void Renderer::ResetFogDefaults() { Fog = FogSettings{}; }

bool Renderer::SetShadowMapResolution(int resolution) {
  if (resolution != 512 && resolution != 1024 && resolution != 2048 &&
      resolution != 4096) {
    return false;
  }
  if (resolution == m_shadowMapResolution &&
      IsValidDepthRenderTarget(m_shadowMap)) {
    return true;
  }

  RenderTexture2D newShadowMap =
      LoadShadowmapRenderTexture(resolution, resolution);
  if (!IsValidDepthRenderTarget(newShadowMap)) {
    return false;
  }

  UnloadRenderTargetSafe(m_shadowMap);
  m_shadowMap = newShadowMap;
  m_shadowMapResolution = resolution;
  m_lightingStats.shadowMapResolution = resolution;
  m_shadowMapNeedsClear = false;
  m_shadowRenderedThisFrame = false;

  if (IsValidOwnedShader(m_shadowShader) &&
      s_defaultLitLocs.shadowMapResolution != -1) {
    SetShaderValue(m_shadowShader, s_defaultLitLocs.shadowMapResolution,
                   &m_shadowMapResolution, SHADER_UNIFORM_INT);
  }
  return true;
}

void Renderer::EnsureDebugResources() {
  if (!m_debugShadersAttempted) {
    m_debugShadersAttempted = true;

    static const char *kDepthVisFS = R"GLSL(
#version 330 core
in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;
uniform int u_isPerspective;
uniform float u_nearPlane;
uniform float u_farPlane;
uniform float u_contrast;
void main() {
    float d = texture(texture0, fragTexCoord).r;
    float vis = 0.0;
    if (u_isPerspective != 0) {
        float z = d * 2.0 - 1.0;
        float linearZ = (2.0 * u_nearPlane * u_farPlane) /
                        max(u_farPlane + u_nearPlane - z * (u_farPlane - u_nearPlane), 0.0001);
        float normZ = clamp((linearZ - u_nearPlane) / max(u_farPlane - u_nearPlane, 0.001), 0.0, 1.0);
        vis = pow(1.0 - normZ, max(u_contrast, 0.1));
    } else {
        vis = pow(clamp(d, 0.0, 1.0), max(u_contrast, 0.1));
    }
    finalColor = vec4(vec3(vis), 1.0);
}
)GLSL";

    static const char *kNormalVisFS = R"GLSL(
#version 330 core
out vec4 finalColor;
uniform vec2 iResolution;
uniform vec3 u_cameraForward;
uniform vec3 u_cameraUp;
uniform vec3 u_cameraRight;
uniform float u_cameraFovY;
uniform float u_nearPlane;
uniform float u_farPlane;
uniform sampler2D depthTexture;

float linearizeDepth(float d) {
    float z = d * 2.0 - 1.0;
    return (2.0 * u_nearPlane * u_farPlane) /
           max(u_farPlane + u_nearPlane - z * (u_farPlane - u_nearPlane), 0.0001);
}

vec3 reconstructViewPos(vec2 uv, float rawDepth) {
    vec2 ndc = uv * 2.0 - 1.0;
    float aspect = iResolution.x / max(iResolution.y, 1.0);
    float tanHalfFov = tan(u_cameraFovY * 0.5);
    float linZ = linearizeDepth(rawDepth);
    return vec3(ndc.x * aspect * tanHalfFov * linZ, ndc.y * tanHalfFov * linZ, linZ);
}

void main() {
    vec2 uv = gl_FragCoord.xy / max(iResolution, vec2(1.0));
    float rawDepth = texture(depthTexture, uv).r;
    if (rawDepth >= 0.99999) {
        finalColor = vec4(0.05, 0.05, 0.07, 1.0);
        return;
    }
    vec2 texel = 1.0 / max(iResolution, vec2(1.0));
    float dX = texture(depthTexture, clamp(uv + vec2(texel.x, 0.0), 0.0, 1.0)).r;
    float dY = texture(depthTexture, clamp(uv + vec2(0.0, texel.y), 0.0, 1.0)).r;
    vec3 p0 = reconstructViewPos(uv, rawDepth);
    vec3 px = reconstructViewPos(uv + vec2(texel.x, 0.0), (dX < 0.99999) ? dX : rawDepth);
    vec3 py = reconstructViewPos(uv + vec2(0.0, texel.y), (dY < 0.99999) ? dY : rawDepth);
    vec3 viewNormal = normalize(cross(px - p0, py - p0));
    vec3 worldNormal = normalize(
        u_cameraRight * viewNormal.x +
        u_cameraUp * viewNormal.y -
        u_cameraForward * viewNormal.z);
    finalColor = vec4(worldNormal * 0.5 + 0.5, 1.0);
}
)GLSL";

    m_depthVisShader = LoadShaderFromMemory(nullptr, kDepthVisFS);
    if (IsValidOwnedShader(m_depthVisShader)) {
      m_depthVisLocs.isPerspective =
          GetShaderLocation(m_depthVisShader, "u_isPerspective");
      m_depthVisLocs.nearPlane =
          GetShaderLocation(m_depthVisShader, "u_nearPlane");
      m_depthVisLocs.farPlane =
          GetShaderLocation(m_depthVisShader, "u_farPlane");
      m_depthVisLocs.contrast =
          GetShaderLocation(m_depthVisShader, "u_contrast");
    } else {
      m_depthVisShader = {0};
    }

    m_normalVisShader = LoadShaderFromMemory(nullptr, kNormalVisFS);
    if (IsValidOwnedShader(m_normalVisShader)) {
      m_normalVisLocs.iResolution =
          GetShaderLocation(m_normalVisShader, "iResolution");
      m_normalVisLocs.u_cameraForward =
          GetShaderLocation(m_normalVisShader, "u_cameraForward");
      m_normalVisLocs.u_cameraUp =
          GetShaderLocation(m_normalVisShader, "u_cameraUp");
      m_normalVisLocs.u_cameraRight =
          GetShaderLocation(m_normalVisShader, "u_cameraRight");
      m_normalVisLocs.u_cameraFovY =
          GetShaderLocation(m_normalVisShader, "u_cameraFovY");
      m_normalVisLocs.u_nearPlane =
          GetShaderLocation(m_normalVisShader, "u_nearPlane");
      m_normalVisLocs.u_farPlane =
          GetShaderLocation(m_normalVisShader, "u_farPlane");
      m_normalVisLocs.depthTexture =
          GetShaderLocation(m_normalVisShader, "depthTexture");
    } else {
      m_normalVisShader = {0};
    }
  }

  if (m_previewTarget.id == 0) {
    m_previewTarget =
        LoadValidatedColorRenderTexture(320, 180, "Inspector Depth Preview");
  }
}

void Renderer::DrawSceneBoundingBoxes(GameObjectManager &scene) {
  for (const auto &obj : scene.GetGameObjects()) {
    if (!obj)
      continue;
    if (auto drawable = obj->GetComponent<DrawableComponent>()) {
      const Model &model = drawable->GetModel();
      if (model.meshCount > 0 && model.meshes != nullptr) {
        BoundingBox localBox = drawable->GetLocalBoundingBox();
        Matrix world = ComputeModelWorldTransform(model, obj.get());
        Vector3 corners[8] = {
            {localBox.min.x, localBox.min.y, localBox.min.z},
            {localBox.max.x, localBox.min.y, localBox.min.z},
            {localBox.min.x, localBox.max.y, localBox.min.z},
            {localBox.max.x, localBox.max.y, localBox.min.z},
            {localBox.min.x, localBox.min.y, localBox.max.z},
            {localBox.max.x, localBox.min.y, localBox.max.z},
            {localBox.min.x, localBox.max.y, localBox.max.z},
            {localBox.max.x, localBox.max.y, localBox.max.z},
        };
        Vector3 wMin = {FLT_MAX, FLT_MAX, FLT_MAX};
        Vector3 wMax = {-FLT_MAX, -FLT_MAX, -FLT_MAX};
        for (const Vector3 &c : corners) {
          Vector3 wc = Vector3Transform(c, world);
          wMin.x = std::min(wMin.x, wc.x);
          wMin.y = std::min(wMin.y, wc.y);
          wMin.z = std::min(wMin.z, wc.z);
          wMax.x = std::max(wMax.x, wc.x);
          wMax.y = std::max(wMax.y, wc.y);
          wMax.z = std::max(wMax.z, wc.z);
        }
        DrawBoundingBox(BoundingBox{wMin, wMax}, LIME);
        continue;
      }
    }
    DrawBoundingBox(obj->GetBoundingBox(), YELLOW);
  }
}

void Renderer::RenderDepthVisualization(Texture2D depthTex, bool isPerspective,
                                        int outWidth, int outHeight) {
  if (depthTex.id == 0 || outWidth <= 0 || outHeight <= 0) {
    ClearBackground(BLACK);
    return;
  }
  EnsureDebugResources();
  if (!IsValidOwnedShader(m_depthVisShader)) {
    ClearBackground(BLACK);
    return;
  }

  int perspFlag = isPerspective ? 1 : 0;
  float nearP = std::max(0.01f, DebugDepthNear);
  float farP = std::max(nearP + 0.1f, DebugDepthFar);
  float contrast = isPerspective ? 1.0f : DebugShadowContrast;

  if (m_depthVisLocs.isPerspective != -1)
    SetShaderValue(m_depthVisShader, m_depthVisLocs.isPerspective, &perspFlag,
                   SHADER_UNIFORM_INT);
  if (m_depthVisLocs.nearPlane != -1)
    SetShaderValue(m_depthVisShader, m_depthVisLocs.nearPlane, &nearP,
                   SHADER_UNIFORM_FLOAT);
  if (m_depthVisLocs.farPlane != -1)
    SetShaderValue(m_depthVisShader, m_depthVisLocs.farPlane, &farP,
                   SHADER_UNIFORM_FLOAT);
  if (m_depthVisLocs.contrast != -1)
    SetShaderValue(m_depthVisShader, m_depthVisLocs.contrast, &contrast,
                   SHADER_UNIFORM_FLOAT);

  ClearBackground(BLACK);
  BeginShaderMode(m_depthVisShader);
  DrawTexturePro(
      depthTex,
      Rectangle{0.0f, 0.0f, (float)depthTex.width, -(float)depthTex.height},
      Rectangle{0.0f, 0.0f, (float)outWidth, (float)outHeight},
      Vector2{0.0f, 0.0f}, 0.0f, WHITE);
  EndShaderMode();
}

void Renderer::RenderNormalVisualization(const Camera &camera, float nearPlane,
                                         float farPlane) {
  if (!IsValidColorRenderTarget(m_target)) {
    ClearBackground(BLACK);
    return;
  }
  EnsureDebugResources();
  if (!IsValidOwnedShader(m_normalVisShader)) {
    ClearBackground(BLACK);
    return;
  }

  float sw = (float)GetScreenWidth();
  float sh = (float)GetScreenHeight();
  float res[2] = {sw, sh};
  Vector3 camFwd =
      Vector3Normalize(Vector3Subtract(camera.target, camera.position));
  Vector3 camUp = Vector3Normalize(camera.up);
  Vector3 camRight = Vector3Normalize(Vector3CrossProduct(camFwd, camUp));
  camUp = Vector3Normalize(Vector3CrossProduct(camRight, camFwd));
  float fovYRad = camera.fovy * DEG2RAD;

  if (m_normalVisLocs.iResolution != -1)
    SetShaderValue(m_normalVisShader, m_normalVisLocs.iResolution, res,
                   SHADER_UNIFORM_VEC2);
  if (m_normalVisLocs.u_cameraForward != -1)
    SetShaderValue(m_normalVisShader, m_normalVisLocs.u_cameraForward, &camFwd,
                   SHADER_UNIFORM_VEC3);
  if (m_normalVisLocs.u_cameraUp != -1)
    SetShaderValue(m_normalVisShader, m_normalVisLocs.u_cameraUp, &camUp,
                   SHADER_UNIFORM_VEC3);
  if (m_normalVisLocs.u_cameraRight != -1)
    SetShaderValue(m_normalVisShader, m_normalVisLocs.u_cameraRight, &camRight,
                   SHADER_UNIFORM_VEC3);
  if (m_normalVisLocs.u_cameraFovY != -1)
    SetShaderValue(m_normalVisShader, m_normalVisLocs.u_cameraFovY, &fovYRad,
                   SHADER_UNIFORM_FLOAT);
  if (m_normalVisLocs.u_nearPlane != -1)
    SetShaderValue(m_normalVisShader, m_normalVisLocs.u_nearPlane, &nearPlane,
                   SHADER_UNIFORM_FLOAT);
  if (m_normalVisLocs.u_farPlane != -1)
    SetShaderValue(m_normalVisShader, m_normalVisLocs.u_farPlane, &farPlane,
                   SHADER_UNIFORM_FLOAT);

  ClearBackground(BLACK);
  BeginShaderMode(m_normalVisShader);
  if (m_normalVisLocs.depthTexture != -1) {
    SetShaderValueTexture(m_normalVisShader, m_normalVisLocs.depthTexture,
                          m_target.depth);
  }
  DrawRectangle(0, 0, (int)sw, (int)sh, WHITE);
  EndShaderMode();
}

void Renderer::RenderFullscreenColorTarget(RenderTexture2D target,
                                           bool isPremultiplied) {
  ClearBackground(BLACK);
  if (!IsValidColorRenderTarget(target)) {
    return;
  }
  if (isPremultiplied) {
    rlSetBlendFactors(RL_ONE, RL_ZERO, RL_FUNC_ADD);
    BeginBlendMode(BLEND_CUSTOM);
  }
  DrawTexturePro(
      target.texture,
      Rectangle{0.0f, 0.0f, (float)target.texture.width,
                -(float)target.texture.height},
      Rectangle{0.0f, 0.0f, (float)GetScreenWidth(), (float)GetScreenHeight()},
      Vector2{0.0f, 0.0f}, 0.0f, WHITE);
  if (isPremultiplied) {
    EndBlendMode();
  }
}

RenderTargetInspectionInfo
Renderer::GetRenderTargetInfo(RenderTargetId id) const {
  RenderTargetInspectionInfo info{};
  switch (id) {
  case RenderTargetId::MainColor:
    info.name = "Main Color";
    info.width = m_target.texture.width;
    info.height = m_target.texture.height;
    info.format = m_target.texture.format;
    info.isDepthOnly = false;
    info.allocated = IsValidColorRenderTarget(m_target);
    info.renderedThisFrame = m_mainRenderedThisFrame;
    info.textureId = info.allocated ? m_target.texture.id : 0;
    break;
  case RenderTargetId::MainDepth:
    info.name = "Main Depth";
    info.width = m_target.depth.width;
    info.height = m_target.depth.height;
    info.format = m_target.depth.format;
    info.isDepthOnly = true;
    info.allocated = (m_target.id > 0 && m_target.depth.id > 0);
    info.renderedThisFrame = m_mainRenderedThisFrame;
    info.textureId = info.allocated ? m_target.depth.id : 0;
    break;
  case RenderTargetId::ShadowMap:
    info.name = "Shadow Map";
    info.width = m_shadowMap.depth.width;
    info.height = m_shadowMap.depth.height;
    info.format = m_shadowMap.depth.format;
    info.isDepthOnly = true;
    info.allocated = IsValidDepthRenderTarget(m_shadowMap);
    info.renderedThisFrame = m_shadowRenderedThisFrame;
    info.textureId = info.allocated ? m_shadowMap.depth.id : 0;
    break;
  case RenderTargetId::PlanarReflection:
    info.name = "Planar Reflection";
    info.width = m_reflectionTarget.texture.width;
    info.height = m_reflectionTarget.texture.height;
    info.format = m_reflectionTarget.texture.format;
    info.isDepthOnly = false;
    info.allocated = IsValidColorRenderTarget(m_reflectionTarget);
    info.renderedThisFrame = m_reflectionRenderedThisFrame;
    info.textureId = info.allocated ? m_reflectionTarget.texture.id : 0;
    break;
  case RenderTargetId::VolumetricClouds:
    info.name = "Volumetric Clouds (1/4 Res)";
    info.width = m_cloudTarget.texture.width;
    info.height = m_cloudTarget.texture.height;
    info.format = m_cloudTarget.texture.format;
    info.isDepthOnly = false;
    info.allocated = IsValidColorRenderTarget(m_cloudTarget);
    info.renderedThisFrame = m_cloudRenderedThisFrame;
    info.textureId = info.allocated ? m_cloudTarget.texture.id : 0;
    break;
  case RenderTargetId::VolumetricFog:
    info.name = "Volumetric Fog";
    info.width = m_fogTarget.texture.width;
    info.height = m_fogTarget.texture.height;
    info.format = m_fogTarget.texture.format;
    info.isDepthOnly = false;
    info.allocated = IsValidColorRenderTarget(m_fogTarget);
    info.renderedThisFrame = m_fogRenderedThisFrame;
    info.textureId = info.allocated ? m_fogTarget.texture.id : 0;
    break;
  default:
    break;
  }
  return info;
}

Texture2D Renderer::GetRenderTargetPreviewTexture(RenderTargetId id) {
  const RenderTargetInspectionInfo info = GetRenderTargetInfo(id);
  if (!info.allocated) {
    return Texture2D{0};
  }

  switch (id) {
  case RenderTargetId::MainColor:
    return m_target.texture;
  case RenderTargetId::PlanarReflection:
    return m_reflectionTarget.texture;
  case RenderTargetId::VolumetricClouds:
    return m_cloudTarget.texture;
  case RenderTargetId::VolumetricFog:
    return m_fogTarget.texture;
  case RenderTargetId::MainDepth:
  case RenderTargetId::ShadowMap: {
    EnsureDebugResources();
    if (!IsValidColorRenderTarget(m_previewTarget) ||
        !IsValidOwnedShader(m_depthVisShader)) {
      return Texture2D{0};
    }
    rlDrawRenderBatchActive();
    BeginTextureMode(m_previewTarget);
    RenderDepthVisualization(
        (id == RenderTargetId::MainDepth) ? m_target.depth : m_shadowMap.depth,
        (id == RenderTargetId::MainDepth), m_previewTarget.texture.width,
        m_previewTarget.texture.height);
    rlDrawRenderBatchActive();
    EndTextureMode();
    return m_previewTarget.texture;
  }
  default:
    return Texture2D{0};
  }
}

void Renderer::Render(GameObjectManager &scene, Camera &camera,
                      PostProcessing &postProcessing, Vector3 &lightDir,
                      bool postProcessingActive, float fov, float shininess,
                      float specularStrength, float cloudCover,
                      float cloudFalloff, float lightCamOrthoSize,
                      Draw3DCallback extraDraw3D,
                      Draw3DCallback extraOpaqueDraw3D,
                      Draw3DCallback debugDraw3D) {
  camera.fovy = fov;
  lightDir = Vector3Normalize(lightDir);

  m_shadowRenderedThisFrame = false;
  m_mainRenderedThisFrame = false;
  m_reflectionRenderedThisFrame = false;
  m_cloudRenderedThisFrame = false;
  m_fogRenderedThisFrame = false;
  m_vegDrawCallsFrame = 0;
  m_vegTrianglesFrame = 0;
  m_cachedVegCategoryMain = -1;
  m_cachedVegCategoryDepth = -1;
  m_cachedVegMaskMain = -1;
  m_cachedVegMaskDepth = -1;

  if (!IsValidOwnedShader(m_shadowShader) ||
      !IsValidColorRenderTarget(m_target)) {
    static bool s_loggedInvalidCoreState = false;
    if (!s_loggedInvalidCoreState) {
      TRACELOG(LOG_ERROR,
               "RENDERER: Skipping 3D passes due to invalid core resource "
               "(m_shadowShader valid=%d, m_target valid=%d)",
               IsValidOwnedShader(m_shadowShader) ? 1 : 0,
               IsValidColorRenderTarget(m_target) ? 1 : 0);
      s_loggedInvalidCoreState = true;
    }
    BeginDrawing();
    ClearBackground(BLACK);
    return;
  }

  // Single source of truth for near/far across all 3D, cloud, and fog passes
  float nearPlane = (Fog.nearPlane > 0.001f) ? Fog.nearPlane : 0.1f;
  float farPlane = (Fog.farPlane > nearPlane + 1.0f) ? Fog.farPlane : 15000.0f;

  // Keep sky direction pointing toward the celestial body in the sky
  m_currentSkySunVector = Vector3Negate(lightDir);

  // Upload shared wind uniforms once per frame to vegetation shaders
  const float defaultTreeProfile[4] = {
      VegetationWind.treeRefHeight,
      VegetationWind.treeBend * VegetationWind.globalBendMultiplier,
      VegetationWind.treeFlutter * VegetationWind.globalFlutterMultiplier,
      0.0f};
  if (IsValidOwnedShader(m_vegetationShader)) {
    UploadWindFrameUniforms(m_vegetationShader, s_vegWindLocs, m_windData,
                            defaultTreeProfile);
  }
  if (IsValidOwnedShader(m_vegetationDepthShader)) {
    UploadWindFrameUniforms(m_vegetationDepthShader, s_vegDepthWindLocs,
                            m_windData, defaultTreeProfile);
  }

  // ── 1. SHADOW MAP PASS ───────────────────────────────────────
  constexpr float kShadowNearPlane = 1.0f;
  constexpr float kShadowFarPlane = 2001.0f;
  constexpr float kShadowPullback = 1001.0f; // Centers target at mid-depth (1000m)

  Vector3 lightForward = Vector3Normalize(lightDir);
  Vector3 upRef = (fabsf(lightForward.y) > 0.99f)
                      ? Vector3{0.0f, 0.0f, 1.0f}
                      : Vector3{0.0f, 1.0f, 0.0f};
  Vector3 lightBack = Vector3Negate(lightForward);
  Vector3 lightRight = Vector3Normalize(Vector3CrossProduct(upRef, lightBack));
  Vector3 lightUp = Vector3CrossProduct(lightBack, lightRight);

  // Snap shadow target in light-space X/Y to shadow texel increments
  Vector3 shadowTarget = camera.target;
  if (lightCamOrthoSize > 0.001f) {
    float texelWorldSize = lightCamOrthoSize / (float)m_shadowMapResolution;
    float lightSpaceX = Vector3DotProduct(shadowTarget, lightRight);
    float lightSpaceY = Vector3DotProduct(shadowTarget, lightUp);
    float lightSpaceZ = Vector3DotProduct(shadowTarget, lightForward);

    float snappedX = roundf(lightSpaceX / texelWorldSize) * texelWorldSize;
    float snappedY = roundf(lightSpaceY / texelWorldSize) * texelWorldSize;

    shadowTarget = Vector3Add(
        Vector3Add(Vector3Scale(lightRight, snappedX),
                   Vector3Scale(lightUp, snappedY)),
        Vector3Scale(lightForward, lightSpaceZ));
  }

  Matrix lightView = MatrixIdentity();
  Matrix lightProj = MatrixIdentity();
  Matrix lightViewProj = MatrixIdentity();

  if (ShadowsEnabled && IsValidDepthRenderTarget(m_shadowMap)) {
    Profiler::Get().BeginRenderPass(RenderPassId::ShadowMap);
    Camera3D lightCam = {0};
    lightCam.target = shadowTarget;
    lightCam.position = Vector3Subtract(
        shadowTarget, Vector3Scale(lightForward, kShadowPullback));
    lightCam.projection = CAMERA_ORTHOGRAPHIC;
    lightCam.up = lightUp;
    lightCam.fovy = lightCamOrthoSize;

    float orthoHalf = lightCamOrthoSize * 0.5f;

    BeginTextureMode(m_shadowMap);
    rlColorMask(false, false, false, false);
    ClearBackground(WHITE);
    BeginMode3D(lightCam);
    ApplyOrthoFrustum(orthoHalf, orthoHalf, kShadowNearPlane, kShadowFarPlane);
    lightView = rlGetMatrixModelview();
    lightProj = rlGetMatrixProjection();
    m_inShadowPass = true;
    if (IsValidOwnedShader(m_shadowDepthShader)) {
      for (const auto &obj : scene.GetGameObjects()) {
        if (auto drawable = obj->GetComponent<DrawableComponent>()) {
          Shader depthShader = m_shadowDepthShader;
          const Model &mdl = drawable->GetModel();
          if (IsValidOwnedShader(m_vegetationShader) &&
              IsValidOwnedShader(m_vegetationDepthShader) &&
              mdl.materialCount > 0 && mdl.materials &&
              mdl.materials[0].shader.id == m_vegetationShader.id) {
            depthShader = m_vegetationDepthShader;
            BeginVegetationCategory(VegetationWindCategory::Tree, true);
            RecordVegetationDraw(mdl.meshCount > 0 && mdl.meshes
                                     ? static_cast<uint64_t>(
                                           mdl.meshes[0].triangleCount)
                                     : 0);
          }
          DrawDrawableWithShader(drawable.get(), depthShader);
        }
      }
    } else {
      scene.Draw();
    }
    if (extraOpaqueDraw3D) {
      extraOpaqueDraw3D();
    }
    m_inShadowPass = false;
    EndMode3D();
    EndTextureMode();
    rlColorMask(true, true, true, true);

    lightViewProj = MatrixMultiply(lightView, lightProj);
    m_shadowRenderedThisFrame = true;
    m_shadowMapNeedsClear = true;
    Profiler::Get().EndRenderPass(RenderPassId::ShadowMap);
  } else if (m_shadowMapNeedsClear && IsValidDepthRenderTarget(m_shadowMap)) {
    // Clear depth to 1.0 once when disabling shadows so shaders do not sample stale shadows
    BeginTextureMode(m_shadowMap);
    rlColorMask(false, false, false, false);
    ClearBackground(WHITE);
    EndTextureMode();
    rlColorMask(true, true, true, true);
    m_shadowMapNeedsClear = false;
  }

  // ── 2. SKYBOX DATA UPDATES ───────────────────────────────────
  Profiler::Get().BeginRenderPass(RenderPassId::SkyAndLightingPrep);
  float time = (float)GetTime();
  float currentScreenWidth = (float)GetScreenWidth();
  float currentScreenHeight = (float)GetScreenHeight();
  float resolutionValues[2] = {currentScreenWidth, currentScreenHeight};

  Vector3 camForward =
      Vector3Normalize(Vector3Subtract(camera.target, camera.position));
  Vector3 camUp = Vector3Normalize(camera.up);
  Vector3 camRight = Vector3Normalize(Vector3CrossProduct(camForward, camUp));
  camUp = Vector3Normalize(Vector3CrossProduct(camRight, camForward));

  float fovYRadians = camera.fovy * DEG2RAD;
  int isNightFlag = m_envIsNight ? 1 : 0;

  if (IsValidOwnedShader(m_skyShader)) {
    if (s_skyLocs.u_lightDir != -1)
      SetShaderValue(m_skyShader, s_skyLocs.u_lightDir, &m_currentSkySunVector,
                     SHADER_UNIFORM_VEC3);
    if (s_skyLocs.iTime != -1)
      SetShaderValue(m_skyShader, s_skyLocs.iTime, &time, SHADER_UNIFORM_FLOAT);
    if (s_skyLocs.iResolution != -1)
      SetShaderValue(m_skyShader, s_skyLocs.iResolution, resolutionValues,
                     SHADER_UNIFORM_VEC2);
    if (s_skyLocs.iChannel0 != -1 && m_noiseTexture.id > 0)
      SetShaderValueTexture(m_skyShader, s_skyLocs.iChannel0, m_noiseTexture);

    if (s_skyLocs.u_cloudCover != -1)
      SetShaderValue(m_skyShader, s_skyLocs.u_cloudCover, &cloudCover,
                     SHADER_UNIFORM_FLOAT);
    if (s_skyLocs.u_cloudFalloff != -1)
      SetShaderValue(m_skyShader, s_skyLocs.u_cloudFalloff, &cloudFalloff,
                     SHADER_UNIFORM_FLOAT);
    if (s_skyLocs.u_cameraPos != -1)
      SetShaderValue(m_skyShader, s_skyLocs.u_cameraPos, &camera.position,
                     SHADER_UNIFORM_VEC3);
    if (s_skyLocs.u_cameraForward != -1)
      SetShaderValue(m_skyShader, s_skyLocs.u_cameraForward, &camForward,
                     SHADER_UNIFORM_VEC3);
    if (s_skyLocs.u_cameraUp != -1)
      SetShaderValue(m_skyShader, s_skyLocs.u_cameraUp, &camUp,
                     SHADER_UNIFORM_VEC3);
    if (s_skyLocs.u_cameraRight != -1)
      SetShaderValue(m_skyShader, s_skyLocs.u_cameraRight, &camRight,
                     SHADER_UNIFORM_VEC3);
    if (s_skyLocs.u_cameraFovY != -1)
      SetShaderValue(m_skyShader, s_skyLocs.u_cameraFovY, &fovYRadians,
                     SHADER_UNIFORM_FLOAT);
    if (s_skyLocs.u_skyColor != -1)
      SetShaderValue(m_skyShader, s_skyLocs.u_skyColor, &m_envSkyColor,
                     SHADER_UNIFORM_VEC3);
    if (s_skyLocs.u_horizonColor != -1)
      SetShaderValue(m_skyShader, s_skyLocs.u_horizonColor,
                     &m_envHorizonColor, SHADER_UNIFORM_VEC3);
    if (s_skyLocs.u_isNight != -1)
      SetShaderValue(m_skyShader, s_skyLocs.u_isNight, &isNightFlag,
                     SHADER_UNIFORM_INT);
    int render2DClouds =
        (!VolumetricCloudsActive && Clouds.render2DFallbackWhenVolumetricOff)
            ? 1
            : 0;
    if (s_skyLocs.u_render2DClouds != -1)
      SetShaderValue(m_skyShader, s_skyLocs.u_render2DClouds, &render2DClouds,
                     SHADER_UNIFORM_INT);
    if (s_skyLocs.u_fogDensity != -1)
      SetShaderValue(m_skyShader, s_skyLocs.u_fogDensity, &m_envSkyFogDensity,
                     SHADER_UNIFORM_FLOAT);
    if (s_skyLocs.u_cloudDrift != -1) {
      float drift[2] = {m_cloudDriftOffset.x, m_cloudDriftOffset.y};
      SetShaderValue(m_skyShader, s_skyLocs.u_cloudDrift, drift,
                     SHADER_UNIFORM_VEC2);
    }
    int useCustomDrift = 1;
    if (s_skyLocs.u_useCustomCloudDrift != -1)
      SetShaderValue(m_skyShader, s_skyLocs.u_useCustomCloudDrift,
                     &useCustomDrift, SHADER_UNIFORM_INT);
    if (s_skyLocs.u_cloudOpacity != -1)
      SetShaderValue(m_skyShader, s_skyLocs.u_cloudOpacity, &Clouds.opacity,
                     SHADER_UNIFORM_FLOAT);
  }

  // Gather and apply shared frame lighting once per frame
  FrameLightingData lightingData = {};
  GatherLightingData(scene, lightDir, lightViewProj, camera.position, shininess,
                     specularStrength, lightingData);
  m_lightingStats.shadowOrthoSize = lightCamOrthoSize;

  // Ensure shadowmap.fs doesn't double-fog when Pass 5.5 volumetric fog is active
  FrameLightingData defaultLightingData = lightingData;
  defaultLightingData.fogDensity = 0.0f;
  ApplySharedLightingToShader(m_defaultLitShader, defaultLightingData);
  if (IsValidOwnedShader(m_vegetationShader)) {
    ApplySharedLightingToShader(m_vegetationShader, defaultLightingData);
  }

  const int skipDistant =
      (FogPassEnabled && Fog.density > 0.00001f &&
       IsValidOwnedShader(m_fogShader) && IsValidColorRenderTarget(m_fogTarget))
          ? 1
          : 0;
  if (s_defaultLitLocs.skipDistantFog != -1) {
    SetShaderValue(m_defaultLitShader, s_defaultLitLocs.skipDistantFog,
                   &skipDistant, SHADER_UNIFORM_INT);
  }
  if (IsValidOwnedShader(m_vegetationShader) &&
      s_vegetationLitLocs.skipDistantFog != -1) {
    SetShaderValue(m_vegetationShader, s_vegetationLitLocs.skipDistantFog,
                   &skipDistant, SHADER_UNIFORM_INT);
  }

  m_appliedSpecializedShaders.clear();
  Profiler::Get().EndRenderPass(RenderPassId::SkyAndLightingPrep);

  // ── 3. PLANAR REFLECTION PASS ────────────────────────────────
  if (PlanarReflectionActive && extraDraw3D &&
      IsValidColorRenderTarget(m_reflectionTarget)) {
    Profiler::Get().BeginRenderPass(RenderPassId::PlanarReflection);
    Camera reflectionCam = camera;
    reflectionCam.position.y = -camera.position.y;
    reflectionCam.target.y = -camera.target.y;

    Vector3 rwd = Vector3Normalize(
        Vector3Subtract(reflectionCam.target, reflectionCam.position));
    Vector3 rRight = Vector3Normalize(Vector3CrossProduct(rwd, camera.up));
    reflectionCam.up = Vector3Normalize(Vector3CrossProduct(rRight, rwd));

    BeginTextureMode(m_reflectionTarget);
    ClearBackground(BLACK);

    if (IsValidOwnedShader(m_skyShader)) {
      BeginShaderMode(m_skyShader);
      DrawRectangle(0, 0, m_reflectionTarget.texture.width,
                    m_reflectionTarget.texture.height, WHITE);
      EndShaderMode();
    }

    rlPushMatrix();
    BeginMode3D(reflectionCam);
    ApplyCustomFrustum(reflectionCam, nearPlane, farPlane);

    if (WireframeMode)
      rlEnableWireMode();

    if (m_shadowMap.depth.id > 0) {
      rlActiveTextureSlot(10);
      rlEnableTexture(m_shadowMap.depth.id);
      rlActiveTextureSlot(0);
    }

    for (const auto &obj : scene.GetGameObjects()) {
      if (auto drawable = obj->GetComponent<DrawableComponent>()) {
        if (obj->name.find("STATIC_TREE_") != std::string::npos)
          continue;
        if (obj->position.y < -0.1f &&
            obj->name.find("underwater_") != std::string::npos)
          continue;
        DrawDrawableWithPolicy(drawable.get(), lightingData,
                               m_appliedSpecializedShaders);
      }
    }

    rlDrawRenderBatchActive();
    if (WireframeMode)
      rlDisableWireMode();

    EndMode3D();
    rlPopMatrix();
    EndTextureMode();
    m_reflectionRenderedThisFrame = true;
    m_reflectionNeedsClear = true;
    Profiler::Get().EndRenderPass(RenderPassId::PlanarReflection);
  } else if (m_reflectionNeedsClear &&
             IsValidColorRenderTarget(m_reflectionTarget)) {
    BeginTextureMode(m_reflectionTarget);
    ClearBackground(BLACK);
    EndTextureMode();
    m_reflectionNeedsClear = false;
  }

  // ── 4. MAIN OPAQUE WORLD PASS ────────────────────────────────
  Profiler::Get().BeginRenderPass(RenderPassId::MainOpaqueWorld);
  BeginTextureMode(m_target);
  ClearBackground(RAYWHITE);

  // Keep skybox from writing to the depth buffer (depth stays 1.0 for sky)
  if (IsValidOwnedShader(m_skyShader)) {
    rlDisableDepthMask();
    BeginShaderMode(m_skyShader);
    DrawRectangle(0, 0, (int)currentScreenWidth, (int)currentScreenHeight,
                  WHITE);
    EndShaderMode();
  }

  rlPushMatrix();
  BeginMode3D(camera);
  ApplyCustomFrustum(camera, nearPlane, farPlane);

  // Match BFS depth state so all DrawableComponents write clean depth for
  // Pass 5.5 fog
  rlEnableDepthTest();
  rlEnableDepthMask();
  rlEnableBackfaceCulling();

  if (WireframeMode)
    rlEnableWireMode();

  if (m_shadowMap.depth.id > 0) {
    rlActiveTextureSlot(10);
    rlEnableTexture(m_shadowMap.depth.id);
    rlActiveTextureSlot(0);
  }

  for (const auto &obj : scene.GetGameObjects()) {
    if (auto drawable = obj->GetComponent<DrawableComponent>()) {
      DrawDrawableWithPolicy(drawable.get(), lightingData,
                             m_appliedSpecializedShaders);
    }
  }
  if (extraOpaqueDraw3D) {
    extraOpaqueDraw3D();
  }
  rlDrawRenderBatchActive();
  if (WireframeMode)
    rlDisableWireMode();

  EndMode3D();
  rlPopMatrix();
  EndTextureMode();
  m_mainRenderedThisFrame = true;
  Profiler::Get().EndRenderPass(RenderPassId::MainOpaqueWorld);

  // ── 4.5. QUARTER-RES VOLUMETRIC CLOUDS PASS ──────────────────
  if (VolumetricCloudsActive && IsValidOwnedShader(m_cloudShader) &&
      IsValidColorRenderTarget(m_cloudTarget)) {
    Profiler::Get().BeginRenderPass(RenderPassId::VolumetricClouds);
    float cloudRes[2] = {(float)m_cloudTarget.texture.width,
                         (float)m_cloudTarget.texture.height};

    if (s_cloudLocs.iTime != -1)
      SetShaderValue(m_cloudShader, s_cloudLocs.iTime, &time,
                     SHADER_UNIFORM_FLOAT);
    if (s_cloudLocs.iResolution != -1)
      SetShaderValue(m_cloudShader, s_cloudLocs.iResolution, cloudRes,
                     SHADER_UNIFORM_VEC2);
    if (s_cloudLocs.u_lightDir != -1)
      SetShaderValue(m_cloudShader, s_cloudLocs.u_lightDir,
                     &m_currentSkySunVector, SHADER_UNIFORM_VEC3);
    if (s_cloudLocs.u_sunColor != -1)
      SetShaderValue(m_cloudShader, s_cloudLocs.u_sunColor, &m_envSunColor,
                     SHADER_UNIFORM_VEC3);
    if (s_cloudLocs.u_skyColor != -1)
      SetShaderValue(m_cloudShader, s_cloudLocs.u_skyColor, &m_envSkyColor,
                     SHADER_UNIFORM_VEC3);
    if (s_cloudLocs.u_horizonColor != -1)
      SetShaderValue(m_cloudShader, s_cloudLocs.u_horizonColor,
                     &m_envHorizonColor, SHADER_UNIFORM_VEC3);
    if (s_cloudLocs.u_isNight != -1)
      SetShaderValue(m_cloudShader, s_cloudLocs.u_isNight, &isNightFlag,
                     SHADER_UNIFORM_INT);
    if (s_cloudLocs.u_cloudCover != -1)
      SetShaderValue(m_cloudShader, s_cloudLocs.u_cloudCover, &cloudCover,
                     SHADER_UNIFORM_FLOAT);
    if (s_cloudLocs.u_cloudFalloff != -1)
      SetShaderValue(m_cloudShader, s_cloudLocs.u_cloudFalloff, &cloudFalloff,
                     SHADER_UNIFORM_FLOAT);
    if (s_cloudLocs.u_cameraPos != -1)
      SetShaderValue(m_cloudShader, s_cloudLocs.u_cameraPos, &camera.position,
                     SHADER_UNIFORM_VEC3);
    if (s_cloudLocs.u_cameraForward != -1)
      SetShaderValue(m_cloudShader, s_cloudLocs.u_cameraForward, &camForward,
                     SHADER_UNIFORM_VEC3);
    if (s_cloudLocs.u_cameraUp != -1)
      SetShaderValue(m_cloudShader, s_cloudLocs.u_cameraUp, &camUp,
                     SHADER_UNIFORM_VEC3);
    if (s_cloudLocs.u_cameraRight != -1)
      SetShaderValue(m_cloudShader, s_cloudLocs.u_cameraRight, &camRight,
                     SHADER_UNIFORM_VEC3);
    if (s_cloudLocs.u_cameraFovY != -1)
      SetShaderValue(m_cloudShader, s_cloudLocs.u_cameraFovY, &fovYRadians,
                     SHADER_UNIFORM_FLOAT);
    if (s_cloudLocs.u_nearPlane != -1)
      SetShaderValue(m_cloudShader, s_cloudLocs.u_nearPlane, &nearPlane,
                     SHADER_UNIFORM_FLOAT);
    if (s_cloudLocs.u_farPlane != -1)
      SetShaderValue(m_cloudShader, s_cloudLocs.u_farPlane, &farPlane,
                     SHADER_UNIFORM_FLOAT);
    if (s_cloudLocs.u_cloudDrift != -1) {
      float drift[2] = {m_cloudDriftOffset.x, m_cloudDriftOffset.y};
      SetShaderValue(m_cloudShader, s_cloudLocs.u_cloudDrift, drift,
                     SHADER_UNIFORM_VEC2);
    }
    int useCustomCloudDrift = 1;
    if (s_cloudLocs.u_useCustomCloudDrift != -1)
      SetShaderValue(m_cloudShader, s_cloudLocs.u_useCustomCloudDrift,
                     &useCustomCloudDrift, SHADER_UNIFORM_INT);
    if (s_cloudLocs.u_cloudMinY != -1)
      SetShaderValue(m_cloudShader, s_cloudLocs.u_cloudMinY,
                     &Clouds.minAltitude, SHADER_UNIFORM_FLOAT);
    if (s_cloudLocs.u_cloudMaxY != -1)
      SetShaderValue(m_cloudShader, s_cloudLocs.u_cloudMaxY,
                     &Clouds.maxAltitude, SHADER_UNIFORM_FLOAT);
    if (s_cloudLocs.u_cloudDensityScale != -1)
      SetShaderValue(m_cloudShader, s_cloudLocs.u_cloudDensityScale,
                     &Clouds.densityScale, SHADER_UNIFORM_FLOAT);
    if (s_cloudLocs.u_cloudOpacity != -1)
      SetShaderValue(m_cloudShader, s_cloudLocs.u_cloudOpacity, &Clouds.opacity,
                     SHADER_UNIFORM_FLOAT);

    // Render premultiplied clouds at 1/4 resolution without double-multiplying alpha
    BeginTextureMode(m_cloudTarget);
    ClearBackground(BLANK);
    rlSetBlendFactors(RL_ONE, RL_ZERO, RL_FUNC_ADD);
    BeginBlendMode(BLEND_CUSTOM);
    BeginShaderMode(m_cloudShader);
    if (s_cloudLocs.depthTexture != -1 && m_target.depth.id > 0)
      SetShaderValueTexture(m_cloudShader, s_cloudLocs.depthTexture,
                            m_target.depth);
    DrawRectangle(0, 0, m_cloudTarget.texture.width,
                  m_cloudTarget.texture.height, WHITE);
    EndShaderMode();
    EndBlendMode();
    EndTextureMode();

    // Composite premultiplied clouds onto m_target (upscaled smoothly via bilinear filtering)
    BeginTextureMode(m_target);
    rlSetBlendFactorsSeparate(RL_ONE, RL_ONE_MINUS_SRC_ALPHA, RL_ZERO, RL_ONE,
                              RL_FUNC_ADD, RL_FUNC_ADD);
    BeginBlendMode(BLEND_CUSTOM_SEPARATE);
    DrawTexturePro(m_cloudTarget.texture,
                   Rectangle{0, 0, (float)m_cloudTarget.texture.width,
                             (float)-m_cloudTarget.texture.height},
                   Rectangle{0, 0, currentScreenWidth, currentScreenHeight},
                   Vector2{0, 0}, 0.0f, WHITE);
    EndBlendMode();
    EndTextureMode();
    m_cloudRenderedThisFrame = true;
    m_cloudNeedsClear = true;
    Profiler::Get().EndRenderPass(RenderPassId::VolumetricClouds);
  } else if (m_cloudNeedsClear && IsValidColorRenderTarget(m_cloudTarget)) {
    BeginTextureMode(m_cloudTarget);
    ClearBackground(BLANK);
    EndTextureMode();
    m_cloudNeedsClear = false;
  }

  // ── 5. TRANSPARENT / EXTRA 3D PASS ───────────────────────────
  if (Extra3DPassEnabled && extraDraw3D) {
    Profiler::Get().BeginRenderPass(RenderPassId::TransparentExtra3D);
    BeginTextureMode(m_target);
    rlPushMatrix();
    BeginMode3D(camera);
    ApplyCustomFrustum(camera, nearPlane, farPlane);

    rlDisableDepthMask();
    rlSetBlendFactorsSeparate(RL_SRC_ALPHA, RL_ONE_MINUS_SRC_ALPHA, RL_ONE,
                              RL_ONE, RL_FUNC_ADD, RL_MAX);
    BeginBlendMode(BLEND_CUSTOM_SEPARATE);

    if (WireframeMode)
      rlEnableWireMode();

    extraDraw3D();

    // Restore Pass 5 transparent/depth-read state in case scene callbacks modified it
    rlDisableDepthMask();
    rlEnableDepthTest();
    rlSetBlendFactorsSeparate(RL_SRC_ALPHA, RL_ONE_MINUS_SRC_ALPHA, RL_ONE,
                              RL_ONE, RL_FUNC_ADD, RL_MAX);
    BeginBlendMode(BLEND_CUSTOM_SEPARATE);

    for (const auto &obj : scene.GetGameObjects()) {
      auto lightComp = obj->GetComponent<LightComponent>();
      if (!lightComp)
        continue;

      for (const auto &light : lightComp->lights) {
        if (!light.enabled || !light.drawBulb)
          continue;

        Vector3 pos = light.GetWorldPosition(obj.get());
        Color core = {(unsigned char)(Clamp(light.color.x, 0.0f, 1.0f) * 255),
                      (unsigned char)(Clamp(light.color.y, 0.0f, 1.0f) * 255),
                      (unsigned char)(Clamp(light.color.z, 0.0f, 1.0f) * 255),
                      255};
        DrawSphere(pos, light.bulbSize, core);
        DrawSphere(pos, light.bulbSize * 2.5f, Fade(core, 0.25f));
      }
    }

    rlDrawRenderBatchActive();
    if (WireframeMode)
      rlDisableWireMode();

    EndBlendMode();
    rlEnableDepthMask();

    EndMode3D();
    rlPopMatrix();
    EndTextureMode();
    Profiler::Get().EndRenderPass(RenderPassId::TransparentExtra3D);
  }

  // ── 5.2. ENGINE TOOLS 3D DEBUG PASS ──────────────────────────
  if (ShowBoundingBoxes || debugDraw3D) {
    Profiler::Get().BeginRenderPass(RenderPassId::Debug3D);
    BeginTextureMode(m_target);
    rlPushMatrix();
    BeginMode3D(camera);
    ApplyCustomFrustum(camera, nearPlane, farPlane);

    rlEnableDepthTest();
    rlEnableDepthMask();
    if (ShowBoundingBoxes) {
      DrawSceneBoundingBoxes(scene);
    }
    if (debugDraw3D) {
      debugDraw3D();
    }
    rlDrawRenderBatchActive();

    EndMode3D();
    rlPopMatrix();
    EndTextureMode();
    Profiler::Get().EndRenderPass(RenderPassId::Debug3D);
  }

  // ── 5.5. VOLUMETRIC VALLEY / OCEAN FOG PASS ──────────────────
  if (FogPassEnabled && Fog.density > 0.00001f &&
      IsValidOwnedShader(m_fogShader) &&
      IsValidColorRenderTarget(m_fogTarget)) {
    Profiler::Get().BeginRenderPass(RenderPassId::VolumetricFog);
    float fogRes[2] = {(float)m_fogTarget.texture.width,
                       (float)m_fogTarget.texture.height};

    if (s_fogLocs.iTime != -1)
      SetShaderValue(m_fogShader, s_fogLocs.iTime, &time, SHADER_UNIFORM_FLOAT);
    if (s_fogLocs.iResolution != -1)
      SetShaderValue(m_fogShader, s_fogLocs.iResolution, fogRes,
                     SHADER_UNIFORM_VEC2);
    if (s_fogLocs.u_cameraPos != -1)
      SetShaderValue(m_fogShader, s_fogLocs.u_cameraPos, &camera.position,
                     SHADER_UNIFORM_VEC3);
    if (s_fogLocs.u_cameraForward != -1)
      SetShaderValue(m_fogShader, s_fogLocs.u_cameraForward, &camForward,
                     SHADER_UNIFORM_VEC3);
    if (s_fogLocs.u_cameraUp != -1)
      SetShaderValue(m_fogShader, s_fogLocs.u_cameraUp, &camUp,
                     SHADER_UNIFORM_VEC3);
    if (s_fogLocs.u_cameraRight != -1)
      SetShaderValue(m_fogShader, s_fogLocs.u_cameraRight, &camRight,
                     SHADER_UNIFORM_VEC3);
    if (s_fogLocs.u_cameraFovY != -1)
      SetShaderValue(m_fogShader, s_fogLocs.u_cameraFovY, &fovYRadians,
                     SHADER_UNIFORM_FLOAT);
    if (s_fogLocs.u_nearPlane != -1)
      SetShaderValue(m_fogShader, s_fogLocs.u_nearPlane, &nearPlane,
                     SHADER_UNIFORM_FLOAT);
    if (s_fogLocs.u_farPlane != -1)
      SetShaderValue(m_fogShader, s_fogLocs.u_farPlane, &farPlane,
                     SHADER_UNIFORM_FLOAT);
    if (s_fogLocs.u_fogDensity != -1)
      SetShaderValue(m_fogShader, s_fogLocs.u_fogDensity, &Fog.density,
                     SHADER_UNIFORM_FLOAT);
    if (s_fogLocs.u_fogColor != -1)
      SetShaderValue(m_fogShader, s_fogLocs.u_fogColor, &Fog.color,
                     SHADER_UNIFORM_VEC3);
    if (s_fogLocs.u_fogBaseHeight != -1)
      SetShaderValue(m_fogShader, s_fogLocs.u_fogBaseHeight, &Fog.baseHeight,
                     SHADER_UNIFORM_FLOAT);
    if (s_fogLocs.u_fogMaxHeight != -1)
      SetShaderValue(m_fogShader, s_fogLocs.u_fogMaxHeight, &Fog.maxHeight,
                     SHADER_UNIFORM_FLOAT);
    if (s_fogLocs.u_fogStartDist != -1)
      SetShaderValue(m_fogShader, s_fogLocs.u_fogStartDist, &Fog.startDist,
                     SHADER_UNIFORM_FLOAT);
    if (s_fogLocs.u_fogEndDist != -1)
      SetShaderValue(m_fogShader, s_fogLocs.u_fogEndDist, &Fog.endDist,
                     SHADER_UNIFORM_FLOAT);
    if (s_fogLocs.u_fogHeightFalloff != -1)
      SetShaderValue(m_fogShader, s_fogLocs.u_fogHeightFalloff,
                     &Fog.heightFalloff, SHADER_UNIFORM_FLOAT);
    if (s_fogLocs.u_fogSunScatter != -1)
      SetShaderValue(m_fogShader, s_fogLocs.u_fogSunScatter, &Fog.sunScatter,
                     SHADER_UNIFORM_FLOAT);
    if (s_fogLocs.u_lightDir != -1)
      SetShaderValue(m_fogShader, s_fogLocs.u_lightDir, &m_currentSkySunVector,
                     SHADER_UNIFORM_VEC3);
    if (s_fogLocs.u_sunColor != -1)
      SetShaderValue(m_fogShader, s_fogLocs.u_sunColor, &m_envSunColor,
                     SHADER_UNIFORM_VEC3);
    if (s_fogLocs.u_horizonColor != -1)
      SetShaderValue(m_fogShader, s_fogLocs.u_horizonColor, &m_envHorizonColor,
                     SHADER_UNIFORM_VEC3);
    if (s_fogLocs.u_isNight != -1)
      SetShaderValue(m_fogShader, s_fogLocs.u_isNight, &isNightFlag,
                     SHADER_UNIFORM_INT);

    // 1. Render fog into m_fogTarget (no feedback loop on m_target.depth)
    BeginTextureMode(m_fogTarget);
    ClearBackground(BLANK);
    rlSetBlendFactors(RL_ONE, RL_ZERO, RL_FUNC_ADD);
    BeginBlendMode(BLEND_CUSTOM);
    BeginShaderMode(m_fogShader);
    if (s_fogLocs.depthTexture != -1 && m_target.depth.id > 0)
      SetShaderValueTexture(m_fogShader, s_fogLocs.depthTexture,
                            m_target.depth);
    DrawRectangle(0, 0, m_fogTarget.texture.width, m_fogTarget.texture.height,
                  WHITE);
    EndShaderMode();
    EndBlendMode();
    EndTextureMode();

    // 2. Composite fog onto m_target while preserving destination alpha
    BeginTextureMode(m_target);
    rlSetBlendFactorsSeparate(RL_SRC_ALPHA, RL_ONE_MINUS_SRC_ALPHA, RL_ZERO,
                              RL_ONE, RL_FUNC_ADD, RL_FUNC_ADD);
    BeginBlendMode(BLEND_CUSTOM_SEPARATE);
    DrawTexturePro(m_fogTarget.texture,
                   Rectangle{0, 0, (float)m_fogTarget.texture.width,
                             (float)-m_fogTarget.texture.height},
                   Rectangle{0, 0, (float)m_target.texture.width,
                             (float)m_target.texture.height},
                   Vector2{0, 0}, 0.0f, WHITE);
    EndBlendMode();
    EndTextureMode();
    m_fogRenderedThisFrame = true;
    m_fogNeedsClear = true;
    Profiler::Get().EndRenderPass(RenderPassId::VolumetricFog);
  } else if (m_fogNeedsClear && IsValidColorRenderTarget(m_fogTarget)) {
    BeginTextureMode(m_fogTarget);
    ClearBackground(BLANK);
    EndTextureMode();
    m_fogNeedsClear = false;
  }

  // ── 6. FINAL SCREEN COMPOSITION ──────────────────────────────
  BeginDrawing();
  rlDisableWireMode();
  Profiler::Get().BeginRenderPass(RenderPassId::FinalComposition);

  if (DebugView != DebugViewMode::None) {
    switch (DebugView) {
    case DebugViewMode::DepthBuffer:
      RenderDepthVisualization(m_target.depth, true, (int)currentScreenWidth,
                               (int)currentScreenHeight);
      break;
    case DebugViewMode::ShadowMap:
      RenderDepthVisualization(m_shadowMap.depth, false,
                               (int)currentScreenWidth,
                               (int)currentScreenHeight);
      break;
    case DebugViewMode::Normals:
      RenderNormalVisualization(camera, nearPlane, farPlane);
      break;
    case DebugViewMode::ReflectionTarget:
      RenderFullscreenColorTarget(m_reflectionTarget, false);
      break;
    case DebugViewMode::CloudTarget:
      RenderFullscreenColorTarget(m_cloudTarget, true);
      break;
    case DebugViewMode::FogTarget:
      RenderFullscreenColorTarget(m_fogTarget, false);
      break;
    default:
      break;
    }
  } else if (postProcessingActive) {
    Shader activeShader = postProcessing.GetCurrentShader();
    if (activeShader.id > 0) {
      auto it = m_postProLocsCache.find(activeShader.id);
      if (it == m_postProLocsCache.end()) {
        PostProcessLocations locs;
        locs.time = GetShaderLocation(activeShader, "time");
        locs.depthTexture = GetShaderLocation(activeShader, "depthTexture");
        locs.resolution = GetShaderLocation(activeShader, "resolution");
        it = m_postProLocsCache.emplace(activeShader.id, locs).first;
      }

      if (it->second.time != -1)
        SetShaderValue(activeShader, it->second.time, &time,
                       SHADER_UNIFORM_FLOAT);

      if (it->second.resolution != -1) {
        float targetRes[2] = {(float)m_target.texture.width,
                              (float)m_target.texture.height};
        SetShaderValue(activeShader, it->second.resolution, targetRes,
                       SHADER_UNIFORM_VEC2);
      }

      if (it->second.depthTexture != -1 && m_target.depth.id > 0) {
        SetShaderValueTexture(activeShader, it->second.depthTexture,
                              m_target.depth);
      }

      postProcessing.ApplyCurrentShaderParams();
    }

    BeginShaderMode(activeShader);
    DrawTextureRec(m_target.texture,
                   Rectangle{0, 0, (float)m_target.texture.width,
                             (float)-m_target.texture.height},
                   Vector2{0, 0}, WHITE);
    EndShaderMode();
  } else {
    DrawTextureRec(m_target.texture,
                   Rectangle{0, 0, (float)m_target.texture.width,
                             (float)-m_target.texture.height},
                   Vector2{0, 0}, WHITE);
  }
  m_lastVegDrawCalls = m_vegDrawCallsFrame;
  m_lastVegTriangles = m_vegTrianglesFrame;
  Profiler::Get().EndRenderPass(RenderPassId::FinalComposition);
}

void Renderer::OnResize(int width, int height) {
  int safeW = std::max(1, width);
  int safeH = std::max(1, height);
  int cloudDiv = std::clamp(Clouds.resolutionDivisor, 1, 16);
  int cloudW = std::max(1, safeW / cloudDiv);
  int cloudH = std::max(1, safeH / cloudDiv);

  UnloadRenderTargetSafe(m_target);
  UnloadRenderTargetSafe(m_reflectionTarget);
  UnloadRenderTargetSafe(m_cloudTarget);
  UnloadRenderTargetSafe(m_fogTarget);

  m_target = LoadDepthRenderTexture(safeW, safeH);
  m_reflectionTarget = LoadValidatedColorRenderTexture(
      safeW, safeH, "Reflection Target (resize)");
  m_cloudTarget = LoadValidatedColorRenderTexture(
      cloudW, cloudH, "Volumetric Cloud Target (resize)");
  if (IsValidColorRenderTarget(m_cloudTarget)) {
    SetTextureFilter(m_cloudTarget.texture, TEXTURE_FILTER_BILINEAR);
  }
  m_fogTarget =
      LoadValidatedColorRenderTexture(safeW, safeH, "Fog Target (resize)");
}

Shader &Renderer::GetShadowShader() { return m_shadowShader; }

RenderTexture2D LoadShadowmapRenderTexture(int width, int height) {
  if (width <= 0 || height <= 0) {
    TRACELOG(LOG_ERROR, "FBO: Invalid dimensions (%dx%d) for Shadowmap", width,
             height);
    return {0};
  }

  RenderTexture2D target = {0};
  target.id = rlLoadFramebuffer();
  if (target.id == 0) {
    TRACELOG(LOG_ERROR, "FBO: Framebuffer object can not be created for Shadowmap");
    return {0};
  }

  target.texture.width = width;
  target.texture.height = height;

  rlEnableFramebuffer(target.id);
  target.depth.id = rlLoadTextureDepth(width, height, false);
  if (target.depth.id == 0) {
    TRACELOG(LOG_ERROR,
             "FBO: Failed to allocate depth texture (%dx%d) for Shadowmap",
             width, height);
    rlDisableFramebuffer();
    UnloadRenderTargetSafe(target);
    return {0};
  }
  target.depth.width = width;
  target.depth.height = height;
  target.depth.format = 19;
  target.depth.mipmaps = 1;
  rlFramebufferAttach(target.id, target.depth.id, RL_ATTACHMENT_DEPTH,
                      RL_ATTACHMENT_TEXTURE2D, 0);

  if (!rlFramebufferComplete(target.id)) {
    TRACELOG(LOG_ERROR,
             "FBO: Shadowmap [ID %u] (%dx%d) failed completeness check",
             target.id, width, height);
    rlDisableFramebuffer();
    UnloadRenderTargetSafe(target);
    return {0};
  }

  TRACELOG(LOG_INFO, "FBO: [ID %i] Framebuffer object created successfully",
           target.id);
  rlDisableFramebuffer();
  return target;
}

Image GenImageWhiteNoise(int width, int height) {
  Color *pixels = (Color *)malloc(width * height * sizeof(Color));
  for (int y = 0; y < height; y++) {
    for (int x = 0; x < width; x++) {
      unsigned char val = (unsigned char)(rand() % 255);
      pixels[y * width + x] = {val, val, val, 255};
    }
  }
  return Image{pixels, width, height, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
}
