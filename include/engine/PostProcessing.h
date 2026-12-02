#pragma once

#include "asset_loader.hpp"
#include "raylib.h"

typedef enum {
  FX_GRAYSCALE = 0,
  FX_POSTERIZATION,
  FX_DREAM_VISION,
  FX_PIXELIZER,
  FX_CROSS_HATCHING,
  FX_CROSS_STITCHING,
  FX_PREDATOR_VIEW,
  FX_SCANLINES,
  FX_FISHEYE,
  FX_SOBEL,
  FX_BLOOM,
  FX_BLUR,
  FX_HORROR,
  FX_BRAINROT,
  FX_FOG,
  FX_FXAA,
  FX_CEL_FXAA
} PostproShader;

static const char *postproShaderText[] = {
    "GRAYSCALE",      "POSTERIZATION",   "DREAM_VISION",  "PIXELIZER",
    "CROSS_HATCHING", "CROSS_STITCHING", "PREDATOR_VIEW", "SCANLINES",
    "FISHEYE",        "SOBEL",           "BLOOM",         "BLUR",
    "HORROR",         "BRAINROT",        "FOG",           "FXAA",
    "CELL_FXAA"};

struct PostProcessParams {
  float pixelWidth = 5.0f;
  float pixelHeight = 5.0f;
  int invert = 0;
  float fogNearPlane = 1.0f;
  float fogFarPlane = 1000.0f;
  float fogDensity = 0.002f;
  Vector4 fogColor = {0.50f, 0.60f, 0.75f, 1.0f};
};

struct PostProcessShaderCaps {
  bool loaded = false;
  bool hasTime = false;
  bool hasDepthTexture = false;
  bool hasResolution = false;
  int pixelWidthLoc = -1;
  int pixelHeightLoc = -1;
  int invertLoc = -1;
  int nearPlaneLoc = -1;
  int farPlaneLoc = -1;
  int fogDensityLoc = -1;
  int fogColorLoc = -1;
};

class PostProcessing {
public:
  static constexpr int kShaderCount = 17;

  PostProcessing(AssetPacking::AssetLoader &assetLoader);
  ~PostProcessing();

  Shader GetShader(PostproShader shaderType);
  Shader GetShader(const char *shaderName);
  void SetShader(PostproShader shaderType);
  void SetShader(const char *shaderName);
  void SetShaderByIndex(int index);
  Shader GetCurrentShader();
  int GetCurrentShaderIndex() const;

  int GetShaderCount() const { return kShaderCount; }
  const char *GetShaderName(int index) const;
  bool IsShaderLoaded(int index) const;
  const PostProcessShaderCaps &GetShaderCaps(int index) const;
  PostProcessParams &GetParams() { return m_params; }
  const PostProcessParams &GetParams() const { return m_params; }
  void ApplyCurrentShaderParams();

  int timeLoc;

private:
  Shader shader[kShaderCount] = {0};
  PostProcessShaderCaps m_caps[kShaderCount] = {};
  PostProcessParams m_params;
  PostproShader currentShader;
};
