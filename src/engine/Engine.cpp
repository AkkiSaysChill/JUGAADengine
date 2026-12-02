#include "engine/Engine.h"
#include "engine/Profiler.h"
#include "engine/Scene.h"
#include "raylib.h"
#include "rlgl.h"
#include <algorithm>
#include <raymath.h>

static void SyncRendererEnvironment(Renderer *renderer,
                                    const DayNightCycle &dayNight,
                                    const WeatherSystem &weatherSys) {
  if (!renderer)
    return;
  const auto &lighting = dayNight.GetCurrentLighting();
  const auto &weather = weatherSys.GetActiveProfile();
  Vector3 dimmedSunColor = {lighting.lightColor.x * weather.sunDimFactor,
                            lighting.lightColor.y * weather.sunDimFactor,
                            lighting.lightColor.z * weather.sunDimFactor};
  Vector3 horizonColor =
      Vector3Multiply(lighting.equatorColor, weather.horizonHazeTint);
  renderer->SetEnvironmentLighting(dimmedSunColor, lighting.skyColor,
                                   lighting.equatorColor, lighting.groundColor,
                                   horizonColor, lighting.isNight);
  renderer->SetSkyFogDensity(weather.fogDensity);

  const auto &windSettings = weatherSys.GetWindSettings();
  const auto &windRuntime = weatherSys.GetWindRuntimeState();
  WindUniformData windUniform{};
  windUniform.enabled = windSettings.enabled;
  windUniform.directionXZ = windRuntime.normalizedDirectionXZ;
  windUniform.animationTime = windRuntime.animationTime;
  windUniform.strength = windRuntime.effectiveStrength;
  windUniform.speed = windSettings.enabled ? windSettings.speed : 0.0f;
  windUniform.turbulence = windSettings.enabled ? windSettings.turbulence : 0.0f;
  windUniform.gust = windSettings.enabled
                         ? (windRuntime.currentGustFactor * windSettings.gustIntensity)
                         : 0.0f;
  renderer->SetWindUniformData(windUniform);
}

Engine::Engine()
    : m_screenWidth(1280), m_screenHeight(720), m_renderer(nullptr),
      m_postProcessing(nullptr) {}

Engine::~Engine() {}

void Engine::Initialize() {
  SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT | FLAG_MSAA_4X_HINT);
  InitWindow(m_screenWidth, m_screenHeight, "Sheep Race");
  SetTargetFPS(60);
  ChangeDirectory(GetApplicationDirectory());
  SetExitKey(KEY_NULL);

  m_assetLoader.loadPackedFile("shaders.bin");
  m_assetLoader.loadPackedFile("effects.dyum");
  m_textManager.Initialize();

  m_renderer = new Renderer(m_screenWidth, m_screenHeight, m_assetLoader);
  m_postProcessing = new PostProcessing(m_assetLoader);

  m_sceneManager.Initialize(this);
  m_weatherSystem.Initialize(1400);
  SyncRendererEnvironment(m_renderer, m_dayNightCycle, m_weatherSystem);

  m_camera.up = {0.0f, 1.0f, 0.0f};
  m_camera.projection = CAMERA_PERSPECTIVE;
  m_camera.fovy = 45.0f;
  m_camera.position = {0.0f, 5.0f, -10.0f};
  m_camera.target = {0.0f, 0.0f, 0.0f};

  if (m_engineTools) {
    m_engineToolsSystem.Initialize(this);
  }
}

void Engine::resize() {
  m_screenWidth = GetScreenWidth();
  m_screenHeight = GetScreenHeight();
  rlViewport(0, 0, m_screenWidth, m_screenHeight);
  if (m_renderer)
    m_renderer->OnResize(m_screenWidth, m_screenHeight);
  m_sceneManager.OnResize(m_screenWidth, m_screenHeight);
}

void Engine::Run() {
  while (!WindowShouldClose()) {
    if (m_engineTools && !m_engineToolsSystem.IsInitialized()) {
      m_engineToolsSystem.Initialize(this);
    } else if (!m_engineTools && m_engineToolsSystem.IsInitialized()) {
      m_engineToolsSystem.Shutdown();
    }

    Profiler &profiler = Profiler::Get();
    const bool profiling = profiler.IsEnabled();
    profiler.BeginFrame();
    const auto cpuWorkStart =
        profiling ? Profiler::Clock::now() : Profiler::Clock::time_point{};

    if (IsWindowResized())
      resize();

    float dt = GetFrameTime();
    m_engineToolsSystem.BeginFrame(dt);
    m_weatherSystem.BeginEngineFrame();
    if (m_renderer) {
      m_renderer->BeginFrameSceneTracking();
    }

    const auto updateStart =
        profiling ? Profiler::Clock::now() : Profiler::Clock::time_point{};
    m_sceneManager.Update(dt);
    m_weatherSystem.EnsureFrameSimulated(dt, m_camera.position);
    if (m_renderer) {
      m_renderer->AdvanceCloudDrift(dt);
    }
    if (profiling) {
      profiler.RecordSceneUpdate(
          std::chrono::duration<double, std::milli>(Profiler::Clock::now() -
                                                    updateStart)
              .count());
    }

    // If an Exit button was pressed during Update, break out BEFORE rendering!
    if (ShouldQuit()) {
      m_engineToolsSystem.ClearGameplayInputBlock();
      m_engineToolsSystem.CancelFrame();
      profiler.EndFrame();
      break;
    }

    // ── Render frame ───────────────────────────────────────────
    // NOTE: BeginDrawing() is now called INSIDE Renderer::Render(),
    // right before the final blit, so the flow is:
    //
    //   Renderer::Render()
    //     → shadow pass     (into m_shadowMap RenderTexture)
    //     → main 3D pass    (into m_target RenderTexture)
    //         scene.Draw()          ← world geometry
    //         extraDraw3D()         ← particles, debug, etc.
    //     → BeginDrawing()
    //     → blit m_target to screen (with or without post-fx)
    //
    //   activeScene->Draw()         ← HUD, UI, 2D overlays ONLY
    //   EndDrawing()
    //
    Scene *activeScene = m_sceneManager.GetActiveScene();
    if (activeScene) {
      auto &dayNightLighting = m_dayNightCycle.GetCurrentLighting();
      auto &weather = m_weatherSystem.GetActiveProfile();

      Vector3 lightDir = dayNightLighting.lightDir;

      float shininess = 16.0f;
      float specStrength = 0.15f * weather.sunDimFactor;

      // Dynamic blend of DayNight clouds and Weather preset cloud cover
      float cloudCover = std::clamp(weather.cloudCover, 0.05f, 0.98f);
      float cloudFalloff = weather.cloudFalloff;

      float lightOrthoSize = 650.0f;

      SyncRendererEnvironment(m_renderer, m_dayNightCycle, m_weatherSystem);

      Draw3DCallback debugDraw = nullptr;
      if (m_engineToolsSystem.IsInitialized()) {
        debugDraw = [&]() { m_engineToolsSystem.Draw3D(); };
      }

      uint64_t renDrawsBefore = 0, renTrisBefore = 0;
      if (profiling) {
        Profiler::GetCurrentRenderStats(renDrawsBefore, renTrisBefore);
      }
      const auto renStart =
          profiling ? Profiler::Clock::now() : Profiler::Clock::time_point{};

      m_renderer->Render(
          m_gameObjectManager, m_camera, *m_postProcessing, lightDir,
          PostProcessingActive, m_camera.fovy, shininess, specStrength,
          cloudCover, cloudFalloff, lightOrthoSize,
          [&]() {
            activeScene->Draw3D();
            if (!m_weatherSystem.DidDrawThisFrame()) {
              m_weatherSystem.Draw3D(m_camera.position);
            }
          },
          [&]() { activeScene->DrawOpaque3D(); }, debugDraw);

      if (profiling) {
        uint64_t renDrawsAfter = 0, renTrisAfter = 0;
        Profiler::GetCurrentRenderStats(renDrawsAfter, renTrisAfter);
        profiler.RecordRendererCpu(
            std::chrono::duration<double, std::milli>(Profiler::Clock::now() -
                                                      renStart)
                .count(),
            (renDrawsAfter >= renDrawsBefore) ? (renDrawsAfter - renDrawsBefore)
                                              : 0,
            (renTrisAfter >= renTrisBefore) ? (renTrisAfter - renTrisBefore)
                                            : 0);
        profiler.RecordEnvironmentMetrics(
            m_weatherSystem.GetLastUpdateCpuMs(),
            m_weatherSystem.GetLastWindCpuMs(),
            m_renderer->GetLastFrameVegetationDrawCalls(),
            m_renderer->GetLastFrameVegetationTriangles());
      }

      uint64_t hudDrawsBefore = 0, hudTrisBefore = 0;
      if (profiling) {
        Profiler::GetCurrentRenderStats(hudDrawsBefore, hudTrisBefore);
      }
      const auto hudStart =
          profiling ? Profiler::Clock::now() : Profiler::Clock::time_point{};

      activeScene->Draw();

      if (profiling) {
        rlDrawRenderBatchActive();
        uint64_t hudDrawsAfter = 0, hudTrisAfter = 0;
        Profiler::GetCurrentRenderStats(hudDrawsAfter, hudTrisAfter);
        profiler.RecordSceneDraw2D(
            std::chrono::duration<double, std::milli>(Profiler::Clock::now() -
                                                      hudStart)
                .count(),
            (hudDrawsAfter >= hudDrawsBefore) ? (hudDrawsAfter - hudDrawsBefore)
                                              : 0,
            (hudTrisAfter >= hudTrisBefore) ? (hudTrisAfter - hudTrisBefore)
                                            : 0);
      }
    } else {
      BeginDrawing();
      ClearBackground(BLACK);
    }

    m_engineToolsSystem.ClearGameplayInputBlock();
    m_engineToolsSystem.EndFrame();

    if (profiling) {
      profiler.RecordCpuWorkMs(
          std::chrono::duration<double, std::milli>(Profiler::Clock::now() -
                                                    cpuWorkStart)
              .count());
    }

    const auto presentStart =
        profiling ? Profiler::Clock::now() : Profiler::Clock::time_point{};
    EndDrawing();
    if (profiling) {
      profiler.RecordPresentAndWaitMs(
          std::chrono::duration<double, std::milli>(Profiler::Clock::now() -
                                                    presentStart)
              .count());
      profiler.EndFrame();
    }

    if (IsKeyPressed(KEY_F11)) {
      ToggleFullscreen();
      resize();
    }
  }
}

void Engine::Shutdown() {
  m_sceneManager.Shutdown();
  m_engineToolsSystem.Shutdown();
  delete m_renderer;
  delete m_postProcessing;
  m_textManager.Shutdown();
  CloseWindow();
}
