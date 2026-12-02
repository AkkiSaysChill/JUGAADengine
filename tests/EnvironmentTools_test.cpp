#include "engine/DayNightCycle.h"
#include "engine/Engine.h"
#include "engine/EngineTools.h"
#include "engine/Profiler.h"
#include "engine/Renderer.h"
#include "engine/WeatherSystem.h"
#include "engine/tools/EnvironmentPanel.h"
#include "gtest/gtest.h"
#include <cmath>
#include <cstdlib>
#include <limits>

TEST(EnvironmentToolsTest, WeatherPresetsTransitionsAndAutoModeWork) {
  WeatherSystem weather;
  EXPECT_EQ(weather.GetCurrentPreset(), WeatherPreset::PARTLY_CLOUDY);
  EXPECT_TRUE(weather.IsAutoWeatherEnabled());
  EXPECT_FALSE(weather.IsTransitioning());

  // Switch preset with smooth transition duration (no 2x speedup bug)
  weather.SetWeather(WeatherPreset::STORMY_RAIN, 4.0f);
  EXPECT_TRUE(weather.IsTransitioning());
  EXPECT_EQ(weather.GetTargetPreset(), WeatherPreset::STORMY_RAIN);

  weather.Update(2.0f, Vector3{0, 0, 0}, Vector3{0, 0, 0});
  EXPECT_TRUE(weather.IsTransitioning());
  EXPECT_NEAR(weather.GetTransitionProgress(), 0.5f, 1e-4f);

  const float midRain = weather.GetActiveProfile().rainIntensity;
  EXPECT_GT(midRain, 0.1f);
  EXPECT_LT(midRain, 0.9f);

  weather.Update(2.0f, Vector3{0, 0, 0}, Vector3{0, 0, 0});
  EXPECT_FALSE(weather.IsTransitioning());
  EXPECT_EQ(weather.GetCurrentPreset(), WeatherPreset::STORMY_RAIN);
  EXPECT_NEAR(weather.GetActiveProfile().rainIntensity, 1.0f, 1e-4f);

  // Auto-weather toggle preserves current profile
  const float beforeCloud = weather.GetActiveProfile().cloudCover;
  weather.SetAutoWeatherEnabled(false);
  EXPECT_FALSE(weather.IsAutoWeatherEnabled());
  EXPECT_FLOAT_EQ(weather.GetActiveProfile().cloudCover, beforeCloud);
}

TEST(EnvironmentToolsTest, WindDirectionNormalizationGustsAndControlsWork) {
  WeatherSystem weather;
  weather.SetWindEnabled(true);
  weather.SetManualWindOverride(true);

  weather.SetWindDirection(Vector2{3.0f, 4.0f});
  const auto &runtime = weather.GetWindRuntimeState();
  EXPECT_NEAR(runtime.normalizedDirectionXZ.x, 0.6f, 1e-5f);
  EXPECT_NEAR(runtime.normalizedDirectionXZ.y, 0.8f, 1e-5f);

  weather.SetWindSpeed(2.0f);
  weather.SetWindStrength(1.0f);
  weather.SetGustIntensity(0.8f);
  weather.SetGustFrequency(0.5f);

  const float t0 = runtime.animationTime;
  weather.EnsureWindAdvanced(0.5f);
  EXPECT_GT(weather.GetWindRuntimeState().animationTime, t0);
  EXPECT_GE(weather.GetWindRuntimeState().effectiveStrength, 1.0f);

  // Disabling wind zeroes effective deformation while preserving config
  weather.SetWindEnabled(false);
  EXPECT_FALSE(weather.IsWindEnabled());
  EXPECT_FLOAT_EQ(weather.GetWindRuntimeState().effectiveStrength, 0.0f);
  EXPECT_FLOAT_EQ(weather.GetWindRuntimeState().currentGustFactor, 0.0f);

  // Re-enable restores deformation strength
  weather.SetWindEnabled(true);
  EXPECT_GE(weather.GetWindRuntimeState().effectiveStrength, 1.0f);

  // Weather preset integration updates wind when manual override is cleared
  weather.SetManualWindOverride(false);
  weather.SetWeather(WeatherPreset::STORMY_RAIN, 1.0f);
  weather.Update(1.0f, Vector3{0, 0, 0}, Vector3{0, 0, 0});
  const float stormStr = weather.GetWindSettings().strength;
  weather.SetWeather(WeatherPreset::CLEAR, 2.0f);
  weather.Update(1.0f, Vector3{0, 0, 0}, Vector3{0, 0, 0});
  const float midStr = weather.GetWindSettings().strength;
  weather.Update(1.0f, Vector3{0, 0, 0}, Vector3{0, 0, 0});
  const float clearStr = weather.GetWindSettings().strength;
  EXPECT_GT(stormStr, midStr);
  EXPECT_GT(midStr, clearStr);
}

TEST(EnvironmentToolsTest, RainAndCloudOverridesModifyWeatherSystemDirectly) {
  WeatherSystem weather;
  weather.Initialize(100);
  EXPECT_EQ(weather.GetRainParticleCapacity(), 100);

  // Override rain intensity & density
  weather.SetRainEnabled(true);
  weather.SetRainIntensity(0.8f);
  weather.SetRainDensityScale(0.5f);
  weather.SetRainSpeedScale(2.0f);
  weather.SetRainWindInfluence(0.1f);
  EXPECT_TRUE(weather.IsRainManualOverride());
  EXPECT_FLOAT_EQ(weather.GetActiveProfile().rainIntensity, 0.8f);
  EXPECT_EQ(weather.GetActiveRainParticleCount(), 40); // 100 * 0.8 * 0.5

  weather.SetRainEnabled(false);
  EXPECT_EQ(weather.GetActiveRainParticleCount(), 0);
  weather.SetRainEnabled(true);
  EXPECT_EQ(weather.GetActiveRainParticleCount(), 40);

  // Immediate preset snap (transitionDuration == 0) activates rain right away
  weather.SetRainManualOverride(false);
  weather.SetWeather(WeatherPreset::STORMY_RAIN, 0.0f);
  EXPECT_FALSE(weather.IsTransitioning());
  EXPECT_EQ(weather.GetCurrentPreset(), WeatherPreset::STORMY_RAIN);
  EXPECT_FLOAT_EQ(weather.GetActiveProfile().rainIntensity, 1.0f);
  EXPECT_EQ(weather.GetActiveRainParticleCount(), 50); // 100 * 1.0 * 0.5

  // Rain simulation update wraps particles cleanly within box bounds even on large steps
  weather.BeginEngineFrame();
  EXPECT_FALSE(weather.DidDrawThisFrame());
  weather.Update(0.5f, Vector3{0, 0, 0}, Vector3{10.0f, 0.0f, -5.0f});
  weather.Update(2.5f, Vector3{0, 0, 0}, Vector3{120.0f, 0.0f, -80.0f});
  weather.EnsureFrameSimulated(0.1f);
  EXPECT_EQ(weather.GetActiveRainParticleCount(), 50);

  // Manual cloud override
  weather.SetCloudCover(0.9f);
  weather.SetCloudFalloff(0.4f);
  EXPECT_TRUE(weather.IsManualCloudOverride());
  EXPECT_FLOAT_EQ(weather.GetActiveProfile().cloudCover, 0.9f);
  EXPECT_FLOAT_EQ(weather.GetActiveProfile().cloudFalloff, 0.4f);
}

TEST(EnvironmentToolsTest, VegetationAndEnvironmentSettingsDefaultsAndCleanup) {
  FogSettings fog;
  EXPECT_GT(fog.density, 0.0f);
  EXPECT_GT(fog.endDist, fog.startDist);

  CloudSettings clouds;
  EXPECT_EQ(clouds.resolutionDivisor, 4);
  EXPECT_GT(clouds.maxAltitude, clouds.minAltitude);
  EXPECT_TRUE(clouds.followWorldWind);

  VegetationWindTuning veg;
  EXPECT_FALSE(veg.useVertexMaskWhenAvailable);
  EXPECT_GT(veg.grassBend, veg.treeBend);
  EXPECT_GT(veg.grassFlutter, veg.treeFlutter);

  EnvironmentDebugSettings dbg;
  EXPECT_FALSE(dbg.HasAnyActive());
  dbg.enabled = true;
  EXPECT_TRUE(dbg.HasAnyActive());
  dbg.Reset();
  EXPECT_FALSE(dbg.enabled);
  EXPECT_FALSE(dbg.HasAnyActive());

  // Verify DayNight + EngineTools disabled safety
  Engine engine;
  EXPECT_FALSE(engine.m_engineTools);
  EXPECT_FLOAT_EQ(engine.GetDayNightCycle().GetTime(),
                  DayNightCycle::kDefaultTimeOfDay);
  EngineTools tools;
  EXPECT_FALSE(tools.IsInitialized());
  tools.Draw3D();
  tools.Shutdown();
  EXPECT_FALSE(tools.IsInitialized());
}

TEST(EnvironmentToolsTest, RainSimulationIsDeterministicFrameRateStableAndBounded) {
  // 1. Deterministic initialization independent of global rand()
  WeatherSystem a;
  WeatherSystem b;
  std::srand(12345);
  (void)std::rand();
  a.Initialize(120);
  std::srand(99999);
  b.Initialize(120);

  const auto &pa0 = a.GetRainParticles();
  const auto &pb0 = b.GetRainParticles();
  ASSERT_EQ(pa0.size(), 120u);
  ASSERT_EQ(pb0.size(), 120u);

  int nearCount = 0;
  int farCount = 0;
  for (size_t i = 0; i < pa0.size(); ++i) {
    EXPECT_FLOAT_EQ(pa0[i].offset.x, pb0[i].offset.x);
    EXPECT_FLOAT_EQ(pa0[i].offset.y, pb0[i].offset.y);
    EXPECT_FLOAT_EQ(pa0[i].offset.z, pb0[i].offset.z);
    EXPECT_FLOAT_EQ(pa0[i].baseSpeed, pb0[i].baseSpeed);
    EXPECT_FLOAT_EQ(pa0[i].length, pb0[i].length);
    EXPECT_EQ(pa0[i].isNear, pb0[i].isNear);
    if (pa0[i].isNear) {
      ++nearCount;
      EXPECT_LE(std::fabs(pa0[i].offset.x), 10.0f + 1e-4f);
      EXPECT_LE(std::fabs(pa0[i].offset.y), 10.0f + 1e-4f);
      EXPECT_LE(std::fabs(pa0[i].offset.z), 10.0f + 1e-4f);
    } else {
      ++farCount;
      EXPECT_LE(std::fabs(pa0[i].offset.x), 24.0f + 1e-4f);
      EXPECT_LE(std::fabs(pa0[i].offset.y), 24.0f + 1e-4f);
      EXPECT_LE(std::fabs(pa0[i].offset.z), 24.0f + 1e-4f);
    }
  }
  EXPECT_EQ(nearCount, 60);
  EXPECT_EQ(farCount, 60);

  // 2. Stable movement at different frame rates (60 Hz vs 30 Hz) & wind direction influence
  auto configureSteadyStorm = [](WeatherSystem &w) {
    w.SetAutoWeatherEnabled(false);
    w.SetWeather(WeatherPreset::STORMY_RAIN, 0.0f);
    w.SetManualWindOverride(true);
    w.SetWindDirection(Vector2{3.0f, 4.0f}); // (0.6, 0.8)
    w.SetWindSpeed(2.0f);
    w.SetWindStrength(1.0f);
    w.SetGustIntensity(0.0f);
  };
  configureSteadyStorm(a);
  configureSteadyStorm(b);

  for (int i = 0; i < 6; ++i) {
    a.Update(1.0f / 60.0f, Vector3{0, 0, 0}, Vector3{0, 0, 0});
  }
  for (int i = 0; i < 3; ++i) {
    b.Update(1.0f / 30.0f, Vector3{0, 0, 0}, Vector3{0, 0, 0});
  }

  for (size_t i = 0; i < a.GetRainParticles().size(); ++i) {
    const auto &da = a.GetRainParticles()[i];
    const auto &db = b.GetRainParticles()[i];
    EXPECT_NEAR(da.offset.x, db.offset.x, 1e-3f);
    EXPECT_NEAR(da.offset.y, db.offset.y, 1e-3f);
    EXPECT_NEAR(da.offset.z, db.offset.z, 1e-3f);
    EXPECT_GT(da.velocity.x, 0.0f);
    EXPECT_GT(da.velocity.z, 0.0f);
    EXPECT_LT(da.velocity.y, 0.0f);
    EXPECT_NEAR(da.velocity.x / 0.6f, da.velocity.z / 0.8f, 1e-4f);
  }

  // 3. No duplicate simulation within one engine frame
  a.BeginEngineFrame();
  a.Update(0.02f, Vector3{0, 0, 0}, Vector3{0, 0, 0});
  const std::vector<RainParticle> afterFirstUpdate = a.GetRainParticles();
  a.Update(0.02f, Vector3{5.0f, 0.0f, 5.0f}, Vector3{0, 0, 0});
  a.EnsureFrameSimulated(0.02f, Vector3{5.0f, 0.0f, 5.0f});
  for (size_t i = 0; i < afterFirstUpdate.size(); ++i) {
    EXPECT_FLOAT_EQ(a.GetRainParticles()[i].offset.x, afterFirstUpdate[i].offset.x);
    EXPECT_FLOAT_EQ(a.GetRainParticles()[i].offset.y, afterFirstUpdate[i].offset.y);
    EXPECT_FLOAT_EQ(a.GetRainParticles()[i].offset.z, afterFirstUpdate[i].offset.z);
    EXPECT_EQ(a.GetRainParticles()[i].generation, afterFirstUpdate[i].generation);
  }

  // 4. Large delta-time clamp, continuous wrapping/respawning, & NaN/Inf safety
  a.BeginEngineFrame();
  a.Update(12.0f, Vector3{1.0f, 0.0f, -1.0f}, Vector3{0, 0, 0});
  const float nanVal = std::numeric_limits<float>::quiet_NaN();
  a.BeginEngineFrame();
  a.Update(nanVal, Vector3{nanVal, 0.0f, 0.0f}, Vector3{nanVal, 0.0f, 0.0f});
  for (int step = 0; step < 30; ++step) {
    a.BeginEngineFrame();
    a.Update(0.05f, Vector3{step * 0.8f, 0.0f, -step * 0.4f},
             Vector3{20.0f, 0.0f, 0.0f});
  }
  uint32_t respawnedCount = 0;
  for (const auto &drop : a.GetRainParticles()) {
    EXPECT_TRUE(std::isfinite(drop.offset.x));
    EXPECT_TRUE(std::isfinite(drop.offset.y));
    EXPECT_TRUE(std::isfinite(drop.offset.z));
    EXPECT_TRUE(std::isfinite(drop.velocity.x));
    EXPECT_TRUE(std::isfinite(drop.velocity.y));
    EXPECT_TRUE(std::isfinite(drop.velocity.z));
    const float half = drop.boxSize * 0.5f;
    EXPECT_LE(std::fabs(drop.offset.x), half + 1e-4f);
    EXPECT_LE(std::fabs(drop.offset.y), half + 1e-4f);
    EXPECT_LE(std::fabs(drop.offset.z), half + 1e-4f);
    if (drop.generation > 0) {
      ++respawnedCount;
    }
  }
  EXPECT_GT(respawnedCount, 0u);
  EXPECT_EQ(a.GetActiveRainParticleCount(), 120);

  // 5. Disable & re-enable does not apply accumulated jump from camera travel while disabled
  const RainParticle refBeforeDisable = a.GetRainParticles()[0];
  a.SetRainEnabled(false);
  EXPECT_EQ(a.GetActiveRainParticleCount(), 0);
  a.BeginEngineFrame();
  a.Update(0.05f, Vector3{500.0f, 20.0f, -500.0f}, Vector3{0, 0, 0});
  EXPECT_FLOAT_EQ(a.GetRainParticles()[0].offset.x, refBeforeDisable.offset.x);
  EXPECT_FLOAT_EQ(a.GetRainParticles()[0].offset.y, refBeforeDisable.offset.y);
  a.SetRainEnabled(true);
  EXPECT_EQ(a.GetActiveRainParticleCount(), 120);
  a.BeginEngineFrame();
  a.Update(0.01f, Vector3{500.0f, 20.0f, -500.0f}, Vector3{0, 0, 0});
  EXPECT_NEAR(a.GetRainParticles()[0].offset.x,
              refBeforeDisable.offset.x + a.GetRainParticles()[0].velocity.x * 0.01f,
              1e-3f);
}
