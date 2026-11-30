#include "game/EndlessOceanScene.h"
#include "engine/DrawableComponent.h"
#include "engine/Engine.h"
#include "engine/GameObject.h"
#include "engine/LightComponent.h"
#include "engine/PhysicsComponent.h"
#include "game/ItemDatabase.h"
#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace {
constexpr int TREE_CHOP_HITS_REQUIRED = 3;
constexpr int TREE_WOOD_YIELD = 2;
constexpr float SHIP_REPAIR_RANGE = 32.0f;
} // namespace

void EndlessOceanScene::SyncIslandLoot() {
  m_worldPickups.clear();
  int missingDefs = 0;
  for (const auto &loot : m_island.GetLootSpawns()) {
    if (!ItemDatabase::GetInstance().GetItem(loot.itemId)) {
      missingDefs++;
    }
    m_worldPickups.push_back({loot.itemId, loot.position, 1.8f, false});
  }
  TraceLog(LOG_INFO,
           "[EndlessOceanScene] Synced %d pickups (missing item defs: %d)",
           (int)m_worldPickups.size(), missingDefs);
}

EndlessOceanScene::EndlessOceanScene()
    : m_engine(nullptr), m_modelLoaded(false) {}

EndlessOceanScene::~EndlessOceanScene() { Shutdown(); }

void EndlessOceanScene::Initialize(Engine *engine) {
  Scene3D::Initialize(engine);
  m_engine = engine;

  auto &renderer = m_engine->GetRenderer();
  renderer.VolumetricCloudsActive = true;

  renderer.Fog.nearPlane = 0.1f;
  renderer.Fog.farPlane = 3000.0f;
  renderer.Fog.baseHeight = -10.0f;

  auto &gameObjectManager = m_engine->GetGameObjectManager();
  Shader shadowShader = renderer.GetShadowShader();

  auto &dayNight = m_engine->GetDayNightCycle();
  dayNight.SetTime(20.5f);
  dayNight.SetTimeScale(0.00f);

  auto &weatherSys = m_engine->GetWeatherSystem();
  weatherSys.SetWeather(WeatherPreset::STORMY_RAIN, 0.0f);
  weatherSys.SetAutoWeatherEnabled(false);

  auto &assetLoader = m_engine->GetAssetLoader();
  assetLoader.loadPackedFile("shaders.bin");
  assetLoader.loadPackedFile("boat.bin");
  assetLoader.loadPackedFile("items.bin");

  ItemDatabase::GetInstance().LoadFromAssetLoader(assetLoader, shadowShader);

  m_inventory.AddItem("flashlight", 1);
  m_inventory.SelectQuickSlot(0);

  auto boatData = assetLoader.getAssetData("boat.glb");
  if (!boatData.empty()) {
    m_boatModel = assetLoader.LoadModelFromAssetData(boatData, ".glb");
    for (int i = 0; i < m_boatModel.materialCount; ++i) {
      m_boatModel.materials[i].shader = shadowShader;
    }
    m_boatLoaded = true;

    m_boatObject = std::make_shared<GameObject>();
    m_boatObject->name = "PLAYER_BOAT";
    m_boatObject->position = {0.0f, m_boatBaseY, 0.0f};
    m_boatObject->scale = {0.15f, 0.15f, 0.15f};
    m_boatObject->AddComponent<DrawableComponent>(m_boatModel);

    auto boatLights = m_boatObject->AddComponent<LightComponent>();
    boatLights->AddLight(LightPreset::LANTERN, Vector3{16.6f, 13.0f, -3.8f});
    boatLights->AddLight(LightPreset::LANTERN, Vector3{16.6f, 13.0f, 3.6f});

    m_boatTriMesh = new btTriangleMesh();
    for (int m = 0; m < m_boatModel.meshCount; ++m) {
      Mesh &mesh = m_boatModel.meshes[m];
      float *verts = mesh.vertices;
      if (!verts)
        continue;

      if (mesh.indices) {
        for (int t = 0; t < mesh.triangleCount; ++t) {
          unsigned short i0 = mesh.indices[t * 3 + 0];
          unsigned short i1 = mesh.indices[t * 3 + 1];
          unsigned short i2 = mesh.indices[t * 3 + 2];
          btVector3 v0(verts[i0 * 3], verts[i0 * 3 + 1], verts[i0 * 3 + 2]);
          btVector3 v1(verts[i1 * 3], verts[i1 * 3 + 1], verts[i1 * 3 + 2]);
          btVector3 v2(verts[i2 * 3], verts[i2 * 3 + 1], verts[i2 * 3 + 2]);
          m_boatTriMesh->addTriangle(v0, v1, v2);
        }
      } else {
        for (int t = 0; t < mesh.triangleCount; ++t) {
          int b = t * 9;
          btVector3 v0(verts[b + 0], verts[b + 1], verts[b + 2]);
          btVector3 v1(verts[b + 3], verts[b + 4], verts[b + 5]);
          btVector3 v2(verts[b + 6], verts[b + 7], verts[b + 8]);
          m_boatTriMesh->addTriangle(v0, v1, v2);
        }
      }
    }

    btBvhTriangleMeshShape *boatShape =
        new btBvhTriangleMeshShape(m_boatTriMesh, true);
    boatShape->setLocalScaling(btVector3(
        m_boatObject->scale.x, m_boatObject->scale.y, m_boatObject->scale.z));

    m_boatObject->AddComponent<PhysicsComponent>(
        &m_engine->GetPhysicsSystem(), boatShape, PhysicsShapeType::MESH, 0.0f,
        m_boatObject->position, QuaternionIdentity());

    gameObjectManager.AddGameObject(m_boatObject);
  }

  assetLoader.loadPackedFile("env.bin");

  m_islandIndex = 0;
  m_rodUnlockedInProgression = false;
  m_island.Initialize(m_engine);
  m_island.Generate({-940.0f, 0.0f, 0.0f}, m_islandSeed, m_islandRadius,
                    m_islandMaxHeight, m_islandTreeCount, m_islandIndex,
                    &m_rodUnlockedInProgression, -1);
  m_treeChopHits.assign(m_island.GetTrees().size(), 0);
  SyncIslandLoot();

  m_ocean.Initialize(m_engine, 1200.0f, 120);
  m_player.Initialize(m_engine, {2.0f, m_boatBaseY + 7.5f, 2.0f});
}

ShipCondition EndlessOceanScene::GetShipCondition() const {
  if (m_shipHealth <= 0.0f)
    return ShipCondition::DESTROYED;
  if (m_shipHealth < 200.0f)
    return ShipCondition::CRITICAL;
  if (m_shipHealth < 350.0f)
    return ShipCondition::DAMAGED;
  return ShipCondition::HEALTHY;
}

void EndlessOceanScene::Update(float deltaTime) {
  float safeDt = std::max(deltaTime, 0.0001f);
  if (m_chopFeedbackTimer > 0.0f) {
    m_chopFeedbackTimer = std::max(0.0f, m_chopFeedbackTimer - deltaTime);
  }

  auto &weatherSys = m_engine->GetWeatherSystem();
  if (IsKeyPressed(KEY_L)) {
    weatherSys.CycleNextWeather(4.0f);
    weatherSys.ResetStateTimer();
  }
  if (IsKeyPressed(KEY_K)) {
    int prev =
        ((int)weatherSys.GetCurrentPreset() + (int)WeatherPreset::COUNT - 1) %
        (int)WeatherPreset::COUNT;
    weatherSys.SetWeather((WeatherPreset)prev, 4.0f);
    weatherSys.ResetStateTimer();
  }

  Camera &cam = m_engine->GetCamera();
  weatherSys.Update(deltaTime, cam.position, Vector3Zero());

  auto &dayNight = m_engine->GetDayNightCycle();
  dayNight.Update(deltaTime);

  if (IsKeyDown(KEY_P))
    dayNight.SetTime(dayNight.GetTime() + 1.5f * deltaTime);
  if (IsKeyDown(KEY_O))
    dayNight.SetTime(dayNight.GetTime() - 1.5f * deltaTime);

  if (IsKeyPressed(KEY_M)) {
    m_shipHealth = Clamp(m_shipHealth + 50.0f, 0.0f, m_shipMaxHealth);
    if (m_shipHealth > 0.0f) {
      m_gameOver = false;
      m_sinkOffset = 0.0f;
    }
  }
  if (IsKeyPressed(KEY_N)) {
    m_shipHealth = Clamp(m_shipHealth - 50.0f, 0.0f, m_shipMaxHealth);
  }

  ShipCondition shipCond = GetShipCondition();
  float speedMult = 1.0f;
  if (shipCond == ShipCondition::DAMAGED) {
    speedMult = 0.45f;
  } else if (shipCond == ShipCondition::CRITICAL) {
    speedMult = 0.0f;
  } else if (shipCond == ShipCondition::DESTROYED) {
    speedMult = 0.0f;
    m_gameOver = true;
    m_sinkOffset = fminf(m_sinkOffset + 2.2f * deltaTime, 18.0f);
  }

  Shader shadowShader = m_engine->GetRenderer().GetShadowShader();
  Shader skyShader = m_engine->GetRenderer().GetSkyShader();

  dayNight.ApplyToShaders(shadowShader, skyShader);

  const auto &weatherProf = weatherSys.GetActiveProfile();
  Vector4 dimmedSun = Vector4Scale(dayNight.GetCurrentLighting().lightColor,
                                   weatherProf.sunDimFactor);
  int lightColLoc = GetShaderLocation(shadowShader, "lightColor");
  if (lightColLoc != -1) {
    SetShaderValue(shadowShader, lightColLoc, &dimmedSun, SHADER_UNIFORM_VEC4);
  }

  if (skyShader.id > 0) {
    int covLoc = GetShaderLocation(skyShader, "u_cloudCover");
    if (covLoc != -1)
      SetShaderValue(skyShader, covLoc, &weatherProf.cloudCover,
                     SHADER_UNIFORM_FLOAT);

    int falLoc = GetShaderLocation(skyShader, "u_cloudFalloff");
    if (falLoc != -1)
      SetShaderValue(skyShader, falLoc, &weatherProf.cloudFalloff,
                     SHADER_UNIFORM_FLOAT);

    int fogLoc = GetShaderLocation(skyShader, "u_fogDensity");
    if (fogLoc != -1)
      SetShaderValue(skyShader, fogLoc, &weatherProf.fogDensity,
                     SHADER_UNIFORM_FLOAT);

    int horLoc = GetShaderLocation(skyShader, "u_horizonColor");
    if (horLoc != -1) {
      Vector3 blendedHor =
          Vector3Multiply(dayNight.GetCurrentLighting().equatorColor,
                          weatherProf.horizonHazeTint);
      SetShaderValue(skyShader, horLoc, &blendedHor, SHADER_UNIFORM_VEC3);
    }
  }

  auto &fog = m_engine->GetRenderer().Fog;
  fog.nearPlane = 0.1f;
  fog.farPlane = 15000.0f;
  fog.color = Vector3Multiply(dayNight.GetCurrentLighting().equatorColor,
                              weatherProf.horizonHazeTint);
  fog.density = 10.0f;
  fog.baseHeight = -10.0f;
  fog.maxHeight = 140.0f;
  fog.startDist = 1.2f;

  // Debug [T]: Cycle island profile (0=Wilderness, 1=Settlement,
  // 2=SpecialIsland)
  if (IsKeyPressed(KEY_T) && m_boatObject) {
    m_debugProfileCycle = (m_debugProfileCycle + 1) % 3;
    m_islandSeed += 13;
    Vector3 fwd = Vector3RotateByQuaternion(
        {-1.0f, 0.0f, 0.0f}, QuaternionFromEuler(0.0f, m_shipYaw, 0.0f));
    Vector3 testCenter = Vector3Add(m_boatObject->position,
                                    Vector3Scale(fwd, m_islandRadius + 60.0f));
    testCenter.y = 0.0f;

    m_island.Generate(testCenter, m_islandSeed, m_islandRadius,
                      m_islandMaxHeight, m_islandTreeCount, m_islandIndex,
                      &m_rodUnlockedInProgression, m_debugProfileCycle);
    m_treeChopHits.assign(m_island.GetTrees().size(), 0);
    SyncIslandLoot();
    m_voyageState = VoyageState::SAILING;
  }

  // ── SHIP MOVEMENT BEFORE PHYSICS STEP (PREVENTS DECK JITTER) ──
  Vector3 shipCarryVel = {0.0f, 0.0f, 0.0f};
  if (m_boatObject && m_island.IsGenerated()) {
    auto moveAndRotateBoat = [&](Vector3 deltaPos, float deltaYaw) {
      Vector3 oldBoatPos = m_boatObject->position;
      m_shipYaw += deltaYaw;
      m_boatObject->position.x += deltaPos.x;
      m_boatObject->position.z += deltaPos.z;

      if (btRigidBody *pBody = m_player.GetRigidBody()) {
        btTransform pTr = pBody->getWorldTransform();
        Vector3 pPos = {(float)pTr.getOrigin().x(), (float)pTr.getOrigin().y(),
                        (float)pTr.getOrigin().z()};

        Vector3 rel = Vector3Subtract(pPos, oldBoatPos);
        Vector3 localRel = Vector3RotateByQuaternion(
            rel, QuaternionInvert(
                     QuaternionFromEuler(0.0f, m_shipYaw - deltaYaw, 0.0f)));

        bool isOnShip = (fabsf(localRel.x) < 22.0f) &&
                        (fabsf(localRel.z) < 9.0f) &&
                        (localRel.y > 2.0f && localRel.y < 20.0f);

        if (isOnShip) {
          // Rotate relative offset for ship yaw without double-adding linear
          // translation
          Vector3 rotatedRel =
              Vector3RotateByAxisAngle(rel, {0.0f, 1.0f, 0.0f}, deltaYaw);
          Vector3 yawDelta = Vector3Subtract(rotatedRel, rel);

          shipCarryVel = {(deltaPos.x + yawDelta.x) / safeDt, 0.0f,
                          (deltaPos.z + yawDelta.z) / safeDt};
        }
      }
    };
    if (m_voyageState == VoyageState::SAILING) {
      Vector3 target = m_island.GetShipStopPos();
      Vector3 toTarget = Vector3Subtract(target, m_boatObject->position);
      toTarget.y = 0.0f;
      float dist = Vector3Length(toTarget);

      if (dist > 2.0f) {
        if (speedMult > 0.0f) {
          float desiredYaw = atan2f(toTarget.z, -toTarget.x);
          float yawDiff = desiredYaw - m_shipYaw;
          while (yawDiff > PI)
            yawDiff -= 2.0f * PI;
          while (yawDiff < -PI)
            yawDiff += 2.0f * PI;

          float turnStep = Clamp(yawDiff, -0.45f * speedMult * deltaTime,
                                 0.45f * speedMult * deltaTime);

          Vector3 fwd = Vector3RotateByQuaternion(
              {-1.0f, 0.0f, 0.0f},
              QuaternionFromEuler(0.0f, m_shipYaw + turnStep, 0.0f));
          float step = fminf(m_shipSpeed * speedMult * deltaTime, dist);
          moveAndRotateBoat(Vector3Scale(fwd, step), turnStep);
        }
      } else {
        m_voyageState = VoyageState::EXPLORING;
        m_scoutTimer = 1020.0f;
      }
    } else if (m_voyageState == VoyageState::EXPLORING) {
      m_scoutTimer -= deltaTime;

      if (m_scoutTimer <= 0.0f || IsKeyPressed(KEY_G)) {
        m_voyageState = VoyageState::DEPARTING;
        m_departTargetYaw = m_shipYaw + 105.0f * DEG2RAD;
      }
    } else if (m_voyageState == VoyageState::DEPARTING) {
      if (speedMult > 0.0f) {
        float yawDiff = m_departTargetYaw - m_shipYaw;
        float turnStep = Clamp(yawDiff, -0.32f * speedMult * deltaTime,
                               0.32f * speedMult * deltaTime);

        Vector3 fwd = Vector3RotateByQuaternion(
            {-1.0f, 0.0f, 0.0f},
            QuaternionFromEuler(0.0f, m_shipYaw + turnStep, 0.0f));
        moveAndRotateBoat(
            Vector3Scale(fwd, m_shipSpeed * 0.85f * speedMult * deltaTime),
            turnStep);
      }

      float distFromOld = Vector3Distance(
          {m_boatObject->position.x, 0.0f, m_boatObject->position.z},
          {m_island.GetCenter().x, 0.0f, m_island.GetCenter().z});

      float shrinkStart = m_islandRadius + 40.0f;
      float shrinkEnd = m_islandRadius + 220.0f;
      float fadeT = Clamp(
          (distFromOld - shrinkStart) / (shrinkEnd - shrinkStart), 0.0f, 1.0f);
      m_island.SetVisualScale(1.0f - fadeT);

      if (distFromOld > shrinkEnd) {
        m_islandSeed += 77;
        m_islandIndex++;
        srand(m_islandSeed);

        float randDist = 750.0f + ((float)rand() / (float)RAND_MAX) * 300.0f;
        float randAngle = ((float)rand() / (float)RAND_MAX) * 2.0f * PI;

        Vector3 nextIslandPos = {
            m_boatObject->position.x + cosf(randAngle) * randDist, 0.0f,
            m_boatObject->position.z + sinf(randAngle) * randDist};

        m_island.Generate(nextIslandPos, m_islandSeed, m_islandRadius,
                          m_islandMaxHeight, m_islandTreeCount, m_islandIndex,
                          &m_rodUnlockedInProgression, -1);
        m_treeChopHits.assign(m_island.GetTrees().size(), 0);
        SyncIslandLoot();
        m_voyageState = VoyageState::SAILING;
      }
    }

    float waveTime = (float)GetTime();
    float turbScale = (m_voyageState == VoyageState::EXPLORING) ? 0.45f : 1.0f;

    float waveHeave =
        (sinf(waveTime * 1.4f) * 0.28f + cosf(waveTime * 0.85f) * 0.14f) *
        turbScale;
    float wavePitch = sinf(waveTime * 1.15f + 0.5f) * 0.030f * turbScale;
    float waveRoll = cosf(waveTime * 0.95f) * 0.045f * turbScale;

    float sinkRoll = Clamp(m_sinkOffset * 0.035f, 0.0f, 0.45f);
    float sinkPitch = Clamp(m_sinkOffset * 0.02f, 0.0f, 0.25f);

    m_boatObject->position.y = m_boatBaseY + waveHeave - m_sinkOffset;
    m_boatObject->rotation = QuaternionFromEuler(
        wavePitch + sinkPitch, m_shipYaw, waveRoll + sinkRoll);

    if (auto phys = m_boatObject->GetComponent<PhysicsComponent>()) {
      btRigidBody *rb = phys->GetRigidBody();
      btTransform tr;
      tr.setIdentity();
      tr.setOrigin(btVector3(m_boatObject->position.x, m_boatObject->position.y,
                             m_boatObject->position.z));
      Quaternion q = m_boatObject->rotation;
      tr.setRotation(btQuaternion(q.x, q.y, q.z, q.w));
      rb->setWorldTransform(tr);
      if (rb->getMotionState())
        rb->getMotionState()->setWorldTransform(tr);
    }
  }

  if (IsKeyPressed(KEY_ONE))
    m_inventory.SelectQuickSlot(0);
  if (IsKeyPressed(KEY_TWO))
    m_inventory.SelectQuickSlot(1);
  if (IsKeyPressed(KEY_THREE))
    m_inventory.SelectQuickSlot(2);
  if (IsKeyPressed(KEY_FOUR))
    m_inventory.SelectQuickSlot(3);

  if (IsKeyPressed(KEY_B)) {
    m_inventory.SetBackpackEquipped(!m_inventory.HasBackpackEquipped());
  }

  if (IsKeyPressed(KEY_I)) {
    m_inventoryOpen = !m_inventoryOpen;
    if (m_inventoryOpen) {
      m_craftingOpen = false;
      EnableCursor();
    } else if (!m_craftingOpen) {
      DisableCursor();
    }
  }

  bool anyOverlayOpen = m_inventoryOpen || m_craftingOpen;

  m_player.Update(deltaTime, anyOverlayOpen,
                  m_inventory.IsItemEquipped("flashlight"), shipCarryVel);
  m_engine->GetPhysicsSystem().Update(deltaTime);

  Vector3 lightDir = m_engine->GetDayNightCycle().GetCurrentLighting().lightDir;
  m_ocean.Update(deltaTime, m_engine->GetCamera(), lightDir);

  // ── TIGHT CROSSHAIR RAYCAST: PICKUPS & AXE TREE GATHERING ────
  m_hoveredPickupIdx = -1;
  m_hoveredTreeIdx = -1;

  if (!anyOverlayOpen) {
    Vector3 rayOrigin = cam.position;
    Vector3 rayDir = Vector3Normalize(m_player.GetForward());
    float bestScore = 9999.0f;

    for (int i = 0; i < (int)m_worldPickups.size(); ++i) {
      if (m_worldPickups[i].collected)
        continue;

      Vector3 target = {m_worldPickups[i].position.x,
                        m_worldPickups[i].position.y + 0.15f,
                        m_worldPickups[i].position.z};
      Vector3 toTarget = Vector3Subtract(target, rayOrigin);
      float along = Vector3DotProduct(toTarget, rayDir);
      if (along < 0.4f || along > 4.8f)
        continue;

      Vector3 closestPt = Vector3Add(rayOrigin, Vector3Scale(rayDir, along));
      float perpDist = Vector3Distance(target, closestPt);
      if (perpDist <= 0.55f) {
        float score = along + perpDist * 3.0f;
        if (score < bestScore) {
          bestScore = score;
          m_hoveredPickupIdx = i;
          m_hoveredTreeIdx = -1;
        }
      }
    }

    if (m_hoveredPickupIdx == -1 && m_island.IsGenerated()) {
      const auto &trees = m_island.GetTrees();
      float bestTreeScore = 9999.0f;
      for (size_t i = 0; i < trees.size(); ++i) {
        if (trees[i].harvested)
          continue;

        Vector3 trunkBase = trees[i].position;
        Vector3 toTrunk = Vector3Subtract(trunkBase, rayOrigin);
        toTrunk.y = 0.0f;
        Vector3 flatDir = Vector3Normalize({rayDir.x, 0.0f, rayDir.z});
        float along = Vector3DotProduct(toTrunk, flatDir);
        if (along < 0.5f || along > 4.5f)
          continue;

        float hitY = rayOrigin.y + rayDir.y * along;
        if (hitY < trunkBase.y - 0.5f || hitY > trunkBase.y + 4.5f)
          continue;

        Vector2 p2 = {trunkBase.x, trunkBase.z};
        Vector2 c2 = {rayOrigin.x + flatDir.x * along,
                      rayOrigin.z + flatDir.z * along};
        float perpDist = Vector2Distance(p2, c2);
        if (perpDist <= 0.75f && along < bestTreeScore) {
          bestTreeScore = along;
          m_hoveredTreeIdx = (int)i;
        }
      }
    }

    if (IsKeyPressed(KEY_E)) {
      if (m_hoveredPickupIdx != -1) {
        auto &pickup = m_worldPickups[m_hoveredPickupIdx];
        int added = 0;
        if (m_inventory.AddItem(pickup.itemId, 1, &added) && added > 0) {
          pickup.collected = true;
        } else {
          m_inventory.SetStatus("Inventory full — pickup left in world.");
        }
      } else if (m_hoveredTreeIdx != -1) {
        if (!m_inventory.IsItemEquipped("axe")) {
          m_inventory.SetStatus("Equip Axe [1-4] to chop trees.");
        } else {
          if (m_treeChopHits.size() != m_island.GetTrees().size()) {
            m_treeChopHits.assign(m_island.GetTrees().size(), 0);
          }
          m_treeChopHits[m_hoveredTreeIdx]++;
          m_chopFeedbackTimer = 0.25f;

          if (m_treeChopHits[m_hoveredTreeIdx] >= TREE_CHOP_HITS_REQUIRED) {
            m_island.HarvestTreeAndSpawnWood((size_t)m_hoveredTreeIdx,
                                             TREE_WOOD_YIELD);
            SyncIslandLoot();
            m_inventory.SetStatus("Tree harvested — wooden planks spawned.");
          } else {
            m_inventory.SetStatus(TextFormat("Chopping tree (%d/%d)...",
                                             m_treeChopHits[m_hoveredTreeIdx],
                                             TREE_CHOP_HITS_REQUIRED));
          }
        }
      }
    }

    if (m_boatObject && IsKeyPressed(KEY_R)) {
      float distToBoat =
          Vector3Distance(m_player.GetPosition(), m_boatObject->position);
      if (distToBoat <= SHIP_REPAIR_RANGE) {
        if (m_shipHealth < m_shipMaxHealth &&
            m_inventory.CountItem("ship_spare_part") >= 1) {
          const ItemDef *partDef =
              ItemDatabase::GetInstance().GetItem("ship_spare_part");
          int repairAmt = partDef ? partDef->repairAmount : 100;
          if (m_inventory.RemoveItem("ship_spare_part", 1)) {
            m_shipHealth =
                Clamp(m_shipHealth + (float)repairAmt, 0.0f, m_shipMaxHealth);
            if (m_shipHealth > 0.0f) {
              m_gameOver = false;
              m_sinkOffset = 0.0f;
            }
            m_inventory.SetStatus(
                TextFormat("Repaired ship (+%d HP -> %.0f/%.0f).", repairAmt,
                           m_shipHealth, m_shipMaxHealth));
          }
        } else if (m_shipHealth >= m_shipMaxHealth) {
          m_inventory.SetStatus("Ship hull is already full (500 HP).");
        } else {
          m_inventory.SetStatus("Requires 1 Ship Spare Part to repair.");
        }
      }
    }

    if (IsKeyPressed(KEY_H) && m_inventory.CountItem("bandage") >= 1) {
      const ItemDef *bDef = ItemDatabase::GetInstance().GetItem("bandage");
      int healAmt = bDef ? bDef->healAmount : 35;
      if (m_inventory.RemoveItem("bandage", 1)) {
        m_inventory.SetStatus(
            TextFormat("Used First-Aid Bandage (+%d HP).", healAmt));
      }
    }
  }

  m_canBoardShip = false;
  if (m_boatObject && !anyOverlayOpen && !m_gameOver) {
    Vector3 pPos = m_player.GetPosition();
    float distToShip =
        Vector3Distance({pPos.x, 0.0f, pPos.z}, {m_boatObject->position.x, 0.0f,
                                                 m_boatObject->position.z});

    if (distToShip < 28.0f && pPos.y < m_boatObject->position.y + 5.0f) {
      m_canBoardShip = true;

      if (IsKeyPressed(KEY_F)) {
        if (btRigidBody *pBody = m_player.GetRigidBody()) {
          btTransform tr = pBody->getWorldTransform();
          tr.setOrigin(btVector3(m_boatObject->position.x + 2.0f,
                                 m_boatObject->position.y + 7.5f,
                                 m_boatObject->position.z + 2.0f));
          pBody->setWorldTransform(tr);
          if (pBody->getMotionState())
            pBody->getMotionState()->setWorldTransform(tr);
          pBody->setLinearVelocity(btVector3(0.0f, 0.0f, 0.0f));
        }
      }
    }
  }

  m_nearbyWorkbench.clear();
  if (m_island.IsGenerated()) {
    Vector3 pPos = m_player.GetPosition();
    for (const auto &s : m_island.GetStructures()) {
      if (!s.isWorkbench)
        continue;
      float dx = pPos.x - s.position.x;
      float dz = pPos.z - s.position.z;
      if ((dx * dx + dz * dz) < (6.5f * 6.5f)) {
        m_nearbyWorkbench = s.assetKey;
        break;
      }
    }
  }

  if (IsKeyPressed(KEY_C)) {
    if (!m_craftingOpen && !m_nearbyWorkbench.empty()) {
      m_craftingOpen = true;
      m_inventoryOpen = false;
      EnableCursor();
    } else if (m_craftingOpen) {
      m_craftingOpen = false;
      if (!m_inventoryOpen)
        DisableCursor();
    }
  }
}

bool EndlessOceanScene::CanCraftRecipe(const CraftingRecipe &recipe) const {
  if (m_nearbyWorkbench.empty() || m_nearbyWorkbench != recipe.station)
    return false;

  const auto &db = ItemDatabase::GetInstance();
  for (const auto &ing : recipe.ingredients) {
    if (m_inventory.CountItem(ing.itemId) < ing.count)
      return false;
  }

  const ItemDef *resDef = db.GetItem(recipe.resultId);
  if (!resDef)
    return false;

  if (resDef->unique && m_inventory.HasUniqueItem(recipe.resultId)) {
    bool consumedOwnUnique = false;
    for (const auto &ing : recipe.ingredients) {
      if (ing.itemId == recipe.resultId && ing.count > 0)
        consumedOwnUnique = true;
    }
    if (!consumedOwnUnique)
      return false;
  }

  int maxStack = resDef->unique ? 1 : std::max(1, resDef->stackSize);
  int freeCapacity = 0;
  int activeSlots = m_inventory.GetActiveSlotCount();

  for (int i = 0; i < activeSlots; ++i) {
    const auto &slot = m_inventory.GetSlot(i);
    int consumedFromSlot = 0;
    for (const auto &ing : recipe.ingredients) {
      if (slot.itemId == ing.itemId)
        consumedFromSlot += ing.count;
    }
    int remainingCount = std::max(0, slot.count - consumedFromSlot);
    if (slot.IsEmpty() || remainingCount == 0) {
      freeCapacity += maxStack;
    } else if (!resDef->unique && slot.itemId == recipe.resultId &&
               remainingCount < maxStack) {
      freeCapacity += (maxStack - remainingCount);
    }
  }

  return freeCapacity >= recipe.resultCount;
}

bool EndlessOceanScene::CraftRecipe(const CraftingRecipe &recipe) {
  if (!CanCraftRecipe(recipe))
    return false;

  const auto &db = ItemDatabase::GetInstance();
  const ItemDef *resDef = db.GetItem(recipe.resultId);
  if (!resDef)
    return false;

  for (const auto &ing : recipe.ingredients) {
    if (!m_inventory.RemoveItem(ing.itemId, ing.count))
      return false;
  }

  int added = 0;
  if (!m_inventory.AddItem(recipe.resultId, recipe.resultCount, &added) ||
      added < recipe.resultCount) {
    m_inventory.SetStatus("Crafted output could not fit in inventory.");
    return false;
  }

  m_inventory.SetStatus(
      TextFormat("Crafted %s x%d.", resDef->name.c_str(), added));
  return true;
}

void EndlessOceanScene::DrawInventoryOverlay() {
  if (!m_inventoryOpen)
    return;

  int sw = GetScreenWidth();
  int sh = GetScreenHeight();
  int panelW = 580;
  int panelH = 380;
  int px = sw / 2 - panelW / 2;
  int py = sh / 2 - panelH / 2;

  DrawRectangle(0, 0, sw, sh, Fade(BLACK, 0.55f));
  DrawRectangle(px, py, panelW, panelH, Color{18, 22, 28, 248});
  DrawRectangleLines(px, py, panelW, panelH, SKYBLUE);

  DrawText(TextFormat("INVENTORY (%d / %d Slots)  |  Backpack: %s [B]",
                      m_inventory.GetActiveSlotCount(),
                      InventorySystem::MAX_TOTAL_SLOTS,
                      m_inventory.HasBackpackEquipped() ? "ON" : "OFF"),
           px + 18, py + 14, 18, SKYBLUE);
  DrawText("[I] or [ESC] Close", px + panelW - 165, py + 16, 16, LIGHTGRAY);

  const auto &db = ItemDatabase::GetInstance();
  Vector2 mouse = GetMousePosition();
  bool clicked = IsMouseButtonPressed(MOUSE_LEFT_BUTTON);
  bool rightClicked = IsMouseButtonPressed(MOUSE_RIGHT_BUTTON);

  int activeSlots = m_inventory.GetActiveSlotCount();
  int cols = 4;
  int slotW = 124;
  int slotH = 66;
  int startX = px + 20;
  int startY = py + 48;

  for (int i = 0; i < activeSlots; ++i) {
    int col = i % cols;
    int row = i / cols;
    int sx = startX + col * (slotW + 12);
    int sy = startY + row * (slotH + 10);
    Rectangle rec = {(float)sx, (float)sy, (float)slotW, (float)slotH};

    const auto &slot = m_inventory.GetSlot(i);
    bool isSelected = (i == m_selectedInventorySlot);
    bool isEquipped =
        !slot.IsEmpty() && m_inventory.IsItemEquipped(slot.itemId);
    bool hovered = CheckCollisionPointRec(mouse, rec);

    Color bg = isSelected ? Color{44, 62, 82, 255} : Color{28, 34, 42, 255};
    DrawRectangleRec(rec, bg);
    DrawRectangleLinesEx(rec, isSelected ? 2.0f : 1.0f,
                         isEquipped ? LIME : (hovered ? GOLD : GRAY));

    if (!slot.IsEmpty()) {
      const ItemDef *def = db.GetItem(slot.itemId);
      const char *label = def ? def->name.c_str() : slot.itemId.c_str();
      DrawText(label, sx + 8, sy + 8, 14, RAYWHITE);
      DrawText(TextFormat("x%d/%d", slot.count, slot.maxStack), sx + 8, sy + 28,
               14, GOLD);
      if (isEquipped) {
        DrawText("EQUIPPED", sx + 8, sy + 46, 12, LIME);
      }
    } else {
      DrawText(i < InventorySystem::QUICK_SLOTS ? TextFormat("Quick %d", i + 1)
                                                : "Pack",
               sx + 8, sy + 24, 14, DARKGRAY);
    }

    if (hovered && clicked) {
      if (m_selectedInventorySlot != -1 && m_selectedInventorySlot != i) {
        if (!m_inventory.MergeSlots(m_selectedInventorySlot, i)) {
          m_inventory.MoveSlot(m_selectedInventorySlot, i);
        }
        m_selectedInventorySlot = -1;
      } else {
        m_selectedInventorySlot = (m_selectedInventorySlot == i) ? -1 : i;
      }
    }
    if (hovered && rightClicked && !slot.IsEmpty()) {
      m_selectedInventorySlot = i;
    }
  }

  int actIdx =
      (m_selectedInventorySlot >= 0 && m_selectedInventorySlot < activeSlots)
          ? m_selectedInventorySlot
          : -1;
  int barY = py + panelH - 52;
  Rectangle equipBtn = {(float)(px + 20), (float)barY, 100.0f, 32.0f};
  Rectangle splitBtn = {(float)(px + 130), (float)barY, 100.0f, 32.0f};
  Rectangle dropBtn = {(float)(px + 240), (float)barY, 100.0f, 32.0f};

  auto drawActionBtn = [&](Rectangle b, const char *txt, Color col,
                           auto onClick) {
    bool hov = CheckCollisionPointRec(mouse, b);
    DrawRectangleRec(b, hov ? col : Fade(col, 0.75f));
    DrawRectangleLinesEx(b, 1.0f, RAYWHITE);
    DrawText(txt, (int)(b.x + b.width * 0.5f - MeasureText(txt, 14) * 0.5f),
             (int)(b.y + 9), 14, RAYWHITE);
    if (hov && clicked && actIdx != -1) {
      onClick(actIdx);
    }
  };

  drawActionBtn(equipBtn, "EQUIP", DARKGREEN,
                [&](int idx) { m_inventory.EquipSlot(idx); });
  drawActionBtn(splitBtn, "SPLIT", DARKBLUE,
                [&](int idx) { m_inventory.SplitSlot(idx, 1); });
  drawActionBtn(dropBtn, "DISCARD", MAROON,
                [&](int idx) { m_inventory.DiscardSlot(idx, 1); });

  if (!m_inventory.GetLastStatus().empty()) {
    DrawText(m_inventory.GetLastStatus().c_str(), px + 352, barY + 8, 13, GOLD);
  }

  if (IsKeyPressed(KEY_ESCAPE)) {
    m_inventoryOpen = false;
    m_selectedInventorySlot = -1;
    if (!m_craftingOpen)
      DisableCursor();
  }
}

void EndlessOceanScene::DrawCraftingOverlay() {
  if (!m_craftingOpen)
    return;

  int sw = GetScreenWidth();
  int sh = GetScreenHeight();
  int panelW = 560;
  int panelH = 420;
  int px = sw / 2 - panelW / 2;
  int py = sh / 2 - panelH / 2;

  DrawRectangle(0, 0, sw, sh, Fade(BLACK, 0.55f));
  DrawRectangle(px, py, panelW, panelH, Color{20, 24, 30, 245});
  DrawRectangleLines(px, py, panelW, panelH, GOLD);

  const char *benchTitle = "ISLAND WORKBENCH";
  if (m_nearbyWorkbench == "wb_ship")
    benchTitle = "SHIP REPAIR BENCH";
  else if (m_nearbyWorkbench == "wb_medical")
    benchTitle = "MEDICAL BENCH";
  else if (m_nearbyWorkbench == "wb_tools")
    benchTitle = "TOOLS BENCH";

  DrawText(benchTitle, px + 20, py + 16, 22, GOLD);
  DrawText("[C] or [ESC] Close", px + panelW - 170, py + 20, 16, LIGHTGRAY);

  const auto &recipes = ItemDatabase::GetInstance().GetRecipes();
  const auto &db = ItemDatabase::GetInstance();
  Vector2 mouse = GetMousePosition();
  bool clicked = IsMouseButtonPressed(MOUSE_LEFT_BUTTON);

  int rowY = py + 58;
  for (const auto &recipe : recipes) {
    if (recipe.station != m_nearbyWorkbench)
      continue;

    const ItemDef *resDef = db.GetItem(recipe.resultId);
    if (!resDef)
      continue;

    DrawRectangle(px + 18, rowY, panelW - 36, 56, Color{32, 38, 48, 255});
    DrawText(
        TextFormat("Output: %s x%d", resDef->name.c_str(), recipe.resultCount),
        px + 28, rowY + 6, 17, RAYWHITE);

    std::string reqText = "Ingredients: ";
    std::string missingText = "";
    for (size_t i = 0; i < recipe.ingredients.size(); ++i) {
      const auto &ing = recipe.ingredients[i];
      const ItemDef *ingDef = db.GetItem(ing.itemId);
      std::string ingName = ingDef ? ingDef->name : ing.itemId;
      int have = m_inventory.CountItem(ing.itemId);
      reqText += TextFormat("%s (%d/%d)%s", ingName.c_str(), have, ing.count,
                            (i + 1 < recipe.ingredients.size()) ? ", " : "");
      if (have < ing.count) {
        if (!missingText.empty())
          missingText += ", ";
        missingText += TextFormat("%s -%d", ingName.c_str(), ing.count - have);
      }
    }
    DrawText(reqText.c_str(), px + 28, rowY + 26, 13, LIGHTGRAY);
    if (!missingText.empty()) {
      DrawText(TextFormat("Missing: %s", missingText.c_str()), px + 28,
               rowY + 41, 12, RED);
    }

    bool canCraft = CanCraftRecipe(recipe);
    Rectangle btn = {(float)(px + panelW - 126), (float)(rowY + 12), 96.0f,
                     32.0f};
    bool hovered = CheckCollisionPointRec(mouse, btn);

    Color btnCol = !canCraft ? DARKGRAY : (hovered ? LIME : DARKGREEN);
    DrawRectangleRec(btn, btnCol);
    DrawRectangleLinesEx(btn, 1.0f, canCraft ? LIME : GRAY);

    const char *btnLabel = canCraft ? "CRAFT" : "LOCKED";
    DrawText(btnLabel,
             (int)(btn.x + btn.width * 0.5f - MeasureText(btnLabel, 15) * 0.5f),
             (int)(btn.y + 8), 15, RAYWHITE);

    if (canCraft && hovered && clicked) {
      CraftRecipe(recipe);
    }

    rowY += 64;
  }

  if (IsKeyPressed(KEY_ESCAPE)) {
    m_craftingOpen = false;
    if (!m_inventoryOpen)
      DisableCursor();
  }
}

void EndlessOceanScene::Draw3D() {
  Camera &cam = m_engine->GetCamera();

  rlEnableDepthTest();
  rlEnableDepthMask();
  rlEnableBackfaceCulling();

  for (const auto &pickup : m_worldPickups) {
    if (pickup.collected)
      continue;
    const ItemDef *def = ItemDatabase::GetInstance().GetItem(pickup.itemId);
    if (def && def->modelLoaded) {
      DrawModel(def->model, pickup.position, def->scale, WHITE);
    }
  }

  m_ocean.Draw();
  m_island.Draw();

  const ItemDef *equippedDef =
      ItemDatabase::GetInstance().GetItem(m_inventory.GetEquippedItemId());
  m_player.Draw3D(equippedDef);

  rlDrawRenderBatchActive();

  rlDisableDepthMask();
  m_engine->GetWeatherSystem().Draw3D(cam.position);
  rlEnableDepthMask();
}

void EndlessOceanScene::Draw() {
  int sw = GetScreenWidth();
  int sh = GetScreenHeight();

  DrawRectangle(15, 15, 300, 85, Fade(BLACK, 0.6f));
  DrawRectangleLines(15, 15, 300, 85, LIME);

  Vector3 pPos = m_player.GetPosition();
  DrawText(TextFormat("POS: %.1f, %.1f, %.1f", pPos.x, pPos.y, pPos.z), 30, 75,
           16, YELLOW);

  if (m_voyageState == VoyageState::SAILING) {
    float dist =
        Vector3Distance(m_boatObject->position, m_island.GetShipStopPos());
    const char *txt = TextFormat("SAILING TO ANOMALY  |  %.0fm", dist);
    int w = MeasureText(txt, 20);
    DrawRectangle(sw / 2 - w / 2 - 14, 16, w + 28, 34, Fade(BLACK, 0.65f));
    DrawText(txt, sw / 2 - w / 2, 23, 20, SKYBLUE);
  } else if (m_voyageState == VoyageState::DEPARTING) {
    const char *txt = "LEAVING ISLAND — SETTING COURSE...";
    int w = MeasureText(txt, 20);
    DrawRectangle(sw / 2 - w / 2 - 14, 16, w + 28, 34, Fade(BLACK, 0.65f));
    DrawText(txt, sw / 2 - w / 2, 23, 20, ORANGE);
  } else {
    int mins = (int)m_scoutTimer / 60;
    int secs = (int)m_scoutTimer % 60;
    Color tCol = (m_scoutTimer < 20.0f) ? RED : GOLD;
    const char *txt = TextFormat(
        "DOCKED — SCOUT TIMER: %02d:%02d  |  [G] Set Sail", mins, secs);
    int w = MeasureText(txt, 20);
    DrawRectangle(sw / 2 - w / 2 - 14, 16, w + 28, 34, Fade(BLACK, 0.65f));
    DrawText(txt, sw / 2 - w / 2, 23, 20, tCol);
  }

  ShipCondition cond = GetShipCondition();
  const char *condText = "HEALTHY";
  Color condColor = LIME;

  if (cond == ShipCondition::DAMAGED) {
    condText = "DAMAGED (SLOW)";
    condColor = ORANGE;
  } else if (cond == ShipCondition::CRITICAL) {
    condText = "CRITICAL (STOPPED)";
    condColor = RED;
  } else if (cond == ShipCondition::DESTROYED) {
    condText = "DESTROYED (SINKING)";
    condColor = MAROON;
  }

  int boxW = 250;
  int boxX = sw - boxW - 15;
  int boxY = 15;
  DrawRectangle(boxX, boxY, boxW, 74, Fade(BLACK, 0.65f));
  DrawRectangleLines(boxX, boxY, boxW, 74, condColor);

  DrawText(TextFormat("SHIP HULL: %.0f / %.0f", m_shipHealth, m_shipMaxHealth),
           boxX + 12, boxY + 10, 16, RAYWHITE);
  DrawText(condText, boxX + 12, boxY + 30, 14, condColor);

  float hpRatio = Clamp(m_shipHealth / m_shipMaxHealth, 0.0f, 1.0f);
  DrawRectangle(boxX + 12, boxY + 52, boxW - 24, 12, Fade(DARKGRAY, 0.8f));
  DrawRectangle(boxX + 12, boxY + 52, (int)((boxW - 24) * hpRatio), 12,
                condColor);

  float t = m_engine->GetDayNightCycle().GetTime();
  int hours = (int)t;
  int minutes = (int)((t - (float)hours) * 60.0f);
  DrawText(TextFormat("TIME:    %02d:%02d", hours, minutes), 30, 25, 18, LIME);

  auto &weatherSys = m_engine->GetWeatherSystem();
  std::string weatherText =
      TextFormat("WEATHER: %s", weatherSys.GetCurrentWeatherName().c_str());
  if (weatherSys.IsTransitioning()) {
    weatherText +=
        TextFormat(" (%.0f%%)", weatherSys.GetTransitionProgress() * 100.0f);
  } else if (weatherSys.IsAutoWeatherEnabled()) {
    weatherText += " [AUTO]";
  }
  DrawText(weatherText.c_str(), 30, 52, 18, SKYBLUE);

  DrawText(
      "[1-4] QuickSlot | [I] Inv | [B] Bag | [T] Profile | [E] Take/Chop | "
      "[R] Repair | [H] Bandage",
      20, sh - 25, 14, RAYWHITE);

  int qsW = 74;
  int qsH = 44;
  int qsTotalW = InventorySystem::QUICK_SLOTS * (qsW + 8) - 8;
  int qsStartX = sw / 2 - qsTotalW / 2;
  int qsY = sh - 78;
  for (int i = 0; i < InventorySystem::QUICK_SLOTS; ++i) {
    int x = qsStartX + i * (qsW + 8);
    const auto &slot = m_inventory.GetSlot(i);
    bool sel = (i == m_inventory.GetSelectedQuickSlot());
    DrawRectangle(x, qsY, qsW, qsH, Fade(BLACK, 0.75f));
    DrawRectangleLines(x, qsY, qsW, qsH, sel ? GOLD : GRAY);
    const ItemDef *def = !slot.IsEmpty()
                             ? ItemDatabase::GetInstance().GetItem(slot.itemId)
                             : nullptr;
    const char *nm =
        def ? def->name.c_str() : (slot.IsEmpty() ? "-" : slot.itemId.c_str());
    DrawText(TextFormat("%d:%s", i + 1, nm), x + 5, qsY + 6, 12, RAYWHITE);
    if (!slot.IsEmpty()) {
      DrawText(TextFormat("x%d", slot.count), x + 5, qsY + 24, 13, GOLD);
    }
  }

  m_player.DrawHUD();

  int cx = sw / 2;
  int cy = sh / 2;
  DrawCircle(cx, cy, m_chopFeedbackTimer > 0.0f ? 5.0f : 2.5f,
             m_chopFeedbackTimer > 0.0f ? GOLD : Fade(WHITE, 0.7f));

  if (m_hoveredPickupIdx != -1) {
    const auto &pickup = m_worldPickups[m_hoveredPickupIdx];
    const ItemDef *def = ItemDatabase::GetInstance().GetItem(pickup.itemId);
    if (def) {
      const char *prompt = TextFormat("[E] Pick up %s (Stack %d)",
                                      def->name.c_str(), def->stackSize);
      int w = MeasureText(prompt, 18);
      DrawRectangle(cx - w / 2 - 10, cy + 22, w + 20, 30, Fade(BLACK, 0.7f));
      DrawText(prompt, cx - w / 2, cy + 28, 18, RAYWHITE);
    }
  } else if (m_hoveredTreeIdx != -1) {
    int hits = (m_hoveredTreeIdx < (int)m_treeChopHits.size())
                   ? m_treeChopHits[m_hoveredTreeIdx]
                   : 0;
    const char *prompt =
        m_inventory.IsItemEquipped("axe")
            ? TextFormat("[E] Chop Tree (%d/%d)", hits, TREE_CHOP_HITS_REQUIRED)
            : "Equip Axe [1-4] to Chop Tree";
    int w = MeasureText(prompt, 18);
    DrawRectangle(cx - w / 2 - 10, cy + 22, w + 20, 30, Fade(BLACK, 0.7f));
    DrawText(prompt, cx - w / 2, cy + 28, 18,
             m_inventory.IsItemEquipped("axe") ? LIME : ORANGE);
  }

  if (!m_nearbyWorkbench.empty() && !m_craftingOpen) {
    const char *benchName = "Ship Repair Bench";
    if (m_nearbyWorkbench == "wb_medical")
      benchName = "Medical Bench";
    else if (m_nearbyWorkbench == "wb_tools")
      benchName = "Tools Bench";

    const char *prompt = TextFormat("[C] Open %s", benchName);
    int w = MeasureText(prompt, 18);
    DrawRectangle(cx - w / 2 - 10, cy + 90, w + 20, 30, Fade(BLACK, 0.7f));
    DrawText(prompt, cx - w / 2, cy + 96, 18, GOLD);
  }

  if (m_canBoardShip) {
    const char *prompt = "[F] Board Ship";
    int w = MeasureText(prompt, 18);
    DrawRectangle(cx - w / 2 - 10, cy + 56, w + 20, 30, Fade(BLACK, 0.7f));
    DrawText(prompt, cx - w / 2, cy + 62, 18, SKYBLUE);
  }

  DrawInventoryOverlay();
  DrawCraftingOverlay();

  if (m_showIslandDebug && m_island.IsGenerated()) {
    int dbgW = 360;
    int dbgX = 15;
    int dbgY = 110;

    // Count lines to size the box dynamically
    int lines = 3; // Header + Island Center + Dock
    for (const auto &s : m_island.GetStructures()) {
      if (!s.isWorkbench && s.roleKey != "corpse")
        lines++;
    }
    int dbgH = 18 + lines * 17;

    DrawRectangle(dbgX, dbgY, dbgW, dbgH, Fade(BLACK, 0.68f));
    DrawRectangleLines(dbgX, dbgY, dbgW, dbgH, GOLD);

    int y = dbgY + 8;
    DrawText(TextFormat("ISLAND PRESET: %s  [T] Cycle | [F1] Hide",
                        m_island.GetLayoutName().c_str()),
             dbgX + 10, y, 14, GOLD);
    y += 18;

    Vector3 ic = m_island.GetCenter();
    Vector3 dk = m_island.GetDockWorldPos();
    DrawText(TextFormat("Center: (%.0f, %.0f) | Dist: %.0fm", ic.x, ic.z,
                        Vector2Distance({pPos.x, pPos.z}, {ic.x, ic.z})),
             dbgX + 10, y, 13, SKYBLUE);
    y += 17;

    DrawText(TextFormat("Dock (+X): (%.0f, %.1f, %.0f) [%.0fm]", dk.x, dk.y,
                        dk.z, Vector3Distance(pPos, dk)),
             dbgX + 10, y, 13, LIME);
    y += 17;

    for (const auto &s : m_island.GetStructures()) {
      if (s.isWorkbench || s.roleKey == "corpse")
        continue;
      float d = Vector3Distance(pPos, s.position);
      Color col = (s.roleKey == "village_district") ? ORANGE : RAYWHITE;
      DrawText(TextFormat("- %s: (%.0f, %.1f, %.0f) [%.0fm]", s.roleKey.c_str(),
                          s.position.x, s.position.y, s.position.z, d),
               dbgX + 10, y, 13, col);
      y += 17;
    }
  }

  if (m_gameOver) {
    DrawRectangle(0, 0, sw, sh, Fade(Color{15, 0, 0, 255}, 0.65f));

    const char *title = "SHIP DESTROYED — GAME OVER";
    const char *sub = "The vessel has been lost to the Bermuda Triangle.";
    const char *hint = "Press [M] to restore hull or [R] with Ship Spare Part";

    DrawText(title, sw / 2 - MeasureText(title, 34) / 2, sh / 2 - 40, 34, RED);
    DrawText(sub, sw / 2 - MeasureText(sub, 18) / 2, sh / 2 + 8, 18, RAYWHITE);
    DrawText(hint, sw / 2 - MeasureText(hint, 16) / 2, sh / 2 + 42, 16,
             LIGHTGRAY);
  }
}

void EndlessOceanScene::Shutdown() {
  if (m_modelLoaded) {
    UnloadModel(m_sampleModel);
    m_modelLoaded = false;
  }
  m_boatLoaded = false;
  if (m_boatTriMesh) {
    delete m_boatTriMesh;
    m_boatTriMesh = nullptr;
  }
  m_ocean.Unload();
  m_player.Shutdown();
  m_island.Unload();
}
