#pragma once
#include "engine/Engine.h"
#include "raylib.h"

class ToonOcean {
public:
  void Initialize(Engine *engine, float size = 1200.0f, int subdivisions = 120);
  void Update(float deltaTime, const Camera3D &camera, Vector3 lightDir);
  void Draw();
  void Unload();

  // Matches toon_ocean.vs so boats & floating objects bob on the exact same
  // waves
  static float GetWaveHeight(float x, float z, float time);

  // Night-time horror palette (tweakable per scene)
  Vector3 deepColor = {0.02f, 0.05f, 0.11f};
  Vector3 crestColor = {0.07f, 0.16f, 0.25f};
  Vector3 foamColor = {0.50f, 0.62f, 0.70f};

private:
  Model m_model = {0};
  Shader m_shader = {0};
  Vector3 m_snappedPos = {0.0f, 0.0f, 0.0f};
  float m_cellSize = 10.0f;
  bool m_initialized = false;
};
