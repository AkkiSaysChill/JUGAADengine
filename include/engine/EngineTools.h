#pragma once

#include "engine/tools/EnvironmentPanel.h"
#include "engine/tools/LightingPanel.h"
#include "engine/tools/PhysicsPanel.h"
#include "engine/tools/ProfilerPanel.h"
#include "engine/tools/RendererPanel.h"
#include <string>

class Engine;

class EngineTools {
public:
  EngineTools() = default;
  ~EngineTools();

  void Initialize(Engine *engine);
  void Shutdown();

  bool IsInitialized() const { return m_initialized; }
  bool IsUIVisible() const { return m_uiVisible; }
  bool IsGameplayFocus() const { return m_gameplayFocus; }

  // Called at the start of Engine::Run() iteration before Scene::Update()
  void BeginFrame(float deltaTime);

  // Called before Engine::Run() handles engine-level post-frame keys (e.g. F11)
  void ClearGameplayInputBlock();

  // Called inside Renderer's 3D pass for tool visualizations (e.g. Bullet debug)
  void Draw3D();

  // Called inside BeginDrawing() after activeScene->Draw(), before EndDrawing()
  void EndFrame();

  // Safely closes an open ImGui frame if the loop breaks early before EndFrame()
  void CancelFrame();

private:
  void ApplyDarkTheme();
  void DrawMainMenuBar();
  void ApplyDefaultPanelLayout(int index, float menuBarHeight);
  std::string ResolveIniFilePath() const;

  Engine *m_engine = nullptr;
  bool m_initialized = false;
  bool m_uiVisible = true;
  bool m_gameplayFocus = false;
  bool m_imguiFrameActive = false;
  bool m_resetLayoutRequested = false;

  bool m_showLighting = true;
  bool m_showEnvironment = true;
  bool m_showProfiler = true;
  bool m_showPhysics = true;
  bool m_showRenderer = true;

  std::string m_iniFilePath;

  LightingPanel m_lightingPanel;
  EnvironmentPanel m_environmentPanel;
  ProfilerPanel m_profilerPanel;
  PhysicsPanel m_physicsPanel;
  RendererPanel m_rendererPanel;
};
