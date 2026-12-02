#include "engine/PostProcessing.h"
#include "engine/asset_loader.hpp"
#include "raylib.h"
#include "rlgl.h"
#include <cstring>
#include <iostream>
#include <iterator>

namespace {

constexpr int kShaderCount = PostProcessing::kShaderCount;

const char *const kShaderNames[kShaderCount] = {
    "glsl330/grayscale.fs",      "glsl330/posterization.fs",
    "glsl330/dream_vision.fs",   "glsl330/pixelizer.fs",
    "glsl330/cross_hatching.fs", "glsl330/cross_stitching.fs",
    "glsl330/predator.fs",       "glsl330/scanlines.fs",
    "glsl330/fisheye.fs",        "glsl330/sobel.fs",
    "glsl330/bloom.fs",          "glsl330/blur.fs",
    "glsl330/horror.fs",         "glsl330/brainrot.fs",
    "glsl330/fog.fs",            "glsl330/fxaa.fs",
    "glsl330/cel_fxaa.fs"};

static_assert(std::size(postproShaderText) == kShaderCount,
              "postproShaderText must match kShaderCount");

bool IsOwnedShader(const Shader &s) {
  return s.id > 0 && s.id != rlGetShaderIdDefault();
}

Shader ResolveSafeShader(const Shader &s) {
  if (s.id > 0 && s.locs != nullptr) {
    return s;
  }
  const unsigned int defaultId = rlGetShaderIdDefault();
  return (defaultId > 0) ? Shader{defaultId, rlGetShaderLocsDefault()}
                         : Shader{0};
}

} // namespace

PostProcessing::PostProcessing(AssetPacking::AssetLoader &assetLoader) {
  static_assert(std::size(shader) == kShaderCount,
                "PostProcessing::shader array must match kShaderCount");

  currentShader = FX_FXAA;

  for (int i = 0; i < kShaderCount; i++) {
    std::vector<char> shader_data = assetLoader.getAssetData(kShaderNames[i]);

    if (!shader_data.empty()) {
      Shader loaded = LoadShaderFromMemory(nullptr, shader_data.data());
      if (IsOwnedShader(loaded)) {
        shader[i] = loaded;
        m_caps[i].loaded = true;
        m_caps[i].hasTime = GetShaderLocation(loaded, "time") != -1;
        m_caps[i].hasDepthTexture =
            GetShaderLocation(loaded, "depthTexture") != -1;
        m_caps[i].hasResolution = GetShaderLocation(loaded, "resolution") != -1;
        m_caps[i].pixelWidthLoc = GetShaderLocation(loaded, "pixelWidth");
        m_caps[i].pixelHeightLoc = GetShaderLocation(loaded, "pixelHeight");
        m_caps[i].invertLoc = GetShaderLocation(loaded, "invert");
        m_caps[i].nearPlaneLoc = GetShaderLocation(loaded, "nearPlane");
        m_caps[i].farPlaneLoc = GetShaderLocation(loaded, "farPlane");
        m_caps[i].fogDensityLoc = GetShaderLocation(loaded, "fogDensity");
        m_caps[i].fogColorLoc = GetShaderLocation(loaded, "fogColor");
      } else {
        std::cout << "SCAM ALERT: Failed to compile shader -> "
                  << kShaderNames[i] << std::endl;
        shader[i] = Shader{0};
      }
    } else {
      std::cout << "SCAM ALERT: Missing shader -> " << kShaderNames[i]
                << std::endl;
      shader[i] = Shader{0};
    }
  }

  timeLoc = IsOwnedShader(shader[FX_BRAINROT])
                ? GetShaderLocation(shader[FX_BRAINROT], "time")
                : -1;
}

PostProcessing::~PostProcessing() {
  unsigned int unloadedIds[kShaderCount] = {0};
  int unloadedCount = 0;

  for (int i = 0; i < kShaderCount; i++) {
    if (IsOwnedShader(shader[i])) {
      const unsigned int id = shader[i].id;
      bool alreadyUnloaded = false;
      for (int j = 0; j < unloadedCount; j++) {
        if (unloadedIds[j] == id) {
          alreadyUnloaded = true;
          break;
        }
      }
      if (!alreadyUnloaded) {
        UnloadShader(shader[i]);
        unloadedIds[unloadedCount++] = id;
      }
    }
    shader[i] = Shader{0};
  }
}

Shader PostProcessing::GetShader(PostproShader shaderType) {
  const int idx = static_cast<int>(shaderType);
  if (idx < 0 || idx >= kShaderCount) {
    return ResolveSafeShader(Shader{0});
  }
  return ResolveSafeShader(shader[idx]);
}

Shader PostProcessing::GetShader(const char *shaderName) {
  if (shaderName) {
    for (int i = 0; i < kShaderCount; i++) {
      if (std::strcmp(shaderName, postproShaderText[i]) == 0) {
        return ResolveSafeShader(shader[i]);
      }
    }
  }
  return ResolveSafeShader(shader[FX_GRAYSCALE]);
}

void PostProcessing::SetShader(PostproShader shaderType) {
  const int idx = static_cast<int>(shaderType);
  if (idx >= 0 && idx < kShaderCount) {
    currentShader = shaderType;
  }
}

void PostProcessing::SetShader(const char *shaderName) {
  if (!shaderName) {
    return;
  }
  for (int i = 0; i < kShaderCount; i++) {
    if (std::strcmp(shaderName, postproShaderText[i]) == 0) {
      currentShader = static_cast<PostproShader>(i);
      return;
    }
  }
}

void PostProcessing::SetShaderByIndex(int index) {
  if (index >= 0 && index < kShaderCount) {
    currentShader = static_cast<PostproShader>(index);
  }
}

Shader PostProcessing::GetCurrentShader() {
  const int idx = static_cast<int>(currentShader);
  if (idx < 0 || idx >= kShaderCount) {
    return ResolveSafeShader(Shader{0});
  }
  return ResolveSafeShader(shader[idx]);
}

int PostProcessing::GetCurrentShaderIndex() const {
  return static_cast<int>(currentShader);
}

const char *PostProcessing::GetShaderName(int index) const {
  if (index < 0 || index >= kShaderCount) {
    return "INVALID";
  }
  return postproShaderText[index];
}

bool PostProcessing::IsShaderLoaded(int index) const {
  if (index < 0 || index >= kShaderCount) {
    return false;
  }
  return m_caps[index].loaded;
}

const PostProcessShaderCaps &PostProcessing::GetShaderCaps(int index) const {
  static const PostProcessShaderCaps kEmptyCaps{};
  if (index < 0 || index >= kShaderCount) {
    return kEmptyCaps;
  }
  return m_caps[index];
}

void PostProcessing::ApplyCurrentShaderParams() {
  const int idx = static_cast<int>(currentShader);
  if (idx < 0 || idx >= kShaderCount || !m_caps[idx].loaded) {
    return;
  }
  const Shader s = shader[idx];
  const PostProcessShaderCaps &caps = m_caps[idx];
  if (caps.pixelWidthLoc != -1) {
    SetShaderValue(s, caps.pixelWidthLoc, &m_params.pixelWidth,
                   SHADER_UNIFORM_FLOAT);
  }
  if (caps.pixelHeightLoc != -1) {
    SetShaderValue(s, caps.pixelHeightLoc, &m_params.pixelHeight,
                   SHADER_UNIFORM_FLOAT);
  }
  if (caps.invertLoc != -1) {
    SetShaderValue(s, caps.invertLoc, &m_params.invert, SHADER_UNIFORM_INT);
  }
  if (caps.nearPlaneLoc != -1) {
    SetShaderValue(s, caps.nearPlaneLoc, &m_params.fogNearPlane,
                   SHADER_UNIFORM_FLOAT);
  }
  if (caps.farPlaneLoc != -1) {
    SetShaderValue(s, caps.farPlaneLoc, &m_params.fogFarPlane,
                   SHADER_UNIFORM_FLOAT);
  }
  if (caps.fogDensityLoc != -1) {
    SetShaderValue(s, caps.fogDensityLoc, &m_params.fogDensity,
                   SHADER_UNIFORM_FLOAT);
  }
  if (caps.fogColorLoc != -1) {
    SetShaderValue(s, caps.fogColorLoc, &m_params.fogColor, SHADER_UNIFORM_VEC4);
  }
}
