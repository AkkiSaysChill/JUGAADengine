#pragma once

#include "engine/LightingDiagnostics.h"
#include <array>

class Engine;

class LightingPanel {
public:
  void Initialize(Engine *engine) { m_engine = engine; }
  void Draw(bool *pOpen);

  void DrawDebug3D();
  void ResetDebugSettings() { m_debugSettings.Reset(); }
  const LightDebugSettings &GetDebugSettings() const { return m_debugSettings; }
  LightRuntimeKey GetSelectedLightKey() const { return m_selectedKey; }

private:
  Engine *m_engine = nullptr;
  LightingDiagnosticSnapshot m_snapshot;
  LightRuntimeKey m_selectedKey{};
  LightDebugSettings m_debugSettings;

  int m_typeFilter = 0;    // 0=All, 1=Point, 2=Spot
  int m_enabledFilter = 0; // 0=All, 1=Enabled, 2=Disabled
  std::array<char, 64> m_searchFilter{};
  bool m_filterPresetsByType = true;
  bool m_showShadowPreview = false;
};
