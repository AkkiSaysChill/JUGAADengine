#pragma once

#include "engine/BulletDebugDrawer.h"
#include "raylib.h"
#include <btBulletDynamicsCommon.h>
#include <memory>
#include <vector>

class PhysicsComponent; // Forward declaration

class PhysicsSystem {
public:
    static constexpr Vector3 kDefaultGravity = {0.0f, -10.0f, 0.0f};

    PhysicsSystem();
    ~PhysicsSystem();

    void setG(float newG);
    float GetGravity() const { return g; }
    void SetGravity(const Vector3& gravity);
    Vector3 GetGravityVector() const;
    void ResetGravity();

    void Update(float deltaTime);
    void DrawDebug();
    void AddPhysicsComponent(PhysicsComponent* component);
    void RemovePhysicsComponent(PhysicsComponent* component);

    bool IsWorldInitialized() const { return m_dynamicsWorld != nullptr; }
    bool HasStepped() const { return m_hasStepped; }
    float GetLastStepDeltaTime() const { return m_lastStepDeltaTime; }
    float GetFixedTimeStep() const;

    btDiscreteDynamicsWorld* GetDynamicsWorld() { return m_dynamicsWorld.get(); }
    const btDiscreteDynamicsWorld* GetDynamicsWorld() const { return m_dynamicsWorld.get(); }
    BulletDebugDrawer& GetDebugDrawer() { return m_debugDrawer; }
    const BulletDebugDrawer& GetDebugDrawer() const { return m_debugDrawer; }
    const std::vector<PhysicsComponent*>& GetPhysicsComponents() const { return m_physicsComponents; }

private:
    float g;
    bool m_hasStepped = false;
    float m_lastStepDeltaTime = 0.0f;

    std::unique_ptr<btDefaultCollisionConfiguration> m_collisionConfiguration;
    std::unique_ptr<btCollisionDispatcher> m_dispatcher;
    std::unique_ptr<btBroadphaseInterface> m_overlappingPairCache;
    std::unique_ptr<btSequentialImpulseConstraintSolver> m_solver;
    std::unique_ptr<btDiscreteDynamicsWorld> m_dynamicsWorld;

    BulletDebugDrawer m_debugDrawer;
    std::vector<PhysicsComponent*> m_physicsComponents;
};
