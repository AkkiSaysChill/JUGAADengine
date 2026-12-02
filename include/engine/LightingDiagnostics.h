#pragma once

#include "engine/LightComponent.h"
#include "raylib.h"
#include <array>
#include <cstdint>
#include <vector>

class GameObject;
class GameObjectManager;

struct LightRuntimeKey {
  uint64_t componentId = 0;
  uint32_t lightIndex = 0;

  bool IsValid() const { return componentId != 0; }

  bool operator==(const LightRuntimeKey &other) const {
    return componentId == other.componentId && lightIndex == other.lightIndex;
  }

  bool operator!=(const LightRuntimeKey &other) const {
    return !(*this == other);
  }
};

struct LightingSummaryStats {
  int maxSupportedLights = 16;
  int totalComponents = 0;
  int totalLights = 0;
  int enabledLights = 0;
  int disabledLights = 0;
  int pointLights = 0;
  int spotLights = 0;
  int gatheredLights = 0;
  int skippedOverLimitLights = 0;
};

struct LightSourceSnapshot {
  LightRuntimeKey key{};
  std::array<char, 64> ownerName{};
  bool hasCustomName = false;
  LightType type = LightType::POINT;
  bool enabled = true;

  Vector3 color = {1.0f, 1.0f, 1.0f};
  float intensity = 1.0f;
  float currentIntensity = 1.0f;
  float radius = 1.0f;

  Vector3 localOffset = {0.0f, 0.0f, 0.0f};
  Vector3 localDirection = {0.0f, -1.0f, 0.0f};
  Vector3 worldPosition = {0.0f, 0.0f, 0.0f};
  Vector3 worldDirection = {0.0f, -1.0f, 0.0f};

  float innerCutoff = 0.0f;
  float outerCutoff = 0.0f;
  float innerAngleDeg = 0.0f;
  float outerAngleDeg = 0.0f;

  float flickerAmount = 0.0f;
  float flickerSpeed = 0.0f;
  bool flickerEnabled = false;

  bool drawBulb = false;
  float bulbSize = 0.15f;

  bool gatheredByRenderer = false;
  bool skippedOverLimit = false;
};

struct LightingDiagnosticSnapshot {
  LightingSummaryStats stats{};
  std::vector<LightSourceSnapshot> lights;
};

struct LightDebugSettings {
  bool enabled = false;
  bool showPointRadius = true;
  bool showSpotCones = true;
  bool showMarkers = true;
  bool showDirection = true;
  bool highlightSelected = true;
  bool includeDisabled = false;

  void Reset() {
    enabled = false;
    showPointRadius = true;
    showSpotCones = true;
    showMarkers = true;
    showDirection = true;
    highlightSelected = true;
    includeDisabled = false;
  }

  bool HasAnyActive() const {
    return enabled && (showPointRadius || showSpotCones || showMarkers ||
                       showDirection || highlightSelected);
  }
};

struct MutableLightHandle {
  GameObject *owner = nullptr;
  LightComponent *component = nullptr;
  LightSource *source = nullptr;

  bool IsValid() const {
    return owner != nullptr && component != nullptr && source != nullptr;
  }
};

void CollectLightingDiagnostics(const GameObjectManager &scene,
                                int maxSupportedLights, double timeNow,
                                LightingDiagnosticSnapshot &outSnapshot);

MutableLightHandle FindMutableLightSource(GameObjectManager &scene,
                                          LightRuntimeKey key);

void DrawLightingDebugVisualization(const GameObjectManager &scene,
                                    const LightDebugSettings &settings,
                                    LightRuntimeKey selectedKey,
                                    double timeNow);
