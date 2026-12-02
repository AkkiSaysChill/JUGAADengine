#pragma once

#include <LinearMath/btIDebugDraw.h>
#include <cstdint>

class btDiscreteDynamicsWorld;

class BulletDebugDrawer : public btIDebugDraw {
public:
  BulletDebugDrawer() = default;
  ~BulletDebugDrawer() override = default;

  // Granular debug toggles exposed to PhysicsPanel
  bool showWireframes = false;
  bool showAABBs = false;
  bool showContactPoints = false;
  bool showContactNormals = false;
  bool showConstraints = false;
  bool depthTestEnabled = true;
  float contactNormalLength = 1.0f;

  void SyncDebugMode();
  bool HasAnyDebugDraw() const;
  void Reset();

  uint64_t GetLastDebugLineCount() const { return m_lastDebugLineCount; }
  void ClearLastLineCount() { m_lastDebugLineCount = 0; }

  void DrawWorld(btDiscreteDynamicsWorld *world);

  // btIDebugDraw interface
  void drawLine(const btVector3 &from, const btVector3 &to,
                const btVector3 &color) override;
  void drawLine(const btVector3 &from, const btVector3 &to,
                const btVector3 &fromColor,
                const btVector3 &toColor) override;
  void drawPlane(const btVector3 &planeNormal, btScalar planeConst,
                 const btTransform &transform, const btVector3 &color) override;
  void drawContactPoint(const btVector3 &PointOnB, const btVector3 &normalOnB,
                        btScalar distance, int lifeTime,
                        const btVector3 &color) override;
  void reportErrorWarning(const char *warningString) override;
  void draw3dText(const btVector3 &location, const char *textString) override;
  void setDebugMode(int debugMode) override;
  int getDebugMode() const override;

private:
  int m_debugMode = DBG_NoDebug;
  bool m_drawingLines = false;
  uint64_t m_currentDebugLineCount = 0;
  uint64_t m_lastDebugLineCount = 0;
};
