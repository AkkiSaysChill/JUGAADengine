#pragma once
#include "engine/GameObjectManager.h"
#include "engine/PostProcessing.h"
#include "engine/asset_loader.hpp"
#include "functional"
#include "raylib.h"
#include <unordered_map>
#include <vector>

using Draw3DCallback = std::function<void()>;

enum class DebugViewMode : int {
  None = 0,
  DepthBuffer,
  ShadowMap,
  Normals,
  ReflectionTarget,
  CloudTarget,
  FogTarget,
  Count
};

enum class RenderTargetId : int {
  MainColor = 0,
  MainDepth,
  ShadowMap,
  PlanarReflection,
  VolumetricClouds,
  VolumetricFog,
  Count
};

struct RenderTargetInspectionInfo {
  const char *name = "";
  int width = 0;
  int height = 0;
  int format = 0;
  bool isDepthOnly = false;
  bool allocated = false;
  bool renderedThisFrame = false;
  unsigned int textureId = 0;
};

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

enum class VegetationWindCategory : int {
  Tree = 0,
  Bush = 1,
  Grass = 2,
  Custom = 3
};

struct WindUniformData {
  bool enabled = true;
  Vector2 directionXZ = {0.857f, -0.514f};
  float animationTime = 0.0f;
  float strength = 0.0f;
  float speed = 0.0f;
  float turbulence = 0.0f;
  float gust = 0.0f;
};

struct VegetationWindTuning {
  bool useVertexMaskWhenAvailable = false;
  float globalBendMultiplier = 1.0f;
  float globalFlutterMultiplier = 1.0f;
  float treeRefHeight = 14.0f;
  float treeBend = 0.14f;
  float treeFlutter = 0.40f;
  float bushRefHeight = 2.6f;
  float bushBend = 0.25f;
  float bushFlutter = 0.50f;
  float grassRefHeight = 3.5f;
  float grassBend = 0.55f;
  float grassFlutter = 0.85f;
};

struct CloudSettings {
  float minAltitude = 250.0f;
  float maxAltitude = 650.0f;
  float densityScale = 1.0f;
  float opacity = 1.0f;
  float speedMultiplier = 1.0f;
  bool followWorldWind = true;
  Vector2 manualDirectionXZ = {0.894f, 0.447f};
  int resolutionDivisor = 4; // 2=Half, 4=Quarter, 8=Eighth
  bool render2DFallbackWhenVolumetricOff = true;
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
  static constexpr int kMaxLights = 16;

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
  GPULight lights[kMaxLights];
};

struct LightingFrameStats {
  int maxSupportedLights = FrameLightingData::kMaxLights;
  int lightComponentCount = 0;
  int totalLightSources = 0;
  int enabledLightSources = 0;
  int disabledLightSources = 0;
  int pointLightSources = 0;
  int spotLightSources = 0;
  int gatheredLights = 0;
  int skippedOverLimitLights = 0;
  double gatherCpuMs = 0.0;
  int shadowMapResolution = 4096;
  float shadowOrthoSize = 650.0f;
};

class Renderer {
public:
  static constexpr int kMaxGatheredLights = FrameLightingData::kMaxLights;
  static constexpr int kDefaultShadowMapResolution = 4096;

  Renderer(int screenWidth, int screenHeight,
           AssetPacking::AssetLoader &assetLoader);
  ~Renderer();

  void Render(GameObjectManager &scene, Camera &camera,
              PostProcessing &postProcessing, Vector3 &lightDir,
              bool postProcessingActive, float fov, float shininess,
              float specularStrength, float cloudCover, float cloudFalloff,
              float lightCamOrthoSize,
              Draw3DCallback extraDraw3D = nullptr,
              Draw3DCallback extraOpaqueDraw3D = nullptr,
              Draw3DCallback debugDraw3D = nullptr); // <-- ADD THIS

  Shader &GetShadowShader();
  Shader &GetDefaultLitShader() { return m_defaultLitShader; }
  Shader &GetUnlitShader() { return m_unlitShader; }
  Shader &GetShadowDepthShader() { return m_shadowDepthShader; }
  Shader &GetVegetationShader();
  Shader &GetVegetationShadowDepthShader();
  bool IsVegetationShaderLoaded() const;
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
  RenderTexture2D GetShadowMapTarget() const { return m_shadowMap; }
  RenderTexture2D GetCloudTarget() const { return m_cloudTarget; }
  RenderTexture2D GetFogTarget() const { return m_fogTarget; }

  RenderTargetInspectionInfo GetRenderTargetInfo(RenderTargetId id) const;
  Texture2D GetRenderTargetPreviewTexture(RenderTargetId id);
  void ResetDebugModes();

  int GetMaxSupportedLights() const { return kMaxGatheredLights; }
  int GetShadowMapResolution() const { return m_shadowMapResolution; }
  bool SetShadowMapResolution(int resolution);
  const LightingFrameStats &GetLightingFrameStats() const {
    return m_lightingStats;
  }

  // Wind, vegetation, cloud, and fog engine hooks
  void SetWindUniformData(const WindUniformData &data);
  const WindUniformData &GetWindUniformData() const { return m_windData; }
  void BeginVegetationCategory(VegetationWindCategory category,
                               bool inShadowPass, float customHeight = 0.0f,
                               bool hasVertexColorMask = false);
  void RecordVegetationDraw(uint64_t triangleCount);
  uint64_t GetLastFrameVegetationDrawCalls() const {
    return m_lastVegDrawCalls;
  }
  uint64_t GetLastFrameVegetationTriangles() const {
    return m_lastVegTriangles;
  }

  void AdvanceCloudDrift(float deltaTime);
  Vector2 GetCloudDriftOffset() const { return m_cloudDriftOffset; }
  bool SetCloudQualityDivisor(int divisor);

  void BeginFrameSceneTracking() { m_fogDrivenByScene = false; }
  void MarkSceneDrivenFog() { m_fogDrivenByScene = true; }
  bool IsFogDrivenByScene() const { return m_fogDrivenByScene; }
  void ResetFogDefaults();

  Vector3 GetEnvSunColor() const { return m_envSunColor; }
  Vector3 GetEnvSkyColor() const { return m_envSkyColor; }
  Vector3 GetEnvEquatorColor() const { return m_envEquatorColor; }
  Vector3 GetEnvGroundColor() const { return m_envGroundColor; }
  Vector3 GetEnvHorizonColor() const { return m_envHorizonColor; }
  bool GetEnvIsNight() const { return m_envIsNight; }

  Vector3 GetSkySunVector() const { return m_currentSkySunVector; }
  Shader GetSkyShader() const { return m_skyShader; }

  bool VolumetricCloudsActive = false;
  bool PlanarReflectionActive = false;
  bool ShadowsEnabled = true;
  bool Extra3DPassEnabled = true;
  bool FogPassEnabled = true;
  bool FogManualOverride = false;
  bool WireframeMode = false;
  bool ShowBoundingBoxes = false;
  DebugViewMode DebugView = DebugViewMode::None;
  float DebugDepthNear = 1.0f;
  float DebugDepthFar = 500.0f;
  float DebugShadowContrast = 1.0f;
  FogSettings Fog;
  CloudSettings Clouds;
  VegetationWindTuning VegetationWind;

private:
  void EnsureDebugResources();
  void DrawSceneBoundingBoxes(GameObjectManager &scene);
  void RenderFullscreenColorTarget(RenderTexture2D target, bool isPremultiplied);
  void RenderDepthVisualization(Texture2D depthTex, bool isPerspective,
                                int outWidth, int outHeight);
  void RenderNormalVisualization(const Camera &camera, float nearPlane,
                                 float farPlane);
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
  Shader m_vegetationShader = {0};  // Owns wind-enabled vegetation shader
  Shader m_vegetationDepthShader = {0}; // Owns wind-enabled shadow depth shader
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
    int resolution = -1;
  };
  std::unordered_map<unsigned int, PostProcessLocations> m_postProLocsCache;
  std::vector<unsigned int> m_appliedSpecializedShaders;

  // Lazy debug visualization & preview resources (unused when tools are off)
  Shader m_depthVisShader = {0};
  Shader m_normalVisShader = {0};
  RenderTexture2D m_previewTarget = {0};
  bool m_debugShadersAttempted = false;

  struct DepthVisLocations {
    int isPerspective = -1;
    int nearPlane = -1;
    int farPlane = -1;
    int contrast = -1;
  } m_depthVisLocs;

  struct NormalVisLocations {
    int iResolution = -1;
    int u_cameraForward = -1;
    int u_cameraUp = -1;
    int u_cameraRight = -1;
    int u_cameraFovY = -1;
    int u_nearPlane = -1;
    int u_farPlane = -1;
    int depthTexture = -1;
  } m_normalVisLocs;

  bool m_shadowRenderedThisFrame = false;
  bool m_mainRenderedThisFrame = false;
  bool m_reflectionRenderedThisFrame = false;
  bool m_cloudRenderedThisFrame = false;
  bool m_fogRenderedThisFrame = false;

  bool m_shadowMapNeedsClear = false;
  bool m_reflectionNeedsClear = false;
  bool m_cloudNeedsClear = false;
  bool m_fogNeedsClear = false;

  int m_shadowMapResolution = kDefaultShadowMapResolution;
  LightingFrameStats m_lightingStats{};

  WindUniformData m_windData{};
  Vector2 m_cloudDriftOffset = {0.0f, 0.0f};
  bool m_fogDrivenByScene = false;
  uint64_t m_vegDrawCallsFrame = 0;
  uint64_t m_vegTrianglesFrame = 0;
  uint64_t m_lastVegDrawCalls = 0;
  uint64_t m_lastVegTriangles = 0;
  int m_cachedVegCategoryMain = -1;
  int m_cachedVegCategoryDepth = -1;
  int m_cachedVegMaskMain = -1;
  int m_cachedVegMaskDepth = -1;
};
