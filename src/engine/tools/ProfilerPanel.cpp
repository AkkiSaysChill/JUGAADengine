#include "engine/tools/ProfilerPanel.h"
#include "engine/Engine.h"
#include "engine/PhysicsSystem.h"
#include "engine/Profiler.h"
#include "imgui.h"
#include "raylib.h"
#include <algorithm>
#include <cstdio>

namespace {

void FormatBytes(uint64_t bytes, char *outBuf, size_t bufSize) {
  const double kb = static_cast<double>(bytes) / 1024.0;
  const double mb = kb / 1024.0;
  const double gb = mb / 1024.0;
  if (gb >= 1.0) {
    std::snprintf(outBuf, bufSize, "%.2f GiB", gb);
  } else if (mb >= 1.0) {
    std::snprintf(outBuf, bufSize, "%.2f MiB", mb);
  } else {
    std::snprintf(outBuf, bufSize, "%.0f KiB", kb);
  }
}

void DrawHistoryPlot(const char *label, const RollingHistoryBuffer<300> &hist,
                     int windowSize, const char *unit, float scaleMin,
                     float scaleMax, float spikeFloor) {
  float buf[RollingHistoryBuffer<300>::kCapacity];
  const size_t n = hist.CopyWindowOrdered(buf, static_cast<size_t>(windowSize));
  const HistorySummary s =
      hist.ComputeSummary(static_cast<size_t>(windowSize), spikeFloor);

  if (n == 0) {
    ImGui::TextDisabled("%s: No samples yet", label);
    return;
  }

  float plotMax = scaleMax;
  if (plotMax <= 0.0f) {
    plotMax = std::max(s.maxVal * 1.15f, 1.0f);
  }

  char overlay[96];
  std::snprintf(overlay, sizeof(overlay),
                "cur %.2f %s | avg %.2f | min %.2f | max %.2f | spikes %zu",
                s.latest, unit, s.avg, s.minVal, s.maxVal, s.spikeCount);

  ImGui::PlotLines(label, buf, static_cast<int>(n), 0, overlay, scaleMin,
                   plotMax, ImVec2(-1.0f, 44.0f));
}

} // namespace

void ProfilerPanel::Draw(bool *pOpen) {
  if (!ImGui::Begin("Profiler", pOpen)) {
    ImGui::End();
    return;
  }

  if (!m_engine) {
    ImGui::TextDisabled("Engine not bound.");
    ImGui::End();
    return;
  }

  Profiler &profiler = Profiler::Get();
  const ProfilerFrameData &frame = profiler.GetLastFrame();
  const ProfilerMemoryInfo &mem = profiler.GetMemoryInfo();

  // ── Controls Bar ─────────────────────────────────────────────
  bool paused = profiler.IsPaused();
  if (ImGui::Button(paused ? "Resume" : "Pause")) {
    profiler.SetPaused(!paused);
  }
  ImGui::SameLine();
  if (ImGui::Button("Clear History")) {
    profiler.ClearHistory();
  }
  ImGui::SameLine();
  if (ImGui::Button("Reset Stats")) {
    profiler.ResetStats();
  }
  ImGui::SameLine();
  ImGui::SetNextItemWidth(110.0f);
  ImGui::SliderInt("History", &m_historyWindow, 60, 300, "%d frames");
  ImGui::SameLine();
  if (ImGui::Button("Categories")) {
    ImGui::OpenPopup("ProfilerCategoriesPopup");
  }
  if (ImGui::BeginPopup("ProfilerCategoriesPopup")) {
    ImGui::Checkbox("Graphs", &m_showGraphs);
    ImGui::Checkbox("FPS Graph", &m_showFpsGraph);
    ImGui::Checkbox("Engine Subsystems", &m_showSubsystems);
    ImGui::Checkbox("Renderer Passes", &m_showRenderPasses);
    ImGui::Checkbox("Physics Breakdown", &m_showPhysics);
    ImGui::Checkbox("Draw Calls & Triangles", &m_showGeometry);
    ImGui::Checkbox("Memory", &m_showMemory);
    ImGui::EndPopup();
  }

  ImGui::Separator();

  // ── TOP: Summary Metrics ─────────────────────────────────────
  const double instantFps =
      (frame.totalFrameMs > 0.001) ? (1000.0 / frame.totalFrameMs) : 0.0;
  ImGui::Text("FPS: %d (inst %.1f)  |  Total Frame: %.2f ms  |  CPU Work: "
              "%.2f ms  |  Present/Wait: %.2f ms",
              GetFPS(), instantFps, frame.totalFrameMs, frame.cpuWorkMs,
              frame.presentAndWaitMs);

  if (!frame.gpuTimerSupported) {
    ImGui::TextDisabled("GPU Render Time: N/A (GL_TIME_ELAPSED unsupported)");
  } else if (!frame.gpuFrameValid) {
    ImGui::TextDisabled("GPU Render Time: Collecting initial async queries...");
  } else {
    ImGui::Text(
        "GPU Render Time: %.2f ms  (async delay: %llu frame%s)",
        frame.rendererGpuMs,
        static_cast<unsigned long long>(frame.maxGpuFrameDelay),
        frame.maxGpuFrameDelay == 1 ? "" : "s");
  }

  // ── MIDDLE: Historical Graphs ────────────────────────────────
  if (m_showGraphs && ImGui::CollapsingHeader("Performance History",
                                              ImGuiTreeNodeFlags_DefaultOpen)) {
    DrawHistoryPlot("Frame (ms)", profiler.GetFrameTimeHistory(),
                    m_historyWindow, "ms", 0.0f, 0.0f, 33.33f);
    DrawHistoryPlot("CPU Work (ms)", profiler.GetCpuWorkHistory(),
                    m_historyWindow, "ms", 0.0f, 0.0f, 16.67f);
    if (frame.gpuTimerSupported) {
      DrawHistoryPlot("GPU (ms)", profiler.GetGpuTimeHistory(), m_historyWindow,
                      "ms", 0.0f, 0.0f, 16.67f);
    }
    DrawHistoryPlot("Renderer CPU (ms)", profiler.GetRendererCpuHistory(),
                    m_historyWindow, "ms", 0.0f, 0.0f, 16.67f);
    DrawHistoryPlot("Physics (ms)", profiler.GetPhysicsHistory(),
                    m_historyWindow, "ms", 0.0f, 0.0f, 8.0f);
    if (m_showFpsGraph) {
      DrawHistoryPlot("FPS", profiler.GetFpsHistory(), m_historyWindow, "fps",
                      0.0f, 0.0f, 1000.0f);
    }
  }

  // ── LOWER: Engine Subsystems ─────────────────────────────────
  if (m_showSubsystems &&
      ImGui::CollapsingHeader("Engine Subsystem Timings (CPU)",
                              ImGuiTreeNodeFlags_DefaultOpen)) {
    ImGui::TextDisabled(
        "Automatic engine measurements (Scene::Update includes Physics::Update; "
        "Renderer includes passes & debug draw)");
    if (ImGui::BeginTable("SubsystemTable", 3,
                          ImGuiTableFlags_BordersInnerV |
                              ImGuiTableFlags_RowBg |
                              ImGuiTableFlags_SizingStretchProp)) {
      ImGui::TableSetupColumn("Subsystem");
      ImGui::TableSetupColumn("Time (ms)", ImGuiTableColumnFlags_WidthFixed,
                              90.0f);
      ImGui::TableSetupColumn("Scope");
      ImGui::TableHeadersRow();

      auto addRow = [](const char *name, double ms, const char *scope) {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextUnformatted(name);
        ImGui::TableSetColumnIndex(1);
        ImGui::Text("%.3f", ms);
        ImGui::TableSetColumnIndex(2);
        ImGui::TextDisabled("%s", scope);
      };

      addRow("SceneManager::Update", frame.sceneUpdateMs,
             "Game logic + scene-invoked physics");
      addRow("Renderer::Render", frame.rendererCpuMs,
             "All active render passes + debug 3D");
      addRow("Scene::Draw (2D/HUD)", frame.sceneDraw2DMs, "2D HUD & overlays");
      addRow("EngineTools UI", frame.engineToolsUiMs,
             "ImGui begin/layout/render");
      addRow("Present / VSync / Poll", frame.presentAndWaitMs,
             "EndDrawing swap, wait, input poll");

      ImGui::EndTable();
    }
  }

  // ── LOWER: Renderer Passes (CPU + GPU + Draw Calls) ──────────
  if (m_showRenderPasses &&
      ImGui::CollapsingHeader("Renderer Passes",
                              ImGuiTreeNodeFlags_DefaultOpen)) {
    if (frame.gpuTimerSupported) {
      ImGui::TextDisabled(
          "GPU pass times use non-blocking GL_TIME_ELAPSED ring buffers "
          "(delayed 1-%llu frames).",
          static_cast<unsigned long long>(
              std::max<uint64_t>(1, frame.maxGpuFrameDelay)));
    }
    if (ImGui::BeginTable("RenderPassesTable", 6,
                          ImGuiTableFlags_BordersInnerV |
                              ImGuiTableFlags_RowBg |
                              ImGuiTableFlags_SizingStretchProp)) {
      ImGui::TableSetupColumn("Render Pass");
      ImGui::TableSetupColumn("State", ImGuiTableColumnFlags_WidthFixed, 68.0f);
      ImGui::TableSetupColumn("CPU (ms)", ImGuiTableColumnFlags_WidthFixed,
                              75.0f);
      ImGui::TableSetupColumn("GPU (ms)", ImGuiTableColumnFlags_WidthFixed,
                              85.0f);
      ImGui::TableSetupColumn("Draws", ImGuiTableColumnFlags_WidthFixed, 60.0f);
      ImGui::TableSetupColumn("Triangles", ImGuiTableColumnFlags_WidthFixed,
                              80.0f);
      ImGui::TableHeadersRow();

      for (const auto &pass : frame.passes) {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        if (pass.executed) {
          ImGui::TextUnformatted(pass.name);
        } else {
          ImGui::TextDisabled("%s", pass.name);
        }

        ImGui::TableSetColumnIndex(1);
        if (pass.executed) {
          ImGui::TextColored(ImVec4(0.45f, 0.90f, 0.55f, 1.0f), "Active");
        } else {
          ImGui::TextDisabled("Skipped");
        }

        ImGui::TableSetColumnIndex(2);
        if (pass.executed) {
          ImGui::Text("%.3f", pass.cpuMs);
        } else {
          ImGui::TextDisabled("--");
        }

        ImGui::TableSetColumnIndex(3);
        if (!pass.executed) {
          ImGui::TextDisabled("--");
        } else if (!pass.supportsGpuTiming) {
          ImGui::TextDisabled("CPU Only");
        } else if (!frame.gpuTimerSupported) {
          ImGui::TextDisabled("N/A");
        } else if (!pass.gpuValid) {
          ImGui::TextDisabled("Pending");
        } else {
          ImGui::Text("%.3f", pass.gpuMs);
        }

        ImGui::TableSetColumnIndex(4);
        if (pass.executed) {
          ImGui::Text("%llu", static_cast<unsigned long long>(pass.drawCalls));
        } else {
          ImGui::TextDisabled("--");
        }

        ImGui::TableSetColumnIndex(5);
        if (pass.executed) {
          ImGui::Text("%llu", static_cast<unsigned long long>(pass.triangles));
        } else {
          ImGui::TextDisabled("--");
        }
      }

      ImGui::EndTable();
    }
  }

  // ── LOWER: Physics Timings ───────────────────────────────────
  if (m_showPhysics && ImGui::CollapsingHeader("Physics Timings")) {
    const size_t bodyCount =
        m_engine->GetPhysicsSystem().GetPhysicsComponents().size();
    ImGui::Text("PhysicsSystem::Update() calls this frame: %d  |  Components: %zu",
                frame.physicsUpdateCalls, bodyCount);
    if (frame.physicsUpdateCalls > 0) {
      ImGui::Text("Total Physics Update: %.3f ms  (Bullet stepSimulation: %.3f ms)",
                  frame.physicsUpdateMs, frame.bulletStepMs);
    } else {
      ImGui::TextDisabled("PhysicsSystem::Update() did not run this frame.");
    }
    if (frame.physicsDebugExecuted) {
      ImGui::Text("Bullet Debug Render: %.3f ms", frame.physicsDebugMs);
    } else {
      ImGui::TextDisabled("Bullet Debug Render: Inactive");
    }
  }

  // ── BOTTOM: Draw Calls & Geometry ────────────────────────────
  if (m_showGeometry &&
      ImGui::CollapsingHeader("Draw Calls & Submitted Geometry",
                              ImGuiTreeNodeFlags_DefaultOpen)) {
    ImGui::Text("Total Frame: %llu draws  |  %llu triangles",
                static_cast<unsigned long long>(frame.totalDrawCalls),
                static_cast<unsigned long long>(frame.totalTriangles));
    ImGui::Text("  Renderer Passes: %llu draws  |  %llu triangles",
                static_cast<unsigned long long>(frame.rendererDrawCalls),
                static_cast<unsigned long long>(frame.rendererTriangles));
    ImGui::Text("  Scene 2D HUD:    %llu draws  |  %llu triangles",
                static_cast<unsigned long long>(frame.scene2DDrawCalls),
                static_cast<unsigned long long>(frame.scene2DTriangles));
    ImGui::Text("  EngineTools UI:  %llu draws  |  %llu triangles",
                static_cast<unsigned long long>(frame.engineToolsDrawCalls),
                static_cast<unsigned long long>(frame.engineToolsTriangles));
  }

  // ── BOTTOM: Memory Usage ─────────────────────────────────────
  if (m_showMemory && ImGui::CollapsingHeader("Memory Usage")) {
    if (mem.processMemoryAvailable) {
      char rssBuf[32], peakBuf[32];
      FormatBytes(mem.processRssBytes, rssBuf, sizeof(rssBuf));
      FormatBytes(mem.processPeakRssBytes, peakBuf, sizeof(peakBuf));
      ImGui::Text("Process RAM (RSS): %s  |  Peak RSS: %s", rssBuf, peakBuf);
    } else {
      ImGui::TextDisabled("Process RAM: N/A");
    }

    if (mem.systemMemoryAvailable) {
      char availBuf[32], totalBuf[32];
      FormatBytes(mem.systemAvailableBytes, availBuf, sizeof(availBuf));
      FormatBytes(mem.systemTotalBytes, totalBuf, sizeof(totalBuf));
      ImGui::Text("System RAM: %s available / %s total", availBuf, totalBuf);
    }

    ImGui::TextDisabled(
        "GPU VRAM: N/A (not exposed portably in OpenGL 3.3 core)");
  }

  ImGui::End();
}
