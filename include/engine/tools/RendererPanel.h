#pragma once

class Engine;

class RendererPanel {
public:
  void Initialize(Engine *engine) { m_engine = engine; }
  void Draw(bool *pOpen);

private:
  Engine *m_engine = nullptr;
  int m_selectedTargetIdx = 0;
};
