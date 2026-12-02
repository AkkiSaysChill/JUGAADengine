#include "engine/LightingDiagnostics.h"
#include "engine/GameObject.h"
#include "engine/GameObjectManager.h"
#include "raymath.h"
#include "rlgl.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {

void BuildOwnerLabel(const GameObject *obj, uint64_t componentId,
                     uint32_t lightIndex, char *outBuf, size_t outSize,
                     bool &outHasCustomName) {
  if (!outBuf || outSize == 0) {
    outHasCustomName = false;
    return;
  }
  if (obj && !obj->name.empty() && obj->name != "GameObject") {
    std::snprintf(outBuf, outSize, "%s", obj->name.c_str());
    outHasCustomName = true;
    return;
  }
  std::snprintf(outBuf, outSize, "Light #%llu.%u",
                static_cast<unsigned long long>(componentId), lightIndex);
  outHasCustomName = false;
}

unsigned char ToByte(float c) {
  const float clamped = std::clamp(c, 0.0f, 1.0f);
  return static_cast<unsigned char>(clamped * 255.0f);
}

void EmitLine(Vector3 a, Vector3 b, unsigned char r, unsigned char g,
              unsigned char bl, unsigned char al) {
  rlCheckRenderBatchLimit(2);
  rlColor4ub(r, g, bl, al);
  rlVertex3f(a.x, a.y, a.z);
  rlVertex3f(b.x, b.y, b.z);
}

void EmitWireCircle(Vector3 center, Vector3 axisU, Vector3 axisV, float radius,
                    int segments, unsigned char r, unsigned char g,
                    unsigned char bl, unsigned char al) {
  if (radius <= 0.001f || segments < 4) {
    return;
  }
  const float step = (2.0f * PI) / static_cast<float>(segments);
  Vector3 prev = Vector3Add(center, Vector3Scale(axisU, radius));
  for (int i = 1; i <= segments; ++i) {
    const float angle = static_cast<float>(i) * step;
    const float c = cosf(angle);
    const float s = sinf(angle);
    const Vector3 offset = Vector3Add(Vector3Scale(axisU, c * radius),
                                      Vector3Scale(axisV, s * radius));
    const Vector3 next = Vector3Add(center, offset);
    EmitLine(prev, next, r, g, bl, al);
    prev = next;
  }
}

void BuildBasisFromDirection(Vector3 dir, Vector3 &outRight, Vector3 &outUp) {
  const Vector3 normDir =
      (Vector3LengthSqr(dir) > 1.0e-6f) ? Vector3Normalize(dir)
                                        : Vector3{0.0f, -1.0f, 0.0f};
  const Vector3 upRef = (std::fabs(normDir.y) > 0.95f)
                            ? Vector3{0.0f, 0.0f, 1.0f}
                            : Vector3{0.0f, 1.0f, 0.0f};
  outRight = Vector3Normalize(Vector3CrossProduct(upRef, normDir));
  outUp = Vector3Normalize(Vector3CrossProduct(normDir, outRight));
}

} // namespace

void CollectLightingDiagnostics(const GameObjectManager &scene,
                                int maxSupportedLights, double timeNow,
                                LightingDiagnosticSnapshot &outSnapshot) {
  outSnapshot.stats = LightingSummaryStats{};
  outSnapshot.stats.maxSupportedLights = std::max(0, maxSupportedLights);
  outSnapshot.lights.clear();

  const float tNow = static_cast<float>(timeNow);

  for (const auto &obj : scene.GetGameObjects()) {
    if (!obj) {
      continue;
    }
    auto lightComp = obj->GetComponent<LightComponent>();
    if (!lightComp) {
      continue;
    }

    outSnapshot.stats.totalComponents++;
    const uint64_t compId = lightComp->GetRuntimeId();

    for (size_t i = 0; i < lightComp->lights.size(); ++i) {
      const LightSource &src = lightComp->lights[i];
      LightSourceSnapshot snap{};
      snap.key.componentId = compId;
      snap.key.lightIndex = static_cast<uint32_t>(i);
      BuildOwnerLabel(obj.get(), compId, snap.key.lightIndex,
                      snap.ownerName.data(), snap.ownerName.size(),
                      snap.hasCustomName);

      snap.type = src.type;
      snap.enabled = src.enabled;
      snap.color = src.color;
      snap.intensity = src.intensity;
      snap.currentIntensity = src.GetCurrentIntensity(tNow);
      snap.radius = src.radius;
      snap.localOffset = src.localOffset;
      snap.localDirection = src.localDirection;
      snap.worldPosition = src.GetWorldPosition(obj.get());
      snap.worldDirection = src.GetWorldDirection(obj.get());
      snap.innerCutoff = src.innerCutoff;
      snap.outerCutoff = src.outerCutoff;
      snap.innerAngleDeg = src.GetInnerConeAngleDeg();
      snap.outerAngleDeg = src.GetOuterConeAngleDeg();
      snap.flickerAmount = src.flickerAmount;
      snap.flickerSpeed = src.flickerSpeed;
      snap.flickerEnabled = src.IsFlickerEnabled();
      snap.drawBulb = src.drawBulb;
      snap.bulbSize = src.bulbSize;

      outSnapshot.stats.totalLights++;
      if (src.type == LightType::SPOT) {
        outSnapshot.stats.spotLights++;
      } else {
        outSnapshot.stats.pointLights++;
      }

      if (src.enabled) {
        outSnapshot.stats.enabledLights++;
        if (outSnapshot.stats.gatheredLights <
            outSnapshot.stats.maxSupportedLights) {
          outSnapshot.stats.gatheredLights++;
          snap.gatheredByRenderer = true;
          snap.skippedOverLimit = false;
        } else {
          outSnapshot.stats.skippedOverLimitLights++;
          snap.gatheredByRenderer = false;
          snap.skippedOverLimit = true;
        }
      } else {
        outSnapshot.stats.disabledLights++;
        snap.gatheredByRenderer = false;
        snap.skippedOverLimit = false;
      }

      outSnapshot.lights.push_back(snap);
    }
  }
}

MutableLightHandle FindMutableLightSource(GameObjectManager &scene,
                                          LightRuntimeKey key) {
  if (!key.IsValid()) {
    return MutableLightHandle{};
  }

  for (const auto &obj : scene.GetGameObjects()) {
    if (!obj) {
      continue;
    }
    auto lightComp = obj->GetComponent<LightComponent>();
    if (!lightComp || lightComp->GetRuntimeId() != key.componentId) {
      continue;
    }
    if (key.lightIndex < lightComp->lights.size()) {
      return MutableLightHandle{obj.get(), lightComp.get(),
                                &lightComp->lights[key.lightIndex]};
    }
    return MutableLightHandle{};
  }
  return MutableLightHandle{};
}

void DrawLightingDebugVisualization(const GameObjectManager &scene,
                                    const LightDebugSettings &settings,
                                    LightRuntimeKey selectedKey,
                                    double /*timeNow*/) {
  if (!settings.HasAnyActive()) {
    return;
  }

  rlBegin(RL_LINES);

  for (const auto &obj : scene.GetGameObjects()) {
    if (!obj) {
      continue;
    }
    auto lightComp = obj->GetComponent<LightComponent>();
    if (!lightComp) {
      continue;
    }

    const uint64_t compId = lightComp->GetRuntimeId();

    for (size_t i = 0; i < lightComp->lights.size(); ++i) {
      const LightSource &src = lightComp->lights[i];
      if (!src.enabled && !settings.includeDisabled) {
        continue;
      }

      const LightRuntimeKey key{compId, static_cast<uint32_t>(i)};
      const bool isSelected = (key == selectedKey && settings.highlightSelected);

      unsigned char r = src.enabled ? ToByte(src.color.x) : 110;
      unsigned char g = src.enabled ? ToByte(src.color.y) : 110;
      unsigned char b = src.enabled ? ToByte(src.color.z) : 120;
      const unsigned char a = src.enabled ? 235 : 130;

      if (isSelected) {
        r = 255;
        g = 230;
        b = 60;
      }

      const Vector3 pos = src.GetWorldPosition(obj.get());
      const Vector3 dir = src.GetWorldDirection(obj.get());

      // Position marker crosshair
      if (settings.showMarkers || isSelected) {
        const float ms = isSelected ? 0.55f : 0.30f;
        EmitLine(Vector3{pos.x - ms, pos.y, pos.z},
                 Vector3{pos.x + ms, pos.y, pos.z}, r, g, b, a);
        EmitLine(Vector3{pos.x, pos.y - ms, pos.z},
                 Vector3{pos.x, pos.y + ms, pos.z}, r, g, b, a);
        EmitLine(Vector3{pos.x, pos.y, pos.z - ms},
                 Vector3{pos.x, pos.y, pos.z + ms}, r, g, b, a);

        if (isSelected) {
          EmitWireCircle(pos, Vector3{1, 0, 0}, Vector3{0, 0, 1}, ms * 1.4f, 16,
                         255, 255, 120, 255);
        }
      }

      if (src.type == LightType::POINT) {
        if (settings.showPointRadius || isSelected) {
          const int segs = isSelected ? 32 : 20;
          const unsigned char ringA = isSelected ? 240 : (src.enabled ? 160 : 90);
          EmitWireCircle(pos, Vector3{1, 0, 0}, Vector3{0, 0, 1}, src.radius,
                         segs, r, g, b, ringA);
          EmitWireCircle(pos, Vector3{1, 0, 0}, Vector3{0, 1, 0}, src.radius,
                         segs, r, g, b, ringA);
          EmitWireCircle(pos, Vector3{0, 0, 1}, Vector3{0, 1, 0}, src.radius,
                         segs, r, g, b, ringA);
        }
      } else {
        // SPOT light direction & cone visualization
        Vector3 right = {1, 0, 0}, up = {0, 1, 0};
        BuildBasisFromDirection(dir, right, up);

        const float coneLen = std::clamp(src.radius, 0.5f, 18.0f);
        if (settings.showDirection || isSelected) {
          const float arrowLen = std::min(src.radius, 6.0f);
          const Vector3 tip = Vector3Add(pos, Vector3Scale(dir, arrowLen));
          EmitLine(pos, tip, 255, 255, 150, a);
          const Vector3 headBack = Vector3Subtract(tip, Vector3Scale(dir, 0.35f));
          EmitLine(tip, Vector3Add(headBack, Vector3Scale(right, 0.18f)), 255,
                   255, 150, a);
          EmitLine(tip, Vector3Subtract(headBack, Vector3Scale(right, 0.18f)),
                   255, 255, 150, a);
        }

        if (settings.showSpotCones || isSelected) {
          const float outerCos = std::clamp(src.outerCutoff, 0.05f, 0.999f);
          const float innerCos =
              std::clamp(src.innerCutoff, outerCos, 0.9999f);
          const float outerTan = sqrtf(std::max(0.0f, 1.0f - outerCos * outerCos)) /
                                 outerCos;
          const float innerTan = sqrtf(std::max(0.0f, 1.0f - innerCos * innerCos)) /
                                 innerCos;

          const Vector3 capCenter = Vector3Add(pos, Vector3Scale(dir, coneLen));
          const float outerR = coneLen * outerTan;
          const float innerR = coneLen * innerTan;

          EmitWireCircle(capCenter, right, up, outerR, isSelected ? 32 : 20, r,
                         g, b, a);
          EmitWireCircle(capCenter, right, up, innerR, isSelected ? 24 : 16, 255,
                         255, 200, static_cast<unsigned char>(a * 0.8f));

          constexpr int kConeRays = 8;
          for (int k = 0; k < kConeRays; ++k) {
            const float ang =
                (2.0f * PI * static_cast<float>(k)) / static_cast<float>(kConeRays);
            const Vector3 rimPt = Vector3Add(
                capCenter,
                Vector3Add(Vector3Scale(right, cosf(ang) * outerR),
                           Vector3Scale(up, sinf(ang) * outerR)));
            EmitLine(pos, rimPt, r, g, b, a);
          }

          // If true attenuation radius exceeds clamped coneLen, show faint axis tick
          if (src.radius > coneLen + 0.1f) {
            const Vector3 fullEnd = Vector3Add(pos, Vector3Scale(dir, src.radius));
            EmitLine(capCenter, fullEnd, r, g, b,
                     static_cast<unsigned char>(a * 0.45f));
          }
        }
      }
    }
  }

  rlEnd();
}
