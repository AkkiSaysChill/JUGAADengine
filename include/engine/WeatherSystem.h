#pragma once

#include "raylib.h"
#include "raymath.h"
#include <cstdint>
#include <random>
#include <string>
#include <vector>

enum class WeatherPreset {
  CLEAR = 0,
  PARTLY_CLOUDY,
  OVERCAST,
  DENSE_FOG,
  STORMY_RAIN,
  COUNT
};

struct WeatherProfile {
  float cloudCover;        // 0.0 (clear) to 1.0 (thick overcast)
  float cloudFalloff;      // Softness / edge contrast
  float sunDimFactor;      // Multiplier on sunlight/moonlight
  float fogDensity;        // Distance fog thickness
  Vector3 horizonHazeTint; // Sky/horizon blend tint
  Vector3 windVector;      // In-world wind velocity in m/s (X, Y, Z)
  float turbulence;        // Irregularity / shake factor [0..1+]
  float rainIntensity;     // 0.0 (dry) to 1.0 (torrential downpour)

  // Extended per-preset wind shaping parameters
  float windSpeed = 1.5f;
  float windStrength = 0.45f;
  float gustIntensity = 0.30f;
  float gustFrequency = 0.22f;
  float gustVariation = 0.35f;
};

struct WindSettings {
  bool enabled = true;
  Vector2 directionXZ = {0.857f, -0.514f}; // Normalized X/Z direction
  float speed = 1.5f;                      // Oscillation speed multiplier
  float strength = 0.45f;                  // Vegetation bending multiplier
  float turbulence = 0.12f;                // Irregular high-frequency sway
  float gustIntensity = 0.30f;             // Extra surge amplitude during gusts
  float gustFrequency = 0.22f;             // Cycles per second
  float gustVariation = 0.35f;             // Variation between gust peaks
};

struct WindRuntimeState {
  float animationTime = 0.0f;
  float gustPhase = 0.0f;
  float currentGustFactor = 0.0f; // Smooth [0..1] gust envelope
  float effectiveStrength = 0.0f; // strength * (1 + gustFactor * gustIntensity)
  Vector2 normalizedDirectionXZ = {0.857f, -0.514f};
  Vector3 worldWindVector = {5.0f, 0.0f, -3.0f};
};

struct RainParticle {
  Vector3 offset;   // Position relative to camera box
  Vector3 velocity; // World-space particle velocity (m/s)
  float baseSpeed;  // Persistent base fall rate (m/s)
  float length;     // Streak segment length (m)
  float boxSize = 48.0f;
  uint32_t generation = 0;
  bool isNear = false;
};

class WeatherSystem {
public:
  static constexpr uint32_t kDefaultRainSeed = 0x5241494Eu;

  WeatherSystem();

  void Initialize(int rainDropCount = 1200);
  void Update(float deltaTime, const Vector3 &cameraPos,
              const Vector3 &aircraftVel);
  // Advances wind simulation only when active scene does not call Update()
  void BeginEngineFrame();
  void EnsureWindAdvanced(float deltaTime);
  void EnsureFrameSimulated(float deltaTime);
  void EnsureFrameSimulated(float deltaTime, const Vector3 &cameraPos);
  void Draw3D(const Vector3 &cameraPos);
  bool DidDrawThisFrame() const { return m_drewRainThisFrame; }
  const std::vector<RainParticle> &GetRainParticles() const {
    return m_rainDrops;
  }

  void SetWeather(WeatherPreset preset, float transitionDuration = 4.0f);
  void CycleNextWeather(float transitionDuration = 4.0f);

  WeatherPreset GetCurrentPreset() const { return m_currentPreset; }
  WeatherPreset GetTargetPreset() const { return m_targetPreset; }
  std::string GetCurrentWeatherName() const;
  static const char *GetPresetName(WeatherPreset preset);
  const WeatherProfile &GetActiveProfile() const { return m_activeProfile; }

  bool IsTransitioning() const { return m_transitionProgress < 1.0f; }
  float GetTransitionProgress() const { return m_transitionProgress; }
  float GetTransitionDuration() const { return m_transitionDuration; }
  void SetDefaultTransitionDuration(float sec);
  float GetDefaultTransitionDuration() const {
    return m_defaultTransitionDuration;
  }

  void SetAutoWeatherEnabled(bool enabled) { m_autoWeatherEnabled = enabled; }
  bool IsAutoWeatherEnabled() const { return m_autoWeatherEnabled; }

  void SetWeatherDurationRange(float minSeconds, float maxSeconds) {
    m_minDuration = (minSeconds >= 5.0f) ? minSeconds : 5.0f;
    m_maxDuration = (maxSeconds >= m_minDuration) ? maxSeconds : m_minDuration;
  }
  float GetMinDuration() const { return m_minDuration; }
  float GetMaxDuration() const { return m_maxDuration; }
  float GetStateTimer() const { return m_stateTimer; }
  float GetStateDuration() const { return m_stateDuration; }

  void ResetStateTimer();

  // Engine-wide wind API
  const WindSettings &GetWindSettings() const { return m_windSettings; }
  const WindRuntimeState &GetWindRuntimeState() const { return m_windState; }

  void SetWindEnabled(bool enabled);
  bool IsWindEnabled() const { return m_windSettings.enabled; }

  void SetManualWindOverride(bool overrideEnabled);
  bool IsManualWindOverride() const { return m_windManualOverride; }
  void SyncWindFromActiveWeather();

  void SetWindDirection(Vector2 dirXZ);
  void SetWindSpeed(float speed);
  void SetWindStrength(float strength);
  void SetWindTurbulence(float turbulence);
  void SetGustIntensity(float intensity);
  void SetGustFrequency(float frequency);
  void SetGustVariation(float variation);
  void ResetWindDefaults();

  // Rain controls (reusing existing WeatherSystem particle volume)
  void SetRainEnabled(bool enabled);
  bool IsRainEnabled() const { return m_rainEnabled; }
  void SetRainManualOverride(bool overrideEnabled);
  bool IsRainManualOverride() const { return m_rainManualOverride; }
  void SetRainIntensity(float intensity);
  void SetRainSpeedScale(float scale);
  float GetRainSpeedScale() const { return m_rainSpeedScale; }
  void SetRainDensityScale(float scale);
  float GetRainDensityScale() const { return m_rainDensityScale; }
  void SetRainWindInfluence(float influence);
  float GetRainWindInfluence() const { return m_rainWindInfluence; }
  int GetRainParticleCapacity() const {
    return static_cast<int>(m_rainDrops.size());
  }
  int GetActiveRainParticleCount() const;

  // Cloud / haze overrides layered cleanly on active weather
  void SetManualCloudOverride(bool overrideEnabled);
  bool IsManualCloudOverride() const { return m_cloudManualOverride; }
  void SetCloudCover(float cover);
  void SetCloudFalloff(float falloff);

  // Diagnostics CPU timings (last step)
  double GetLastUpdateCpuMs() const { return m_lastUpdateCpuMs; }
  double GetLastWindCpuMs() const { return m_lastWindCpuMs; }

private:
  void UpdateWindInternal(float deltaTime);
  void ApplyWeatherWindToSettings();
  void SyncWindToActiveProfile();
  WeatherProfile GetPresetProfile(WeatherPreset preset) const;
  void BlendProfiles(const WeatherProfile &a, const WeatherProfile &b, float t);

  WeatherPreset m_currentPreset;
  WeatherPreset m_targetPreset;
  float m_transitionDuration;
  float m_defaultTransitionDuration = 4.0f;
  float m_transitionProgress;

  WeatherProfile m_currentProfile;
  WeatherProfile m_activeProfile;

  WindSettings m_windSettings{};
  WindRuntimeState m_windState{};
  double m_windTimeAccum = 0.0;
  float m_activeVerticalWindY = 0.0f;
  bool m_windManualOverride = false;
  bool m_windAdvancedThisFrame = false;
  bool m_inEngineFrame = false;
  bool m_weatherUpdatedThisFrame = false;
  bool m_drewRainThisFrame = false;

  // Deterministic RNG & camera continuity state
  mutable std::mt19937 m_weatherRng{0x57454154u};
  std::mt19937 m_rainRng{kDefaultRainSeed};
  Vector3 m_lastCameraPos{0.0f, 0.0f, 0.0f};
  bool m_hasLastCameraPos = false;

  // Rain settings
  std::vector<RainParticle> m_rainDrops;
  float m_rainBoxSize;
  bool m_rainEnabled = true;
  bool m_rainManualOverride = false;
  float m_manualRainIntensity = 0.0f;
  float m_rainSpeedScale = 1.0f;
  float m_rainDensityScale = 1.0f;
  float m_rainWindInfluence = 0.04f;

  // Manual cloud parameter override
  bool m_cloudManualOverride = false;
  float m_manualCloudCover = 0.40f;
  float m_manualCloudFalloff = 0.95f;

  WeatherPreset PickNextWeatherPreset(WeatherPreset current) const;

  bool m_autoWeatherEnabled = true;
  float m_stateTimer = 0.0f;
  float m_stateDuration = 180.0f;
  float m_minDuration = 120.0f;
  float m_maxDuration = 300.0f;

  double m_lastUpdateCpuMs = 0.0;
  double m_lastWindCpuMs = 0.0;
};
