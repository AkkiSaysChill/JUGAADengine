#pragma once
#include "engine/GameObjectManager.h"
#include "engine/PostProcessing.h"
#include "engine/asset_loader.hpp"
#include "functional"
#include "raylib.h"

using Draw3DCallback = std::function<void()>;

struct FogSettings {
  float density = 0.0002f;            // Controlled by WeatherSystem or manually
  Vector3 color = {0.0f, 0.0f, 0.0f}; // {0,0,0} = auto-use sky equator color
  float heightFalloff = 0.004f; // 0.0 = uniform, higher = hugs ground/ocean
  float baseHeight = 0.0f;      // Sea level / floor Y
  float startDist = 1800.0f;    // Where distant hiding begins
  float endDist = 9500.0f;      // Where distant objects are 100% hidden
  float sunScatter = 0.35f;     // Volumetric sun glow in mist
  float maxHeight = 1400.0f;
  float nearPlane = 2.0f;
  float farPlane = 15000.0f;
};

class Renderer {
public:
  Renderer(int screenWidth, int screenHeight,
           AssetPacking::AssetLoader &assetLoader);
  ~Renderer();

  void Render(GameObjectManager &scene, Camera &camera,
              PostProcessing &postProcessing, Vector3 &lightDir,
              bool postProcessingActive, float fov, float shininess,
              float specularStrength, float cloudCover, float cloudFalloff,
              float lightCamOrthoSize,
              Draw3DCallback extraDraw3D = nullptr); // <-- ADD THIS

  Shader &GetShadowShader();
  void OnResize(int width, int height);
  RenderTexture2D GetTarget() const { return m_target; }
  Texture2D GetMainTargetTexture() const { return m_target.texture; }
  RenderTexture2D GetReflectionTarget() const { return m_reflectionTarget; }

  Vector3 GetSkySunVector() const { return m_currentSkySunVector; }
  Shader GetSkyShader() const { return m_skyShader; }

  bool VolumetricCloudsActive = false;
  FogSettings Fog;

private:
  Shader m_fogShader;
  Shader m_shadowShader;
  Shader m_skyShader;
  RenderTexture2D m_shadowMap;
  RenderTexture2D m_target;
  RenderTexture2D m_reflectionTarget;
  Texture2D m_noiseTexture;

  Shader m_cloudShader;
  RenderTexture2D m_cloudTarget;

  Vector3 m_currentSkySunVector = {-0.35f, 0.85f, -0.40f};
};
