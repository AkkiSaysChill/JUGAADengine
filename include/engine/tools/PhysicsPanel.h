#pragma once

#include "engine/PhysicsDiagnostics.h"
#include <array>

class Engine;

class PhysicsPanel {
public:
  void Initialize(Engine *engine) { m_engine = engine; }
  void Draw(bool *pOpen);

private:
  Engine *m_engine = nullptr;
  PhysicsDiagnosticSnapshot m_snapshot;
  int m_selectedBodyId = -1;
  int m_classFilter = 0; // 0=All, 1=Dynamic, 2=Static, 3=Kinematic
  std::array<char, 64> m_searchFilter{};
  bool m_contactsExpanded = false;
  bool m_captureContacts = true;
};
