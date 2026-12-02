#include "engine/EngineTools.h"
#include "engine/Engine.h"
#include "engine/PhysicsSystem.h"
#include "engine/Profiler.h"
#include "engine/Renderer.h"
#include "imgui.h"
#include "raylib.h"
#include "rlImGui.h"
#include "rlgl.h"
#include <algorithm>
#include <cstdlib>
#include <filesystem>

extern "C" {
void jugaad_rl_set_input_block(bool blockKeyboard, bool blockMouseButtons,
                               bool blockMouseDelta);
void jugaad_rl_set_cursor_override(bool overrideActive);
bool jugaad_rl_get_saved_cursor_locked(void);
}

EngineTools::~EngineTools() { Shutdown(); }

std::string EngineTools::ResolveIniFilePath() const {
  namespace fs = std::filesystem;
  fs::path baseDir;

#if defined(_WIN32)
  if (const char *appData = std::getenv("APPDATA"); appData && *appData) {
    baseDir = fs::path(appData);
  } else if (const char *userProfile = std::getenv("USERPROFILE");
             userProfile && *userProfile) {
    baseDir = fs::path(userProfile) / "AppData" / "Roaming";
  }
#else
  if (const char *xdgConfig = std::getenv("XDG_CONFIG_HOME");
      xdgConfig && *xdgConfig) {
    baseDir = fs::path(xdgConfig);
  } else if (const char *home = std::getenv("HOME"); home && *home) {
    baseDir = fs::path(home) / ".config";
  }
#endif

  if (baseDir.empty()) {
    std::error_code ec;
    baseDir = fs::temp_directory_path(ec);
  }

  fs::path configDir = baseDir / "JUGAADengine";
  std::error_code ec;
  fs::create_directories(configDir, ec);
  return (configDir / "engine_tools.ini").string();
}

void EngineTools::ApplyDarkTheme() {
  ImGui::StyleColorsDark();
  ImGuiStyle &style = ImGui::GetStyle();
  style.WindowRounding = 5.0f;
  style.ChildRounding = 4.0f;
  style.FrameRounding = 3.0f;
  style.GrabRounding = 3.0f;
  style.ScrollbarRounding = 4.0f;
  style.TabRounding = 4.0f;
  style.WindowBorderSize = 1.0f;
  style.FrameBorderSize = 0.0f;
  style.WindowPadding = ImVec2(8.0f, 8.0f);
  style.FramePadding = ImVec2(6.0f, 4.0f);
  style.ItemSpacing = ImVec2(6.0f, 5.0f);

  ImVec4 *colors = style.Colors;
  colors[ImGuiCol_WindowBg] = ImVec4(0.10f, 0.11f, 0.13f, 0.92f);
  colors[ImGuiCol_TitleBg] = ImVec4(0.07f, 0.08f, 0.10f, 1.00f);
  colors[ImGuiCol_TitleBgActive] = ImVec4(0.13f, 0.16f, 0.21f, 1.00f);
  colors[ImGuiCol_MenuBarBg] = ImVec4(0.08f, 0.09f, 0.11f, 0.96f);
  colors[ImGuiCol_Header] = ImVec4(0.20f, 0.27f, 0.37f, 0.80f);
  colors[ImGuiCol_HeaderHovered] = ImVec4(0.26f, 0.36f, 0.50f, 0.90f);
  colors[ImGuiCol_FrameBg] = ImVec4(0.16f, 0.18f, 0.22f, 0.90f);
  colors[ImGuiCol_FrameBgHovered] = ImVec4(0.22f, 0.26f, 0.32f, 1.00f);
  colors[ImGuiCol_Button] = ImVec4(0.20f, 0.27f, 0.36f, 0.85f);
  colors[ImGuiCol_ButtonHovered] = ImVec4(0.28f, 0.38f, 0.52f, 1.00f);
  colors[ImGuiCol_CheckMark] = ImVec4(0.42f, 0.75f, 0.98f, 1.00f);
  colors[ImGuiCol_SliderGrab] = ImVec4(0.38f, 0.68f, 0.92f, 1.00f);
}

void EngineTools::Initialize(Engine *engine) {
  if (m_initialized || !engine || !IsWindowReady()) {
    return;
  }

  m_iniFilePath = ResolveIniFilePath();

  rlImGuiBeginInitImGui();
  ImGuiIO &io = ImGui::GetIO();
  io.IniFilename = m_iniFilePath.c_str();
#ifdef IMGUI_HAS_DOCK
  io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
#endif
  ApplyDarkTheme();
  rlImGuiEndInitImGui();

  m_engine = engine;
  m_lightingPanel.Initialize(engine);
  m_environmentPanel.Initialize(engine);
  m_profilerPanel.Initialize(engine);
  m_physicsPanel.Initialize(engine);
  m_rendererPanel.Initialize(engine);

  m_uiVisible = true;
  m_gameplayFocus = false;
  m_imguiFrameActive = false;
  m_initialized = true;

  Profiler::Get().SetEnabled(true);
  Profiler::Get().InitGpuQueries();

  jugaad_rl_set_cursor_override(true);
}

void EngineTools::Shutdown() {
  if (!m_initialized) {
    return;
  }

  jugaad_rl_set_input_block(false, false, false);
  jugaad_rl_set_cursor_override(false);

  CancelFrame();
  m_lightingPanel.ResetDebugSettings();
  m_environmentPanel.ResetDebugSettings();
  if (m_engine) {
    m_engine->GetRenderer().ResetDebugModes();
    m_engine->GetPhysicsSystem().GetDebugDrawer().Reset();
  }
  Profiler::Get().ShutdownGpuQueries();
  Profiler::Get().SetEnabled(false);
  rlImGuiShutdown();

  m_engine = nullptr;
  m_initialized = false;
}

void EngineTools::BeginFrame(float deltaTime) {
  if (!m_initialized) {
    return;
  }

  const auto start = Profiler::Clock::now();

  if (IsKeyPressed(KEY_F9)) {
    m_uiVisible = !m_uiVisible;
    if (!m_uiVisible) {
      m_gameplayFocus = false;
    }
  }

  if (m_uiVisible && IsKeyPressed(KEY_F10)) {
    m_gameplayFocus = !m_gameplayFocus;
  }

  const bool shouldUnlockCursor = m_uiVisible && !m_gameplayFocus;
  jugaad_rl_set_cursor_override(shouldUnlockCursor);

  if (!m_uiVisible) {
    jugaad_rl_set_input_block(false, false, false);
    Profiler::Get().AddEngineToolsUiTime(
        std::chrono::duration<double, std::milli>(Profiler::Clock::now() -
                                                  start)
            .count());
    return;
  }

  rlImGuiBeginDelta(deltaTime);
  m_imguiFrameActive = true;

  ImGuiIO &io = ImGui::GetIO();
  const bool blockKeyboard = !m_gameplayFocus && io.WantCaptureKeyboard;
  const bool blockMouseButtons = !m_gameplayFocus && io.WantCaptureMouse;
  const bool blockMouseDelta =
      !m_gameplayFocus &&
      (io.WantCaptureMouse || jugaad_rl_get_saved_cursor_locked());

  jugaad_rl_set_input_block(blockKeyboard, blockMouseButtons, blockMouseDelta);

  Profiler::Get().AddEngineToolsUiTime(
      std::chrono::duration<double, std::milli>(Profiler::Clock::now() - start)
          .count());
}

void EngineTools::ClearGameplayInputBlock() {
  jugaad_rl_set_input_block(false, false, false);
}

void EngineTools::Draw3D() {
  if (!m_initialized || !m_engine) {
    return;
  }
  m_engine->GetPhysicsSystem().DrawDebug();
  m_lightingPanel.DrawDebug3D();
  m_environmentPanel.DrawDebug3D();
}

void EngineTools::DrawMainMenuBar() {
  if (!ImGui::BeginMainMenuBar()) {
    return;
  }

  if (ImGui::BeginMenu("Tools")) {
    if (ImGui::MenuItem("Hide Tools UI", "F9", false)) {
      m_uiVisible = false;
      m_gameplayFocus = false;
    }
    if (ImGui::MenuItem("Gameplay Input Pass-Through", "F10",
                        m_gameplayFocus)) {
      m_gameplayFocus = !m_gameplayFocus;
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Reset Panel Layout")) {
      m_showLighting = true;
      m_showEnvironment = true;
      m_showProfiler = true;
      m_showPhysics = true;
      m_showRenderer = true;
      m_resetLayoutRequested = true;
    }
    ImGui::EndMenu();
  }

  if (ImGui::BeginMenu("Panels")) {
    ImGui::MenuItem("Lighting", nullptr, &m_showLighting);
    ImGui::MenuItem("Environment", nullptr, &m_showEnvironment);
    ImGui::MenuItem("Profiler", nullptr, &m_showProfiler);
    ImGui::MenuItem("Physics", nullptr, &m_showPhysics);
    ImGui::MenuItem("Renderer", nullptr, &m_showRenderer);
    ImGui::EndMenu();
  }

  const char *modeLabel = m_gameplayFocus ? "Input: GAME [F10]" : "Input: UI [F10]";
  const char *statusText =
      TextFormat("  |  [F9] Toggle UI  |  %s  |  %d FPS", modeLabel, GetFPS());
  const float avail = ImGui::GetContentRegionAvail().x;
  const float textW = ImGui::CalcTextSize(statusText).x;
  if (avail > textW) {
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + avail - textW);
  }
  ImGui::TextDisabled("%s", statusText);

  ImGui::EndMainMenuBar();
}

void EngineTools::ApplyDefaultPanelLayout(int index, float menuBarHeight) {
  const ImGuiViewport *vp = ImGui::GetMainViewport();
  const float sw = vp->Size.x;
  const float sh = vp->Size.y;
  const float pad = 8.0f;
  const float topY = vp->Pos.y + menuBarHeight + pad;
  const float leftW = std::clamp(sw * 0.22f, 240.0f, 340.0f);
  const float rightW = std::clamp(sw * 0.22f, 240.0f, 340.0f);
  const float bottomH = std::clamp(sh * 0.22f, 140.0f, 220.0f);
  const float sideH = std::max(160.0f, (sh - menuBarHeight - pad * 3.0f));
  const float halfSideH = std::max(100.0f, (sideH - pad) * 0.5f);

  const ImGuiCond cond =
      m_resetLayoutRequested ? ImGuiCond_Always : ImGuiCond_FirstUseEver;

  switch (index) {
  case 0: // Physics (top-left)
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + pad, topY), cond);
    ImGui::SetNextWindowSize(ImVec2(leftW, halfSideH), cond);
    break;
  case 1: // Renderer (bottom-left)
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + pad, topY + halfSideH + pad),
                            cond);
    ImGui::SetNextWindowSize(ImVec2(leftW, halfSideH), cond);
    break;
  case 2: // Lighting (top-right)
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + sw - rightW - pad, topY), cond);
    ImGui::SetNextWindowSize(ImVec2(rightW, halfSideH), cond);
    break;
  case 3: // Environment (bottom-right)
    ImGui::SetNextWindowPos(
        ImVec2(vp->Pos.x + sw - rightW - pad, topY + halfSideH + pad), cond);
    ImGui::SetNextWindowSize(ImVec2(rightW, halfSideH), cond);
    break;
  case 4: // Profiler (bottom-center)
  {
    const float centerX = vp->Pos.x + leftW + pad * 2.0f;
    const float centerW = std::max(260.0f, sw - leftW - rightW - pad * 4.0f);
    ImGui::SetNextWindowPos(ImVec2(centerX, vp->Pos.y + sh - bottomH - pad),
                            cond);
    ImGui::SetNextWindowSize(ImVec2(centerW, bottomH), cond);
    break;
  }
  default:
    break;
  }
}

void EngineTools::EndFrame() {
  if (!m_initialized || !m_imguiFrameActive) {
    return;
  }

  const auto start = Profiler::Clock::now();

  DrawMainMenuBar();

#ifdef IMGUI_HAS_DOCK
  ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport(),
                               ImGuiDockNodeFlags_PassthruCentralNode);
#endif

  const float menuBarHeight = ImGui::GetFrameHeight();

  if (m_showPhysics) {
    ApplyDefaultPanelLayout(0, menuBarHeight);
    m_physicsPanel.Draw(&m_showPhysics);
  }
  if (m_showRenderer) {
    ApplyDefaultPanelLayout(1, menuBarHeight);
    m_rendererPanel.Draw(&m_showRenderer);
  }
  if (m_showLighting) {
    ApplyDefaultPanelLayout(2, menuBarHeight);
    m_lightingPanel.Draw(&m_showLighting);
  }
  if (m_showEnvironment) {
    ApplyDefaultPanelLayout(3, menuBarHeight);
    m_environmentPanel.Draw(&m_showEnvironment);
  }
  if (m_showProfiler) {
    ApplyDefaultPanelLayout(4, menuBarHeight);
    m_profilerPanel.Draw(&m_showProfiler);
  }

  m_resetLayoutRequested = false;

  rlDrawRenderBatchActive();
  uint64_t uiDrawsBefore = 0, uiTrisBefore = 0;
  Profiler::GetCurrentRenderStats(uiDrawsBefore, uiTrisBefore);
  rlImGuiEnd();
  uint64_t uiDrawsAfter = 0, uiTrisAfter = 0;
  Profiler::GetCurrentRenderStats(uiDrawsAfter, uiTrisAfter);

  m_imguiFrameActive = false;

  Profiler &profiler = Profiler::Get();
  if (profiler.IsEnabled()) {
    profiler.RecordEngineToolsDraws(
        (uiDrawsAfter >= uiDrawsBefore) ? (uiDrawsAfter - uiDrawsBefore) : 0,
        (uiTrisAfter >= uiTrisBefore) ? (uiTrisAfter - uiTrisBefore) : 0);
    profiler.AddEngineToolsUiTime(
        std::chrono::duration<double, std::milli>(Profiler::Clock::now() -
                                                  start)
            .count());
  }
}

void EngineTools::CancelFrame() {
  if (m_imguiFrameActive) {
    ImGui::EndFrame();
    m_imguiFrameActive = false;
  }
}
