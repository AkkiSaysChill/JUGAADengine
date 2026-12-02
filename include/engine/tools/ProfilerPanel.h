#pragma once

class Engine;

class ProfilerPanel {
public:
  void Initialize(Engine *engine) { m_engine = engine; }
  void Draw(bool *pOpen);

private:
  Engine *m_engine = nullptr;
  int m_historyWindow = 180;
  bool m_showGraphs = true;
  bool m_showFpsGraph = false;
  bool m_showSubsystems = true;
  bool m_showRenderPasses = true;
  bool m_showPhysics = true;
  bool m_showGeometry = true;
  bool m_showMemory = true;
};
