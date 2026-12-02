#include "engine/tools/RendererPanel.h"
#include "engine/Engine.h"
#include "engine/PhysicsSystem.h"
#include "engine/PostProcessing.h"
#include "engine/Profiler.h"
#include "engine/Renderer.h"
#include "imgui.h"
#include "raylib.h"
#include "rlImGui.h"
#include "rlgl.h"
#include <algorithm>
#include <array>
#include <cstdio>

namespace {

const char *GetDebugViewLabel(DebugViewMode mode) {
  switch (mode) {
  case DebugViewMode::None:
    return "None (Final Output)";
  case DebugViewMode::DepthBuffer:
    return "Depth Buffer (Linearized)";
  case DebugViewMode::ShadowMap:
    return "Shadow Map Depth";
  case DebugViewMode::Normals:
    return "Normals (Screen-Space)";
  case DebugViewMode::ReflectionTarget:
    return "Planar Reflection Target";
  case DebugViewMode::CloudTarget:
    return "Volumetric Cloud Target";
  case DebugViewMode::FogTarget:
    return "Volumetric Fog Target";
  default:
    return "Unknown";
  }
}

bool IsRenderPassActive(RenderPassId id, Engine &engine,
                        const Renderer &renderer, bool executedThisFrame) {
  switch (id) {
  case RenderPassId::ShadowMap:
    return renderer.ShadowsEnabled;
  case RenderPassId::SkyAndLightingPrep:
    return true;
  case RenderPassId::PlanarReflection:
    return renderer.PlanarReflectionActive;
  case RenderPassId::MainOpaqueWorld:
    return true;
  case RenderPassId::VolumetricClouds:
    return renderer.VolumetricCloudsActive;
  case RenderPassId::TransparentExtra3D:
    return renderer.Extra3DPassEnabled;
  case RenderPassId::Debug3D:
    return renderer.ShowBoundingBoxes ||
           engine.GetPhysicsSystem().GetDebugDrawer().HasAnyDebugDraw() ||
           executedThisFrame;
  case RenderPassId::VolumetricFog:
    return renderer.FogPassEnabled;
  case RenderPassId::FinalComposition:
    return true;
  default:
    return false;
  }
}

} // namespace

void RendererPanel::Draw(bool *pOpen) {
  if (!ImGui::Begin("Renderer", pOpen)) {
    ImGui::End();
    return;
  }

  if (!m_engine) {
    ImGui::TextDisabled("RendererPanel not attached to an Engine instance.");
    ImGui::End();
    return;
  }

  Renderer &renderer = m_engine->GetRenderer();
  PostProcessing &postPro = m_engine->GetPostProcessing();
  const Camera &camera = m_engine->GetCamera();
  const ProfilerFrameData &frame = Profiler::Get().GetLastFrame();
  const RenderTexture2D mainTarget = renderer.GetTarget();

  // --------------------------------------------------------------------------
  // 1. RENDERER OVERVIEW
  // --------------------------------------------------------------------------
  if (ImGui::CollapsingHeader("Overview", ImGuiTreeNodeFlags_DefaultOpen)) {
    const int winW = GetScreenWidth();
    const int winH = GetScreenHeight();
    const int rtW = mainTarget.texture.width;
    const int rtH = mainTarget.texture.height;

    int activePassCount = 0;
    for (size_t i = 0; i < frame.passes.size(); ++i) {
      if (frame.passes[i].executed) {
        activePassCount++;
      }
    }

    const int curShaderIdx = postPro.GetCurrentShaderIndex();
    const char *shaderName = postPro.GetShaderName(curShaderIdx);

    if (ImGui::BeginTable("RendererOverviewTbl", 2,
                          ImGuiTableFlags_BordersInnerV |
                              ImGuiTableFlags_SizingStretchProp)) {
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Window Resolution");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("%d x %d", winW, winH);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Main Render Target");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("%d x %d", rtW, rtH);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Active Camera");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("%s | FOV %.1f | Pos (%.1f, %.1f, %.1f)",
                  (camera.projection == CAMERA_PERSPECTIVE) ? "Perspective"
                                                            : "Orthographic",
                  camera.fovy, camera.position.x, camera.position.y,
                  camera.position.z);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Draw Calls / Triangles");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("%llu draws / %llu tris",
                  static_cast<unsigned long long>(frame.rendererDrawCalls),
                  static_cast<unsigned long long>(frame.rendererTriangles));

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Executed Passes");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("%d / %d", activePassCount,
                  static_cast<int>(RenderPassId::Count));

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Renderer Time (CPU / GPU)");
      ImGui::TableSetColumnIndex(1);
      if (!frame.gpuTimerSupported) {
        ImGui::Text("%.3f ms CPU | GPU Unsupported", frame.rendererCpuMs);
      } else if (!frame.gpuFrameValid) {
        ImGui::Text("%.3f ms CPU | GPU Pending...", frame.rendererCpuMs);
      } else {
        ImGui::Text("%.3f ms CPU | %.3f ms GPU", frame.rendererCpuMs,
                    frame.rendererGpuMs);
      }

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Post-Processing");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("%s (%s)", m_engine->PostProcessingActive ? "Active" : "Off",
                  shaderName);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Volumetric Clouds / Reflection");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("Clouds: %s | Reflection: %s",
                  renderer.VolumetricCloudsActive ? "Active" : "Off",
                  renderer.PlanarReflectionActive ? "Active" : "Off");

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Fog Pass State");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("%s (density %.5f)",
                  renderer.FogPassEnabled ? "Enabled" : "Disabled",
                  renderer.Fog.density);

      ImGui::EndTable();
    }
  }

  // --------------------------------------------------------------------------
  // 2. RENDER PASS INSPECTOR & SAFE PASS TOGGLES
  // --------------------------------------------------------------------------
  if (ImGui::CollapsingHeader("Render Passes", ImGuiTreeNodeFlags_DefaultOpen)) {
    ImGui::TextDisabled("Safe Feature & Pass Toggles:");
    ImGui::Checkbox("Shadows", &renderer.ShadowsEnabled);
    ImGui::SameLine();
    ImGui::Checkbox("Reflection", &renderer.PlanarReflectionActive);
    ImGui::SameLine();
    ImGui::Checkbox("Clouds", &renderer.VolumetricCloudsActive);

    ImGui::Checkbox("Extra 3D / Transparent", &renderer.Extra3DPassEnabled);
    ImGui::SameLine();
    ImGui::Checkbox("Fog Pass", &renderer.FogPassEnabled);
    ImGui::SameLine();
    ImGui::Checkbox("Post-Processing", &m_engine->PostProcessingActive);

    ImGui::Spacing();

    if (ImGui::BeginTable("RendererPassesTbl", 7,
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                              ImGuiTableFlags_SizingStretchProp)) {
      ImGui::TableSetupColumn("Pass");
      ImGui::TableSetupColumn("Active");
      ImGui::TableSetupColumn("Ran");
      ImGui::TableSetupColumn("CPU (ms)");
      ImGui::TableSetupColumn("GPU (ms)");
      ImGui::TableSetupColumn("Draws");
      ImGui::TableSetupColumn("Triangles");
      ImGui::TableHeadersRow();

      for (int i = 0; i < static_cast<int>(RenderPassId::Count); ++i) {
        const RenderPassStats &p = frame.passes[static_cast<size_t>(i)];
        const bool active = IsRenderPassActive(static_cast<RenderPassId>(i),
                                               *m_engine, renderer, p.executed);

        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextUnformatted(p.name[0] ? p.name : "Pass");

        ImGui::TableSetColumnIndex(1);
        ImGui::TextUnformatted(active ? "Yes" : "No");

        ImGui::TableSetColumnIndex(2);
        ImGui::TextUnformatted(p.executed ? "Yes" : "No");

        ImGui::TableSetColumnIndex(3);
        ImGui::Text("%.3f", p.cpuMs);

        ImGui::TableSetColumnIndex(4);
        if (!p.supportsGpuTiming) {
          ImGui::TextDisabled("CPU Only");
        } else if (!frame.gpuTimerSupported) {
          ImGui::TextDisabled("N/A");
        } else if (!p.executed) {
          ImGui::TextDisabled("-");
        } else if (!p.gpuValid) {
          ImGui::TextDisabled("Pending");
        } else {
          ImGui::Text("%.3f", p.gpuMs);
        }

        ImGui::TableSetColumnIndex(5);
        ImGui::Text("%llu", static_cast<unsigned long long>(p.drawCalls));

        ImGui::TableSetColumnIndex(6);
        ImGui::Text("%llu", static_cast<unsigned long long>(p.triangles));
      }

      ImGui::EndTable();
    }
  }

  // --------------------------------------------------------------------------
  // 3. WIREFRAME & DEBUG VIEWS
  // --------------------------------------------------------------------------
  if (ImGui::CollapsingHeader("Debug Views & Rasterization",
                              ImGuiTreeNodeFlags_DefaultOpen)) {
    ImGui::Checkbox("Global Wireframe Mode (3D Geometry)",
                    &renderer.WireframeMode);
    ImGui::Checkbox("Show Bounding Boxes (3D Objects)",
                    &renderer.ShowBoundingBoxes);

    const int currentDebugIdx = static_cast<int>(renderer.DebugView);
    if (ImGui::BeginCombo("Debug Output View",
                          GetDebugViewLabel(renderer.DebugView))) {
      for (int i = 0; i < static_cast<int>(DebugViewMode::Count); ++i) {
        const auto mode = static_cast<DebugViewMode>(i);
        const bool selected = (i == currentDebugIdx);
        if (ImGui::Selectable(GetDebugViewLabel(mode), selected)) {
          renderer.DebugView = mode;
        }
        if (selected) {
          ImGui::SetItemDefaultFocus();
        }
      }
      ImGui::EndCombo();
    }

    if (renderer.DebugView == DebugViewMode::DepthBuffer) {
      ImGui::DragFloat("Depth Near", &renderer.DebugDepthNear, 0.5f, 0.05f,
                       100.0f, "%.2f");
      ImGui::DragFloat("Depth Far", &renderer.DebugDepthFar, 5.0f, 1.0f,
                       20000.0f, "%.1f");
    } else if (renderer.DebugView == DebugViewMode::ShadowMap) {
      ImGui::SliderFloat("Shadow Contrast", &renderer.DebugShadowContrast, 0.1f,
                         8.0f, "%.2f");
    }

    if (ImGui::Button("Reset Debug Modes")) {
      renderer.ResetDebugModes();
    }
  }

  // --------------------------------------------------------------------------
  // 4. FRAMEBUFFER / RENDER TARGET INSPECTOR
  // --------------------------------------------------------------------------
  if (ImGui::CollapsingHeader("Framebuffer Inspector")) {
    constexpr int targetCount = static_cast<int>(RenderTargetId::Count);
    if (m_selectedTargetIdx < 0 || m_selectedTargetIdx >= targetCount) {
      m_selectedTargetIdx = 0;
    }

    const auto selectedId = static_cast<RenderTargetId>(m_selectedTargetIdx);
    const RenderTargetInspectionInfo selectedInfo =
        renderer.GetRenderTargetInfo(selectedId);

    if (ImGui::BeginCombo("Inspect Target", selectedInfo.name)) {
      for (int i = 0; i < targetCount; ++i) {
        const RenderTargetInspectionInfo info =
            renderer.GetRenderTargetInfo(static_cast<RenderTargetId>(i));
        const bool selected = (i == m_selectedTargetIdx);
        if (ImGui::Selectable(info.name, selected)) {
          m_selectedTargetIdx = i;
        }
        if (selected) {
          ImGui::SetItemDefaultFocus();
        }
      }
      ImGui::EndCombo();
    }

    if (ImGui::BeginTable("RenderTargetMetaTbl", 2,
                          ImGuiTableFlags_BordersInnerV |
                              ImGuiTableFlags_SizingStretchProp)) {
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Allocated");
      ImGui::TableSetColumnIndex(1);
      ImGui::TextUnformatted(selectedInfo.allocated ? "Yes" : "No");

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Rendered This Frame");
      ImGui::TableSetColumnIndex(1);
      ImGui::TextUnformatted(selectedInfo.renderedThisFrame ? "Yes" : "No");

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Resolution");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("%d x %d", selectedInfo.width, selectedInfo.height);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Format");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("%s (%d)%s",
                  rlGetPixelFormatName(
                      static_cast<unsigned int>(selectedInfo.format)),
                  selectedInfo.format,
                  selectedInfo.isDepthOnly ? " [Depth]" : "");

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("GL Texture ID");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("%u", selectedInfo.textureId);

      ImGui::EndTable();
    }

    if (selectedId == RenderTargetId::MainDepth) {
      ImGui::DragFloat("Preview Depth Near", &renderer.DebugDepthNear, 0.5f,
                       0.05f, 100.0f, "%.2f");
      ImGui::DragFloat("Preview Depth Far", &renderer.DebugDepthFar, 5.0f, 1.0f,
                       20000.0f, "%.1f");
    } else if (selectedId == RenderTargetId::ShadowMap) {
      ImGui::SliderFloat("Preview Shadow Contrast",
                         &renderer.DebugShadowContrast, 0.1f, 8.0f, "%.2f");
    }

    const Texture2D previewTex =
        renderer.GetRenderTargetPreviewTexture(selectedId);
    if (previewTex.id != 0 && previewTex.width > 0 && previewTex.height > 0) {
      const float availW = std::max(ImGui::GetContentRegionAvail().x, 120.0f);
      const float aspect = static_cast<float>(previewTex.height) /
                           static_cast<float>(previewTex.width);
      int dispW = static_cast<int>(std::min(availW, 340.0f));
      int dispH = static_cast<int>(static_cast<float>(dispW) * aspect);
      if (dispH > 220) {
        dispH = 220;
        dispW = std::max(1, static_cast<int>(static_cast<float>(dispH) / aspect));
      }
      rlImGuiImageRect(
          &previewTex, dispW, dispH,
          Rectangle{0.0f, 0.0f, static_cast<float>(previewTex.width),
                    -static_cast<float>(previewTex.height)});
    } else {
      ImGui::TextDisabled("Preview unavailable (target not allocated).");
    }
  }

  // --------------------------------------------------------------------------
  // 5. POST-PROCESSING CONTROLS
  // --------------------------------------------------------------------------
  if (ImGui::CollapsingHeader("Post-Processing")) {
    ImGui::Checkbox("Enable Post-Processing", &m_engine->PostProcessingActive);

    const int shaderCount = postPro.GetShaderCount();
    int curIdx = postPro.GetCurrentShaderIndex();
    char curLabel[96];
    std::snprintf(curLabel, sizeof(curLabel), "%s%s",
                  postPro.GetShaderName(curIdx),
                  postPro.IsShaderLoaded(curIdx) ? "" : " [Not Loaded]");

    if (ImGui::BeginCombo("Post-Process Shader", curLabel)) {
      for (int i = 0; i < shaderCount; ++i) {
        const bool loaded = postPro.IsShaderLoaded(i);
        char itemLabel[96];
        std::snprintf(itemLabel, sizeof(itemLabel), "%s%s",
                      postPro.GetShaderName(i), loaded ? "" : " [Not Loaded]");
        const bool selected = (i == curIdx);
        ImGui::BeginDisabled(!loaded);
        if (ImGui::Selectable(itemLabel, selected) && loaded) {
          postPro.SetShaderByIndex(i);
          curIdx = i;
        }
        if (selected) {
          ImGui::SetItemDefaultFocus();
        }
        ImGui::EndDisabled();
      }
      ImGui::EndCombo();
    }

    const PostProcessShaderCaps &caps = postPro.GetShaderCaps(curIdx);
    PostProcessParams &params = postPro.GetParams();

    ImGui::TextDisabled(
        "Shader status: %s | Uniforms: time=%s, resolution=%s, depth=%s",
        caps.loaded ? "Loaded" : "Missing", caps.hasTime ? "yes" : "no",
        caps.hasResolution ? "yes" : "no",
        caps.hasDepthTexture ? "yes" : "no");

    bool hasEditableParams = false;
    if (caps.pixelWidthLoc >= 0) {
      hasEditableParams = true;
      ImGui::SliderFloat("Pixel Width", &params.pixelWidth, 1.0f, 32.0f,
                         "%.1f");
    }
    if (caps.pixelHeightLoc >= 0) {
      hasEditableParams = true;
      ImGui::SliderFloat("Pixel Height", &params.pixelHeight, 1.0f, 32.0f,
                         "%.1f");
    }
    if (caps.invertLoc >= 0) {
      hasEditableParams = true;
      bool invert = (params.invert != 0);
      if (ImGui::Checkbox("Invert Cross Stitch", &invert)) {
        params.invert = invert ? 1 : 0;
      }
    }
    if (caps.nearPlaneLoc >= 0) {
      hasEditableParams = true;
      ImGui::DragFloat("Post Fog Near", &params.fogNearPlane, 0.5f, 0.05f,
                       100.0f, "%.2f");
    }
    if (caps.farPlaneLoc >= 0) {
      hasEditableParams = true;
      ImGui::DragFloat("Post Fog Far", &params.fogFarPlane, 5.0f, 1.0f,
                       20000.0f, "%.1f");
    }
    if (caps.fogDensityLoc >= 0) {
      hasEditableParams = true;
      ImGui::SliderFloat("Post Fog Density", &params.fogDensity, 0.0f, 0.05f,
                         "%.5f");
    }
    if (caps.fogColorLoc >= 0) {
      hasEditableParams = true;
      float col[4] = {params.fogColor.x, params.fogColor.y, params.fogColor.z,
                      params.fogColor.w};
      if (ImGui::ColorEdit4("Post Fog Color", col)) {
        params.fogColor = {col[0], col[1], col[2], col[3]};
      }
    }

    if (!hasEditableParams) {
      ImGui::TextDisabled(
          "Selected shader exposes no editable parameter uniforms.");
    }
  }

  ImGui::End();
}
