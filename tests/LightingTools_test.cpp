#include "engine/DayNightCycle.h"
#include "engine/Engine.h"
#include "engine/EngineTools.h"
#include "engine/GameObject.h"
#include "engine/GameObjectManager.h"
#include "engine/LightComponent.h"
#include "engine/LightingDiagnostics.h"
#include "engine/Profiler.h"
#include "engine/Renderer.h"
#include "gtest/gtest.h"
#include "raymath.h"
#include <cmath>
#include <cstring>
#include <memory>

TEST(LightingToolsTest,
     EnumeratesLightsClassifiesTypesAndTracksRendererCapacityLimit) {
  GameObjectManager scene;
  LightingDiagnosticSnapshot snapshot;

  // Create 18 enabled lights (10 point + 8 spot) plus 2 disabled lights
  // across multiple GameObjects, exceeding Renderer::kMaxGatheredLights (16).
  for (int i = 0; i < 9; ++i) {
    auto obj = std::make_shared<GameObject>();
    obj->name = "Rig_" + std::to_string(i);
    obj->position = {static_cast<float>(i), 2.0f, 0.0f};
    auto lc = obj->AddComponent<LightComponent>();
    lc->AddLight(LightPreset::LANTERN, Vector3{0.0f, 1.0f, 0.0f});
    lc->AddLight(LightPreset::STREET_LIGHT, Vector3{1.0f, 0.0f, 0.0f});
    scene.AddGameObject(obj);
  }

  auto extraObj = std::make_shared<GameObject>();
  // Unnamed GameObject (keeps default "GameObject" -> uses runtime fallback ID)
  auto extraLc = extraObj->AddComponent<LightComponent>();
  extraLc->AddLight(LightPreset::LIGHT_BULB); // #19 enabled (over limit)
  auto &disabledPoint = extraLc->AddLight(LightPreset::LANTERN);
  disabledPoint.SetEnabled(false);
  auto &disabledSpot = extraLc->AddLight(LightPreset::FLASHLIGHT);
  disabledSpot.SetEnabled(false);
  scene.AddGameObject(extraObj);

  CollectLightingDiagnostics(scene, Renderer::kMaxGatheredLights, 0.0,
                             snapshot);
  const LightingSummaryStats &s = snapshot.stats;

  EXPECT_EQ(s.maxSupportedLights, Renderer::kMaxGatheredLights);
  EXPECT_EQ(s.totalComponents, 10);
  EXPECT_EQ(s.totalLights, 21);
  EXPECT_EQ(s.enabledLights, 19);
  EXPECT_EQ(s.disabledLights, 2);
  EXPECT_EQ(s.pointLights, 11);
  EXPECT_EQ(s.spotLights, 10);
  EXPECT_EQ(s.gatheredLights, 16);
  EXPECT_EQ(s.skippedOverLimitLights, 3);

  ASSERT_EQ(snapshot.lights.size(), 21u);
  EXPECT_STREQ(snapshot.lights[0].ownerName.data(), "Rig_0");
  EXPECT_TRUE(snapshot.lights[0].hasCustomName);
  EXPECT_TRUE(snapshot.lights[0].gatheredByRenderer);
  EXPECT_FALSE(snapshot.lights[0].skippedOverLimit);

  // Light #18 (index 18) is enabled but exceeds the 16-light cap
  EXPECT_FALSE(snapshot.lights[18].hasCustomName);
  EXPECT_EQ(std::strncmp(snapshot.lights[18].ownerName.data(), "Light #", 7),
            0);
  EXPECT_FALSE(snapshot.lights[18].gatheredByRenderer);
  EXPECT_TRUE(snapshot.lights[18].skippedOverLimit);

  // Disabled lights are neither gathered nor marked as over-limit
  EXPECT_FALSE(snapshot.lights[19].enabled);
  EXPECT_FALSE(snapshot.lights[19].gatheredByRenderer);
  EXPECT_FALSE(snapshot.lights[19].skippedOverLimit);
}

TEST(LightingToolsTest, InspectsAndSafelyModifiesLightPropertiesAndPresets) {
  GameObjectManager scene;
  auto obj = std::make_shared<GameObject>();
  obj->name = "SpotLamp";
  obj->position = {10.0f, 5.0f, -3.0f};
  auto lc = obj->AddComponent<LightComponent>(LightPreset::FLASHLIGHT,
                                              Vector3{0.0f, 1.0f, 0.0f});
  scene.AddGameObject(obj);

  LightingDiagnosticSnapshot snapshot;
  CollectLightingDiagnostics(scene, Renderer::kMaxGatheredLights, 0.0,
                             snapshot);
  ASSERT_EQ(snapshot.lights.size(), 1u);

  const LightRuntimeKey key = snapshot.lights[0].key;
  ASSERT_TRUE(key.IsValid());
  EXPECT_EQ(snapshot.lights[0].type, LightType::SPOT);
  EXPECT_FLOAT_EQ(snapshot.lights[0].worldPosition.x, 10.0f);
  EXPECT_FLOAT_EQ(snapshot.lights[0].worldPosition.y, 6.0f);
  EXPECT_FLOAT_EQ(snapshot.lights[0].worldPosition.z, -3.0f);

  MutableLightHandle handle = FindMutableLightSource(scene, key);
  ASSERT_TRUE(handle.IsValid());

  // Property setters enforce clamping and valid inner/outer ordering
  handle.source->SetIntensity(-5.0f);
  EXPECT_FLOAT_EQ(handle.source->intensity, 0.0f);
  handle.source->SetRadius(0.0f);
  EXPECT_FLOAT_EQ(handle.source->radius, 0.1f);
  handle.source->SetColorRGB(Vector3{2.0f, -0.5f, 0.4f});
  EXPECT_FLOAT_EQ(handle.source->color.x, 1.0f);
  EXPECT_FLOAT_EQ(handle.source->color.y, 0.0f);
  EXPECT_FLOAT_EQ(handle.source->color.z, 0.4f);

  // Outer angle must stay >= inner angle so shader smoothstep eps stays valid
  handle.source->SetConeAnglesDeg(30.0f, 15.0f);
  EXPECT_NEAR(handle.source->GetInnerConeAngleDeg(), 30.0f, 0.01f);
  EXPECT_NEAR(handle.source->GetOuterConeAngleDeg(), 30.0f, 0.01f);
  EXPECT_GE(handle.source->innerCutoff, handle.source->outerCutoff);

  handle.source->SetLocalDirection(Vector3{0.0f, -2.0f, 0.0f});
  EXPECT_NEAR(handle.source->localDirection.y, -1.0f, 1e-5f);

  handle.source->SetFlicker(true, 0.2f, 12.0f);
  EXPECT_TRUE(handle.source->IsFlickerEnabled());

  // Preset compatibility and safe application preserving enabled & localOffset
  EXPECT_TRUE(
      IsPresetCompatibleWithType(LightPreset::STREET_LIGHT, LightType::SPOT));
  EXPECT_FALSE(
      IsPresetCompatibleWithType(LightPreset::LANTERN, LightType::SPOT));

  handle.source->ApplyPreset(LightPreset::STREET_LIGHT);
  EXPECT_EQ(handle.source->type, LightType::SPOT);
  EXPECT_FLOAT_EQ(handle.source->intensity, 2.6f);
  EXPECT_FLOAT_EQ(handle.source->localOffset.y, 1.0f);
  EXPECT_TRUE(handle.source->enabled);

  // Switching to LIGHT_BULB clears leftover flicker from STREET_LIGHT cleanly
  handle.source->ApplyPreset(LightPreset::LIGHT_BULB);
  EXPECT_EQ(handle.source->type, LightType::POINT);
  EXPECT_FALSE(handle.source->IsFlickerEnabled());
  EXPECT_FLOAT_EQ(handle.source->flickerAmount, 0.0f);

  // Destroying the GameObject invalidates the key cleanly without crashing
  scene.RemoveGameObject(obj);
  obj.reset();
  MutableLightHandle staleHandle = FindMutableLightSource(scene, key);
  EXPECT_FALSE(staleHandle.IsValid());

  CollectLightingDiagnostics(scene, Renderer::kMaxGatheredLights, 0.0,
                             snapshot);
  EXPECT_EQ(snapshot.stats.totalLights, 0);
  EXPECT_TRUE(snapshot.lights.empty());
}

TEST(LightingToolsTest, DayNightCycleTimePauseStepAndResetWorkAccurately) {
  DayNightCycle cycle;
  EXPECT_FLOAT_EQ(cycle.GetTime(), DayNightCycle::kDefaultTimeOfDay);
  EXPECT_FLOAT_EQ(cycle.GetTimeScale(), DayNightCycle::kDefaultTimeScale);
  EXPECT_FALSE(cycle.IsPaused());
  EXPECT_TRUE(cycle.IsAutoProgressEnabled());
  EXPECT_FALSE(cycle.GetCurrentLighting().isNight);

  // Pause prevents Update from changing time
  cycle.SetPaused(true);
  EXPECT_FALSE(cycle.IsAutoProgressEnabled());
  cycle.Update(5.0f);
  EXPECT_FLOAT_EQ(cycle.GetTime(), 12.0f);

  // StepTime still allows manual scrubbing while paused, wrapping 24h cleanly
  cycle.StepTime(13.0f);
  EXPECT_NEAR(cycle.GetTime(), 1.0f, 1e-4f);
  EXPECT_TRUE(cycle.GetCurrentLighting().isNight);

  // Time scale change takes effect when unpaused
  cycle.SetPaused(false);
  cycle.SetTimeScale(0.5f);
  EXPECT_TRUE(cycle.IsAutoProgressEnabled());
  cycle.Update(4.0f); // +2.0 hours -> 3.0h
  EXPECT_NEAR(cycle.GetTime(), 3.0f, 1e-4f);

  cycle.SetTimeScale(-1.0f); // clamped >= 0
  EXPECT_FLOAT_EQ(cycle.GetTimeScale(), 0.0f);
  EXPECT_FALSE(cycle.IsAutoProgressEnabled());

  cycle.Reset();
  EXPECT_FLOAT_EQ(cycle.GetTime(), DayNightCycle::kDefaultTimeOfDay);
  EXPECT_FLOAT_EQ(cycle.GetTimeScale(), DayNightCycle::kDefaultTimeScale);
  EXPECT_FALSE(cycle.IsPaused());
  EXPECT_FALSE(cycle.GetCurrentLighting().isNight);
}

TEST(LightingToolsTest,
     ShadowStatsDebugSettingsAndDisabledEngineToolsAreSafe) {
  LightingFrameStats frameStats;
  EXPECT_EQ(frameStats.maxSupportedLights, Renderer::kMaxGatheredLights);
  EXPECT_EQ(frameStats.shadowMapResolution,
            Renderer::kDefaultShadowMapResolution);
  EXPECT_EQ(frameStats.gatheredLights, 0);
  EXPECT_EQ(frameStats.skippedOverLimitLights, 0);

  LightDebugSettings debugCfg;
  EXPECT_FALSE(debugCfg.enabled);
  EXPECT_FALSE(debugCfg.HasAnyActive());

  debugCfg.enabled = true;
  EXPECT_TRUE(debugCfg.HasAnyActive());
  debugCfg.Reset();
  EXPECT_FALSE(debugCfg.enabled);
  EXPECT_FALSE(debugCfg.HasAnyActive());
  EXPECT_TRUE(debugCfg.showPointRadius);
  EXPECT_TRUE(debugCfg.showSpotCones);
  EXPECT_FALSE(debugCfg.includeDisabled);

  // Disabled EngineTools keeps EngineTools uninitialized and draws nothing
  Engine engine;
  EXPECT_FALSE(engine.m_engineTools);
  EngineTools tools;
  EXPECT_FALSE(tools.IsInitialized());
  tools.Draw3D();
  tools.Shutdown();
  EXPECT_FALSE(tools.IsInitialized());
}
