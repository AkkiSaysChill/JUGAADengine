#pragma once
#include "engine/Component.h"
#include "engine/GameObject.h"
#include "raylib.h"
#include "raymath.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

enum class LightType : int { POINT = 0, SPOT = 1 };

enum class LightPreset {
  LANTERN,
  FLASHLIGHT,
  STREET_LIGHT,
  LIGHT_BULB,
  CUSTOM
};

inline const char *GetLightTypeName(LightType type) {
  return (type == LightType::SPOT) ? "SPOT" : "POINT";
}

inline const char *GetLightPresetName(LightPreset preset) {
  switch (preset) {
  case LightPreset::LANTERN:
    return "Lantern";
  case LightPreset::FLASHLIGHT:
    return "Flashlight";
  case LightPreset::STREET_LIGHT:
    return "Street Light";
  case LightPreset::LIGHT_BULB:
    return "Light Bulb";
  case LightPreset::CUSTOM:
  default:
    return "Custom";
  }
}

inline LightType GetLightPresetCompatibleType(LightPreset preset) {
  switch (preset) {
  case LightPreset::FLASHLIGHT:
  case LightPreset::STREET_LIGHT:
    return LightType::SPOT;
  case LightPreset::LANTERN:
  case LightPreset::LIGHT_BULB:
  case LightPreset::CUSTOM:
  default:
    return LightType::POINT;
  }
}

inline bool IsPresetCompatibleWithType(LightPreset preset, LightType type) {
  if (preset == LightPreset::CUSTOM) {
    return true;
  }
  return GetLightPresetCompatibleType(preset) == type;
}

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
      flickerAmount = 0.0f;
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
      flickerAmount = 0.0f;
      drawBulb = true;
      bulbSize = 0.12f;
      break;
    case LightPreset::CUSTOM:
    default:
      break;
    }
  }

  void SetColor(Color c) { color = {c.r / 255.0f, c.g / 255.0f, c.b / 255.0f}; }

  void SetEnabled(bool isEnabled) { enabled = isEnabled; }

  void SetType(LightType newType) { type = newType; }

  void SetColorRGB(Vector3 rgb) {
    color = {std::clamp(rgb.x, 0.0f, 1.0f), std::clamp(rgb.y, 0.0f, 1.0f),
             std::clamp(rgb.z, 0.0f, 1.0f)};
  }

  void SetIntensity(float value) { intensity = std::max(0.0f, value); }

  void SetRadius(float value) { radius = std::max(0.1f, value); }

  void SetLocalOffset(Vector3 offset) { localOffset = offset; }

  void SetLocalDirection(Vector3 dir) {
    const float lenSq = dir.x * dir.x + dir.y * dir.y + dir.z * dir.z;
    if (lenSq > 1.0e-6f) {
      localDirection = Vector3Normalize(dir);
    }
  }

  void SetConeAnglesDeg(float innerDeg, float outerDeg) {
    const float clampedInner = std::clamp(innerDeg, 1.0f, 85.0f);
    const float clampedOuter = std::clamp(outerDeg, clampedInner, 89.0f);
    innerCutoff = cosf(clampedInner * DEG2RAD);
    outerCutoff = cosf(clampedOuter * DEG2RAD);
  }

  float GetInnerConeAngleDeg() const {
    return acosf(std::clamp(innerCutoff, -1.0f, 1.0f)) * RAD2DEG;
  }

  float GetOuterConeAngleDeg() const {
    return acosf(std::clamp(outerCutoff, -1.0f, 1.0f)) * RAD2DEG;
  }

  bool IsFlickerEnabled() const { return flickerAmount > 0.001f; }

  void SetFlicker(bool enable, float amount, float speed) {
    flickerSpeed = std::clamp(speed, 0.0f, 100.0f);
    if (!enable) {
      flickerAmount = 0.0f;
    } else {
      const float sanitized = (amount > 0.001f) ? amount : 0.15f;
      flickerAmount = std::clamp(sanitized, 0.002f, 1.0f);
    }
  }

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

  LightComponent() : m_runtimeId(AllocateNextRuntimeId()) {}

  // Still works for single-light one-liners
  LightComponent(LightPreset preset, Vector3 offset = {0.0f, 0.0f, 0.0f})
      : m_runtimeId(AllocateNextRuntimeId()) {
    lights.emplace_back(preset, offset);
  }

  uint64_t GetRuntimeId() const { return m_runtimeId; }

  LightSource &AddLight(LightPreset preset,
                        Vector3 offset = {0.0f, 0.0f, 0.0f}) {
    lights.emplace_back(preset, offset);
    return lights.back();
  }

private:
  static uint64_t AllocateNextRuntimeId() {
    static std::atomic<uint64_t> s_nextId{1};
    return s_nextId.fetch_add(1, std::memory_order_relaxed);
  }

  uint64_t m_runtimeId = 0;
};
