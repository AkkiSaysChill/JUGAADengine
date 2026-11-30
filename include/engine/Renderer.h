#pragma once
#include "engine/GameObjectManager.h"
#include "engine/PostProcessing.h"
#include "engine/asset_loader.hpp"
#include "functional"
#include "raylib.h"
#include <unordered_map>
#include <vector>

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

struct GPULight {
  int type; // 0 = POINT, 1 = SPOT
  Vector3 position;
  Vector3 direction;
  Vector3 color;
  float intensity;
  float radius;
  float innerCutoff;
  float outerCutoff;
};

struct FrameLightingData {
  Vector3 sunDir;
  Vector3 sunColor;
  Vector3 skyColor;
  Vector3 equatorColor;
  Vector3 groundColor;
  Matrix lightViewProj;
  Vector3 viewPos;
  float shininess;
  float specularStrength;
  float fogDensity;
  Vector3 fogColor;
  int lightCount;
  GPULight lights[16];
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
              Draw3DCallback extraDraw3D = nullptr,
              Draw3DCallback extraOpaqueDraw3D = nullptr); // <-- ADD THIS

  Shader &GetShadowShader();
  Shader &GetDefaultLitShader() { return m_defaultLitShader; }
  Shader &GetUnlitShader() { return m_unlitShader; }
  Shader &GetShadowDepthShader() { return m_shadowDepthShader; }
  bool IsInShadowPass() const { return m_inShadowPass; }

  void SetEnvironmentLighting(Vector3 sunColor, Vector3 skyColor,
                              Vector3 equatorColor, Vector3 groundColor);
  void SetEnvironmentLighting(Vector3 sunColor, Vector3 skyColor,
                              Vector3 equatorColor, Vector3 groundColor,
                              Vector3 horizonColor, bool isNight);
  void SetSkyFogDensity(float fogDensity);

  void ApplySharedLightingToShader(Shader shader,
                                   const FrameLightingData &data);

  void OnResize(int width, int height);
  RenderTexture2D GetTarget() const { return m_target; }
  Texture2D GetMainTargetTexture() const { return m_target.texture; }
  RenderTexture2D GetReflectionTarget() const { return m_reflectionTarget; }

  Vector3 GetSkySunVector() const { return m_currentSkySunVector; }
  Shader GetSkyShader() const { return m_skyShader; }

  bool VolumetricCloudsActive = false;
  bool PlanarReflectionActive = false;
  FogSettings Fog;

private:
  void GatherLightingData(GameObjectManager &scene, Vector3 lightDir,
                          Matrix lightVP, Vector3 viewPos, float shininess,
                          float specularStrength, FrameLightingData &outData);
  void DrawDrawableWithPolicy(class DrawableComponent *drawable,
                              const FrameLightingData &lightingData,
                              std::vector<unsigned int> &appliedShaders);
  void DrawDrawableWithShader(class DrawableComponent *drawable, Shader shader);

  Shader m_fogShader = {0};
  Shader m_shadowShader = {0};     // Owns the shared world-lighting shader
  Shader m_defaultLitShader = {0}; // Non-owning alias to m_shadowShader
  Shader m_shadowDepthShader = {0}; // Owns depth-only shadow pass shader
  Shader m_unlitShader = {0};      // Owns base unlit shader (base.vs/fs)
  bool m_inShadowPass = false;
  Shader m_skyShader = {0};
  RenderTexture2D m_shadowMap = {0};
  RenderTexture2D m_target = {0};
  RenderTexture2D m_reflectionTarget = {0};
  Texture2D m_noiseTexture = {0};

  Shader m_cloudShader = {0};
  RenderTexture2D m_cloudTarget = {0};
  RenderTexture2D m_fogTarget = {0};

  Vector3 m_currentSkySunVector = {-0.35f, 0.85f, -0.40f};
  Vector3 m_envSunColor = {1.0f, 0.98f, 0.92f};
  Vector3 m_envSkyColor = {0.50f, 0.60f, 0.85f};
  Vector3 m_envEquatorColor = {0.45f, 0.45f, 0.50f};
  Vector3 m_envGroundColor = {0.20f, 0.18f, 0.18f};
  Vector3 m_envHorizonColor = {0.45f, 0.45f, 0.50f};
  bool m_envIsNight = false;
  float m_envSkyFogDensity = 0.0f;

  struct PostProcessLocations {
    int time = -1;
    int depthTexture = -1;
  };
  std::unordered_map<unsigned int, PostProcessLocations> m_postProLocsCache;
  std::vector<unsigned int> m_appliedSpecializedShaders;
};
