#pragma once

#include "Component.h"
#include "raylib.h"

enum class ShadingPolicy {
  DEFAULT_LIT, // Uses the engine's shared world-lighting shader
  UNLIT,       // No lighting, uses base texture/color
  SPECIALIZED  // Uses its own custom shader, but can opt-in to shared lighting
};

class DrawableComponent : public Component {
public:
  DrawableComponent(Model model, bool shouldUnload = false);
  ~DrawableComponent();

  void Draw();

  Model &GetModel() { return m_model; }
  Model &GetModelRef() { return m_model; }

  void SetShadingPolicy(ShadingPolicy policy) { m_shadingPolicy = policy; }
  ShadingPolicy GetShadingPolicy() const { return m_shadingPolicy; }

  BoundingBox GetLocalBoundingBox();

private:
  Model m_model;
  bool m_shouldUnload;
  ShadingPolicy m_shadingPolicy = ShadingPolicy::DEFAULT_LIT;
  bool m_boundsCached = false;
  BoundingBox m_cachedBounds = {};
};
