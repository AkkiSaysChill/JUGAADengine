#pragma once
#include "engine/Engine.h"
#include "engine/GameObject.h"
#include "engine/LightComponent.h"
#include "engine/PhysicsComponent.h"
#include "engine/PhysicsSystem.h"
#include "game/ItemDatabase.h"
#include "raylib.h"
#include <memory>

class Player {
public:
  Player() = default;

  void Initialize(Engine *engine, Vector3 spawnPos);
  void Update(float deltaTime, bool inputLocked = false,
              bool flashlightEquipped = true,
              Vector3 platformVel = {0.0f, 0.0f, 0.0f});
  void Draw3D(const ItemDef *equippedItem = nullptr);
  void DrawHUD();
  void Shutdown();

  Vector3 GetPosition() const;
  Vector3 GetForward() const;
  btRigidBody *GetRigidBody() const { return m_playerBody; }

  bool IsFlashlightOn() const { return m_flashlightOn; }
  void SetFlashlightOn(bool on) { m_flashlightOn = on; }

  float walkSpeed = 10.0f;
  float sprintSpeed = 16.0f;
  float crouchSpeed = 5.0f;
  float jumpForce = 11.0f;
  float mouseSensitivity = 0.002f;
  float standEyeHeight = 0.6f;
  float crouchEyeHeight = 0.0f;

private:
  Engine *m_engine = nullptr;
  std::shared_ptr<GameObject> m_gameObject = nullptr;
  btRigidBody *m_playerBody = nullptr;
  std::shared_ptr<LightComponent> m_flashlightComp = nullptr;

  Model m_flashlightModel = {0};
  bool m_flashlightModelLoaded = false;
  bool m_flashlightOn = true;

  float m_cameraYaw = 0.0f;
  float m_cameraPitch = 0.0f;
  bool m_isCrouching = false;
  float m_bobTimer = 0.0f;
};
