#pragma once

#include "raylib.h"
#include <array>
#include <cstdint>
#include <string>
#include <vector>

class btCollisionObject;
class btCollisionShape;
class PhysicsSystem;

enum class PhysicsShapeCategory : int {
  Box = 0,
  Sphere,
  Capsule,
  Cylinder,
  ConvexHull,
  TriangleMesh,
  StaticPlane,
  Compound,
  Cone,
  ConvexTriangleMesh,
  Other,
  Count
};

enum class BodyClassification : int {
  Static = 0,
  Dynamic,
  Kinematic,
  NonRigidCollisionObject
};

struct PhysicsWorldStats {
  bool worldInitialized = false;
  int totalCollisionObjects = 0;
  int totalRigidBodies = 0;
  int activeRigidBodies = 0;
  int sleepingRigidBodies = 0;
  int staticBodies = 0;
  int dynamicBodies = 0;
  int kinematicBodies = 0;
  int uniqueCollisionShapes = 0;
  int totalShapeInstances = 0;
  int constraintCount = 0;
  int manifoldCount = 0;
  int activeContactPoints = 0;
  int overlappingPairs = -1; // -1 when broadphase pair cache is unavailable

  std::array<int, static_cast<size_t>(PhysicsShapeCategory::Count)>
      shapeCounts{};

  int convexHullWithoutPolyhedronCount = 0;
  int nonUniformScaledSphereCount = 0;
  int nonUniformScaledCylinderCount = 0;
  int unsupportedShapeCount = 0;
};

struct RigidBodySnapshot {
  int runtimeId = 0;
  std::array<char, 64> displayName{};
  bool hasCustomName = false;
  BodyClassification classification = BodyClassification::Static;
  PhysicsShapeCategory shapeCategory = PhysicsShapeCategory::Other;
  const char *shapeTypeName = "Unknown";
  float mass = 0.0f;
  Vector3 position = {0.0f, 0.0f, 0.0f};
  Vector3 linearVelocity = {0.0f, 0.0f, 0.0f};
  Vector3 angularVelocity = {0.0f, 0.0f, 0.0f};
  Vector3 localScaling = {1.0f, 1.0f, 1.0f};
  int activationState = 0;
  bool isActive = false;
  bool isSleeping = false;
  int collisionFlags = 0;
  bool visualizeDisabled = false;
  bool hasConvexPolyhedronLimitation = false;
  bool hasNonUniformScaleLimitation = false;
};

struct ContactPointSnapshot {
  int bodyAId = 0;
  int bodyBId = 0;
  std::array<char, 48> bodyAName{};
  std::array<char, 48> bodyBName{};
  Vector3 positionWorldOnB = {0.0f, 0.0f, 0.0f};
  Vector3 normalWorldOnB = {0.0f, 0.0f, 0.0f};
  float distance = 0.0f;
  float appliedImpulse = 0.0f;
};

struct PhysicsDiagnosticSnapshot {
  PhysicsWorldStats stats{};
  std::vector<RigidBodySnapshot> bodies;
  std::vector<ContactPointSnapshot> contacts;
  // Reused scratch buffer for unique shape counting without heap churn
  std::vector<const btCollisionShape *> scratchShapes;
};

PhysicsShapeCategory ClassifyBulletShape(int broadphaseShapeType);
const char *GetPhysicsShapeCategoryName(PhysicsShapeCategory category);
const char *GetBodyClassificationName(BodyClassification classification);
const char *GetActivationStateName(int activationState);
void FormatCollisionFlags(int flags, char *outBuf, size_t bufSize);

void CollectPhysicsDiagnostics(PhysicsSystem &physics,
                               PhysicsDiagnosticSnapshot &outSnapshot,
                               bool collectContacts);
