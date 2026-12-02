#include "engine/Engine.h"
#include "game/EndlessOceanScene.h"
#include <memory>

void RegisterGameScenes(Engine &engine) {
  engine.m_engineTools = true;
  auto &sceneManager = engine.GetSceneManager();

  // Register Default Scene
  sceneManager.AddScene<EndlessOceanScene>("DefaultScene");

  // Load Default Scene
  sceneManager.LoadScene("DefaultScene");
}
