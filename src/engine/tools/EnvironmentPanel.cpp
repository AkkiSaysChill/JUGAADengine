#include "engine/tools/EnvironmentPanel.h"
#include "engine/DayNightCycle.h"
#include "engine/Engine.h"
#include "engine/Profiler.h"
#include "engine/Renderer.h"
#include "engine/WeatherSystem.h"
#include "imgui.h"
#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {

void EmitLine3D(Vector3 a, Vector3 b, unsigned char r, unsigned char g,
                unsigned char bl, unsigned char al) {
  rlCheckRenderBatchLimit(2);
  rlColor4ub(r, g, bl, al);
  rlVertex3f(a.x, a.y, a.z);
  rlVertex3f(b.x, b.y, b.z);
}

void EmitHorizontalCircle(Vector3 center, float radius, int segments,
                          unsigned char r, unsigned char g, unsigned char bl,
                          unsigned char al) {
  if (radius <= 0.01f || segments < 4) {
    return;
  }
  const float step = (2.0f * PI) / static_cast<float>(segments);
  Vector3 prev = {center.x + radius, center.y, center.z};
  for (int i = 1; i <= segments; ++i) {
    const float ang = static_cast<float>(i) * step;
    const Vector3 next = {center.x + cosf(ang) * radius, center.y,
                          center.z + sinf(ang) * radius};
    EmitLine3D(prev, next, r, g, bl, al);
    prev = next;
  }
}

void FormatClockHHMM(float hours, char *outBuf, size_t bufSize) {
  int totalMin = static_cast<int>(hours * 60.0f + 0.5f);
  totalMin = ((totalMin % (24 * 60)) + (24 * 60)) % (24 * 60);
  std::snprintf(outBuf, bufSize, "%02d:%02d", totalMin / 60, totalMin % 60);
}

} // namespace

void EnvironmentPanel::DrawDebug3D() {
  if (!m_engine || !m_debugSettings.HasAnyActive()) {
    return;
  }

  const Camera &cam = m_engine->GetCamera();
  const WeatherSystem &weather = m_engine->GetWeatherSystem();
  const WindSettings &windCfg = weather.GetWindSettings();
  const WindRuntimeState &windRun = weather.GetWindRuntimeState();

  Vector3 fwd = Vector3Subtract(cam.target, cam.position);
  if (Vector3LengthSqr(fwd) < 1.0e-5f) {
    fwd = {0.0f, 0.0f, -1.0f};
  } else {
    fwd = Vector3Normalize(fwd);
  }
  const Vector3 camUp =
      (Vector3LengthSqr(cam.up) > 1.0e-5f) ? Vector3Normalize(cam.up)
                                           : Vector3{0.0f, 1.0f, 0.0f};
  const Vector3 anchor = Vector3Add(
      cam.position,
      Vector3Add(Vector3Scale(fwd, 12.0f), Vector3Scale(camUp, -1.4f)));

  const Vector3 dir3 = {windRun.normalizedDirectionXZ.x, 0.0f,
                        windRun.normalizedDirectionXZ.y};
  const Vector3 cross3 = {-dir3.z, 0.0f, dir3.x};

  rlBegin(RL_LINES);

  // Small center origin cross
  EmitLine3D(Vector3Add(anchor, Vector3Scale(cross3, -0.35f)),
             Vector3Add(anchor, Vector3Scale(cross3, 0.35f)), 220, 220, 220,
             220);
  EmitLine3D(Vector3{anchor.x, anchor.y - 0.35f, anchor.z},
             Vector3{anchor.x, anchor.y + 0.35f, anchor.z}, 220, 220, 220, 220);

  if (m_debugSettings.showWindDirectionArrow) {
    const float scaleMult =
        windCfg.enabled ? (0.35f + windRun.effectiveStrength * 0.65f) : 0.25f;
    const float arrowLen = m_debugSettings.arrowScale * scaleMult;
    const Vector3 tip = Vector3Add(anchor, Vector3Scale(dir3, arrowLen));

    const unsigned char r =
        windCfg.enabled
            ? static_cast<unsigned char>(
                  std::clamp(110.0f + windRun.currentGustFactor * 145.0f, 0.0f,
                             255.0f))
            : 130;
    const unsigned char g = windCfg.enabled ? 220 : 130;
    const unsigned char b =
        windCfg.enabled
            ? static_cast<unsigned char>(
                  std::clamp(255.0f - windRun.currentGustFactor * 180.0f, 0.0f,
                             255.0f))
            : 140;

    EmitLine3D(anchor, tip, r, g, b, 255);
    const Vector3 headBack = Vector3Subtract(tip, Vector3Scale(dir3, 0.45f));
    EmitLine3D(tip, Vector3Add(headBack, Vector3Scale(cross3, 0.25f)), r, g, b,
               255);
    EmitLine3D(tip, Vector3Subtract(headBack, Vector3Scale(cross3, 0.25f)), r,
               g, b, 255);
  }

  if (m_debugSettings.showStrengthAndGustRings) {
    const float baseR =
        windCfg.enabled ? std::clamp(windCfg.strength * 1.3f, 0.35f, 3.2f)
                        : 0.35f;
    EmitHorizontalCircle(anchor, baseR, 24, 90, 200, 255, 200);

    if (windCfg.enabled && windRun.currentGustFactor > 0.04f) {
      const float gustR =
          std::clamp(windRun.effectiveStrength * 1.3f, baseR + 0.1f, 4.2f);
      EmitHorizontalCircle(anchor, gustR, 24, 255, 190, 60, 230);
    }
  }

  rlEnd();
}

void EnvironmentPanel::Draw(bool *pOpen) {
  if (!ImGui::Begin("Environment", pOpen)) {
    ImGui::End();
    return;
  }

  if (!m_engine) {
    ImGui::TextDisabled("EnvironmentPanel not attached to an Engine instance.");
    ImGui::End();
    return;
  }

  WeatherSystem &weather = m_engine->GetWeatherSystem();
  Renderer &renderer = m_engine->GetRenderer();
  const DayNightCycle &dayNight = m_engine->GetDayNightCycle();
  const ProfilerFrameData &frame = Profiler::Get().GetLastFrame();

  const WeatherProfile &profile = weather.GetActiveProfile();
  const WindSettings &windCfg = weather.GetWindSettings();
  const WindRuntimeState &windRun = weather.GetWindRuntimeState();

  const RenderPassStats &cloudPassStats =
      frame.passes[static_cast<size_t>(RenderPassId::VolumetricClouds)];
  const RenderPassStats &fogPassStats =
      frame.passes[static_cast<size_t>(RenderPassId::VolumetricFog)];

  // --------------------------------------------------------------------------
  // 1. ENVIRONMENT OVERVIEW
  // --------------------------------------------------------------------------
  if (ImGui::CollapsingHeader("Environment Overview",
                              ImGuiTreeNodeFlags_DefaultOpen)) {
    if (ImGui::BeginTable("EnvOverviewTbl", 2,
                          ImGuiTableFlags_BordersInnerV |
                              ImGuiTableFlags_SizingStretchProp)) {
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Weather Preset / Transition");
      ImGui::TableSetColumnIndex(1);
      if (weather.IsTransitioning()) {
        ImGui::Text("%s -> %s (%.0f%%)", weather.GetCurrentWeatherName().c_str(),
                    WeatherSystem::GetPresetName(weather.GetTargetPreset()),
                    weather.GetTransitionProgress() * 100.0f);
      } else {
        ImGui::Text("%s | Auto: %s", weather.GetCurrentWeatherName().c_str(),
                    weather.IsAutoWeatherEnabled() ? "On" : "Off");
      }

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Wind State");
      ImGui::TableSetColumnIndex(1);
      if (!windCfg.enabled) {
        ImGui::TextUnformatted("Disabled");
      } else {
        ImGui::Text("Dir (%.2f, %.2f) | Spd %.2f | Eff Str %.2f | Gust %.0f%%",
                    windRun.normalizedDirectionXZ.x,
                    windRun.normalizedDirectionXZ.y, windCfg.speed,
                    windRun.effectiveStrength, windRun.currentGustFactor * 100.0f);
      }

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Fog State");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("%s | Dens %.5f (%s)",
                  renderer.FogPassEnabled ? "Active" : "Disabled",
                  renderer.Fog.density,
                  renderer.FogManualOverride
                      ? "Manual Override"
                      : (renderer.IsFogDrivenByScene() ? "Scene-Driven"
                                                       : "Global"));

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Cloud State");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("3D Volumetric: %s | Cover %.2f | Res 1/%d",
                  renderer.VolumetricCloudsActive ? "On" : "Off (2D Sky)",
                  profile.cloudCover, renderer.Clouds.resolutionDivisor);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Rain State");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("%s | Int %.2f | %d / %d particles",
                  weather.IsRainEnabled() ? "Enabled" : "Disabled",
                  profile.rainIntensity, weather.GetActiveRainParticleCount(),
                  weather.GetRainParticleCapacity());

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Weather / Wind CPU Time");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("Weather %.4f ms | Wind %.4f ms (CPU)",
                  weather.GetLastUpdateCpuMs(), weather.GetLastWindCpuMs());

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Vegetation Draw Stats");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("%llu draws | %llu tris",
                  static_cast<unsigned long long>(
                      renderer.GetLastFrameVegetationDrawCalls()),
                  static_cast<unsigned long long>(
                      renderer.GetLastFrameVegetationTriangles()));

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Cloud / Fog Render Passes");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("Clouds: %s (%.2f ms CPU%s) | Fog: %s (%.2f ms CPU%s)",
                  cloudPassStats.executed ? "Ran" : "Off", cloudPassStats.cpuMs,
                  (cloudPassStats.executed && cloudPassStats.gpuValid)
                      ? TextFormat(" / %.2f GPU", cloudPassStats.gpuMs)
                      : "",
                  fogPassStats.executed ? "Ran" : "Off", fogPassStats.cpuMs,
                  (fogPassStats.executed && fogPassStats.gpuValid)
                      ? TextFormat(" / %.2f GPU", fogPassStats.gpuMs)
                      : "");

      ImGui::EndTable();
    }
  }

  // --------------------------------------------------------------------------
  // 2. WEATHER
  // --------------------------------------------------------------------------
  if (ImGui::CollapsingHeader("Weather", ImGuiTreeNodeFlags_DefaultOpen)) {
    const char *presetNames[] = {"CLEAR", "PARTLY CLOUDY", "OVERCAST",
                                 "DENSE FOG", "STORMY RAIN"};
    int selectedPreset = static_cast<int>(weather.GetTargetPreset());
    if (ImGui::Combo("Weather Preset", &selectedPreset, presetNames,
                     static_cast<int>(WeatherPreset::COUNT))) {
      weather.SetWeather(static_cast<WeatherPreset>(selectedPreset),
                         m_uiTransitionDuration);
      weather.ResetStateTimer();
    }

    ImGui::SliderFloat("Transition Duration (s)", &m_uiTransitionDuration, 0.1f,
                       25.0f, "%.1f s");

    if (ImGui::Button("Apply Selected")) {
      weather.SetWeather(static_cast<WeatherPreset>(selectedPreset),
                         m_uiTransitionDuration);
      weather.ResetStateTimer();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cycle Next Preset")) {
      weather.CycleNextWeather(m_uiTransitionDuration);
      weather.ResetStateTimer();
    }

    if (weather.IsTransitioning()) {
      ImGui::ProgressBar(weather.GetTransitionProgress(), ImVec2(-1.0f, 0.0f),
                         TextFormat("Transitioning to %s (%.0f%%)",
                                    WeatherSystem::GetPresetName(
                                        weather.GetTargetPreset()),
                                    weather.GetTransitionProgress() * 100.0f));
    }

    bool autoWeather = weather.IsAutoWeatherEnabled();
    if (ImGui::Checkbox("Automatic Weather Cycle", &autoWeather)) {
      weather.SetAutoWeatherEnabled(autoWeather);
    }

    float minDur = weather.GetMinDuration();
    float maxDur = weather.GetMaxDuration();
    bool rangeChanged = false;
    if (ImGui::DragFloat("Auto Min Duration (s)", &minDur, 2.0f, 5.0f, 600.0f,
                         "%.0f")) {
      rangeChanged = true;
    }
    if (ImGui::DragFloat("Auto Max Duration (s)", &maxDur, 2.0f, 5.0f, 900.0f,
                         "%.0f")) {
      rangeChanged = true;
    }
    if (rangeChanged) {
      weather.SetWeatherDurationRange(minDur, std::max(minDur, maxDur));
    }

    if (autoWeather) {
      ImGui::TextDisabled("Auto Timer: %.1f / %.1f s", weather.GetStateTimer(),
                          weather.GetStateDuration());
      ImGui::SameLine();
      if (ImGui::SmallButton("Reset Timer")) {
        weather.ResetStateTimer();
      }
    }
  }

  // --------------------------------------------------------------------------
  // 3. WIND SIMULATION
  // --------------------------------------------------------------------------
  if (ImGui::CollapsingHeader("Wind Simulation",
                              ImGuiTreeNodeFlags_DefaultOpen)) {
    bool windEnabled = weather.IsWindEnabled();
    if (ImGui::Checkbox("Wind Enabled", &windEnabled)) {
      weather.SetWindEnabled(windEnabled);
    }
    ImGui::SameLine();
    bool manualWind = weather.IsManualWindOverride();
    if (ImGui::Checkbox("Manual Wind Override", &manualWind)) {
      weather.SetManualWindOverride(manualWind);
    }

    if (ImGui::Button("Sync to Weather")) {
      weather.SetManualWindOverride(false);
    }
    ImGui::SameLine();
    if (ImGui::Button("Reset Wind Defaults")) {
      weather.ResetWindDefaults();
    }

    // Wind direction angle & XZ components
    float angleDeg =
        atan2f(windRun.normalizedDirectionXZ.y, windRun.normalizedDirectionXZ.x) *
        RAD2DEG;
    if (angleDeg < 0.0f) {
      angleDeg += 360.0f;
    }
    if (ImGui::SliderFloat("Wind Azimuth (deg)", &angleDeg, 0.0f, 360.0f,
                           "%.1f deg")) {
      weather.SetManualWindOverride(true);
      const float rad = angleDeg * DEG2RAD;
      weather.SetWindDirection(Vector2{cosf(rad), sinf(rad)});
    }

    float dirXZ[2] = {windRun.normalizedDirectionXZ.x,
                      windRun.normalizedDirectionXZ.y};
    if (ImGui::DragFloat2("Wind Direction (X, Z)", dirXZ, 0.02f, -1.0f, 1.0f,
                          "%.3f")) {
      weather.SetManualWindOverride(true);
      weather.SetWindDirection(Vector2{dirXZ[0], dirXZ[1]});
    }

    if (ImGui::SmallButton("N (-Z)")) {
      weather.SetManualWindOverride(true);
      weather.SetWindDirection(Vector2{0.0f, -1.0f});
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("E (+X)")) {
      weather.SetManualWindOverride(true);
      weather.SetWindDirection(Vector2{1.0f, 0.0f});
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("S (+Z)")) {
      weather.SetManualWindOverride(true);
      weather.SetWindDirection(Vector2{0.0f, 1.0f});
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("W (-X)")) {
      weather.SetManualWindOverride(true);
      weather.SetWindDirection(Vector2{-1.0f, 0.0f});
    }

    float spd = windCfg.speed;
    if (ImGui::SliderFloat("Wind Speed", &spd, 0.0f, 8.0f, "%.2f")) {
      weather.SetManualWindOverride(true);
      weather.SetWindSpeed(spd);
    }

    float str = windCfg.strength;
    if (ImGui::SliderFloat("Wind Strength", &str, 0.0f, 3.0f, "%.2f")) {
      weather.SetManualWindOverride(true);
      weather.SetWindStrength(str);
    }

    float turb = windCfg.turbulence;
    if (ImGui::SliderFloat("Turbulence", &turb, 0.0f, 1.5f, "%.2f")) {
      weather.SetManualWindOverride(true);
      weather.SetWindTurbulence(turb);
    }

    float gustInt = windCfg.gustIntensity;
    if (ImGui::SliderFloat("Gust Intensity", &gustInt, 0.0f, 2.0f, "%.2f")) {
      weather.SetManualWindOverride(true);
      weather.SetGustIntensity(gustInt);
    }

    float gustFreq = windCfg.gustFrequency;
    if (ImGui::SliderFloat("Gust Frequency (Hz)", &gustFreq, 0.0f, 2.5f,
                           "%.2f Hz")) {
      weather.SetManualWindOverride(true);
      weather.SetGustFrequency(gustFreq);
    }

    float gustVar = windCfg.gustVariation;
    if (ImGui::SliderFloat("Gust Variation", &gustVar, 0.0f, 1.0f, "%.2f")) {
      weather.SetManualWindOverride(true);
      weather.SetGustVariation(gustVar);
    }

    ImGui::ProgressBar(
        windRun.currentGustFactor, ImVec2(-1.0f, 0.0f),
        TextFormat("Gust Surge %.0f%% | Eff Str %.2f | Anim %.1fs",
                   windRun.currentGustFactor * 100.0f,
                   windRun.effectiveStrength, windRun.animationTime));
    ImGui::TextDisabled("World Wind Velocity: (%.2f, %.2f, %.2f) m/s",
                        windRun.worldWindVector.x, windRun.worldWindVector.y,
                        windRun.worldWindVector.z);
  }

  // --------------------------------------------------------------------------
  // 4. VEGETATION WIND
  // --------------------------------------------------------------------------
  if (ImGui::CollapsingHeader("Vegetation Wind")) {
    const bool shaderOk = renderer.IsVegetationShaderLoaded();
    ImGui::Text("Vegetation Wind Shader: %s | Shadow Depth Shader: Synced",
                shaderOk ? "Loaded (GLSL 330)" : "Fallback Only");
    ImGui::Text("Frame Vegetation Output: %llu draws / %llu triangles",
                static_cast<unsigned long long>(
                    renderer.GetLastFrameVegetationDrawCalls()),
                static_cast<unsigned long long>(
                    renderer.GetLastFrameVegetationTriangles()));

    ImGui::SliderFloat("Global Bend Multiplier",
                       &renderer.VegetationWind.globalBendMultiplier, 0.0f,
                       2.5f, "%.2f");
    ImGui::SliderFloat("Global Leaf Flutter Multiplier",
                       &renderer.VegetationWind.globalFlutterMultiplier, 0.0f,
                       2.5f, "%.2f");
    ImGui::Checkbox("Use Vertex Color Mask (when present)",
                    &renderer.VegetationWind.useVertexMaskWhenAvailable);

    if (ImGui::TreeNode("Category Deformation Profiles")) {
      ImGui::DragFloat("Tree Ref Height (m)",
                       &renderer.VegetationWind.treeRefHeight, 0.25f, 1.0f,
                       40.0f, "%.1f");
      ImGui::SliderFloat("Tree Trunk/Canopy Bend",
                         &renderer.VegetationWind.treeBend, 0.0f, 0.6f, "%.2f");
      ImGui::SliderFloat("Tree Leaf Flutter",
                         &renderer.VegetationWind.treeFlutter, 0.0f, 1.5f,
                         "%.2f");

      ImGui::Separator();
      ImGui::DragFloat("Bush Ref Height (m)",
                       &renderer.VegetationWind.bushRefHeight, 0.1f, 0.5f,
                       15.0f, "%.1f");
      ImGui::SliderFloat("Bush Bend", &renderer.VegetationWind.bushBend, 0.0f,
                         1.0f, "%.2f");
      ImGui::SliderFloat("Bush Flutter", &renderer.VegetationWind.bushFlutter,
                         0.0f, 1.5f, "%.2f");

      ImGui::Separator();
      ImGui::DragFloat("Grass Ref Height (m)",
                       &renderer.VegetationWind.grassRefHeight, 0.1f, 0.5f,
                       15.0f, "%.1f");
      ImGui::SliderFloat("Grass Bend", &renderer.VegetationWind.grassBend, 0.0f,
                         1.5f, "%.2f");
      ImGui::SliderFloat("Grass Tip Flutter",
                         &renderer.VegetationWind.grassFlutter, 0.0f, 2.0f,
                         "%.2f");
      ImGui::TreePop();
    }

    ImGui::TextDisabled(
        "Active Foliage Paths: EndlessOcean (trees/bushes/grass in "
        "nature_pack.glb), BudgetFlightSimulator (trees/shrubs). Rocks & "
        "non-foliage meshes remain static.");
  }

  // --------------------------------------------------------------------------
  // 5. FOG
  // --------------------------------------------------------------------------
  if (ImGui::CollapsingHeader("Fog")) {
    ImGui::Checkbox("Enable Volumetric Fog Pass", &renderer.FogPassEnabled);
    ImGui::Checkbox("Manual Fog Override (Lock Against Scene Updates)",
                    &renderer.FogManualOverride);

    if (renderer.IsFogDrivenByScene() && !renderer.FogManualOverride) {
      ImGui::TextColored(
          ImVec4(1.0f, 0.8f, 0.3f, 1.0f),
          "Active scene updates Renderer::Fog each frame. Enable Manual Fog "
          "Override to edit parameters directly.");
    }

    const bool fogReadOnly =
        renderer.IsFogDrivenByScene() && !renderer.FogManualOverride;
    ImGui::BeginDisabled(fogReadOnly);
    ImGui::SliderFloat("Fog Density", &renderer.Fog.density, 0.0f, 0.01f,
                       "%.5f");
    float fogCol[3] = {renderer.Fog.color.x, renderer.Fog.color.y,
                       renderer.Fog.color.z};
    if (ImGui::ColorEdit3("Fog Color (0=Auto Horizon)", fogCol)) {
      renderer.Fog.color = {fogCol[0], fogCol[1], fogCol[2]};
    }
    ImGui::DragFloat("Start Distance", &renderer.Fog.startDist, 5.0f, 0.0f,
                     10000.0f, "%.1f m");
    ImGui::DragFloat("End Distance", &renderer.Fog.endDist, 25.0f, 10.0f,
                     25000.0f, "%.1f m");
    ImGui::DragFloat("Base Height", &renderer.Fog.baseHeight, 1.0f, -500.0f,
                     2000.0f, "%.1f m");
    ImGui::DragFloat("Max Height", &renderer.Fog.maxHeight, 5.0f, -400.0f,
                     5000.0f, "%.1f m");
    ImGui::SliderFloat("Height Falloff", &renderer.Fog.heightFalloff, 0.0f,
                       0.05f, "%.4f");
    ImGui::SliderFloat("Sun In-Scatter", &renderer.Fog.sunScatter, 0.0f, 1.5f,
                       "%.2f");
    if (ImGui::Button("Reset Fog Defaults")) {
      renderer.ResetFogDefaults();
    }
    ImGui::EndDisabled();
  }

  // --------------------------------------------------------------------------
  // 6. CLOUDS
  // --------------------------------------------------------------------------
  if (ImGui::CollapsingHeader("Clouds")) {
    ImGui::Checkbox("Enable Volumetric Clouds",
                    &renderer.VolumetricCloudsActive);
    ImGui::Checkbox("Enable 2D Sky Cloud Fallback (when 3D off)",
                    &renderer.Clouds.render2DFallbackWhenVolumetricOff);

    bool manualClouds = weather.IsManualCloudOverride();
    if (ImGui::Checkbox("Manual Coverage & Falloff Override",
                        &manualClouds)) {
      weather.SetManualCloudOverride(manualClouds);
    }

    float cover = profile.cloudCover;
    if (ImGui::SliderFloat("Cloud Coverage", &cover, 0.0f, 1.0f, "%.2f")) {
      weather.SetCloudCover(cover);
    }

    float falloff = profile.cloudFalloff;
    if (ImGui::SliderFloat("Cloud Edge Falloff", &falloff, 0.1f, 2.0f,
                           "%.2f")) {
      weather.SetCloudFalloff(falloff);
    }

    ImGui::SliderFloat("Density Multiplier", &renderer.Clouds.densityScale,
                       0.1f, 2.5f, "%.2f");
    ImGui::SliderFloat("Cloud Opacity", &renderer.Clouds.opacity, 0.0f, 1.0f,
                       "%.2f");
    ImGui::DragFloat("Min Altitude (m)", &renderer.Clouds.minAltitude, 5.0f,
                     50.0f, 2000.0f, "%.0f m");
    ImGui::DragFloat("Max Altitude (m)", &renderer.Clouds.maxAltitude, 5.0f,
                     100.0f, 4000.0f, "%.0f m");
    if (renderer.Clouds.maxAltitude < renderer.Clouds.minAltitude + 20.0f) {
      renderer.Clouds.maxAltitude = renderer.Clouds.minAltitude + 20.0f;
    }

    ImGui::SliderFloat("Cloud Drift Speed", &renderer.Clouds.speedMultiplier,
                       0.0f, 4.0f, "%.2fx");
    ImGui::Checkbox("Follow World Wind Direction",
                    &renderer.Clouds.followWorldWind);
    if (!renderer.Clouds.followWorldWind) {
      float cloudDir[2] = {renderer.Clouds.manualDirectionXZ.x,
                           renderer.Clouds.manualDirectionXZ.y};
      if (ImGui::DragFloat2("Manual Cloud Dir (X, Z)", cloudDir, 0.02f, -1.0f,
                            1.0f, "%.2f")) {
        renderer.Clouds.manualDirectionXZ = {cloudDir[0], cloudDir[1]};
      }
    }

    constexpr int kDivOpts[] = {2, 4, 8};
    const char *kDivLabels[] = {"Half Res (1/2)", "Quarter Res (1/4)",
                                "Eighth Res (1/8)"};
    int curDivIdx = 1;
    for (int i = 0; i < 3; ++i) {
      if (kDivOpts[i] == renderer.Clouds.resolutionDivisor) {
        curDivIdx = i;
        break;
      }
    }
    if (ImGui::Combo("Volumetric Cloud Quality", &curDivIdx, kDivLabels, 3)) {
      renderer.SetCloudQualityDivisor(kDivOpts[curDivIdx]);
    }
    const RenderTexture2D ct = renderer.GetCloudTarget();
    ImGui::TextDisabled("Cloud Render Target: %d x %d", ct.texture.width,
                        ct.texture.height);
  }

  // --------------------------------------------------------------------------
  // 7. RAIN
  // --------------------------------------------------------------------------
  if (ImGui::CollapsingHeader("Rain")) {
    bool rainOn = weather.IsRainEnabled();
    if (ImGui::Checkbox("Rain Enabled", &rainOn)) {
      weather.SetRainEnabled(rainOn);
    }
    ImGui::SameLine();
    bool manualRain = weather.IsRainManualOverride();
    if (ImGui::Checkbox("Manual Intensity Override", &manualRain)) {
      weather.SetRainManualOverride(manualRain);
    }

    float rainInt = profile.rainIntensity;
    if (ImGui::SliderFloat("Rain Intensity", &rainInt, 0.0f, 1.0f, "%.2f")) {
      weather.SetRainIntensity(rainInt);
    }

    float rainSpd = weather.GetRainSpeedScale();
    if (ImGui::SliderFloat("Rain Fall Speed Scale", &rainSpd, 0.2f, 3.0f,
                           "%.2fx")) {
      weather.SetRainSpeedScale(rainSpd);
    }

    float rainDens = weather.GetRainDensityScale();
    if (ImGui::SliderFloat("Rain Visual Density", &rainDens, 0.0f, 1.0f,
                           "%.2f")) {
      weather.SetRainDensityScale(rainDens);
    }

    float rainWindInf = weather.GetRainWindInfluence();
    if (ImGui::SliderFloat("Rain Wind Slant Influence", &rainWindInf, 0.0f,
                           0.2f, "%.3f")) {
      weather.SetRainWindInfluence(rainWindInf);
    }

    ImGui::TextDisabled("Active Rain Streaks: %d / %d",
                        weather.GetActiveRainParticleCount(),
                        weather.GetRainParticleCapacity());
  }

  // --------------------------------------------------------------------------
  // 8. DAY/NIGHT INTEGRATION
  // --------------------------------------------------------------------------
  if (ImGui::CollapsingHeader("Day/Night Integration")) {
    char clockStr[16];
    FormatClockHHMM(dayNight.GetTime(), clockStr, sizeof(clockStr));
    const LightingState &ls = dayNight.GetCurrentLighting();

    ImGui::Text("Time: %s (%.2f h) | Phase: %s", clockStr, dayNight.GetTime(),
                dayNight.GetCurrentPhaseName());
    ImGui::Text("Solar Elevation: %.3f | State: %s | Paused: %s",
                dayNight.GetSolarElevation(), ls.isNight ? "Night" : "Day",
                dayNight.IsPaused() ? "Yes" : "No");
    ImGui::Text("Weather Sun Dim Factor: %.2fx | Haze Tint: (%.2f, %.2f, %.2f)",
                profile.sunDimFactor, profile.horizonHazeTint.x,
                profile.horizonHazeTint.y, profile.horizonHazeTint.z);
    ImGui::TextDisabled(
        "Solar orbit is owned by DayNightCycle; adjust Time of Day in "
        "LightingPanel.");
  }

  // --------------------------------------------------------------------------
  // 9. DEBUG VISUALIZATION
  // --------------------------------------------------------------------------
  if (ImGui::CollapsingHeader("Debug Visualization",
                              ImGuiTreeNodeFlags_DefaultOpen)) {
    ImGui::Checkbox("Enable Wind Debug Visualization",
                    &m_debugSettings.enabled);
    ImGui::BeginDisabled(!m_debugSettings.enabled);
    ImGui::Checkbox("Show Wind Direction Arrow",
                    &m_debugSettings.showWindDirectionArrow);
    ImGui::Checkbox("Show Strength & Gust Rings",
                    &m_debugSettings.showStrengthAndGustRings);
    ImGui::SliderFloat("Arrow Base Scale", &m_debugSettings.arrowScale, 1.0f,
                       12.0f, "%.1f m");
    ImGui::EndDisabled();

    if (ImGui::Button("Reset Environment Debug")) {
      m_debugSettings.Reset();
    }
    ImGui::SameLine();
    ImGui::TextDisabled("Draws ahead of camera in Debug3D pass only.");
  }

  ImGui::End();
}
