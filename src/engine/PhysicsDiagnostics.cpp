#include "engine/PhysicsDiagnostics.h"
#include "engine/GameObject.h"
#include "engine/PhysicsComponent.h"
#include "engine/PhysicsSystem.h"
#include <algorithm>
#include <btBulletDynamicsCommon.h>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {

bool IsUniformScale(const btVector3 &scale) {
  const float eps = 1.0e-4f;
  return std::fabs(static_cast<float>(scale.x() - scale.y())) <= eps &&
         std::fabs(static_cast<float>(scale.x() - scale.z())) <= eps;
}

int GetObjectRuntimeId(const btCollisionObject *obj, int fallbackIndex) {
  if (obj && obj->getBroadphaseHandle()) {
    return obj->getBroadphaseHandle()->getUid();
  }
  return -(fallbackIndex + 1);
}

bool TryExtractObjectLabel(const btCollisionObject *obj, int runtimeId,
                           char *outBuf, size_t outSize) {
  if (!outBuf || outSize == 0) {
    return false;
  }
  outBuf[0] = '\0';

  if (obj && obj->getUserIndex() == PhysicsComponent::kUserIndexTag &&
      obj->getUserPointer() != nullptr) {
    const auto *comp =
        static_cast<const PhysicsComponent *>(obj->getUserPointer());
    const GameObject *owner = comp->GetOwner();
    if (owner && !owner->name.empty() && owner->name != "GameObject") {
      std::snprintf(outBuf, outSize, "%s", owner->name.c_str());
      return true;
    }
  }

  const bool isRigid = (btRigidBody::upcast(obj) != nullptr);
  std::snprintf(outBuf, outSize, "%s #%d", isRigid ? "Body" : "Collider",
                runtimeId);
  return false;
}

void InspectShapeRecursive(const btCollisionShape *shape,
                           PhysicsWorldStats &stats,
                           std::vector<const btCollisionShape *> &scratchShapes,
                           bool &outHasConvexLimitation,
                           bool &outHasNonUniformScaleLimitation) {
  if (!shape) {
    return;
  }

  scratchShapes.push_back(shape);
  stats.totalShapeInstances++;

  const PhysicsShapeCategory cat = ClassifyBulletShape(shape->getShapeType());
  stats.shapeCounts[static_cast<size_t>(cat)]++;

  if (shape->getShapeType() == CONVEX_HULL_SHAPE_PROXYTYPE) {
    const auto *poly = static_cast<const btPolyhedralConvexShape *>(shape);
    if (poly->getConvexPolyhedron() == nullptr) {
      stats.convexHullWithoutPolyhedronCount++;
      outHasConvexLimitation = true;
    }
  } else if (shape->getShapeType() == SPHERE_SHAPE_PROXYTYPE) {
    if (!IsUniformScale(shape->getLocalScaling())) {
      stats.nonUniformScaledSphereCount++;
      outHasNonUniformScaleLimitation = true;
    }
  } else if (shape->getShapeType() == CYLINDER_SHAPE_PROXYTYPE) {
    const auto *cyl = static_cast<const btCylinderShape *>(shape);
    const int upAxis = cyl->getUpAxis();
    const btVector3 &s = shape->getLocalScaling();
    const btScalar r0 = s[(upAxis + 1) % 3];
    const btScalar r1 = s[(upAxis + 2) % 3];
    if (std::fabs(static_cast<float>(r0 - r1)) > 1.0e-4f) {
      stats.nonUniformScaledCylinderCount++;
      outHasNonUniformScaleLimitation = true;
    }
  } else if (shape->getShapeType() == EMPTY_SHAPE_PROXYTYPE ||
             cat == PhysicsShapeCategory::Other) {
    stats.unsupportedShapeCount++;
  }

  if (shape->getShapeType() == COMPOUND_SHAPE_PROXYTYPE) {
    const auto *compound = static_cast<const btCompoundShape *>(shape);
    const int numChildren = compound->getNumChildShapes();
    for (int c = 0; c < numChildren; ++c) {
      InspectShapeRecursive(compound->getChildShape(c), stats, scratchShapes,
                            outHasConvexLimitation,
                            outHasNonUniformScaleLimitation);
    }
  }
}

void AppendFlag(char *buf, size_t bufSize, bool &first, const char *flagName) {
  const size_t len = std::strlen(buf);
  if (len + 1 >= bufSize) {
    return;
  }
  std::snprintf(buf + len, bufSize - len, "%s%s", first ? "" : " | ", flagName);
  first = false;
}

} // namespace

PhysicsShapeCategory ClassifyBulletShape(int broadphaseShapeType) {
  switch (broadphaseShapeType) {
  case BOX_SHAPE_PROXYTYPE:
    return PhysicsShapeCategory::Box;
  case SPHERE_SHAPE_PROXYTYPE:
    return PhysicsShapeCategory::Sphere;
  case CAPSULE_SHAPE_PROXYTYPE:
    return PhysicsShapeCategory::Capsule;
  case CYLINDER_SHAPE_PROXYTYPE:
    return PhysicsShapeCategory::Cylinder;
  case CONVEX_HULL_SHAPE_PROXYTYPE:
    return PhysicsShapeCategory::ConvexHull;
  case TRIANGLE_MESH_SHAPE_PROXYTYPE:
  case SCALED_TRIANGLE_MESH_SHAPE_PROXYTYPE:
  case FAST_CONCAVE_MESH_PROXYTYPE:
  case MULTIMATERIAL_TRIANGLE_MESH_PROXYTYPE:
    return PhysicsShapeCategory::TriangleMesh;
  case STATIC_PLANE_PROXYTYPE:
    return PhysicsShapeCategory::StaticPlane;
  case COMPOUND_SHAPE_PROXYTYPE:
    return PhysicsShapeCategory::Compound;
  case CONE_SHAPE_PROXYTYPE:
    return PhysicsShapeCategory::Cone;
  case CONVEX_TRIANGLEMESH_SHAPE_PROXYTYPE:
    return PhysicsShapeCategory::ConvexTriangleMesh;
  default:
    return PhysicsShapeCategory::Other;
  }
}

const char *GetPhysicsShapeCategoryName(PhysicsShapeCategory category) {
  switch (category) {
  case PhysicsShapeCategory::Box:
    return "Box";
  case PhysicsShapeCategory::Sphere:
    return "Sphere";
  case PhysicsShapeCategory::Capsule:
    return "Capsule";
  case PhysicsShapeCategory::Cylinder:
    return "Cylinder";
  case PhysicsShapeCategory::ConvexHull:
    return "Convex Hull";
  case PhysicsShapeCategory::TriangleMesh:
    return "Triangle Mesh";
  case PhysicsShapeCategory::StaticPlane:
    return "Static Plane";
  case PhysicsShapeCategory::Compound:
    return "Compound";
  case PhysicsShapeCategory::Cone:
    return "Cone";
  case PhysicsShapeCategory::ConvexTriangleMesh:
    return "Convex TriMesh";
  case PhysicsShapeCategory::Other:
  default:
    return "Other";
  }
}

const char *GetBodyClassificationName(BodyClassification classification) {
  switch (classification) {
  case BodyClassification::Static:
    return "Static";
  case BodyClassification::Dynamic:
    return "Dynamic";
  case BodyClassification::Kinematic:
    return "Kinematic";
  case BodyClassification::NonRigidCollisionObject:
  default:
    return "CollisionObj";
  }
}

const char *GetActivationStateName(int activationState) {
  switch (activationState) {
  case ACTIVE_TAG:
    return "ACTIVE";
  case ISLAND_SLEEPING:
    return "ISLAND_SLEEPING";
  case WANTS_DEACTIVATION:
    return "WANTS_DEACTIVATION";
  case DISABLE_DEACTIVATION:
    return "DISABLE_DEACTIVATION";
  case DISABLE_SIMULATION:
    return "DISABLE_SIMULATION";
  case FIXED_BASE_MULTI_BODY:
    return "FIXED_BASE_MULTI_BODY";
  default:
    return "UNKNOWN";
  }
}

void FormatCollisionFlags(int flags, char *outBuf, size_t bufSize) {
  if (!outBuf || bufSize == 0) {
    return;
  }
  outBuf[0] = '\0';
  if (flags == 0) {
    std::snprintf(outBuf, bufSize, "NONE (Dynamic Default)");
    return;
  }

  bool first = true;
  if (flags & btCollisionObject::CF_STATIC_OBJECT)
    AppendFlag(outBuf, bufSize, first, "STATIC");
  if (flags & btCollisionObject::CF_KINEMATIC_OBJECT)
    AppendFlag(outBuf, bufSize, first, "KINEMATIC");
  if (flags & btCollisionObject::CF_NO_CONTACT_RESPONSE)
    AppendFlag(outBuf, bufSize, first, "NO_CONTACT_RESPONSE");
  if (flags & btCollisionObject::CF_CUSTOM_MATERIAL_CALLBACK)
    AppendFlag(outBuf, bufSize, first, "CUSTOM_MATERIAL");
  if (flags & btCollisionObject::CF_CHARACTER_OBJECT)
    AppendFlag(outBuf, bufSize, first, "CHARACTER");
  if (flags & btCollisionObject::CF_DISABLE_VISUALIZE_OBJECT)
    AppendFlag(outBuf, bufSize, first, "DISABLE_VISUALIZE");
  if (flags & btCollisionObject::CF_DISABLE_SPU_COLLISION_PROCESSING)
    AppendFlag(outBuf, bufSize, first, "DISABLE_SPU");
  if (first) {
    std::snprintf(outBuf, bufSize, "0x%X", flags);
  }
}

void CollectPhysicsDiagnostics(PhysicsSystem &physics,
                               PhysicsDiagnosticSnapshot &outSnapshot,
                               bool collectContacts) {
  outSnapshot.stats = PhysicsWorldStats{};
  outSnapshot.bodies.clear();
  outSnapshot.contacts.clear();
  outSnapshot.scratchShapes.clear();

  btDiscreteDynamicsWorld *world = physics.GetDynamicsWorld();
  if (!world) {
    return;
  }

  PhysicsWorldStats &stats = outSnapshot.stats;
  stats.worldInitialized = true;
  stats.constraintCount = world->getNumConstraints();

  const btCollisionObjectArray &objects = world->getCollisionObjectArray();
  const int objCount = objects.size();
  stats.totalCollisionObjects = objCount;
  outSnapshot.bodies.reserve(static_cast<size_t>(objCount));

  for (int i = 0; i < objCount; ++i) {
    const btCollisionObject *colObj = objects[i];
    if (!colObj) {
      continue;
    }

    RigidBodySnapshot entry{};
    entry.runtimeId = GetObjectRuntimeId(colObj, i);
    entry.hasCustomName = TryExtractObjectLabel(
        colObj, entry.runtimeId, entry.displayName.data(),
        entry.displayName.size());

    const btRigidBody *rb = btRigidBody::upcast(colObj);
    if (rb) {
      stats.totalRigidBodies++;
      const int actState = colObj->getActivationState();
      const bool sleeping = (actState == ISLAND_SLEEPING);
      const bool active = colObj->isActive();
      if (sleeping) {
        stats.sleepingRigidBodies++;
      } else if (active) {
        stats.activeRigidBodies++;
      }

      if (colObj->isKinematicObject()) {
        entry.classification = BodyClassification::Kinematic;
        stats.kinematicBodies++;
      } else if (colObj->isStaticObject()) {
        entry.classification = BodyClassification::Static;
        stats.staticBodies++;
      } else {
        entry.classification = BodyClassification::Dynamic;
        stats.dynamicBodies++;
      }

      const btScalar invMass = rb->getInvMass();
      entry.mass = (invMass > btScalar(0))
                       ? static_cast<float>(btScalar(1) / invMass)
                       : 0.0f;

      const btVector3 linVel = rb->getLinearVelocity();
      const btVector3 angVel = rb->getAngularVelocity();
      entry.linearVelocity = {static_cast<float>(linVel.x()),
                              static_cast<float>(linVel.y()),
                              static_cast<float>(linVel.z())};
      entry.angularVelocity = {static_cast<float>(angVel.x()),
                               static_cast<float>(angVel.y()),
                               static_cast<float>(angVel.z())};
    } else {
      entry.classification = BodyClassification::NonRigidCollisionObject;
    }

    const btVector3 &pos = colObj->getWorldTransform().getOrigin();
    entry.position = {static_cast<float>(pos.x()), static_cast<float>(pos.y()),
                      static_cast<float>(pos.z())};
    entry.activationState = colObj->getActivationState();
    entry.isActive = colObj->isActive();
    entry.isSleeping = (entry.activationState == ISLAND_SLEEPING);
    entry.collisionFlags = colObj->getCollisionFlags();
    entry.visualizeDisabled =
        (entry.collisionFlags &
         btCollisionObject::CF_DISABLE_VISUALIZE_OBJECT) != 0;

    const btCollisionShape *shape = colObj->getCollisionShape();
    if (shape) {
      entry.shapeCategory = ClassifyBulletShape(shape->getShapeType());
      entry.shapeTypeName = GetPhysicsShapeCategoryName(entry.shapeCategory);
      const btVector3 &s = shape->getLocalScaling();
      entry.localScaling = {static_cast<float>(s.x()),
                            static_cast<float>(s.y()),
                            static_cast<float>(s.z())};
      InspectShapeRecursive(shape, stats, outSnapshot.scratchShapes,
                            entry.hasConvexPolyhedronLimitation,
                            entry.hasNonUniformScaleLimitation);
    }

    outSnapshot.bodies.push_back(entry);
  }

  // Count distinct btCollisionShape pointers without allocating per frame
  if (!outSnapshot.scratchShapes.empty()) {
    std::sort(outSnapshot.scratchShapes.begin(),
              outSnapshot.scratchShapes.end());
    auto uniqueEnd = std::unique(outSnapshot.scratchShapes.begin(),
                                 outSnapshot.scratchShapes.end());
    stats.uniqueCollisionShapes =
        static_cast<int>(uniqueEnd - outSnapshot.scratchShapes.begin());
  }

  // Broadphase overlapping pair count (reads existing pair cache)
  const btBroadphaseInterface *broadphase = world->getBroadphase();
  if (broadphase && broadphase->getOverlappingPairCache()) {
    stats.overlappingPairs =
        broadphase->getOverlappingPairCache()->getNumOverlappingPairs();
  }

  // Narrowphase manifold / contact inspection (single dispatcher pass)
  btDispatcher *dispatcher = world->getDispatcher();
  if (dispatcher) {
    stats.manifoldCount = dispatcher->getNumManifolds();
    for (int m = 0; m < stats.manifoldCount; ++m) {
      const btPersistentManifold *manifold =
          dispatcher->getManifoldByIndexInternal(m);
      if (!manifold) {
        continue;
      }
      const int numContacts = manifold->getNumContacts();
      stats.activeContactPoints += numContacts;

      if (collectContacts && numContacts > 0) {
        const btCollisionObject *obA = manifold->getBody0();
        const btCollisionObject *obB = manifold->getBody1();
        const int idA = GetObjectRuntimeId(obA, m * 2);
        const int idB = GetObjectRuntimeId(obB, m * 2 + 1);
        std::array<char, 48> nameA{};
        std::array<char, 48> nameB{};
        TryExtractObjectLabel(obA, idA, nameA.data(), nameA.size());
        TryExtractObjectLabel(obB, idB, nameB.data(), nameB.size());

        for (int c = 0; c < numContacts; ++c) {
          const btManifoldPoint &pt = manifold->getContactPoint(c);
          ContactPointSnapshot snap{};
          snap.bodyAId = idA;
          snap.bodyBId = idB;
          snap.bodyAName = nameA;
          snap.bodyBName = nameB;
          snap.positionWorldOnB = {
              static_cast<float>(pt.m_positionWorldOnB.x()),
              static_cast<float>(pt.m_positionWorldOnB.y()),
              static_cast<float>(pt.m_positionWorldOnB.z())};
          snap.normalWorldOnB = {
              static_cast<float>(pt.m_normalWorldOnB.x()),
              static_cast<float>(pt.m_normalWorldOnB.y()),
              static_cast<float>(pt.m_normalWorldOnB.z())};
          snap.distance = static_cast<float>(pt.getDistance());
          snap.appliedImpulse = static_cast<float>(pt.getAppliedImpulse());
          outSnapshot.contacts.push_back(snap);
        }
      }
    }
  }
}
