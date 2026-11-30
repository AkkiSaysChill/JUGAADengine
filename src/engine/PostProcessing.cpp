#include "engine/PostProcessing.h"
#include "engine/asset_loader.hpp"
#include "raylib.h"
#include "rlgl.h"
#include <cstring>
#include <iostream>
#include <iterator>

namespace {

constexpr int kShaderCount = 17;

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

Shader PostProcessing::GetCurrentShader() {
  const int idx = static_cast<int>(currentShader);
  if (idx < 0 || idx >= kShaderCount) {
    return ResolveSafeShader(Shader{0});
  }
  return ResolveSafeShader(shader[idx]);
}

int PostProcessing::GetCurrentShaderIndex() { return currentShader; }
