#include "engine/WeatherSystem.h"
#include "engine/Profiler.h"
#include "rlgl.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>

extern "C" {
struct JugaadRenderState {
  unsigned int shaderId;
  int *shaderLocs;
  unsigned int textureId;
  int blendMode;
  int blendSrcFactor;
  int blendDstFactor;
  int blendEquation;
  int blendSrcFactorRGB;
  int blendDestFactorRGB;
  int blendSrcFactorAlpha;
  int blendDestFactorAlpha;
  int blendEquationRGB;
  int blendEquationAlpha;
  bool customBlendModeModified;
  bool depthTest;
  bool depthMask;
  bool cullFace;
  bool colorBlend;
};
void jugaad_rl_save_render_state(JugaadRenderState *outState);
void jugaad_rl_restore_render_state(const JugaadRenderState *state);
}

namespace {

constexpr float kNearRainBoxSize = 20.0f;
constexpr float kMaxParticleFrameDt = 0.1f;
constexpr float kMaxParticleSubstepDt = 1.0f / 60.0f;

float RngUnit(std::mt19937 &rng) {
  return static_cast<float>(rng() >> 8) * (1.0f / 16777216.0f);
}

float RngRange(std::mt19937 &rng, float minVal, float maxVal) {
  return minVal + RngUnit(rng) * (maxVal - minVal);
}

uint32_t MixHash(uint32_t h) {
  h ^= h >> 16;
  h *= 0x7feb352du;
  h ^= h >> 15;
  h *= 0x846ca68bu;
  h ^= h >> 16;
  return h;
}

float HashRange(uint32_t seed, uint32_t particleIndex, uint32_t generation,
                uint32_t salt, float minVal, float maxVal) {
  uint32_t h = seed ^ (particleIndex * 0x9e3779b1u) ^
               (generation * 0x85ebca77u) ^ (salt * 0xc2b2ae3du);
  h = MixHash(h);
  const float u = static_cast<float>(h >> 8) * (1.0f / 16777216.0f);
  return minVal + u * (maxVal - minVal);
}

bool IsFiniteVec3(const Vector3 &v) {
  return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

float SmoothStep(float edge0, float edge1, float x) {
  if (edge1 <= edge0) {
    return (x >= edge1) ? 1.0f : 0.0f;
  }
  const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
  return t * t * (3.0f - 2.0f * t);
}

Vector3 Vector3LerpRGB(Vector3 a, Vector3 b, float t) {
  return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
}

Vector2 NormalizeDirXZ(Vector2 d) {
  const float lenSq = d.x * d.x + d.y * d.y;
  if (lenSq > 1.0e-6f) {
    const float invLen = 1.0f / sqrtf(lenSq);
    return {d.x * invLen, d.y * invLen};
  }
  return {1.0f, 0.0f};
}

} // namespace

void WeatherSystem::ResetStateTimer() {
  m_stateTimer = 0.0f;
  m_stateDuration = RngRange(m_weatherRng, m_minDuration, m_maxDuration);
}

WeatherPreset WeatherSystem::PickNextWeatherPreset(WeatherPreset current) const {
  float roll = RngUnit(m_weatherRng);

  switch (current) {
  case WeatherPreset::CLEAR:
    return (roll < 0.75f) ? WeatherPreset::PARTLY_CLOUDY
                          : WeatherPreset::DENSE_FOG;
  case WeatherPreset::PARTLY_CLOUDY:
    if (roll < 0.45f)
      return WeatherPreset::OVERCAST;
    if (roll < 0.90f)
      return WeatherPreset::CLEAR;
    return WeatherPreset::DENSE_FOG;
  case WeatherPreset::OVERCAST:
    if (roll < 0.40f)
      return WeatherPreset::STORMY_RAIN;
    if (roll < 0.75f)
      return WeatherPreset::PARTLY_CLOUDY;
    return WeatherPreset::DENSE_FOG;
  case WeatherPreset::DENSE_FOG:
    if (roll < 0.40f)
      return WeatherPreset::OVERCAST;
    if (roll < 0.80f)
      return WeatherPreset::PARTLY_CLOUDY;
    return WeatherPreset::CLEAR;
  case WeatherPreset::STORMY_RAIN:
    return (roll < 0.80f) ? WeatherPreset::OVERCAST : WeatherPreset::DENSE_FOG;
  default:
    return WeatherPreset::CLEAR;
  }
}

WeatherSystem::WeatherSystem()
    : m_currentPreset(WeatherPreset::PARTLY_CLOUDY),
      m_targetPreset(WeatherPreset::PARTLY_CLOUDY),
      m_transitionDuration(1.0f),
      m_transitionProgress(1.0f),
      m_rainBoxSize(48.0f) {
  m_currentProfile = GetPresetProfile(m_currentPreset);
  m_activeProfile = m_currentProfile;
  ApplyWeatherWindToSettings();
  SyncWindToActiveProfile();
}

WeatherProfile WeatherSystem::GetPresetProfile(WeatherPreset preset) const {
  WeatherProfile p{};
  switch (preset) {
  case WeatherPreset::CLEAR:
    p.cloudCover = 0.12f;
    p.cloudFalloff = 1.10f;
    p.sunDimFactor = 1.00f;
    p.fogDensity = 0.00008f;
    p.horizonHazeTint = {0.60f, 0.75f, 0.95f};
    p.windVector = {2.0f, 0.0f, 1.0f};
    p.turbulence = 0.04f;
    p.rainIntensity = 0.0f;
    p.windSpeed = 1.10f;
    p.windStrength = 0.22f;
    p.gustIntensity = 0.15f;
    p.gustFrequency = 0.14f;
    p.gustVariation = 0.25f;
    break;

  case WeatherPreset::PARTLY_CLOUDY:
    p.cloudCover = 0.40f;
    p.cloudFalloff = 0.95f;
    p.sunDimFactor = 0.95f;
    p.fogDensity = 0.00012f;
    p.horizonHazeTint = {0.58f, 0.72f, 0.88f};
    p.windVector = {5.0f, 0.0f, -3.0f};
    p.turbulence = 0.12f;
    p.rainIntensity = 0.0f;
    p.windSpeed = 1.50f;
    p.windStrength = 0.45f;
    p.gustIntensity = 0.30f;
    p.gustFrequency = 0.22f;
    p.gustVariation = 0.35f;
    break;

  case WeatherPreset::OVERCAST:
    p.cloudCover = 0.82f;
    p.cloudFalloff = 0.65f;
    p.sunDimFactor = 0.50f;
    p.fogDensity = 0.00028f;
    p.horizonHazeTint = {0.42f, 0.45f, 0.52f};
    p.windVector = {12.0f, 0.0f, 8.0f};
    p.turbulence = 0.24f;
    p.rainIntensity = 0.0f;
    p.windSpeed = 2.00f;
    p.windStrength = 0.80f;
    p.gustIntensity = 0.45f;
    p.gustFrequency = 0.32f;
    p.gustVariation = 0.45f;
    break;

  case WeatherPreset::DENSE_FOG:
    p.cloudCover = 0.70f;
    p.cloudFalloff = 0.45f;
    p.sunDimFactor = 0.35f;
    p.fogDensity = 0.00095f;
    p.horizonHazeTint = {0.50f, 0.52f, 0.56f};
    p.windVector = {1.5f, 0.0f, 1.0f};
    p.turbulence = 0.04f;
    p.rainIntensity = 0.10f;
    p.windSpeed = 0.75f;
    p.windStrength = 0.14f;
    p.gustIntensity = 0.10f;
    p.gustFrequency = 0.10f;
    p.gustVariation = 0.20f;
    break;

  case WeatherPreset::STORMY_RAIN:
    p.cloudCover = 0.95f;
    p.cloudFalloff = 0.40f;
    p.sunDimFactor = 0.22f;
    p.fogDensity = 0.00055f;
    p.horizonHazeTint = {0.28f, 0.32f, 0.38f};
    p.windVector = {22.0f, -3.0f, 16.0f};
    p.turbulence = 0.65f;
    p.rainIntensity = 1.0f;
    p.windSpeed = 2.85f;
    p.windStrength = 1.35f;
    p.gustIntensity = 0.85f;
    p.gustFrequency = 0.48f;
    p.gustVariation = 0.60f;
    break;

  default:
    break;
  }
  return p;
}

static float WrapSignedCoord(float value, float boxSize) {
  if (boxSize <= 0.001f) {
    return 0.0f;
  }
  const float half = boxSize * 0.5f;
  float wrapped = fmodf(value + half, boxSize);
  if (wrapped < 0.0f) {
    wrapped += boxSize;
  }
  return wrapped - half;
}

void WeatherSystem::Initialize(int rainDropCount) {
  const int count = std::max(0, rainDropCount);
  m_rainDrops.resize(static_cast<size_t>(count));
  m_rainRng.seed(kDefaultRainSeed);
  m_hasLastCameraPos = false;
  m_lastCameraPos = {0.0f, 0.0f, 0.0f};

  for (int i = 0; i < count; ++i) {
    RainParticle &drop = m_rainDrops[static_cast<size_t>(i)];
    const bool nearLayer = (i % 2 == 0);
    drop.isNear = nearLayer;
    drop.boxSize = nearLayer ? kNearRainBoxSize : m_rainBoxSize;
    drop.generation = 0;
    const float half = drop.boxSize * 0.5f;

    drop.offset = {RngRange(m_rainRng, -half, half),
                   RngRange(m_rainRng, -half, half),
                   RngRange(m_rainRng, -half, half)};
    drop.baseSpeed =
        nearLayer ? RngRange(m_rainRng, 36.0f, 56.0f)
                  : RngRange(m_rainRng, 46.0f, 74.0f);
    drop.length =
        nearLayer ? RngRange(m_rainRng, 1.2f, 2.2f)
                  : RngRange(m_rainRng, 1.8f, 3.2f);
    drop.velocity = {0.0f, -drop.baseSpeed, 0.0f};
  }
}

void WeatherSystem::SetWeather(WeatherPreset preset, float transitionDuration) {
  if (preset == m_currentPreset && m_transitionProgress >= 1.0f) {
    return;
  }
  if (transitionDuration <= 0.001f) {
    m_currentPreset = preset;
    m_targetPreset = preset;
    m_transitionDuration = 0.0f;
    m_transitionProgress = 1.0f;
    m_currentProfile = GetPresetProfile(preset);
    m_activeProfile = m_currentProfile;
    if (m_cloudManualOverride) {
      m_activeProfile.cloudCover = m_manualCloudCover;
      m_activeProfile.cloudFalloff = m_manualCloudFalloff;
    }
    if (m_rainManualOverride) {
      m_activeProfile.rainIntensity =
          m_rainEnabled ? m_manualRainIntensity : 0.0f;
    } else if (!m_rainEnabled) {
      m_activeProfile.rainIntensity = 0.0f;
    }
    if (!m_windManualOverride) {
      ApplyWeatherWindToSettings();
    }
    SyncWindToActiveProfile();
    return;
  }
  m_currentProfile = m_activeProfile;
  m_targetPreset = preset;
  m_transitionDuration = std::max(transitionDuration, 0.05f);
  m_transitionProgress = 0.0f;
}

void WeatherSystem::CycleNextWeather(float transitionDuration) {
  int next = ((int)m_targetPreset + 1) % (int)WeatherPreset::COUNT;
  SetWeather(static_cast<WeatherPreset>(next), transitionDuration);
}

void WeatherSystem::SetDefaultTransitionDuration(float sec) {
  m_defaultTransitionDuration = std::clamp(sec, 0.1f, 60.0f);
}

void WeatherSystem::BlendProfiles(const WeatherProfile &a,
                                  const WeatherProfile &b, float t) {
  const float u = std::clamp(t, 0.0f, 1.0f);
  m_activeProfile.cloudCover = a.cloudCover + (b.cloudCover - a.cloudCover) * u;
  m_activeProfile.cloudFalloff =
      a.cloudFalloff + (b.cloudFalloff - a.cloudFalloff) * u;
  m_activeProfile.sunDimFactor =
      a.sunDimFactor + (b.sunDimFactor - a.sunDimFactor) * u;
  m_activeProfile.fogDensity = a.fogDensity + (b.fogDensity - a.fogDensity) * u;
  m_activeProfile.horizonHazeTint =
      Vector3LerpRGB(a.horizonHazeTint, b.horizonHazeTint, u);
  m_activeProfile.windVector = Vector3Lerp(a.windVector, b.windVector, u);
  m_activeProfile.turbulence = a.turbulence + (b.turbulence - a.turbulence) * u;
  m_activeProfile.rainIntensity =
      a.rainIntensity + (b.rainIntensity - a.rainIntensity) * u;
  m_activeProfile.windSpeed = a.windSpeed + (b.windSpeed - a.windSpeed) * u;
  m_activeProfile.windStrength =
      a.windStrength + (b.windStrength - a.windStrength) * u;
  m_activeProfile.gustIntensity =
      a.gustIntensity + (b.gustIntensity - a.gustIntensity) * u;
  m_activeProfile.gustFrequency =
      a.gustFrequency + (b.gustFrequency - a.gustFrequency) * u;
  m_activeProfile.gustVariation =
      a.gustVariation + (b.gustVariation - a.gustVariation) * u;

  if (m_cloudManualOverride) {
    m_activeProfile.cloudCover = m_manualCloudCover;
    m_activeProfile.cloudFalloff = m_manualCloudFalloff;
  }
  if (m_rainManualOverride) {
    m_activeProfile.rainIntensity = m_rainEnabled ? m_manualRainIntensity : 0.0f;
  } else if (!m_rainEnabled) {
    m_activeProfile.rainIntensity = 0.0f;
  }
}

void WeatherSystem::ApplyWeatherWindToSettings() {
  m_windSettings.directionXZ = NormalizeDirXZ(
      Vector2{m_activeProfile.windVector.x, m_activeProfile.windVector.z});
  m_windSettings.speed = m_activeProfile.windSpeed;
  m_windSettings.strength = m_activeProfile.windStrength;
  m_windSettings.turbulence = m_activeProfile.turbulence;
  m_windSettings.gustIntensity = m_activeProfile.gustIntensity;
  m_windSettings.gustFrequency = m_activeProfile.gustFrequency;
  m_windSettings.gustVariation = m_activeProfile.gustVariation;
  m_activeVerticalWindY = m_activeProfile.windVector.y;
}

void WeatherSystem::SyncWindToActiveProfile() {
  const Vector2 dir = NormalizeDirXZ(m_windSettings.directionXZ);
  m_windState.normalizedDirectionXZ = dir;

  if (!m_windSettings.enabled) {
    m_windState.effectiveStrength = 0.0f;
    m_windState.currentGustFactor = 0.0f;
    m_windState.worldWindVector = {0.0f, 0.0f, 0.0f};
    m_activeProfile.windVector = {0.0f, 0.0f, 0.0f};
    m_activeProfile.turbulence = 0.0f;
    m_activeProfile.windSpeed = 0.0f;
    m_activeProfile.windStrength = 0.0f;
    m_activeProfile.gustIntensity = 0.0f;
    m_activeProfile.gustFrequency = 0.0f;
    m_activeProfile.gustVariation = 0.0f;
    return;
  }

  const float gustMultiplier =
      1.0f + m_windState.currentGustFactor * m_windSettings.gustIntensity;
  m_windState.effectiveStrength = m_windSettings.strength * gustMultiplier;

  const float speedMag =
      std::max(0.0f, m_windSettings.speed * (4.0f + m_windSettings.strength * 6.0f));
  const Vector3 computedVel = {dir.x * speedMag * gustMultiplier,
                               m_activeVerticalWindY,
                               dir.y * speedMag * gustMultiplier};
  m_windState.worldWindVector = computedVel;

  m_activeProfile.windSpeed = m_windSettings.speed;
  m_activeProfile.windStrength = m_windSettings.strength;
  m_activeProfile.turbulence = m_windSettings.turbulence;
  m_activeProfile.gustIntensity = m_windSettings.gustIntensity;
  m_activeProfile.gustFrequency = m_windSettings.gustFrequency;
  m_activeProfile.gustVariation = m_windSettings.gustVariation;
  if (m_windManualOverride) {
    m_activeProfile.windVector = computedVel;
  } else {
    // Keep preset vector direction/magnitude smoothly synced while reflecting gusts
    m_activeProfile.windVector = {
        m_activeProfile.windVector.x * gustMultiplier,
        m_activeProfile.windVector.y,
        m_activeProfile.windVector.z * gustMultiplier};
    m_windState.worldWindVector = m_activeProfile.windVector;
  }
}

void WeatherSystem::UpdateWindInternal(float deltaTime) {
  const auto windStart = Profiler::Clock::now();

  if (m_windSettings.enabled && deltaTime > 0.0f) {
    const float dt = std::min(deltaTime, 0.25f);
    m_windTimeAccum += static_cast<double>(dt) *
                       static_cast<double>(std::max(0.0f, m_windSettings.speed));
    m_windState.animationTime = static_cast<float>(m_windTimeAccum);

    m_windState.gustPhase +=
        dt * std::max(0.0f, m_windSettings.gustFrequency) * 2.0f * PI;
    if (m_windState.gustPhase > 10000.0f) {
      m_windState.gustPhase = fmodf(m_windState.gustPhase, 2.0f * PI * 100.0f);
    }

    const float waveA = 0.5f + 0.5f * sinf(m_windState.gustPhase);
    const float waveB =
        0.5f + 0.5f * sinf(m_windState.gustPhase * 0.6180339f + 1.37f);
    const float shaped = powf(waveA, 2.2f);
    const float v = std::clamp(m_windSettings.gustVariation, 0.0f, 1.0f);
    const float targetGust =
        std::clamp(shaped * (1.0f - v * 0.5f + v * waveB), 0.0f, 1.0f);

    const float smooth = 1.0f - expf(-dt * 4.0f);
    m_windState.currentGustFactor +=
        (targetGust - m_windState.currentGustFactor) * smooth;
  } else if (!m_windSettings.enabled) {
    m_windState.currentGustFactor = 0.0f;
  }

  SyncWindToActiveProfile();

  m_lastWindCpuMs = std::chrono::duration<double, std::milli>(
                        Profiler::Clock::now() - windStart)
                        .count();
}

void WeatherSystem::BeginEngineFrame() {
  m_inEngineFrame = true;
  m_windAdvancedThisFrame = false;
  m_weatherUpdatedThisFrame = false;
  m_drewRainThisFrame = false;
}

void WeatherSystem::EnsureWindAdvanced(float deltaTime) {
  if (!m_windAdvancedThisFrame) {
    if (!m_windManualOverride) {
      ApplyWeatherWindToSettings();
    }
    UpdateWindInternal(deltaTime);
    m_windAdvancedThisFrame = true;
  }
}

void WeatherSystem::EnsureFrameSimulated(float deltaTime) {
  EnsureFrameSimulated(deltaTime, m_hasLastCameraPos
                                      ? m_lastCameraPos
                                      : Vector3{0.0f, 0.0f, 0.0f});
}

void WeatherSystem::EnsureFrameSimulated(float deltaTime,
                                         const Vector3 &cameraPos) {
  if (!m_weatherUpdatedThisFrame) {
    Update(deltaTime, cameraPos, Vector3{0.0f, 0.0f, 0.0f});
  } else {
    EnsureWindAdvanced(deltaTime);
  }
}

void WeatherSystem::Update(float deltaTime, const Vector3 &cameraPos,
                           const Vector3 &aircraftVel) {
  if (m_inEngineFrame && m_weatherUpdatedThisFrame) {
    return;
  }

  const auto updateStart = Profiler::Clock::now();
  m_weatherUpdatedThisFrame = true;

  const float safeDt =
      (std::isfinite(deltaTime) && deltaTime > 0.0f) ? deltaTime : 0.0f;

  if (m_autoWeatherEnabled && m_transitionProgress >= 1.0f) {
    m_stateTimer += safeDt;
    if (m_stateTimer >= m_stateDuration) {
      WeatherPreset nextPreset = PickNextWeatherPreset(m_currentPreset);
      SetWeather(nextPreset, 15.0f);
      ResetStateTimer();
    }
  }

  if (m_transitionProgress < 1.0f) {
    m_transitionProgress += safeDt / std::max(m_transitionDuration, 0.001f);
    if (m_transitionProgress >= 1.0f) {
      m_transitionProgress = 1.0f;
      m_currentPreset = m_targetPreset;
    }
    WeatherProfile target = GetPresetProfile(m_targetPreset);
    BlendProfiles(m_currentProfile, target, m_transitionProgress);
  } else {
    if (m_cloudManualOverride) {
      m_activeProfile.cloudCover = m_manualCloudCover;
      m_activeProfile.cloudFalloff = m_manualCloudFalloff;
    }
    if (m_rainManualOverride) {
      m_activeProfile.rainIntensity =
          m_rainEnabled ? m_manualRainIntensity : 0.0f;
    } else if (!m_rainEnabled) {
      m_activeProfile.rainIntensity = 0.0f;
    }
  }

  if (!m_windManualOverride) {
    ApplyWeatherWindToSettings();
  }
  UpdateWindInternal(safeDt);
  m_windAdvancedThisFrame = true;

  // Update Rain Particles around Camera with clamped delta & continuous boundary wrap/respawn
  const Vector3 safeCamPos =
      IsFiniteVec3(cameraPos) ? cameraPos : Vector3{0.0f, 0.0f, 0.0f};
  const Vector3 safeAircraftVel =
      IsFiniteVec3(aircraftVel) ? aircraftVel : Vector3{0.0f, 0.0f, 0.0f};

  if (m_rainEnabled && m_activeProfile.rainIntensity > 0.02f) {
    Vector3 frameCamDelta = {0.0f, 0.0f, 0.0f};
    if (m_hasLastCameraPos) {
      frameCamDelta = Vector3Subtract(safeCamPos, m_lastCameraPos);
      if (Vector3LengthSqr(frameCamDelta) > m_rainBoxSize * m_rainBoxSize) {
        frameCamDelta = {0.0f, 0.0f, 0.0f};
      }
    }
    m_lastCameraPos = safeCamPos;
    m_hasLastCameraPos = true;

    const float particleDt = std::min(safeDt, kMaxParticleFrameDt);
    const int substeps =
        std::max(1, static_cast<int>(ceilf(particleDt / kMaxParticleSubstepDt)));
    const float subDt = particleDt / static_cast<float>(substeps);
    const Vector3 subCamDelta =
        Vector3Scale(frameCamDelta, 1.0f / static_cast<float>(substeps));

    const Vector3 windVel = IsFiniteVec3(m_windState.worldWindVector)
                                ? m_windState.worldWindVector
                                : Vector3{0.0f, 0.0f, 0.0f};

    for (size_t i = 0; i < m_rainDrops.size(); ++i) {
      RainParticle &drop = m_rainDrops[i];
      const float box = (drop.boxSize > 0.001f) ? drop.boxSize : m_rainBoxSize;
      const float half = box * 0.5f;

      drop.velocity = {
          windVel.x - safeAircraftVel.x * 0.25f,
          -(drop.baseSpeed * m_rainSpeedScale) + windVel.y,
          windVel.z - safeAircraftVel.z * 0.25f};

      for (int step = 0; step < substeps; ++step) {
        if (particleDt > 0.0f) {
          drop.offset.x += drop.velocity.x * subDt - subCamDelta.x;
          drop.offset.y += drop.velocity.y * subDt - subCamDelta.y;
          drop.offset.z += drop.velocity.z * subDt - subCamDelta.z;
        }

        if (!IsFiniteVec3(drop.offset)) {
          ++drop.generation;
          drop.offset.x = HashRange(kDefaultRainSeed, static_cast<uint32_t>(i),
                                    drop.generation, 1u, -half, half);
          drop.offset.y = HashRange(kDefaultRainSeed, static_cast<uint32_t>(i),
                                    drop.generation, 2u, -half, half);
          drop.offset.z = HashRange(kDefaultRainSeed, static_cast<uint32_t>(i),
                                    drop.generation, 3u, -half, half);
          continue;
        }

        const bool exitedVertical =
            (drop.offset.y < -half) || (drop.offset.y > half);
        if (exitedVertical) {
          drop.offset.y = WrapSignedCoord(drop.offset.y, box);
          ++drop.generation;
          drop.offset.x = HashRange(kDefaultRainSeed, static_cast<uint32_t>(i),
                                    drop.generation, 1u, -half, half);
          drop.offset.z = HashRange(kDefaultRainSeed, static_cast<uint32_t>(i),
                                    drop.generation, 3u, -half, half);
        } else {
          if (drop.offset.x < -half || drop.offset.x > half) {
            drop.offset.x = WrapSignedCoord(drop.offset.x, box);
          }
          if (drop.offset.z < -half || drop.offset.z > half) {
            drop.offset.z = WrapSignedCoord(drop.offset.z, box);
          }
        }
      }
    }
  } else {
    m_hasLastCameraPos = false;
  }

  m_lastUpdateCpuMs = std::chrono::duration<double, std::milli>(
                          Profiler::Clock::now() - updateStart)
                          .count();
}

int WeatherSystem::GetActiveRainParticleCount() const {
  if (!m_rainEnabled || m_activeProfile.rainIntensity <= 0.02f) {
    return 0;
  }
  const int rawCount =
      static_cast<int>(static_cast<float>(m_rainDrops.size()) *
                       m_activeProfile.rainIntensity * m_rainDensityScale);
  return std::clamp(rawCount, 0, static_cast<int>(m_rainDrops.size()));
}

void WeatherSystem::Draw3D(const Vector3 &cameraPos) {
  m_drewRainThisFrame = true;
  if (!m_rainEnabled || m_activeProfile.rainIntensity <= 0.02f ||
      !IsFiniteVec3(cameraPos)) {
    return;
  }

  const int activeCount = GetActiveRainParticleCount();
  if (activeCount <= 0) {
    return;
  }

  JugaadRenderState savedState{};
  jugaad_rl_save_render_state(&savedState);

  rlDrawRenderBatchActive();
  rlSetShader(rlGetShaderIdDefault(), rlGetShaderLocsDefault());
  rlSetTexture(rlGetTextureIdDefault());
  rlEnableDepthTest();
  rlDisableDepthMask();
  rlDisableBackfaceCulling();
  rlEnableColorBlend();
  rlSetBlendFactorsSeparate(RL_SRC_ALPHA, RL_ONE_MINUS_SRC_ALPHA, RL_ZERO,
                            RL_ONE, RL_FUNC_ADD, RL_FUNC_ADD);
  BeginBlendMode(BLEND_CUSTOM_SEPARATE);

  // Extract true camera basis from the active 3D view matrix
  const Matrix view = rlGetMatrixModelview();
  Vector3 camRight = {view.m0, view.m4, view.m8};
  Vector3 camUp = {view.m1, view.m5, view.m9};
  Vector3 camForward = {-view.m2, -view.m6, -view.m10};

  auto SafeNormalizeOr = [](Vector3 v, Vector3 fallback) -> Vector3 {
    const float lenSq = Vector3LengthSqr(v);
    if (!std::isfinite(lenSq) || lenSq < 1.0e-6f) {
      return fallback;
    }
    return Vector3Scale(v, 1.0f / sqrtf(lenSq));
  };

  camRight = SafeNormalizeOr(camRight, {1.0f, 0.0f, 0.0f});
  camUp = SafeNormalizeOr(camUp, {0.0f, 1.0f, 0.0f});
  camForward = SafeNormalizeOr(camForward, {0.0f, 0.0f, -1.0f});

  const float intensity = std::clamp(m_activeProfile.rainIntensity, 0.0f, 1.0f);
  const float baseAlpha = std::clamp(0.32f + 0.50f * intensity, 0.0f, 0.82f);
  const unsigned char r = 212;
  const unsigned char g = 234;
  const unsigned char b = 255;

  rlBegin(RL_TRIANGLES);
  for (int i = 0; i < activeCount; i++) {
    const auto &drop = m_rainDrops[static_cast<size_t>(i)];
    if (!IsFiniteVec3(drop.offset) || drop.length <= 0.01f) {
      continue;
    }

    const Vector3 start = Vector3Add(cameraPos, drop.offset);
    const Vector3 streakVec = {drop.velocity.x * m_rainWindInfluence,
                               -drop.length,
                               drop.velocity.z * m_rainWindInfluence};
    if (!IsFiniteVec3(streakVec) || Vector3LengthSqr(streakVec) < 1.0e-6f) {
      continue;
    }

    const Vector3 end = Vector3Add(start, streakVec);
    const Vector3 mid = Vector3Add(start, Vector3Scale(streakVec, 0.5f));
    const Vector3 toDrop = Vector3Subtract(mid, cameraPos);

    const float forwardDist = Vector3DotProduct(toDrop, camForward);
    if (forwardDist < 0.35f) {
      continue;
    }

    const float dist = sqrtf(std::max(0.0f, Vector3LengthSqr(toDrop)));
    const float nearFade = SmoothStep(1.2f, 2.8f, dist);
    const float box = (drop.boxSize > 0.001f) ? drop.boxSize : m_rainBoxSize;
    const float farFade = 1.0f - SmoothStep(box * 0.42f, box * 0.55f, dist);
    const float dropAlpha = baseAlpha * nearFade * farFade;
    if (dropAlpha <= 0.01f) {
      continue;
    }

    const float projR = Vector3DotProduct(streakVec, camRight);
    const float projU = Vector3DotProduct(streakVec, camUp);
    const float projLenSq = projR * projR + projU * projU;

    Vector3 side = camRight;
    if (projLenSq > 1.0e-5f) {
      const float invProjLen = 1.0f / sqrtf(projLenSq);
      side = Vector3Add(Vector3Scale(camRight, projU * invProjLen),
                        Vector3Scale(camUp, -projR * invProjLen));
    }

    const float halfW = drop.isNear ? 0.0055f : 0.0095f;
    const Vector3 widthVec = Vector3Scale(side, halfW);

    const Vector3 p0 = Vector3Subtract(start, widthVec);
    const Vector3 p1 = Vector3Add(start, widthVec);
    const Vector3 p2 = Vector3Add(end, widthVec);
    const Vector3 p3 = Vector3Subtract(end, widthVec);

    const unsigned char a =
        static_cast<unsigned char>(std::clamp(dropAlpha, 0.0f, 1.0f) * 255.0f);

    rlCheckRenderBatchLimit(6);
    rlTexCoord2f(0.5f, 0.5f);
    rlColor4ub(r, g, b, a);
    rlVertex3f(p0.x, p0.y, p0.z);
    rlVertex3f(p1.x, p1.y, p1.z);
    rlVertex3f(p2.x, p2.y, p2.z);

    rlVertex3f(p0.x, p0.y, p0.z);
    rlVertex3f(p2.x, p2.y, p2.z);
    rlVertex3f(p3.x, p3.y, p3.z);
  }
  rlEnd();

  jugaad_rl_restore_render_state(&savedState);
}

void WeatherSystem::SetWindEnabled(bool enabled) {
  m_windSettings.enabled = enabled;
  SyncWindToActiveProfile();
}

void WeatherSystem::SetManualWindOverride(bool overrideEnabled) {
  m_windManualOverride = overrideEnabled;
  if (!m_windManualOverride) {
    SyncWindFromActiveWeather();
  }
}

void WeatherSystem::SyncWindFromActiveWeather() {
  const WeatherProfile presetRef = (m_transitionProgress < 1.0f)
                                       ? m_activeProfile
                                       : GetPresetProfile(m_currentPreset);
  if (m_transitionProgress >= 1.0f) {
    m_activeProfile.windVector = presetRef.windVector;
    m_activeProfile.windSpeed = presetRef.windSpeed;
    m_activeProfile.windStrength = presetRef.windStrength;
    m_activeProfile.turbulence = presetRef.turbulence;
    m_activeProfile.gustIntensity = presetRef.gustIntensity;
    m_activeProfile.gustFrequency = presetRef.gustFrequency;
    m_activeProfile.gustVariation = presetRef.gustVariation;
  }
  ApplyWeatherWindToSettings();
  SyncWindToActiveProfile();
}

void WeatherSystem::SetWindDirection(Vector2 dirXZ) {
  m_windSettings.directionXZ = NormalizeDirXZ(dirXZ);
  SyncWindToActiveProfile();
}

void WeatherSystem::SetWindSpeed(float speed) {
  m_windSettings.speed = std::clamp(speed, 0.0f, 10.0f);
  SyncWindToActiveProfile();
}

void WeatherSystem::SetWindStrength(float strength) {
  m_windSettings.strength = std::clamp(strength, 0.0f, 3.0f);
  SyncWindToActiveProfile();
}

void WeatherSystem::SetWindTurbulence(float turbulence) {
  m_windSettings.turbulence = std::clamp(turbulence, 0.0f, 2.0f);
  SyncWindToActiveProfile();
}

void WeatherSystem::SetGustIntensity(float intensity) {
  m_windSettings.gustIntensity = std::clamp(intensity, 0.0f, 2.0f);
  SyncWindToActiveProfile();
}

void WeatherSystem::SetGustFrequency(float frequency) {
  m_windSettings.gustFrequency = std::clamp(frequency, 0.0f, 3.0f);
  SyncWindToActiveProfile();
}

void WeatherSystem::SetGustVariation(float variation) {
  m_windSettings.gustVariation = std::clamp(variation, 0.0f, 1.0f);
  SyncWindToActiveProfile();
}

void WeatherSystem::ResetWindDefaults() {
  m_windManualOverride = false;
  m_windSettings.enabled = true;
  SyncWindFromActiveWeather();
}

void WeatherSystem::SetRainEnabled(bool enabled) {
  m_rainEnabled = enabled;
  m_hasLastCameraPos = false;
  if (!m_rainEnabled) {
    m_activeProfile.rainIntensity = 0.0f;
  } else if (m_rainManualOverride) {
    m_activeProfile.rainIntensity = m_manualRainIntensity;
  } else if (m_transitionProgress < 1.0f) {
    const float targetRain = GetPresetProfile(m_targetPreset).rainIntensity;
    m_activeProfile.rainIntensity =
        m_currentProfile.rainIntensity +
        (targetRain - m_currentProfile.rainIntensity) *
            std::clamp(m_transitionProgress, 0.0f, 1.0f);
  } else {
    m_activeProfile.rainIntensity = GetPresetProfile(m_currentPreset).rainIntensity;
  }
}

void WeatherSystem::SetRainManualOverride(bool overrideEnabled) {
  m_rainManualOverride = overrideEnabled;
  if (overrideEnabled) {
    m_manualRainIntensity = m_activeProfile.rainIntensity;
  } else if (m_transitionProgress >= 1.0f) {
    m_activeProfile.rainIntensity =
        m_rainEnabled ? GetPresetProfile(m_currentPreset).rainIntensity : 0.0f;
  }
}

void WeatherSystem::SetRainIntensity(float intensity) {
  m_manualRainIntensity = std::clamp(intensity, 0.0f, 1.0f);
  m_rainManualOverride = true;
  if (m_rainEnabled) {
    m_activeProfile.rainIntensity = m_manualRainIntensity;
  }
}

void WeatherSystem::SetRainSpeedScale(float scale) {
  m_rainSpeedScale = std::clamp(scale, 0.1f, 4.0f);
}

void WeatherSystem::SetRainDensityScale(float scale) {
  m_rainDensityScale = std::clamp(scale, 0.0f, 1.0f);
}

void WeatherSystem::SetRainWindInfluence(float influence) {
  m_rainWindInfluence = std::clamp(influence, 0.0f, 0.25f);
}

void WeatherSystem::SetManualCloudOverride(bool overrideEnabled) {
  m_cloudManualOverride = overrideEnabled;
  if (overrideEnabled) {
    m_manualCloudCover = m_activeProfile.cloudCover;
    m_manualCloudFalloff = m_activeProfile.cloudFalloff;
  } else if (m_transitionProgress >= 1.0f) {
    const WeatherProfile ref = GetPresetProfile(m_currentPreset);
    m_activeProfile.cloudCover = ref.cloudCover;
    m_activeProfile.cloudFalloff = ref.cloudFalloff;
  }
}

void WeatherSystem::SetCloudCover(float cover) {
  m_manualCloudCover = std::clamp(cover, 0.0f, 1.0f);
  m_cloudManualOverride = true;
  m_activeProfile.cloudCover = m_manualCloudCover;
}

void WeatherSystem::SetCloudFalloff(float falloff) {
  m_manualCloudFalloff = std::clamp(falloff, 0.1f, 2.0f);
  m_cloudManualOverride = true;
  m_activeProfile.cloudFalloff = m_manualCloudFalloff;
}

const char *WeatherSystem::GetPresetName(WeatherPreset preset) {
  switch (preset) {
  case WeatherPreset::CLEAR:
    return "CLEAR";
  case WeatherPreset::PARTLY_CLOUDY:
    return "PARTLY CLOUDY";
  case WeatherPreset::OVERCAST:
    return "OVERCAST";
  case WeatherPreset::DENSE_FOG:
    return "DENSE FOG";
  case WeatherPreset::STORMY_RAIN:
    return "STORMY RAIN";
  default:
    return "UNKNOWN";
  }
}

std::string WeatherSystem::GetCurrentWeatherName() const {
  return GetPresetName(m_currentPreset);
}
