#include "engine/tools/LightingPanel.h"
#include "engine/DayNightCycle.h"
#include "engine/Engine.h"
#include "engine/GameObjectManager.h"
#include "engine/LightComponent.h"
#include "engine/LightingDiagnostics.h"
#include "engine/Profiler.h"
#include "engine/Renderer.h"
#include "engine/WeatherSystem.h"
#include "imgui.h"
#include "raylib.h"
#include "rlImGui.h"
#include "rlgl.h"
#include <algorithm>
#include <cctype>
#include <cstdio>

namespace {

bool ContainsCaseInsensitive(const char *haystack, const char *needle) {
  if (!needle || needle[0] == '\0') {
    return true;
  }
  if (!haystack) {
    return false;
  }
  for (const char *h = haystack; *h != '\0'; ++h) {
    const char *hIt = h;
    const char *nIt = needle;
    while (*hIt != '\0' && *nIt != '\0' &&
           std::tolower(static_cast<unsigned char>(*hIt)) ==
               std::tolower(static_cast<unsigned char>(*nIt))) {
      ++hIt;
      ++nIt;
    }
    if (*nIt == '\0') {
      return true;
    }
  }
  return false;
}

bool MatchesLightFilter(const LightSourceSnapshot &l, int typeFilter,
                        int enabledFilter, const char *search) {
  if (typeFilter == 1 && l.type != LightType::POINT) {
    return false;
  }
  if (typeFilter == 2 && l.type != LightType::SPOT) {
    return false;
  }
  if (enabledFilter == 1 && !l.enabled) {
    return false;
  }
  if (enabledFilter == 2 && l.enabled) {
    return false;
  }
  if (search && search[0] != '\0') {
    if (!ContainsCaseInsensitive(l.ownerName.data(), search) &&
        !ContainsCaseInsensitive(GetLightTypeName(l.type), search)) {
      return false;
    }
  }
  return true;
}

void FormatHoursHHMM(float timeHours, char *outBuf, size_t bufSize) {
  int totalMinutes = static_cast<int>(timeHours * 60.0f + 0.5f);
  totalMinutes = ((totalMinutes % (24 * 60)) + (24 * 60)) % (24 * 60);
  const int hh = totalMinutes / 60;
  const int mm = totalMinutes % 60;
  std::snprintf(outBuf, bufSize, "%02d:%02d", hh, mm);
}

} // namespace

void LightingPanel::DrawDebug3D() {
  if (!m_engine || !m_debugSettings.HasAnyActive()) {
    return;
  }
  DrawLightingDebugVisualization(m_engine->GetGameObjectManager(),
                                 m_debugSettings, m_selectedKey, GetTime());
}

void LightingPanel::Draw(bool *pOpen) {
  if (!ImGui::Begin("Lighting", pOpen)) {
    ImGui::End();
    return;
  }

  if (!m_engine) {
    ImGui::TextDisabled("LightingPanel not attached to an Engine instance.");
    ImGui::End();
    return;
  }

  GameObjectManager &scene = m_engine->GetGameObjectManager();
  Renderer &renderer = m_engine->GetRenderer();
  DayNightCycle &dayNight = m_engine->GetDayNightCycle();
  const WeatherSystem &weather = m_engine->GetWeatherSystem();
  const ProfilerFrameData &frame = Profiler::Get().GetLastFrame();
  const LightingFrameStats &renStats = renderer.GetLightingFrameStats();

  const int maxSupported = renderer.GetMaxSupportedLights();
  CollectLightingDiagnostics(scene, maxSupported, GetTime(), m_snapshot);
  const LightingSummaryStats &summary = m_snapshot.stats;

  // Validate selected key against live snapshot so destroyed objects clear safely
  int selectedIdx = -1;
  if (m_selectedKey.IsValid()) {
    for (size_t i = 0; i < m_snapshot.lights.size(); ++i) {
      if (m_snapshot.lights[i].key == m_selectedKey) {
        selectedIdx = static_cast<int>(i);
        break;
      }
    }
    if (selectedIdx == -1) {
      m_selectedKey = LightRuntimeKey{};
    }
  }

  const RenderTargetInspectionInfo shadowTargetInfo =
      renderer.GetRenderTargetInfo(RenderTargetId::ShadowMap);
  const RenderPassStats &shadowPassStats =
      frame.passes[static_cast<size_t>(RenderPassId::ShadowMap)];
  const LightingState &sunState = dayNight.GetCurrentLighting();

  // --------------------------------------------------------------------------
  // 1. OVERVIEW
  // --------------------------------------------------------------------------
  if (ImGui::CollapsingHeader("Overview", ImGuiTreeNodeFlags_DefaultOpen)) {
    char clockStr[16];
    FormatHoursHHMM(dayNight.GetTime(), clockStr, sizeof(clockStr));

    if (ImGui::BeginTable("LightingOverviewTbl", 2,
                          ImGuiTableFlags_BordersInnerV |
                              ImGuiTableFlags_SizingStretchProp)) {
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Scene Light Components / Sources");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("%d components | %d total lights", summary.totalComponents,
                  summary.totalLights);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Enabled / Disabled Lights");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("%d enabled | %d disabled", summary.enabledLights,
                  summary.disabledLights);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Light Types (Point / Spot)");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("%d point | %d spot", summary.pointLights,
                  summary.spotLights);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Renderer Gathered / Capacity");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("%d gathered / %d max (skipped over limit: %d)",
                  renStats.gatheredLights, maxSupported,
                  renStats.skippedOverLimitLights);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Lighting Gather CPU Time");
      ImGui::TableSetColumnIndex(1);
      if (Profiler::Get().IsEnabled()) {
        ImGui::Text("%.4f ms CPU (frame stats)", frame.lightingGatherCpuMs);
      } else {
        ImGui::Text("%.4f ms CPU", renStats.gatherCpuMs);
      }

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Sun / Key Light & DayNight");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("%s (%s) | %s | Dir (%.2f, %.2f, %.2f)", clockStr,
                  dayNight.GetCurrentPhaseName(),
                  dayNight.IsPaused() ? "Paused" : "Active",
                  sunState.lightDir.x, sunState.lightDir.y, sunState.lightDir.z);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Shadows");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("%s | %dx%d (%s) | Ran: %s",
                  renderer.ShadowsEnabled ? "Enabled" : "Disabled",
                  shadowTargetInfo.width, shadowTargetInfo.height,
                  shadowTargetInfo.allocated ? "Allocated" : "Unallocated",
                  shadowTargetInfo.renderedThisFrame ? "Yes" : "No");

      ImGui::EndTable();
    }

    if (summary.skippedOverLimitLights > 0) {
      ImGui::TextColored(
          ImVec4(1.0f, 0.75f, 0.25f, 1.0f),
          "%d enabled light(s) exceed renderer capacity (%d) and are not "
          "submitted to shaders.",
          summary.skippedOverLimitLights, maxSupported);
    }
  }

  // --------------------------------------------------------------------------
  // 2. LIGHT SOURCES
  // --------------------------------------------------------------------------
  if (ImGui::CollapsingHeader("Light Sources",
                              ImGuiTreeNodeFlags_DefaultOpen)) {
    ImGui::SetNextItemWidth(150.0f);
    ImGui::InputTextWithHint("##LightSearch", "Filter owner / type...",
                             m_searchFilter.data(), m_searchFilter.size());
    ImGui::SameLine();
    const char *typeOpts[] = {"All Types", "Point", "Spot"};
    ImGui::SetNextItemWidth(95.0f);
    ImGui::Combo("##LightTypeFilter", &m_typeFilter, typeOpts, 3);
    ImGui::SameLine();
    const char *stateOpts[] = {"All States", "Enabled", "Disabled"};
    ImGui::SetNextItemWidth(100.0f);
    ImGui::Combo("##LightStateFilter", &m_enabledFilter, stateOpts, 3);

    const int totalLights = static_cast<int>(m_snapshot.lights.size());
    const bool hasFilter = (m_typeFilter != 0 || m_enabledFilter != 0 ||
                            m_searchFilter[0] != '\0');

    if (ImGui::BeginTable(
            "LightSourcesTbl", 8,
            ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable |
                ImGuiTableFlags_SizingStretchProp,
            ImVec2(0.0f, 185.0f))) {
      ImGui::TableSetupScrollFreeze(0, 1);
      ImGui::TableSetupColumn("ID", ImGuiTableColumnFlags_WidthFixed, 52.0f);
      ImGui::TableSetupColumn("Owner");
      ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 48.0f);
      ImGui::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthFixed, 76.0f);
      ImGui::TableSetupColumn("Int", ImGuiTableColumnFlags_WidthFixed, 48.0f);
      ImGui::TableSetupColumn("Rad", ImGuiTableColumnFlags_WidthFixed, 48.0f);
      ImGui::TableSetupColumn("Color", ImGuiTableColumnFlags_WidthFixed, 42.0f);
      ImGui::TableSetupColumn("World Pos");
      ImGui::TableHeadersRow();

      auto drawRow = [&](int rowIdx) {
        const LightSourceSnapshot &l = m_snapshot.lights[rowIdx];
        const bool isSelected = (l.key == m_selectedKey);

        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        char idSel[48];
        std::snprintf(idSel, sizeof(idSel), "%llu.%u##ls_%d",
                      static_cast<unsigned long long>(l.key.componentId),
                      l.key.lightIndex, rowIdx);
        if (ImGui::Selectable(idSel, isSelected,
                              ImGuiSelectableFlags_SpanAllColumns)) {
          m_selectedKey = l.key;
          selectedIdx = rowIdx;
        }

        ImGui::TableSetColumnIndex(1);
        ImGui::TextUnformatted(l.ownerName.data());

        ImGui::TableSetColumnIndex(2);
        ImGui::TextUnformatted(GetLightTypeName(l.type));

        ImGui::TableSetColumnIndex(3);
        if (!l.enabled) {
          ImGui::TextDisabled("Disabled");
        } else if (l.skippedOverLimit) {
          ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.2f, 1.0f), "Over Limit");
        } else {
          ImGui::TextUnformatted("Active");
        }

        ImGui::TableSetColumnIndex(4);
        ImGui::Text("%.2f", l.intensity);

        ImGui::TableSetColumnIndex(5);
        ImGui::Text("%.1f", l.radius);

        ImGui::TableSetColumnIndex(6);
        ImVec4 colVec(std::clamp(l.color.x, 0.0f, 1.0f),
                      std::clamp(l.color.y, 0.0f, 1.0f),
                      std::clamp(l.color.z, 0.0f, 1.0f), 1.0f);
        char swatchId[32];
        std::snprintf(swatchId, sizeof(swatchId), "##col_%d", rowIdx);
        ImGui::ColorButton(swatchId, colVec, ImGuiColorEditFlags_NoTooltip,
                           ImVec2(18.0f, 14.0f));

        ImGui::TableSetColumnIndex(7);
        ImGui::Text("(%.1f, %.1f, %.1f)", l.worldPosition.x, l.worldPosition.y,
                    l.worldPosition.z);
      };

      if (!hasFilter) {
        ImGuiListClipper clipper;
        clipper.Begin(totalLights);
        while (clipper.Step()) {
          for (int row = clipper.DisplayStart; row < clipper.DisplayEnd;
               ++row) {
            drawRow(row);
          }
        }
      } else {
        for (int row = 0; row < totalLights; ++row) {
          if (MatchesLightFilter(m_snapshot.lights[row], m_typeFilter,
                                 m_enabledFilter, m_searchFilter.data())) {
            drawRow(row);
          }
        }
      }

      ImGui::EndTable();
    }
  }

  // --------------------------------------------------------------------------
  // 3. SELECTED LIGHT
  // --------------------------------------------------------------------------
  if (ImGui::CollapsingHeader("Selected Light",
                              ImGuiTreeNodeFlags_DefaultOpen)) {
    if (selectedIdx < 0 ||
        selectedIdx >= static_cast<int>(m_snapshot.lights.size())) {
      ImGui::TextDisabled("Select a light in the table above to inspect or "
                          "edit its parameters.");
    } else {
      const LightSourceSnapshot &sel = m_snapshot.lights[selectedIdx];
      MutableLightHandle handle = FindMutableLightSource(scene, m_selectedKey);

      if (!handle.IsValid()) {
        m_selectedKey = LightRuntimeKey{};
        ImGui::TextDisabled("Selected light was destroyed.");
      } else {
        LightSource &src = *handle.source;

        ImGui::Text("ID #%llu.%u (%s) | Type: %s",
                    static_cast<unsigned long long>(sel.key.componentId),
                    sel.key.lightIndex, sel.ownerName.data(),
                    GetLightTypeName(src.type));
        ImGui::TextDisabled(
            "World Pos (%.2f, %.2f, %.2f) | Effective Int: %.2f | %s",
            sel.worldPosition.x, sel.worldPosition.y, sel.worldPosition.z,
            sel.currentIntensity,
            sel.gatheredByRenderer
                ? "Submitted to shaders"
                : (sel.skippedOverLimit ? "Skipped (exceeds renderer limit)"
                                        : "Disabled"));
        if (src.type == LightType::SPOT) {
          ImGui::TextDisabled("World Dir: (%.2f, %.2f, %.2f) | Shadow "
                              "Contribution: None (Sun/Key Only)",
                              sel.worldDirection.x, sel.worldDirection.y,
                              sel.worldDirection.z);
        } else {
          ImGui::TextDisabled(
              "Shadow Contribution: None (Sun/Key Light Only)");
        }

        ImGui::Separator();

        bool enabled = src.enabled;
        if (ImGui::Checkbox("Enabled", &enabled)) {
          src.SetEnabled(enabled);
        }

        float colArr[3] = {src.color.x, src.color.y, src.color.z};
        if (ImGui::ColorEdit3("Color", colArr)) {
          src.SetColorRGB(Vector3{colArr[0], colArr[1], colArr[2]});
        }

        float intensityVal = src.intensity;
        if (ImGui::DragFloat("Intensity", &intensityVal, 0.05f, 0.0f, 50.0f,
                             "%.2f")) {
          src.SetIntensity(intensityVal);
        }

        float radiusVal = src.radius;
        if (ImGui::DragFloat("Radius", &radiusVal, 0.25f, 0.1f, 500.0f,
                             "%.2f")) {
          src.SetRadius(radiusVal);
        }

        float offsetArr[3] = {src.localOffset.x, src.localOffset.y,
                              src.localOffset.z};
        if (ImGui::DragFloat3("Local Position Offset", offsetArr, 0.1f, -500.0f,
                              500.0f, "%.2f")) {
          src.SetLocalOffset(Vector3{offsetArr[0], offsetArr[1], offsetArr[2]});
        }

        if (src.type == LightType::SPOT) {
          float dirArr[3] = {src.localDirection.x, src.localDirection.y,
                             src.localDirection.z};
          if (ImGui::DragFloat3("Local Direction", dirArr, 0.02f, -1.0f, 1.0f,
                                "%.3f")) {
            src.SetLocalDirection(Vector3{dirArr[0], dirArr[1], dirArr[2]});
          }

          float innerDeg = src.GetInnerConeAngleDeg();
          float outerDeg = src.GetOuterConeAngleDeg();
          bool coneChanged = false;
          if (ImGui::SliderFloat("Inner Cone (deg)", &innerDeg, 1.0f, 85.0f,
                                 "%.1f")) {
            coneChanged = true;
          }
          if (ImGui::SliderFloat("Outer Cone (deg)", &outerDeg, 1.0f, 89.0f,
                                 "%.1f")) {
            coneChanged = true;
          }
          if (coneChanged) {
            src.SetConeAnglesDeg(innerDeg, outerDeg);
          }
        }

        bool flickerOn = src.IsFlickerEnabled();
        if (ImGui::Checkbox("Enable Flicker", &flickerOn)) {
          src.SetFlicker(flickerOn, src.flickerAmount, src.flickerSpeed);
        }
        if (flickerOn) {
          float amt = src.flickerAmount;
          float spd = src.flickerSpeed;
          bool flickerEdited = false;
          if (ImGui::SliderFloat("Flicker Amount", &amt, 0.005f, 1.0f,
                                 "%.3f")) {
            flickerEdited = true;
          }
          if (ImGui::SliderFloat("Flicker Speed", &spd, 0.1f, 40.0f, "%.1f")) {
            flickerEdited = true;
          }
          if (flickerEdited) {
            src.SetFlicker(true, amt, spd);
          }
        }
      }
    }
  }

  // --------------------------------------------------------------------------
  // 4. LIGHT PRESETS
  // --------------------------------------------------------------------------
  if (ImGui::CollapsingHeader("Light Presets")) {
    ImGui::Checkbox("Filter by Selected Light Type", &m_filterPresetsByType);

    if (selectedIdx < 0 ||
        selectedIdx >= static_cast<int>(m_snapshot.lights.size())) {
      ImGui::TextDisabled("Select a light above to apply an engine preset.");
    } else {
      MutableLightHandle handle = FindMutableLightSource(scene, m_selectedKey);
      if (!handle.IsValid()) {
        m_selectedKey = LightRuntimeKey{};
        ImGui::TextDisabled("Selected light no longer exists.");
      } else {
        LightSource &src = *handle.source;
        constexpr LightPreset kPresets[] = {
            LightPreset::LANTERN,
            LightPreset::FLASHLIGHT,
            LightPreset::STREET_LIGHT,
            LightPreset::LIGHT_BULB,
        };

        if (ImGui::BeginTable("LightPresetsTbl", 4,
                              ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                                  ImGuiTableFlags_SizingStretchProp)) {
          ImGui::TableSetupColumn("Preset");
          ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed,
                                  52.0f);
          ImGui::TableSetupColumn("Summary");
          ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthFixed,
                                  68.0f);
          ImGui::TableHeadersRow();

          for (LightPreset preset : kPresets) {
            const LightType targetType = GetLightPresetCompatibleType(preset);
            if (m_filterPresetsByType && targetType != src.type) {
              continue;
            }
            const LightSource preview(preset);

            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextUnformatted(GetLightPresetName(preset));

            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(GetLightTypeName(targetType));

            ImGui::TableSetColumnIndex(2);
            ImGui::Text("Int %.1f | Rad %.0f%s", preview.intensity,
                        preview.radius,
                        preview.IsFlickerEnabled() ? " | Flicker" : "");

            ImGui::TableSetColumnIndex(3);
            char btnId[48];
            std::snprintf(btnId, sizeof(btnId), "Apply##preset_%d",
                          static_cast<int>(preset));
            if (ImGui::SmallButton(btnId)) {
              src.ApplyPreset(preset);
            }
          }

          ImGui::EndTable();
        }
      }
    }
  }

  // --------------------------------------------------------------------------
  // 5. DAY/NIGHT CYCLE
  // --------------------------------------------------------------------------
  if (ImGui::CollapsingHeader("Day/Night Cycle",
                              ImGuiTreeNodeFlags_DefaultOpen)) {
    float timeHours = dayNight.GetTime();
    char clockStr[16];
    FormatHoursHHMM(timeHours, clockStr, sizeof(clockStr));

    ImGui::Text("Time: %s (%.2f h) | Phase: %s", clockStr, timeHours,
                dayNight.GetCurrentPhaseName());
    ImGui::TextDisabled("Auto Progression: %s (requires scene Update(dt))",
                        dayNight.IsAutoProgressEnabled() ? "Active" : "Off");

    if (ImGui::SliderFloat("Time of Day (h)", &timeHours, 0.0f, 24.0f,
                           "%.2f h")) {
      dayNight.SetTime(timeHours);
    }

    if (ImGui::Button("-1h")) {
      dayNight.StepTime(-1.0f);
    }
    ImGui::SameLine();
    if (ImGui::Button("-15m")) {
      dayNight.StepTime(-0.25f);
    }
    ImGui::SameLine();
    if (ImGui::Button("+15m")) {
      dayNight.StepTime(0.25f);
    }
    ImGui::SameLine();
    if (ImGui::Button("+1h")) {
      dayNight.StepTime(1.0f);
    }
    ImGui::SameLine();
    if (ImGui::Button("Dawn")) {
      dayNight.SetTime(6.2f);
    }
    ImGui::SameLine();
    if (ImGui::Button("Noon")) {
      dayNight.SetTime(12.0f);
    }
    ImGui::SameLine();
    if (ImGui::Button("Sunset")) {
      dayNight.SetTime(18.0f);
    }
    ImGui::SameLine();
    if (ImGui::Button("Night")) {
      dayNight.SetTime(0.0f);
    }

    bool paused = dayNight.IsPaused();
    if (ImGui::Checkbox("Pause Cycle", &paused)) {
      dayNight.SetPaused(paused);
    }

    float scale = dayNight.GetTimeScale();
    if (ImGui::SliderFloat("Time Scale", &scale, 0.0f, 2.0f, "%.3f h/s")) {
      dayNight.SetTimeScale(scale);
    }

    if (ImGui::Button("Reset DayNight Defaults")) {
      dayNight.Reset();
    }
  }

  // --------------------------------------------------------------------------
  // 6. SUN & AMBIENT LIGHTING
  // --------------------------------------------------------------------------
  if (ImGui::CollapsingHeader("Sun & Ambient Lighting")) {
    const LightingState &ls = dayNight.GetCurrentLighting();
    const auto &weatherProfile = weather.GetActiveProfile();
    const Vector3 effectiveSun = renderer.GetEnvSunColor();
    const Vector3 toLight = renderer.GetSkySunVector();

    if (ImGui::BeginTable("SunAmbientTbl", 2,
                          ImGuiTableFlags_BordersInnerV |
                              ImGuiTableFlags_SizingStretchProp)) {
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Light Propagation Dir");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("(%.3f, %.3f, %.3f)", ls.lightDir.x, ls.lightDir.y,
                  ls.lightDir.z);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Direction To Sun/Moon");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("(%.3f, %.3f, %.3f) | Elev %.3f", toLight.x, toLight.y,
                  toLight.z, dayNight.GetSolarElevation());

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Key Light Color (DayNight)");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("(%.2f, %.2f, %.2f) | Weather Dim %.2fx", ls.lightColor.x,
                  ls.lightColor.y, ls.lightColor.z,
                  weatherProfile.sunDimFactor);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Effective Renderer Sun RGB");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("(%.2f, %.2f, %.2f)", effectiveSun.x, effectiveSun.y,
                  effectiveSun.z);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Tri-Ambient Sky / Equator / Ground");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("(%.2f,%.2f,%.2f) / (%.2f,%.2f,%.2f) / (%.2f,%.2f,%.2f)",
                  ls.skyColor.x, ls.skyColor.y, ls.skyColor.z,
                  ls.equatorColor.x, ls.equatorColor.y, ls.equatorColor.z,
                  ls.groundColor.x, ls.groundColor.y, ls.groundColor.z);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Cycle Ambient Base / State");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("(%.2f, %.2f, %.2f) | %s", ls.ambientColor.x,
                  ls.ambientColor.y, ls.ambientColor.z,
                  ls.isNight ? "Night (Moon)" : "Day (Sun)");

      ImGui::EndTable();
    }
    ImGui::TextDisabled("Solar direction, color, and ambient GI are driven "
                        "by DayNightCycle + WeatherSystem.");
  }

  // --------------------------------------------------------------------------
  // 7. SHADOWS
  // --------------------------------------------------------------------------
  if (ImGui::CollapsingHeader("Shadows", ImGuiTreeNodeFlags_DefaultOpen)) {
    ImGui::Checkbox("Enable Shadow Pass", &renderer.ShadowsEnabled);

    constexpr int kResOptions[] = {512, 1024, 2048, 4096};
    const char *kResLabels[] = {"512 x 512", "1024 x 1024", "2048 x 2048",
                                "4096 x 4096"};
    const int curRes = renderer.GetShadowMapResolution();
    int curResIdx = 3;
    for (int i = 0; i < 4; ++i) {
      if (kResOptions[i] == curRes) {
        curResIdx = i;
        break;
      }
    }
    if (ImGui::Combo("Shadow Map Resolution", &curResIdx, kResLabels, 4)) {
      renderer.SetShadowMapResolution(kResOptions[curResIdx]);
    }

    if (ImGui::BeginTable("ShadowDiagTbl", 2,
                          ImGuiTableFlags_BordersInnerV |
                              ImGuiTableFlags_SizingStretchProp)) {
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Shadow Map Target");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("%dx%d | %s | Ran: %s | GL ID %u", shadowTargetInfo.width,
                  shadowTargetInfo.height,
                  shadowTargetInfo.allocated ? "Allocated" : "Missing",
                  shadowTargetInfo.renderedThisFrame ? "Yes" : "No",
                  shadowTargetInfo.textureId);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Shadow Format / Frustum");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("%s | Ortho Size %.1f",
                  rlGetPixelFormatName(
                      static_cast<unsigned int>(shadowTargetInfo.format)),
                  renStats.shadowOrthoSize);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Shadow Pass Timing");
      ImGui::TableSetColumnIndex(1);
      if (!shadowPassStats.executed) {
        ImGui::TextDisabled("Did not execute this frame");
      } else if (!frame.gpuTimerSupported) {
        ImGui::Text("%.3f ms CPU | GPU Unsupported", shadowPassStats.cpuMs);
      } else if (!shadowPassStats.gpuValid) {
        ImGui::Text("%.3f ms CPU | GPU Pending...", shadowPassStats.cpuMs);
      } else {
        ImGui::Text("%.3f ms CPU | %.3f ms GPU", shadowPassStats.cpuMs,
                    shadowPassStats.gpuMs);
      }

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Shadow Draw Calls / Triangles");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("%llu draws / %llu tris",
                  static_cast<unsigned long long>(shadowPassStats.drawCalls),
                  static_cast<unsigned long long>(shadowPassStats.triangles));

      ImGui::EndTable();
    }

    ImGui::TextDisabled("Shadow bias is shader-calibrated (shadowmap.fs: "
                        "slope 0.00065, min 0.00012, 5x5 PCF).");

    bool fullscreenShadow = (renderer.DebugView == DebugViewMode::ShadowMap);
    if (ImGui::Checkbox("Fullscreen Shadow Map View", &fullscreenShadow)) {
      renderer.DebugView =
          fullscreenShadow ? DebugViewMode::ShadowMap : DebugViewMode::None;
    }
    ImGui::Checkbox("Show Shadow Map Thumbnail Preview", &m_showShadowPreview);

    if (fullscreenShadow || m_showShadowPreview) {
      ImGui::SliderFloat("Shadow Preview Contrast",
                         &renderer.DebugShadowContrast, 0.1f, 8.0f, "%.2f");
    }

    if (m_showShadowPreview) {
      const Texture2D shadowPreview =
          renderer.GetRenderTargetPreviewTexture(RenderTargetId::ShadowMap);
      if (shadowPreview.id != 0 && shadowPreview.width > 0 &&
          shadowPreview.height > 0) {
        const int previewDim =
            static_cast<int>(std::clamp(ImGui::GetContentRegionAvail().x, 120.0f, 240.0f));
        rlImGuiImageRect(&shadowPreview, previewDim, previewDim,
                         Rectangle{0.0f, 0.0f,
                                   static_cast<float>(shadowPreview.width),
                                   -static_cast<float>(shadowPreview.height)});
      } else {
        ImGui::TextDisabled("Shadow map preview unavailable.");
      }
    }
  }

  // --------------------------------------------------------------------------
  // 8. DEBUG VISUALIZATION
  // --------------------------------------------------------------------------
  if (ImGui::CollapsingHeader("Debug Visualization",
                              ImGuiTreeNodeFlags_DefaultOpen)) {
    ImGui::Checkbox("Enable Light Debug Visualization",
                    &m_debugSettings.enabled);
    ImGui::BeginDisabled(!m_debugSettings.enabled);
    ImGui::Checkbox("Point Light Radius Rings",
                    &m_debugSettings.showPointRadius);
    ImGui::Checkbox("Spot Light Cones", &m_debugSettings.showSpotCones);
    ImGui::Checkbox("Light Position Markers", &m_debugSettings.showMarkers);
    ImGui::Checkbox("Light Direction Arrows", &m_debugSettings.showDirection);
    ImGui::Checkbox("Highlight Selected Light",
                    &m_debugSettings.highlightSelected);
    ImGui::Checkbox("Include Disabled Lights",
                    &m_debugSettings.includeDisabled);
    ImGui::EndDisabled();

    if (ImGui::Button("Reset Light Debug Visualization")) {
      m_debugSettings.Reset();
    }
    ImGui::SameLine();
    ImGui::TextDisabled("Rendered in Debug3D pass; zero overhead when off.");
  }

  ImGui::End();
}
