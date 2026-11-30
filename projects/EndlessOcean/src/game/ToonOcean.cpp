#include "game/ToonOcean.h"
#include <cmath>

void ToonOcean::Initialize(Engine *engine, float size, int subdivisions) {
  auto &assetLoader = engine->GetAssetLoader();

  std::vector<char> vs = assetLoader.getAssetData("glsl330/toon_ocean.vs");
  std::vector<char> fs = assetLoader.getAssetData("glsl330/toon_ocean.fs");
  vs.push_back('\0');
  fs.push_back('\0');
  m_shader = LoadShaderFromMemory(vs.data(), fs.data());

  Mesh plane = GenMeshPlane(size, size, subdivisions, subdivisions);
  m_model = LoadModelFromMesh(plane);
  m_model.materials[0].shader = m_shader;

  // Exact world-space size of one grid cell for seamless snapping
  m_cellSize = size / (float)subdivisions;
  m_initialized = true;
}

void ToonOcean::Update(float deltaTime, const Camera3D &camera,
                       Vector3 lightDir) {
  if (!m_initialized)
    return;

  // Snap ocean center to the nearest grid cell under the camera
  m_snappedPos.x = floorf(camera.position.x / m_cellSize) * m_cellSize;
  m_snappedPos.y = 0.0f;
  m_snappedPos.z = floorf(camera.position.z / m_cellSize) * m_cellSize;

  float time = (float)GetTime();
  SetShaderValue(m_shader, GetShaderLocation(m_shader, "u_time"), &time,
                 SHADER_UNIFORM_FLOAT);
  SetShaderValue(m_shader, GetShaderLocation(m_shader, "u_lightDir"), &lightDir,
                 SHADER_UNIFORM_VEC3);
  SetShaderValue(m_shader, GetShaderLocation(m_shader, "u_viewPos"),
                 &camera.position, SHADER_UNIFORM_VEC3);
  SetShaderValue(m_shader, GetShaderLocation(m_shader, "u_deepColor"),
                 &deepColor, SHADER_UNIFORM_VEC3);
  SetShaderValue(m_shader, GetShaderLocation(m_shader, "u_crestColor"),
                 &crestColor, SHADER_UNIFORM_VEC3);
  SetShaderValue(m_shader, GetShaderLocation(m_shader, "u_foamColor"),
                 &foamColor, SHADER_UNIFORM_VEC3);
}

void ToonOcean::Draw() {
  if (!m_initialized)
    return;
  DrawModel(m_model, m_snappedPos, 1.0f, WHITE);
}

void ToonOcean::Unload() {
  if (!m_initialized)
    return;
  UnloadModel(m_model);
  UnloadShader(m_shader);
  m_initialized = false;
}

float ToonOcean::GetWaveHeight(float x, float z, float time) {
  float w1 = sinf(x * 0.08f + time * 1.4f) * 0.75f;
  float w2 = cosf(z * 0.06f - time * 1.1f) * 0.65f;
  float w3 = sinf((x + z) * 0.14f + time * 2.1f) * 0.30f;
  return w1 + w2 + w3;
}
