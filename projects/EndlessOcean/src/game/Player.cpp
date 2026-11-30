#include "game/Player.h"
#include "raymath.h"
#include "rlgl.h"
#include <cmath>

void Player::Initialize(Engine *engine, Vector3 spawnPos) {
  m_engine = engine;
  auto &gameObjectManager = m_engine->GetGameObjectManager();
  auto &assetLoader = m_engine->GetAssetLoader();
  Shader shadowShader = m_engine->GetRenderer().GetShadowShader();

  m_engine->GetPhysicsSystem().setG(25.0f);

  m_gameObject = std::make_shared<GameObject>();
  m_gameObject->name = "PLAYER";
  m_gameObject->position = spawnPos;

  btCollisionShape *pShape = new btCapsuleShape(0.5f, 1.0f);
  auto phys = m_gameObject->AddComponent<PhysicsComponent>(
      &m_engine->GetPhysicsSystem(), pShape, PhysicsShapeType::CAPSULE, 70.0f,
      m_gameObject->position, QuaternionIdentity());

  m_playerBody = phys->GetRigidBody();
  m_playerBody->setAngularFactor(btVector3(0.0f, 0.0f, 0.0f));
  m_playerBody->setActivationState(DISABLE_DEACTIVATION);
  m_playerBody->setFriction(0.0f);

  m_flashlightComp =
      m_gameObject->AddComponent<LightComponent>(LightPreset::FLASHLIGHT);
  m_flashlightComp->lights[0].radius = 55.0f;
  m_flashlightComp->lights[0].intensity = 3.2f;
  m_flashlightComp->lights[0].enabled = m_flashlightOn;

  gameObjectManager.AddGameObject(m_gameObject);

  auto flData = assetLoader.getAssetData("flash_light.glb");
  if (!flData.empty()) {
    m_flashlightModel = assetLoader.LoadModelFromAssetData(flData, ".glb");
    for (int i = 0; i < m_flashlightModel.materialCount; ++i) {
      m_flashlightModel.materials[i].shader = shadowShader;
    }
    m_flashlightModelLoaded = true;
  }

  Camera &camera = m_engine->GetCamera();
  camera.up = {0.0f, 1.0f, 0.0f};
  camera.fovy = 65.0f;
  camera.projection = CAMERA_PERSPECTIVE;

  DisableCursor();
}

void Player::Update(float deltaTime, bool inputLocked, bool flashlightEquipped,
                    Vector3 platformVel) {
  if (!m_engine || !m_playerBody)
    return;

  Camera &camera = m_engine->GetCamera();

  if (!inputLocked && flashlightEquipped && IsKeyPressed(KEY_F)) {
    m_flashlightOn = !m_flashlightOn;
  }

  if (!inputLocked) {
    Vector2 mouseDelta = GetMouseDelta();
    m_cameraYaw -= mouseDelta.x * mouseSensitivity;
    m_cameraPitch -= mouseDelta.y * mouseSensitivity;
    m_cameraPitch = Clamp(m_cameraPitch, -1.5f, 1.5f);
  }

  Vector3 forward = {cosf(m_cameraPitch) * sinf(m_cameraYaw),
                     sinf(m_cameraPitch),
                     cosf(m_cameraPitch) * cosf(m_cameraYaw)};
  Vector3 walkDir = Vector3Normalize({forward.x, 0.0f, forward.z});
  Vector3 rightDir = {-walkDir.z, 0.0f, walkDir.x};

  Vector3 moveDir = {0.0f, 0.0f, 0.0f};
  if (!inputLocked) {
    m_isCrouching = IsKeyDown(KEY_LEFT_CONTROL);
    bool isSprinting = IsKeyDown(KEY_LEFT_SHIFT) && !m_isCrouching;
    float speed =
        m_isCrouching ? crouchSpeed : (isSprinting ? sprintSpeed : walkSpeed);

    if (IsKeyDown(KEY_W))
      moveDir = Vector3Add(moveDir, walkDir);
    if (IsKeyDown(KEY_S))
      moveDir = Vector3Subtract(moveDir, walkDir);
    if (IsKeyDown(KEY_D))
      moveDir = Vector3Add(moveDir, rightDir);
    if (IsKeyDown(KEY_A))
      moveDir = Vector3Subtract(moveDir, rightDir);

    if (Vector3Length(moveDir) > 0.001f) {
      moveDir = Vector3Scale(Vector3Normalize(moveDir), speed);
      m_bobTimer += deltaTime * (isSprinting ? 11.0f : 7.5f);
    }
  }

  btVector3 vel = m_playerBody->getLinearVelocity();
  float velY = vel.y();
  if (!inputLocked && IsKeyPressed(KEY_SPACE) && fabsf(velY) < 0.15f) {
    velY = jumpForce;
  }

  m_playerBody->activate(true);
  m_playerBody->setFriction(0.0f);
  m_playerBody->setLinearVelocity(
      btVector3(moveDir.x + platformVel.x, velY, moveDir.z + platformVel.z));

  btTransform trans = m_playerBody->getWorldTransform();
  Vector3 bodyPos = {(float)trans.getOrigin().x(), (float)trans.getOrigin().y(),
                     (float)trans.getOrigin().z()};
  m_gameObject->position = bodyPos;

  float eyeHeight = m_isCrouching ? crouchEyeHeight : standEyeHeight;
  camera.position = {bodyPos.x, bodyPos.y + eyeHeight, bodyPos.z};
  camera.target = Vector3Add(camera.position, forward);

  if (m_flashlightComp && !m_flashlightComp->lights.empty()) {
    auto &fl = m_flashlightComp->lights[0];
    fl.enabled = m_flashlightOn && flashlightEquipped && !inputLocked;
    fl.localOffset = {0.0f, eyeHeight - 0.15f, 0.0f};
    fl.localDirection = forward;
  }
}

void Player::Draw3D(const ItemDef *equippedItem) {
  if (!m_engine || !equippedItem || !equippedItem->modelLoaded ||
      equippedItem->isFallbackMesh) {
    return;
  }

  Camera &cam = m_engine->GetCamera();
  Vector3 forward = GetForward();
  Vector3 right = Vector3Normalize(Vector3CrossProduct(forward, cam.up));
  Vector3 up = Vector3Normalize(Vector3CrossProduct(right, forward));

  float bobX = cosf(m_bobTimer * 0.5f) * 0.015f;
  float bobY = sinf(m_bobTimer) * 0.02f;

  Vector3 handPos = cam.position;
  handPos = Vector3Add(handPos, Vector3Scale(right, 0.34f + bobX));
  handPos = Vector3Add(handPos, Vector3Scale(up, -0.25f + bobY));
  handPos = Vector3Add(handPos, Vector3Scale(forward, 0.55f));

  Matrix camBasis = {right.x,    up.x, -forward.x, 0.0f, right.y,    up.y,
                     -forward.y, 0.0f, right.z,    up.z, -forward.z, 0.0f,
                     0.0f,       0.0f, 0.0f,       1.0f};

  Model viewModel = equippedItem->model;
  float viewScale = 0.18f;

  if (equippedItem->id == "flashlight") {
    viewModel.transform =
        MatrixMultiply(MatrixRotateX(-90.0f * DEG2RAD), camBasis);
    viewScale = 0.15f;
  } else if (equippedItem->id == "axe") {
    Matrix axeRot = MatrixMultiply(MatrixRotateY(90.0f * DEG2RAD),
                                   MatrixRotateZ(-25.0f * DEG2RAD));
    viewModel.transform = MatrixMultiply(axeRot, camBasis);
    viewScale = 0.24f;
  } else if (equippedItem->id == "fishing_rod") {
    Matrix rodRot = MatrixMultiply(MatrixRotateX(35.0f * DEG2RAD),
                                   MatrixRotateY(15.0f * DEG2RAD));
    viewModel.transform = MatrixMultiply(rodRot, camBasis);
    viewScale = 0.22f;
  } else {
    viewModel.transform = camBasis;
    viewScale = 0.18f;
  }

  DrawModel(viewModel, handPos, viewScale, WHITE);
}

void Player::DrawHUD() {}

void Player::Shutdown() {
  if (m_flashlightModelLoaded) {
    UnloadModel(m_flashlightModel);
    m_flashlightModelLoaded = false;
  }
}

Vector3 Player::GetPosition() const {
  if (!m_playerBody)
    return Vector3Zero();
  btTransform trans = m_playerBody->getWorldTransform();
  return {(float)trans.getOrigin().x(), (float)trans.getOrigin().y(),
          (float)trans.getOrigin().z()};
}

Vector3 Player::GetForward() const {
  return {cosf(m_cameraPitch) * sinf(m_cameraYaw), sinf(m_cameraPitch),
          cosf(m_cameraPitch) * cosf(m_cameraYaw)};
}
