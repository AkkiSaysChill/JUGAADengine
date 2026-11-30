#pragma once
#include "engine/Component.h"
#include "engine/GameObject.h"
#include "raylib.h"
#include "raymath.h"
#include <cmath>
#include <vector>

enum class LightType : int { POINT = 0, SPOT = 1 };

enum class LightPreset {
  LANTERN,
  FLASHLIGHT,
  STREET_LIGHT,
  LIGHT_BULB,
  CUSTOM
};

struct LightSource {
  LightType type = LightType::POINT;
  bool enabled = true;

  Vector3 color = {1.0f, 1.0f, 1.0f};
  float intensity = 1.5f;
  float radius = 20.0f;

  Vector3 localOffset = {0.0f, 0.0f, 0.0f};
  Vector3 localDirection = {0.0f, -1.0f, 0.0f};

  float innerCutoff = cosf(15.0f * DEG2RAD);
  float outerCutoff = cosf(28.0f * DEG2RAD);

  float flickerAmount = 0.0f;
  float flickerSpeed = 10.0f;

  bool drawBulb = false;
  float bulbSize = 0.15f;

  LightSource(LightPreset preset = LightPreset::LIGHT_BULB,
              Vector3 offset = {0.0f, 0.0f, 0.0f})
      : localOffset(offset) {
    ApplyPreset(preset);
  }

  void ApplyPreset(LightPreset preset) {
    switch (preset) {
    case LightPreset::LANTERN:
      type = LightType::POINT;
      color = {1.0f, 0.52f, 0.15f};
      intensity = 2.2f;
      radius = 22.0f;
      flickerAmount = 0.12f;
      flickerSpeed = 11.0f;
      drawBulb = true;
      bulbSize = 0.15f;
      break;
    case LightPreset::FLASHLIGHT:
      type = LightType::SPOT;
      color = {0.95f, 0.98f, 1.0f};
      intensity = 3.0f;
      radius = 45.0f;
      localDirection = {0.0f, 0.0f, -1.0f};
      innerCutoff = cosf(12.0f * DEG2RAD);
      outerCutoff = cosf(24.0f * DEG2RAD);
      drawBulb = false;
      break;
    case LightPreset::STREET_LIGHT:
      type = LightType::SPOT;
      color = {1.0f, 0.80f, 0.42f};
      intensity = 2.6f;
      radius = 35.0f;
      localDirection = {0.0f, -1.0f, 0.0f};
      innerCutoff = cosf(25.0f * DEG2RAD);
      outerCutoff = cosf(48.0f * DEG2RAD);
      flickerAmount = 0.25f;
      flickerSpeed = 18.0f;
      drawBulb = true;
      bulbSize = 0.25f;
      break;
    case LightPreset::LIGHT_BULB:
      type = LightType::POINT;
      color = {1.0f, 0.92f, 0.78f};
      intensity = 1.8f;
      radius = 18.0f;
      drawBulb = true;
      bulbSize = 0.12f;
      break;
    case LightPreset::CUSTOM:
    default:
      break;
    }
  }

  void SetColor(Color c) { color = {c.r / 255.0f, c.g / 255.0f, c.b / 255.0f}; }

  Vector3 GetWorldPosition(const GameObject *owner) const {
    if (!owner)
      return localOffset;
    Vector3 rotated = Vector3RotateByQuaternion(localOffset, owner->rotation);
    return Vector3Add(owner->position, rotated);
  }

  Vector3 GetWorldDirection(const GameObject *owner) const {
    if (!owner)
      return Vector3Normalize(localDirection);
    return Vector3Normalize(
        Vector3RotateByQuaternion(localDirection, owner->rotation));
  }

  float GetCurrentIntensity(float time) const {
    if (flickerAmount <= 0.001f)
      return intensity;
    float wave = sinf(time * flickerSpeed) * 0.6f +
                 sinf(time * flickerSpeed * 2.13f + 1.3f) * 0.4f;
    return intensity * (1.0f + wave * flickerAmount);
  }
};

class LightComponent : public Component {
public:
  std::vector<LightSource> lights;

  LightComponent() = default;

  // Still works for single-light one-liners
  LightComponent(LightPreset preset, Vector3 offset = {0.0f, 0.0f, 0.0f}) {
    lights.emplace_back(preset, offset);
  }

  LightSource &AddLight(LightPreset preset,
                        Vector3 offset = {0.0f, 0.0f, 0.0f}) {
    lights.emplace_back(preset, offset);
    return lights.back();
  }
};
