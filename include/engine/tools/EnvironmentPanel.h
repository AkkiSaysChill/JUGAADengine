#pragma once

class Engine;

struct EnvironmentDebugSettings {
  bool enabled = false;
  bool showWindDirectionArrow = true;
  bool showStrengthAndGustRings = true;
  float arrowScale = 4.0f;

  void Reset() {
    enabled = false;
    showWindDirectionArrow = true;
    showStrengthAndGustRings = true;
    arrowScale = 4.0f;
  }

  bool HasAnyActive() const {
    return enabled && (showWindDirectionArrow || showStrengthAndGustRings);
  }
};

class EnvironmentPanel {
public:
  void Initialize(Engine *engine) { m_engine = engine; }
  void Draw(bool *pOpen);

  void DrawDebug3D();
  void ResetDebugSettings() { m_debugSettings.Reset(); }
  const EnvironmentDebugSettings &GetDebugSettings() const {
    return m_debugSettings;
  }

private:
  Engine *m_engine = nullptr;
  EnvironmentDebugSettings m_debugSettings;
  float m_uiTransitionDuration = 4.0f;
};
