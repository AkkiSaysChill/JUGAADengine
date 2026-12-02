#include "engine/BulletDebugDrawer.h"
#include "raylib.h"
#include "rlgl.h"
#include <algorithm>
#include <btBulletDynamicsCommon.h>

namespace {
unsigned char ToByteColor(btScalar c) {
  float clamped = std::clamp(static_cast<float>(c), 0.0f, 1.0f);
  return static_cast<unsigned char>(clamped * 255.0f);
}
} // namespace

void BulletDebugDrawer::SyncDebugMode() {
  int mode = DBG_NoDebug;
  if (showWireframes)
    mode |= DBG_DrawWireframe;
  if (showAABBs)
    mode |= DBG_DrawAabb;
  if (showContactPoints || showContactNormals)
    mode |= DBG_DrawContactPoints;
  if (showConstraints)
    mode |= (DBG_DrawConstraints | DBG_DrawConstraintLimits);
  m_debugMode = mode;
}

bool BulletDebugDrawer::HasAnyDebugDraw() const {
  return showWireframes || showAABBs || showContactPoints ||
         showContactNormals || showConstraints;
}

void BulletDebugDrawer::Reset() {
  showWireframes = false;
  showAABBs = false;
  showContactPoints = false;
  showContactNormals = false;
  showConstraints = false;
  depthTestEnabled = true;
  contactNormalLength = 1.0f;
  m_currentDebugLineCount = 0;
  m_lastDebugLineCount = 0;
  SyncDebugMode();
}

void BulletDebugDrawer::DrawWorld(btDiscreteDynamicsWorld *world) {
  if (!world || !HasAnyDebugDraw()) {
    m_lastDebugLineCount = 0;
    return;
  }

  SyncDebugMode();
  m_currentDebugLineCount = 0;

  rlDrawRenderBatchActive();
  if (!depthTestEnabled) {
    rlDisableDepthTest();
  } else {
    rlEnableDepthTest();
  }

  m_drawingLines = true;
  rlBegin(RL_LINES);
  world->debugDrawWorld();
  rlEnd();
  m_drawingLines = false;

  rlDrawRenderBatchActive();
  rlEnableDepthTest();
  m_lastDebugLineCount = m_currentDebugLineCount;
}

void BulletDebugDrawer::drawLine(const btVector3 &from, const btVector3 &to,
                                 const btVector3 &color) {
  drawLine(from, to, color, color);
}

void BulletDebugDrawer::drawLine(const btVector3 &from, const btVector3 &to,
                                 const btVector3 &fromColor,
                                 const btVector3 &toColor) {
  ++m_currentDebugLineCount;
  if (!m_drawingLines) {
    rlBegin(RL_LINES);
    rlColor4ub(ToByteColor(fromColor.x()), ToByteColor(fromColor.y()),
               ToByteColor(fromColor.z()), 255);
    rlVertex3f(static_cast<float>(from.x()), static_cast<float>(from.y()),
               static_cast<float>(from.z()));
    rlColor4ub(ToByteColor(toColor.x()), ToByteColor(toColor.y()),
               ToByteColor(toColor.z()), 255);
    rlVertex3f(static_cast<float>(to.x()), static_cast<float>(to.y()),
               static_cast<float>(to.z()));
    rlEnd();
    return;
  }

  rlCheckRenderBatchLimit(2);
  rlColor4ub(ToByteColor(fromColor.x()), ToByteColor(fromColor.y()),
             ToByteColor(fromColor.z()), 255);
  rlVertex3f(static_cast<float>(from.x()), static_cast<float>(from.y()),
             static_cast<float>(from.z()));
  rlColor4ub(ToByteColor(toColor.x()), ToByteColor(toColor.y()),
             ToByteColor(toColor.z()), 255);
  rlVertex3f(static_cast<float>(to.x()), static_cast<float>(to.y()),
             static_cast<float>(to.z()));
}

void BulletDebugDrawer::drawPlane(const btVector3 &planeNormal,
                                  btScalar planeConst,
                                  const btTransform &transform,
                                  const btVector3 &color) {
  const btVector3 normal =
      planeNormal.length2() > SIMD_EPSILON ? planeNormal.normalized()
                                           : btVector3(0, 1, 0);
  const btVector3 planeOrigin = normal * planeConst;
  btVector3 vec0, vec1;
  btPlaneSpace1(normal, vec0, vec1);

  constexpr btScalar kHalfExtent = btScalar(20.0);
  constexpr int kGridSteps = 5;
  const btScalar step = kHalfExtent / btScalar(kGridSteps);

  for (int i = -kGridSteps; i <= kGridSteps; ++i) {
    const btScalar offset = btScalar(i) * step;
    const btVector3 a0 = planeOrigin + vec1 * offset - vec0 * kHalfExtent;
    const btVector3 b0 = planeOrigin + vec1 * offset + vec0 * kHalfExtent;
    drawLine(transform * a0, transform * b0, color);

    const btVector3 a1 = planeOrigin + vec0 * offset - vec1 * kHalfExtent;
    const btVector3 b1 = planeOrigin + vec0 * offset + vec1 * kHalfExtent;
    drawLine(transform * a1, transform * b1, color);
  }

  // Indicate plane normal direction
  drawLine(transform * planeOrigin, transform * (planeOrigin + normal * btScalar(2.0)),
           btVector3(btScalar(0.2), btScalar(0.8), btScalar(1.0)));
}

void BulletDebugDrawer::drawContactPoint(const btVector3 &PointOnB,
                                         const btVector3 &normalOnB,
                                         btScalar /*distance*/,
                                         int /*lifeTime*/,
                                         const btVector3 &color) {
  if (showContactPoints) {
    const btScalar r = 0.15f;
    const btVector3 pointColor(1.0f, 0.25f, 0.25f);
    drawLine(PointOnB - btVector3(r, 0, 0), PointOnB + btVector3(r, 0, 0),
             pointColor);
    drawLine(PointOnB - btVector3(0, r, 0), PointOnB + btVector3(0, r, 0),
             pointColor);
    drawLine(PointOnB - btVector3(0, 0, r), PointOnB + btVector3(0, 0, r),
             pointColor);
  }

  if (showContactNormals) {
    btVector3 normalEnd =
        PointOnB + normalOnB * static_cast<btScalar>(contactNormalLength);
    drawLine(PointOnB, normalEnd, color);
  }
}

void BulletDebugDrawer::reportErrorWarning(const char *warningString) {
  if (warningString) {
    TraceLog(LOG_WARNING, "BULLET: %s", warningString);
  }
}

void BulletDebugDrawer::draw3dText(const btVector3 & /*location*/,
                                   const char * /*textString*/) {
  // 3D text labels intentionally omitted in line-batch pass
}

void BulletDebugDrawer::setDebugMode(int debugMode) { m_debugMode = debugMode; }

int BulletDebugDrawer::getDebugMode() const { return m_debugMode; }
