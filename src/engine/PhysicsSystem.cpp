#include "engine/PhysicsSystem.h"
#include "engine/PhysicsComponent.h"
#include "engine/Profiler.h"
#include <algorithm>

PhysicsSystem::PhysicsSystem() {
  // rerences to btphysics objs
  m_collisionConfiguration =
      std::make_unique<btDefaultCollisionConfiguration>();
  m_dispatcher =
      std::make_unique<btCollisionDispatcher>(m_collisionConfiguration.get());
  m_overlappingPairCache = std::make_unique<btDbvtBroadphase>();
  m_solver = std::make_unique<btSequentialImpulseConstraintSolver>();
  m_dynamicsWorld = std::make_unique<btDiscreteDynamicsWorld>(
      m_dispatcher.get(), m_overlappingPairCache.get(), m_solver.get(),
      m_collisionConfiguration.get());
  g = -kDefaultGravity.y;

  // gravity baby
  m_dynamicsWorld->setGravity(
      btVector3(kDefaultGravity.x, kDefaultGravity.y, kDefaultGravity.z));
  m_dynamicsWorld->setDebugDrawer(&m_debugDrawer);
}

void PhysicsSystem::setG(float newG) {
  SetGravity(Vector3{0.0f, -newG, 0.0f});
}

void PhysicsSystem::SetGravity(const Vector3 &gravity) {
  g = -gravity.y;
  if (!m_dynamicsWorld) {
    return;
  }
  const btVector3 btGrav(gravity.x, gravity.y, gravity.z);
  m_dynamicsWorld->setGravity(btGrav);

  // Also sync non-static sleeping bodies that opt into world gravity so they
  // don't retain stale gravity when woken later.
  btCollisionObjectArray &objects = m_dynamicsWorld->getCollisionObjectArray();
  for (int i = 0; i < objects.size(); ++i) {
    btRigidBody *body = btRigidBody::upcast(objects[i]);
    if (body && !body->isStaticOrKinematicObject() &&
        !(body->getFlags() & BT_DISABLE_WORLD_GRAVITY)) {
      body->setGravity(btGrav);
    }
  }
}

Vector3 PhysicsSystem::GetGravityVector() const {
  if (!m_dynamicsWorld) {
    return Vector3{0.0f, -g, 0.0f};
  }
  const btVector3 grav = m_dynamicsWorld->getGravity();
  return Vector3{static_cast<float>(grav.x()), static_cast<float>(grav.y()),
                 static_cast<float>(grav.z())};
}

void PhysicsSystem::ResetGravity() { SetGravity(kDefaultGravity); }

float PhysicsSystem::GetFixedTimeStep() const {
  if (!m_dynamicsWorld) {
    return 0.0f;
  }
  return static_cast<float>(m_dynamicsWorld->getSolverInfo().m_timeStep);
}

PhysicsSystem::~PhysicsSystem() {
  if (m_dynamicsWorld) {
    m_dynamicsWorld->setDebugDrawer(nullptr);
  }
}

void PhysicsSystem::DrawDebug() {
  if (!m_dynamicsWorld || !m_debugDrawer.HasAnyDebugDraw()) {
    m_debugDrawer.ClearLastLineCount();
    return;
  }

  Profiler &profiler = Profiler::Get();
  const bool profile = profiler.IsEnabled();
  uint64_t drawsBefore = 0, trisBefore = 0;
  if (profile) {
    Profiler::GetCurrentRenderStats(drawsBefore, trisBefore);
  }
  const auto start =
      profile ? Profiler::Clock::now() : Profiler::Clock::time_point{};

  m_debugDrawer.DrawWorld(m_dynamicsWorld.get());

  if (profile) {
    const double ms = std::chrono::duration<double, std::milli>(
                          Profiler::Clock::now() - start)
                          .count();
    uint64_t drawsAfter = 0, trisAfter = 0;
    Profiler::GetCurrentRenderStats(drawsAfter, trisAfter);
    const uint64_t drawsDelta =
        (drawsAfter >= drawsBefore) ? (drawsAfter - drawsBefore) : 0;
    const uint64_t trisDelta =
        (trisAfter >= trisBefore) ? (trisAfter - trisBefore) : 0;
    profiler.RecordPhysicsDebug(ms, drawsDelta, trisDelta);
  }
}

void PhysicsSystem::Update(float deltaTime) {
  m_lastStepDeltaTime = deltaTime;
  m_hasStepped = true;

  Profiler &profiler = Profiler::Get();
  const bool profile = profiler.IsEnabled();
  const auto totalStart =
      profile ? Profiler::Clock::now() : Profiler::Clock::time_point{};

  const auto stepStart =
      profile ? Profiler::Clock::now() : Profiler::Clock::time_point{};
  m_dynamicsWorld->stepSimulation(deltaTime, 10);
  const double stepMs =
      profile ? std::chrono::duration<double, std::milli>(
                    Profiler::Clock::now() - stepStart)
                    .count()
              : 0.0;

  int numManifolds = m_dynamicsWorld->getDispatcher()->getNumManifolds();
  for (int i = 0; i < numManifolds; i++) {
    btPersistentManifold *contactManifold =
        m_dynamicsWorld->getDispatcher()->getManifoldByIndexInternal(i);
    const btCollisionObject *obA = contactManifold->getBody0();
    const btCollisionObject *obB = contactManifold->getBody1();

    PhysicsComponent *pcA =
        static_cast<PhysicsComponent *>(obA->getUserPointer());
    PhysicsComponent *pcB =
        static_cast<PhysicsComponent *>(obB->getUserPointer());

    if (pcA && pcB) {
      pcA->OnCollision(pcB);
      pcB->OnCollision(pcA);
    }
  }

  for (auto &component : m_physicsComponents) {
    component->Update(deltaTime);
  }

  if (profile) {
    const double totalMs = std::chrono::duration<double, std::milli>(
                               Profiler::Clock::now() - totalStart)
                               .count();
    profiler.AddPhysicsUpdate(totalMs, stepMs);
  }
}

void PhysicsSystem::AddPhysicsComponent(PhysicsComponent *component) {
  m_physicsComponents.push_back(component);
  m_dynamicsWorld->addRigidBody(component->GetRigidBody());
}

void PhysicsSystem::RemovePhysicsComponent(PhysicsComponent *component) {
  auto it = std::find(m_physicsComponents.begin(), m_physicsComponents.end(),
                      component);
  if (it != m_physicsComponents.end()) {
    m_physicsComponents.erase(it);

    if (m_dynamicsWorld != nullptr && component != nullptr) {
      btRigidBody *body = component->GetRigidBody();
      if (body != nullptr) {
        m_dynamicsWorld->removeRigidBody(body);
      }
    }
  }
}
