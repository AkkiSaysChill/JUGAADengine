#include "engine/BulletDebugDrawer.h"
#include "engine/Engine.h"
#include "engine/EngineTools.h"
#include "engine/GameObject.h"
#include "engine/PhysicsComponent.h"
#include "engine/PhysicsDiagnostics.h"
#include "engine/PhysicsSystem.h"
#include "gtest/gtest.h"
#include <btBulletDynamicsCommon.h>
#include <cstring>

namespace {

int FindBodyIndexById(const PhysicsDiagnosticSnapshot &snap, int runtimeId) {
  for (size_t i = 0; i < snap.bodies.size(); ++i) {
    if (snap.bodies[i].runtimeId == runtimeId) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

} // namespace

TEST(PhysicsToolsTest, GravityReadModifyAndResetKeepWorldIntact) {
  PhysicsSystem physics;
  btDiscreteDynamicsWorld *initialWorld = physics.GetDynamicsWorld();
  ASSERT_NE(initialWorld, nullptr);
  EXPECT_TRUE(physics.IsWorldInitialized());
  EXPECT_FALSE(physics.HasStepped());

  const Vector3 defGrav = physics.GetGravityVector();
  EXPECT_FLOAT_EQ(defGrav.x, 0.0f);
  EXPECT_FLOAT_EQ(defGrav.y, -10.0f);
  EXPECT_FLOAT_EQ(defGrav.z, 0.0f);

  // Add a dynamic body (initially active) and one sleeping dynamic body
  GameObject dynObj;
  dynObj.name = "GravBox";
  auto dynComp = std::make_unique<PhysicsComponent>(
      &physics, new btBoxShape(btVector3(1, 1, 1)), PhysicsShapeType::BOX, 2.0f,
      Vector3{0.0f, 5.0f, 0.0f}, QuaternionIdentity());
  dynComp->SetOwner(&dynObj);

  GameObject sleepObj;
  sleepObj.name = "SleepingBox";
  auto sleepComp = std::make_unique<PhysicsComponent>(
      &physics, new btBoxShape(btVector3(1, 1, 1)), PhysicsShapeType::BOX, 2.0f,
      Vector3{10.0f, 5.0f, 0.0f}, QuaternionIdentity());
  sleepComp->SetOwner(&sleepObj);
  sleepComp->GetRigidBody()->setActivationState(ISLAND_SLEEPING);

  const Vector3 customGrav = {1.5f, -4.25f, -2.0f};
  physics.SetGravity(customGrav);

  // Same Bullet world instance (never recreated)
  EXPECT_EQ(physics.GetDynamicsWorld(), initialWorld);

  const Vector3 readBack = physics.GetGravityVector();
  EXPECT_FLOAT_EQ(readBack.x, 1.5f);
  EXPECT_FLOAT_EQ(readBack.y, -4.25f);
  EXPECT_FLOAT_EQ(readBack.z, -2.0f);
  EXPECT_FLOAT_EQ(physics.GetGravity(), 4.25f);

  // Even sleeping non-static bodies receive updated world gravity
  const btVector3 sleepGrav = sleepComp->GetRigidBody()->getGravity();
  EXPECT_FLOAT_EQ(static_cast<float>(sleepGrav.x()), 1.5f);
  EXPECT_FLOAT_EQ(static_cast<float>(sleepGrav.y()), -4.25f);
  EXPECT_FLOAT_EQ(static_cast<float>(sleepGrav.z()), -2.0f);

  physics.ResetGravity();
  const Vector3 afterReset = physics.GetGravityVector();
  EXPECT_FLOAT_EQ(afterReset.x, PhysicsSystem::kDefaultGravity.x);
  EXPECT_FLOAT_EQ(afterReset.y, PhysicsSystem::kDefaultGravity.y);
  EXPECT_FLOAT_EQ(afterReset.z, PhysicsSystem::kDefaultGravity.z);
  EXPECT_EQ(physics.GetDynamicsWorld(), initialWorld);
}

TEST(PhysicsToolsTest, CollectsWorldStatsClassificationsShapesAndHandlesRemoval) {
  PhysicsSystem physics;
  PhysicsDiagnosticSnapshot snapshot;

  // Empty world
  CollectPhysicsDiagnostics(physics, snapshot, true);
  EXPECT_TRUE(snapshot.stats.worldInitialized);
  EXPECT_EQ(snapshot.stats.totalCollisionObjects, 0);
  EXPECT_EQ(snapshot.stats.totalRigidBodies, 0);
  EXPECT_EQ(snapshot.stats.uniqueCollisionShapes, 0);

  // Named dynamic Box
  GameObject playerObj;
  playerObj.name = "HeroCapsule";
  auto capComp = std::make_unique<PhysicsComponent>(
      &physics, new btCapsuleShape(0.5f, 1.0f), PhysicsShapeType::CAPSULE, 10.0f,
      Vector3{0, 2, 0}, QuaternionIdentity());
  capComp->SetOwner(&playerObj);

  // Static Plane (default GameObject name -> falls back to Body #uid)
  GameObject unnamedObj;
  auto planeComp = std::make_unique<PhysicsComponent>(
      &physics, new btStaticPlaneShape(btVector3(0, 1, 0), 0.0f),
      PhysicsShapeType::BOX, 0.0f, Vector3{0, 0, 0}, QuaternionIdentity());
  planeComp->SetOwner(&unnamedObj);

  // Kinematic Cylinder
  GameObject cylObj;
  cylObj.name = "MovingPlatform";
  auto cylComp = std::make_unique<PhysicsComponent>(
      &physics, new btCylinderShape(btVector3(1.0f, 0.25f, 1.0f)),
      PhysicsShapeType::BOX, 0.0f, Vector3{3, 1, 0}, QuaternionIdentity());
  cylComp->SetOwner(&cylObj);
  cylComp->GetRigidBody()->setCollisionFlags(
      cylComp->GetRigidBody()->getCollisionFlags() |
      btCollisionObject::CF_KINEMATIC_OBJECT);

  // Sleeping Dynamic Non-Uniformly Scaled Sphere (records limitation)
  btSphereShape *sphereShape = new btSphereShape(1.0f);
  sphereShape->setLocalScaling(btVector3(1.0f, 2.0f, 1.0f));
  GameObject sphereObj;
  sphereObj.name = "SquashedSphere";
  auto sphereComp = std::make_unique<PhysicsComponent>(
      &physics, sphereShape, PhysicsShapeType::SPHERE, 5.0f,
      Vector3{-5, 2, 0}, QuaternionIdentity());
  sphereComp->SetOwner(&sphereObj);
  sphereComp->GetRigidBody()->setActivationState(ISLAND_SLEEPING);

  // Convex Hull without prebuilt polyhedron (records limitation)
  btConvexHullShape *hullShape = new btConvexHullShape();
  hullShape->addPoint(btVector3(0, 0, 0));
  hullShape->addPoint(btVector3(1, 0, 0));
  hullShape->addPoint(btVector3(0, 1, 0));
  hullShape->addPoint(btVector3(0, 0, 1));
  auto hullComp = std::make_unique<PhysicsComponent>(
      &physics, hullShape, PhysicsShapeType::HULL, 0.0f, Vector3{6, 0, 0},
      QuaternionIdentity());

  // Triangle Mesh (shared btBvhTriangleMeshShape) & Compound Shape
  btTriangleMesh triMesh;
  triMesh.addTriangle(btVector3(0, 0, 0), btVector3(2, 0, 0),
                      btVector3(0, 0, 2));
  auto meshComp = std::make_unique<PhysicsComponent>(
      &physics, new btBvhTriangleMeshShape(&triMesh, true),
      PhysicsShapeType::MESH, 0.0f, Vector3{-10, 0, 0}, QuaternionIdentity());

  btBoxShape *childBox = new btBoxShape(btVector3(0.5f, 0.5f, 0.5f));
  btCompoundShape *compound = new btCompoundShape();
  btTransform childTr;
  childTr.setIdentity();
  compound->addChildShape(childTr, childBox);
  auto compHolder = std::make_unique<PhysicsComponent>(
      &physics, compound, PhysicsShapeType::BOX, 0.0f, Vector3{8, 0, 0},
      QuaternionIdentity());

  // Also add an extra standalone btRigidBody sharing childBox to verify unique shape counting
  btDefaultMotionState sharedMs;
  btRigidBody::btRigidBodyConstructionInfo sharedInfo(0.0f, &sharedMs,
                                                      childBox);
  btRigidBody sharedBody(sharedInfo);
  physics.GetDynamicsWorld()->addRigidBody(&sharedBody);

  CollectPhysicsDiagnostics(physics, snapshot, false);
  const PhysicsWorldStats &s = snapshot.stats;

  EXPECT_EQ(s.totalCollisionObjects, 8);
  EXPECT_EQ(s.totalRigidBodies, 8);
  EXPECT_EQ(s.dynamicBodies, 2);   // Capsule + Sphere
  EXPECT_EQ(s.kinematicBodies, 1); // Cylinder
  EXPECT_EQ(s.staticBodies, 5);    // Plane, Hull, Mesh, Compound, sharedBody
  EXPECT_EQ(s.sleepingRigidBodies, 7); // 6 mass-0 bodies default to ISLAND_SLEEPING in Bullet + 1 slept dynamic sphere
  EXPECT_EQ(s.activeRigidBodies, 1);   // HeroCapsule (active dynamic)

  EXPECT_EQ(s.shapeCounts[static_cast<size_t>(PhysicsShapeCategory::Capsule)],
            1);
  EXPECT_EQ(
      s.shapeCounts[static_cast<size_t>(PhysicsShapeCategory::StaticPlane)], 1);
  EXPECT_EQ(s.shapeCounts[static_cast<size_t>(PhysicsShapeCategory::Cylinder)],
            1);
  EXPECT_EQ(s.shapeCounts[static_cast<size_t>(PhysicsShapeCategory::Sphere)],
            1);
  EXPECT_EQ(
      s.shapeCounts[static_cast<size_t>(PhysicsShapeCategory::ConvexHull)], 1);
  EXPECT_EQ(
      s.shapeCounts[static_cast<size_t>(PhysicsShapeCategory::TriangleMesh)],
      1);
  EXPECT_EQ(s.shapeCounts[static_cast<size_t>(PhysicsShapeCategory::Compound)],
            1);
  EXPECT_EQ(s.shapeCounts[static_cast<size_t>(PhysicsShapeCategory::Box)],
            2); // Compound child + sharedBody
  EXPECT_EQ(s.totalShapeInstances, 9);
  EXPECT_EQ(s.uniqueCollisionShapes, 8); // childBox deduplicated once

  EXPECT_EQ(s.nonUniformScaledSphereCount, 1);
  EXPECT_EQ(s.convexHullWithoutPolyhedronCount, 1);

  const int capUid = capComp->GetRigidBody()->getBroadphaseHandle()->getUid();
  const int capIdx = FindBodyIndexById(snapshot, capUid);
  ASSERT_GE(capIdx, 0);
  EXPECT_STREQ(snapshot.bodies[capIdx].displayName.data(), "HeroCapsule");
  EXPECT_TRUE(snapshot.bodies[capIdx].hasCustomName);
  EXPECT_EQ(snapshot.bodies[capIdx].classification,
            BodyClassification::Dynamic);
  EXPECT_FLOAT_EQ(snapshot.bodies[capIdx].mass, 10.0f);

  const int planeUid =
      planeComp->GetRigidBody()->getBroadphaseHandle()->getUid();
  const int planeIdx = FindBodyIndexById(snapshot, planeUid);
  ASSERT_GE(planeIdx, 0);
  EXPECT_FALSE(snapshot.bodies[planeIdx].hasCustomName);
  EXPECT_EQ(std::strncmp(snapshot.bodies[planeIdx].displayName.data(), "Body #",
                         6),
            0);

  // Clean up standalone sharedBody and childBox, plus remove cylComp while snapshot handles removal safely
  physics.GetDynamicsWorld()->removeRigidBody(&sharedBody);
  cylComp.reset();
  compHolder.reset();
  delete childBox;

  CollectPhysicsDiagnostics(physics, snapshot, false);
  EXPECT_EQ(snapshot.stats.totalCollisionObjects, 5);
  EXPECT_EQ(FindBodyIndexById(snapshot, capUid), capIdx >= 0 ? 0 : -1);
}

TEST(PhysicsToolsTest, InspectsRealManifoldsAndOptionalContactsAfterStepping) {
  PhysicsSystem physics;

  GameObject floorObj;
  floorObj.name = "FloorBox";
  auto floorComp = std::make_unique<PhysicsComponent>(
      &physics, new btBoxShape(btVector3(10.0f, 1.0f, 10.0f)),
      PhysicsShapeType::BOX, 0.0f, Vector3{0.0f, -1.0f, 0.0f},
      QuaternionIdentity());
  floorComp->SetOwner(&floorObj);

  GameObject boxObj;
  boxObj.name = "FallingBox";
  auto boxComp = std::make_unique<PhysicsComponent>(
      &physics, new btBoxShape(btVector3(0.5f, 0.5f, 0.5f)),
      PhysicsShapeType::BOX, 1.0f, Vector3{0.0f, 0.6f, 0.0f},
      QuaternionIdentity());
  boxComp->SetOwner(&boxObj);

  for (int i = 0; i < 30; ++i) {
    physics.Update(1.0f / 60.0f);
  }

  EXPECT_TRUE(physics.HasStepped());
  EXPECT_NEAR(physics.GetLastStepDeltaTime(), 1.0f / 60.0f, 1e-5f);
  EXPECT_NEAR(physics.GetFixedTimeStep(), 1.0f / 60.0f, 1e-5f);

  // First query with collectContacts = false: header counts exist, list skipped
  PhysicsDiagnosticSnapshot snapshot;
  CollectPhysicsDiagnostics(physics, snapshot, false);
  EXPECT_GE(snapshot.stats.overlappingPairs, 1);
  EXPECT_GE(snapshot.stats.manifoldCount, 1);
  EXPECT_GE(snapshot.stats.activeContactPoints, 1);
  EXPECT_TRUE(snapshot.contacts.empty());

  // Now query with collectContacts = true: contact points populated cleanly
  CollectPhysicsDiagnostics(physics, snapshot, true);
  EXPECT_EQ(static_cast<int>(snapshot.contacts.size()),
            snapshot.stats.activeContactPoints);
  ASSERT_FALSE(snapshot.contacts.empty());
  const ContactPointSnapshot &cp = snapshot.contacts[0];
  EXPECT_GT(cp.normalWorldOnB.x * cp.normalWorldOnB.x +
                cp.normalWorldOnB.y * cp.normalWorldOnB.y +
                cp.normalWorldOnB.z * cp.normalWorldOnB.z,
            0.5f);
}

TEST(PhysicsToolsTest, DebugResetAndDisabledEngineToolsSafety) {
  PhysicsSystem physics;
  BulletDebugDrawer &drawer = physics.GetDebugDrawer();
  drawer.showWireframes = true;
  drawer.showAABBs = true;
  drawer.showContactPoints = true;
  drawer.showContactNormals = true;
  drawer.showConstraints = true;
  drawer.depthTestEnabled = false;
  drawer.contactNormalLength = 3.5f;
  drawer.SyncDebugMode();
  EXPECT_TRUE(drawer.HasAnyDebugDraw());

  drawer.Reset();
  EXPECT_FALSE(drawer.HasAnyDebugDraw());
  EXPECT_EQ(drawer.getDebugMode(), btIDebugDraw::DBG_NoDebug);
  EXPECT_TRUE(drawer.depthTestEnabled);
  EXPECT_FLOAT_EQ(drawer.contactNormalLength, 1.0f);

  // DrawDebug with no toggles active returns immediately with zero work even headless
  physics.DrawDebug();
  EXPECT_EQ(drawer.GetLastDebugLineCount(), 0u);

  // Disabled EngineTools keeps EngineTools uninitialized cleanly
  Engine engine;
  EXPECT_FALSE(engine.m_engineTools);
  EngineTools tools;
  EXPECT_FALSE(tools.IsInitialized());
  tools.Draw3D(); // Safe no-op
  tools.Shutdown();
  EXPECT_FALSE(tools.IsInitialized());
}
