#include "game/ProceduralIsland.h"
#include "raymath.h"
#include <cmath>
#include <cstdlib>
#include <unordered_map>
#include <vector>

namespace {
constexpr int TERRAIN_GRID_RES = 84;
} // namespace

static float Hash2D(int x, int z, unsigned int seed) {
  unsigned int n =
      (unsigned int)(x * 374761393 + z * 668265263) ^ (seed * 1442695041u);
  n = (n ^ (n >> 13)) * 1274126177u;
  return (float)((n ^ (n >> 16)) & 0x00FFFFFF) / (float)0x01000000;
}

static float ValueNoise(float x, float z, unsigned int seed) {
  int xi = (int)floorf(x);
  int zi = (int)floorf(z);
  float xf = x - (float)xi;
  float zf = z - (float)zi;
  float u = xf * xf * (3.0f - 2.0f * xf);
  float v = zf * zf * (3.0f - 2.0f * zf);

  float a = Hash2D(xi, zi, seed);
  float b = Hash2D(xi + 1, zi, seed);
  float c = Hash2D(xi, zi + 1, seed);
  float d = Hash2D(xi + 1, zi + 1, seed);
  return Lerp(Lerp(a, b, u), Lerp(c, d, u), v);
}

static btTriangleMesh *BuildTriMeshFromModel(const Model &model) {
  btTriangleMesh *triMesh = new btTriangleMesh();
  for (int m = 0; m < model.meshCount; ++m) {
    const Mesh &mesh = model.meshes[m];
    float *verts = mesh.vertices;
    if (!verts)
      continue;

    if (mesh.indices) {
      for (int t = 0; t < mesh.triangleCount; ++t) {
        unsigned short i0 = mesh.indices[t * 3 + 0];
        unsigned short i1 = mesh.indices[t * 3 + 1];
        unsigned short i2 = mesh.indices[t * 3 + 2];
        triMesh->addTriangle(
            btVector3(verts[i0 * 3], verts[i0 * 3 + 1], verts[i0 * 3 + 2]),
            btVector3(verts[i1 * 3], verts[i1 * 3 + 1], verts[i1 * 3 + 2]),
            btVector3(verts[i2 * 3], verts[i2 * 3 + 1], verts[i2 * 3 + 2]));
      }
    } else {
      for (int t = 0; t < mesh.triangleCount; ++t) {
        int b = t * 9;
        triMesh->addTriangle(
            btVector3(verts[b + 0], verts[b + 1], verts[b + 2]),
            btVector3(verts[b + 3], verts[b + 4], verts[b + 5]),
            btVector3(verts[b + 6], verts[b + 7], verts[b + 8]));
      }
    }
  }
  return triMesh;
}

static void DisableColliderObj(std::shared_ptr<GameObject> &obj) {
  if (!obj)
    return;
  if (auto phys = obj->GetComponent<PhysicsComponent>()) {
    btRigidBody *rb = phys->GetRigidBody();
    rb->setCollisionFlags(rb->getCollisionFlags() |
                          btCollisionObject::CF_NO_CONTACT_RESPONSE);
    btTransform tr;
    tr.setIdentity();
    tr.setOrigin(btVector3(0.0f, -500.0f, 0.0f));
    rb->setWorldTransform(tr);
    if (rb->getMotionState())
      rb->getMotionState()->setWorldTransform(tr);
  }
}

void ProceduralIsland::LoadStructureAsset(const std::string &key,
                                          const std::string &filename,
                                          float defaultScale,
                                          bool buildMeshCollider) {
  if (m_structureAssets.find(key) != m_structureAssets.end())
    return;

  auto &assetLoader = m_engine->GetAssetLoader();
  Shader shadowShader = m_engine->GetRenderer().GetShadowShader();

  auto data = assetLoader.getAssetData(filename);
  if (data.empty()) {
    TraceLog(LOG_WARNING, "[ProceduralIsland] %s not found in env.bin",
             filename.c_str());
    return;
  }

  StructureAsset asset;
  asset.model = assetLoader.LoadModelFromAssetData(data, ".glb");
  for (int i = 0; i < asset.model.materialCount; ++i) {
    asset.model.materials[i].shader = shadowShader;
  }
  asset.defaultScale = defaultScale;

  BoundingBox b = GetModelBoundingBox(asset.model);
  asset.pivot = {(b.min.x + b.max.x) * 0.5f, b.min.y,
                 (b.min.z + b.max.z) * 0.5f};

  if (buildMeshCollider) {
    asset.triMesh = BuildTriMeshFromModel(asset.model);
    asset.sharedMeshShape = new btBvhTriangleMeshShape(asset.triMesh, true);
    asset.sharedMeshShape->setLocalScaling(
        btVector3(defaultScale, defaultScale, defaultScale));
  }

  asset.loaded = true;
  m_structureAssets[key] = asset;
}

void ProceduralIsland::Initialize(Engine *engine) {
  m_engine = engine;
  auto &assetLoader = m_engine->GetAssetLoader();
  Shader shadowShader = m_engine->GetRenderer().GetShadowShader();

  auto natureData = assetLoader.getAssetData("nature_pack.glb");
  if (!natureData.empty()) {
    m_naturePack = assetLoader.LoadModelFromAssetData(natureData, ".glb");
    for (int i = 0; i < m_naturePack.materialCount; ++i) {
      m_naturePack.materials[i].shader = shadowShader;
    }

    m_meshPivots.resize(m_naturePack.meshCount);
    m_meshSizes.resize(m_naturePack.meshCount);
    m_meshTrunkRadii.resize(m_naturePack.meshCount, 0.0f);

    for (int i = 0; i < m_naturePack.meshCount; ++i) {
      const Mesh &mesh = m_naturePack.meshes[i];
      BoundingBox b = GetMeshBoundingBox(mesh);
      Vector3 pivot = {(b.min.x + b.max.x) * 0.5f, b.min.y,
                       (b.min.z + b.max.z) * 0.5f};
      Vector3 size = Vector3Subtract(b.max, b.min);

      m_meshPivots[i] = pivot;
      m_meshSizes[i] = size;

      float maxTrunkR = 0.0f;
      float trunkCutoffY = b.min.y + size.y * 0.22f;
      if (mesh.vertices) {
        for (int v = 0; v < mesh.vertexCount; ++v) {
          float vx = mesh.vertices[v * 3 + 0];
          float vy = mesh.vertices[v * 3 + 1];
          float vz = mesh.vertices[v * 3 + 2];
          if (vy <= trunkCutoffY) {
            float dx = vx - pivot.x;
            float dz = vz - pivot.z;
            float r = sqrtf(dx * dx + dz * dz);
            if (r > maxTrunkR)
              maxTrunkR = r;
          }
        }
      }
      m_meshTrunkRadii[i] = maxTrunkR;
    }
    m_natureLoaded = true;
  }

  auto dockData = assetLoader.getAssetData("dock.glb");
  if (!dockData.empty()) {
    m_dockModel = assetLoader.LoadModelFromAssetData(dockData, ".glb");
    for (int i = 0; i < m_dockModel.materialCount; ++i) {
      m_dockModel.materials[i].shader = shadowShader;
    }
    m_dockTriMesh = BuildTriMeshFromModel(m_dockModel);
    m_dockLoaded = true;
  }

  LoadStructureAsset("village_district", "abandoned_village.glb", 1.0f, true);
  LoadStructureAsset("workshop", "abandoned_coastal_workshop.glb", 1.0f, true);
  LoadStructureAsset("medical_room", "abandoned_medical_room.glb", 1.0f, true);
  LoadStructureAsset("storage", "abandoned_coastal_storage_depot.glb", 1.0f,
                     true);
  LoadStructureAsset("cabin", "abandoned_coastal_cabin.glb", 1.0f, false);
  LoadStructureAsset("watchtower", "abandoned_coastal_watchtower.glb", 1.0f,
                     false);
  LoadStructureAsset("campfire", "burnt_out_campfire.glb", 1.0f, false);
  LoadStructureAsset("corpse", "decaying_human_corpse.glb", 1.0f, false);
  LoadStructureAsset("wb_ship", "ship_repair_workbench.glb", 1.0f, false);
  LoadStructureAsset("wb_medical", "medical_workbench.glb", 1.0f, false);
  LoadStructureAsset("wb_tools", "tools_crafting_workbench.glb", 1.0f, false);
}

float ProceduralIsland::SampleHeightLocal(float lx, float lz) const {
  float dist = sqrtf(lx * lx + lz * lz);
  float normDist = dist / m_radius;
  if (normDist >= 1.15f)
    return -6.0f;

  float n1 = ValueNoise(lx * 0.006f, lz * 0.006f, m_seed);
  float n2 = ValueNoise(lx * 0.015f, lz * 0.015f, m_seed + 101) * 0.50f;
  float n3 = ValueNoise(lx * 0.035f, lz * 0.035f, m_seed + 202) * 0.25f;
  float n4 = ValueNoise(lx * 0.075f, lz * 0.075f, m_seed + 303) * 0.125f;
  float fbm = (n1 + n2 + n3 + n4) / 1.875f;

  float falloff = Clamp(1.0f - powf(normDist, 1.85f), 0.0f, 1.0f);
  return (falloff * (0.35f + fbm * 0.95f)) * m_maxHeight - 3.5f;
}

float ProceduralIsland::GetHeightAt(float worldX, float worldZ) const {
  float lx = worldX - m_center.x;
  float lz = worldZ - m_center.z;

  const int res = TERRAIN_GRID_RES;
  const float size = m_radius * 2.2f;
  const float step = size / (float)res;
  const float half = size * 0.5f;

  float gx = (lx + half) / step;
  float gz = (lz + half) / step;
  int x = (int)floorf(gx);
  int z = (int)floorf(gz);

  if (x < 0 || x >= res || z < 0 || z >= res)
    return SampleHeightLocal(lx, lz);

  float u = gx - (float)x;
  float v = gz - (float)z;

  float x0 = -half + x * step;
  float z0 = -half + z * step;
  float x1 = x0 + step;
  float z1 = z0 + step;

  float h00 = SampleHeightLocal(x0, z0);
  float h10 = SampleHeightLocal(x1, z0);
  float h01 = SampleHeightLocal(x0, z1);
  float h11 = SampleHeightLocal(x1, z1);

  if (v >= u) {
    return h00 + (h01 - h00) * v + (h11 - h01) * u;
  } else {
    return h00 + (h10 - h00) * u + (h11 - h10) * v;
  }
}

void ProceduralIsland::ClearCurrentIsland() {
  if (m_islandModelLoaded) {
    UnloadModel(m_islandModel);
    m_islandModelLoaded = false;
  }
  if (m_islandTriMesh) {
    delete m_islandTriMesh;
    m_islandTriMesh = nullptr;
  }

  m_lootSpawns.clear();
  m_encounterZonesWorld.clear();

  DisableColliderObj(m_islandColliderObj);
  m_islandColliderObj.reset();

  DisableColliderObj(m_dockColliderObj);
  m_dockColliderObj.reset();

  for (auto &obj : m_treeColliderObjs)
    DisableColliderObj(obj);
  m_treeColliderObjs.clear();

  for (auto &obj : m_structureColliderObjs)
    DisableColliderObj(obj);
  m_structureColliderObjs.clear();

  m_trees.clear();
  m_structures.clear();
  m_generated = false;
}

bool ProceduralIsland::IsSpotFlatAndClear(Vector3 localCenter,
                                          float minClearance,
                                          float maxSlopeDelta,
                                          Vector3 &outWorldPos) const {
  float h = SampleHeightLocal(localCenter.x, localCenter.z);
  if (h < 3.0f || h > m_maxHeight * 0.78f)
    return false;

  float hN = SampleHeightLocal(localCenter.x, localCenter.z + 6.0f);
  float hS = SampleHeightLocal(localCenter.x, localCenter.z - 6.0f);
  float hE = SampleHeightLocal(localCenter.x + 6.0f, localCenter.z);
  float hW = SampleHeightLocal(localCenter.x - 6.0f, localCenter.z);
  float maxDiff = fmaxf(fmaxf(fabsf(h - hN), fabsf(h - hS)),
                        fmaxf(fabsf(h - hE), fabsf(h - hW)));
  if (maxDiff > maxSlopeDelta)
    return false;

  float exactY =
      GetHeightAt(m_center.x + localCenter.x, m_center.z + localCenter.z);
  Vector3 candidate = {m_center.x + localCenter.x, exactY,
                       m_center.z + localCenter.z};

  if (Vector3Distance(candidate, m_dockPos) < 32.0f)
    return false;

  for (const auto &s : m_structures) {
    float reqClear = (s.roleKey == "village_district")
                         ? std::max(minClearance, 38.0f)
                         : minClearance;
    if (Vector3Distance(candidate, s.position) < reqClear) {
      return false;
    }
  }

  outWorldPos = candidate;
  return true;
}

bool ProceduralIsland::TryFindFlatSpot(float minRadius, float maxRadius,
                                       float minClearance, float maxSlopeDelta,
                                       Vector3 &outPos) const {
  for (int attempt = 0; attempt < 220; ++attempt) {
    float angle = ((float)rand() / (float)RAND_MAX) * 2.0f * PI;
    float r =
        minRadius + ((float)rand() / (float)RAND_MAX) * (maxRadius - minRadius);
    Vector3 localPt = {cosf(angle) * r, 0.0f, sinf(angle) * r};
    if (IsSpotFlatAndClear(localPt, minClearance, maxSlopeDelta, outPos)) {
      return true;
    }
  }
  return false;
}

void ProceduralIsland::SpawnStructureColliderAndInstance(
    const StructureSlotConfig &slotCfg, Vector3 worldPos, float rotY) {
  auto it = m_structureAssets.find(slotCfg.roleKey);
  if (it == m_structureAssets.end() || !it->second.loaded)
    return;

  const StructureAsset &asset = it->second;
  Vector3 basePos = {worldPos.x, worldPos.y + 0.08f, worldPos.z};

  StructureInstance inst;
  inst.roleKey = slotCfg.roleKey;
  inst.assetKey = slotCfg.roleKey;
  inst.position = basePos;
  inst.scale = {asset.defaultScale, asset.defaultScale, asset.defaultScale};
  inst.rotY = rotY;
  inst.enterable = slotCfg.enterable;
  inst.isWorkbench = false;
  m_structures.push_back(inst);

  Quaternion rot = QuaternionFromEuler(0.0f, rotY * DEG2RAD, 0.0f);

  if (slotCfg.useMeshCollider && asset.sharedMeshShape) {
    auto colObj = std::make_shared<GameObject>();
    colObj->name = "ISLAND_MESH_" + slotCfg.roleKey;
    colObj->position = basePos;
    colObj->rotation = rot;

    colObj->AddComponent<PhysicsComponent>(
        &m_engine->GetPhysicsSystem(), asset.sharedMeshShape,
        PhysicsShapeType::MESH, 0.0f, basePos, rot);
    m_engine->GetGameObjectManager().AddGameObject(colObj);
    m_structureColliderObjs.push_back(colObj);
  } else {
    Vector3 rotatedOffset =
        Vector3RotateByQuaternion(slotCfg.colliderLocalOffset, rot);
    Vector3 colPos = Vector3Add(basePos, rotatedOffset);

    auto colObj = std::make_shared<GameObject>();
    colObj->name = "ISLAND_BOX_" + slotCfg.roleKey;
    colObj->position = colPos;
    colObj->rotation = rot;

    btBoxShape *boxShape = new btBoxShape(
        btVector3(slotCfg.colliderHalfExtents.x, slotCfg.colliderHalfExtents.y,
                  slotCfg.colliderHalfExtents.z));

    colObj->AddComponent<PhysicsComponent>(&m_engine->GetPhysicsSystem(),
                                           boxShape, PhysicsShapeType::BOX,
                                           0.0f, colPos, rot);
    m_engine->GetGameObjectManager().AddGameObject(colObj);
    m_structureColliderObjs.push_back(colObj);
  }
}

void ProceduralIsland::SpawnWorkbenchAtAnchor(
    const StructureInstance &ownerInst,
    const WorkbenchAnchorConfig &anchorCfg) {
  auto wbIt = m_structureAssets.find(anchorCfg.stationKey);
  if (wbIt == m_structureAssets.end() || !wbIt->second.loaded)
    return;

  Quaternion ownerRot =
      QuaternionFromEuler(0.0f, ownerInst.rotY * DEG2RAD, 0.0f);
  Vector3 worldAnchor =
      Vector3Add(ownerInst.position,
                 Vector3RotateByQuaternion(anchorCfg.localAnchor, ownerRot));
  float groundY = GetHeightAt(worldAnchor.x, worldAnchor.z);
  worldAnchor.y = std::max(worldAnchor.y, groundY + 0.08f);

  StructureInstance wbInst;
  wbInst.roleKey = anchorCfg.ownerRoleKey;
  wbInst.assetKey = anchorCfg.stationKey;
  wbInst.position = worldAnchor;
  wbInst.scale = {0.85f, 0.85f, 0.85f};
  wbInst.rotY = ownerInst.rotY + anchorCfg.yawOffsetDeg;
  wbInst.enterable = false;
  wbInst.isWorkbench = true;
  m_structures.push_back(wbInst);

  Quaternion wbRot = QuaternionFromEuler(0.0f, wbInst.rotY * DEG2RAD, 0.0f);
  Vector3 colPos = {worldAnchor.x, worldAnchor.y + 0.55f, worldAnchor.z};
  auto colObj = std::make_shared<GameObject>();
  colObj->name = "ISLAND_WB_" + anchorCfg.stationKey;
  colObj->position = colPos;
  colObj->rotation = wbRot;

  btBoxShape *wbShape = new btBoxShape(btVector3(0.75f, 0.55f, 0.45f));
  colObj->AddComponent<PhysicsComponent>(&m_engine->GetPhysicsSystem(), wbShape,
                                         PhysicsShapeType::BOX, 0.0f, colPos,
                                         wbRot);
  m_engine->GetGameObjectManager().AddGameObject(colObj);
  m_structureColliderObjs.push_back(colObj);
}

bool ProceduralIsland::IsPointOnPath(Vector3 localPos,
                                     float extraMargin) const {
  for (const auto &seg : m_activeLayout.paths) {
    Vector2 p = {localPos.x, localPos.z};
    Vector2 a = {seg.startLocal.x, seg.startLocal.z};
    Vector2 b = {seg.endLocal.x, seg.endLocal.z};
    Vector2 ab = Vector2Subtract(b, a);
    float lenSq = Vector2DotProduct(ab, ab);
    float t = (lenSq > 0.0001f)
                  ? Clamp(Vector2DotProduct(Vector2Subtract(p, a), ab) / lenSq,
                          0.0f, 1.0f)
                  : 0.0f;
    Vector2 closest = Vector2Add(a, Vector2Scale(ab, t));
    if (Vector2Distance(p, closest) <= (seg.halfWidth + extraMargin))
      return true;
  }
  return false;
}

bool ProceduralIsland::IsPointInsideBuildingFootprint(Vector3 worldPos,
                                                      float margin) const {
  for (const auto &s : m_structures) {
    if (s.isWorkbench || s.roleKey == "campfire" || s.roleKey == "corpse")
      continue;
    float dx = worldPos.x - s.position.x;
    float dz = worldPos.z - s.position.z;
    float r = ((s.roleKey == "village_district") ? 22.0f : 6.2f) + margin;
    if ((dx * dx + dz * dz) < (r * r))
      return true;
  }
  return false;
}

void ProceduralIsland::HarvestTreeAndSpawnWood(size_t treeIndex,
                                               int woodCount) {
  if (treeIndex >= m_trees.size())
    return;
  TreeInstance &t = m_trees[treeIndex];
  if (t.harvested)
    return;

  t.harvested = true;
  if (treeIndex < m_treeColliderObjs.size()) {
    DisableColliderObj(m_treeColliderObjs[treeIndex]);
  }

  for (int i = 0; i < woodCount; ++i) {
    float ang = ((float)rand() / (float)RAND_MAX) * 2.0f * PI;
    float dist = 1.4f + ((float)rand() / (float)RAND_MAX) * 2.2f;
    float wx = t.position.x + cosf(ang) * dist;
    float wz = t.position.z + sinf(ang) * dist;
    if (IsPointInsideBuildingFootprint({wx, 0.0f, wz}, 1.0f))
      continue;
    float wy = GetHeightAt(wx, wz);
    if (wy > 1.0f) {
      m_lootSpawns.push_back({"wood", {wx, wy + 0.45f, wz}});
    }
  }
}

void ProceduralIsland::Generate(Vector3 centerPos, unsigned int seed,
                                float radius, float maxHeight, int treeCount,
                                int islandIndex,
                                bool *ioRodUnlockedInProgression,
                                int forcedProfile) {
  ClearCurrentIsland();

  m_center = centerPos;
  m_seed = seed;
  m_radius = radius;
  m_maxHeight = maxHeight;
  m_visualScale = 1.0f;

  srand(seed);
  auto rand01 = []() { return (float)rand() / (float)RAND_MAX; };

  IslandProfileType chosenProfile = IslandProfileType::ABANDONED_SETTLEMENT;
  if (forcedProfile >= 0 && forcedProfile <= 2) {
    chosenProfile = static_cast<IslandProfileType>(forcedProfile);
  } else if (islandIndex > 0) {
    float p = rand01();
    if (p < 0.55f)
      chosenProfile = IslandProfileType::ABANDONED_SETTLEMENT;
    else if (p < 0.85f)
      chosenProfile = IslandProfileType::WILDERNESS;
    else
      chosenProfile = IslandProfileType::SPECIAL_ISLAND;
  }

  m_activeLayout = IslandLayoutLibrary::BuildPreset(chosenProfile, seed);
  Shader shadowShader = m_engine->GetRenderer().GetShadowShader();

  const int res = TERRAIN_GRID_RES;
  const float size = radius * 2.2f;
  const float step = size / (float)res;
  const float half = size * 0.5f;

  int triCount = res * res * 2;
  Mesh mesh = {0};
  mesh.triangleCount = triCount;
  mesh.vertexCount = triCount * 3;
  mesh.vertices = (float *)MemAlloc(mesh.vertexCount * 3 * sizeof(float));
  mesh.normals = (float *)MemAlloc(mesh.vertexCount * 3 * sizeof(float));
  mesh.texcoords = (float *)MemAlloc(mesh.vertexCount * 2 * sizeof(float));
  mesh.colors =
      (unsigned char *)MemAlloc(mesh.vertexCount * 4 * sizeof(unsigned char));

  m_islandTriMesh = new btTriangleMesh();
  int vIdx = 0;

  auto pushTri = [&](Vector3 a, Vector3 b, Vector3 c) {
    Vector3 n = Vector3Normalize(
        Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(c, a)));

    float avgY = (a.y + b.y + c.y) / 3.0f;
    Color col = {54, 72, 46, 255};
    if (avgY < 2.0f)
      col = {126, 112, 82, 255};
    else if (avgY > maxHeight * 0.52f)
      col = {74, 76, 80, 255};

    Vector3 pts[3] = {a, b, c};
    for (int k = 0; k < 3; ++k) {
      mesh.vertices[vIdx * 3 + 0] = pts[k].x;
      mesh.vertices[vIdx * 3 + 1] = pts[k].y;
      mesh.vertices[vIdx * 3 + 2] = pts[k].z;
      mesh.normals[vIdx * 3 + 0] = n.x;
      mesh.normals[vIdx * 3 + 1] = n.y;
      mesh.normals[vIdx * 3 + 2] = n.z;
      mesh.texcoords[vIdx * 2 + 0] = 0.0f;
      mesh.texcoords[vIdx * 2 + 1] = 0.0f;
      mesh.colors[vIdx * 4 + 0] = col.r;
      mesh.colors[vIdx * 4 + 1] = col.g;
      mesh.colors[vIdx * 4 + 2] = col.b;
      mesh.colors[vIdx * 4 + 3] = 255;
      vIdx++;
    }

    m_islandTriMesh->addTriangle(btVector3(a.x, a.y, a.z),
                                 btVector3(b.x, b.y, b.z),
                                 btVector3(c.x, c.y, c.z));
  };

  for (int z = 0; z < res; ++z) {
    for (int x = 0; x < res; ++x) {
      float x0 = -half + x * step;
      float z0 = -half + z * step;
      float x1 = x0 + step;
      float z1 = z0 + step;

      Vector3 p00 = {x0, SampleHeightLocal(x0, z0), z0};
      Vector3 p10 = {x1, SampleHeightLocal(x1, z0), z0};
      Vector3 p01 = {x0, SampleHeightLocal(x0, z1), z1};
      Vector3 p11 = {x1, SampleHeightLocal(x1, z1), z1};

      pushTri(p00, p01, p11);
      pushTri(p00, p11, p10);
    }
  }

  UploadMesh(&mesh, false);
  m_islandModel = LoadModelFromMesh(mesh);
  m_islandModel.materials[0].shader = shadowShader;
  m_islandModelLoaded = true;

  m_islandColliderObj = std::make_shared<GameObject>();
  m_islandColliderObj->name = "PROCEDURAL_ISLAND";
  m_islandColliderObj->position = m_center;
  btBvhTriangleMeshShape *islandShape =
      new btBvhTriangleMeshShape(m_islandTriMesh, true);
  m_islandColliderObj->AddComponent<PhysicsComponent>(
      &m_engine->GetPhysicsSystem(), islandShape, PhysicsShapeType::MESH, 0.0f,
      m_center, QuaternionIdentity());
  m_engine->GetGameObjectManager().AddGameObject(m_islandColliderObj);

  float dockLocalX = m_radius * 0.72f;
  for (float x = m_radius * 0.92f; x > 10.0f; x -= 1.0f) {
    if (SampleHeightLocal(x, 0.0f) > 0.6f) {
      dockLocalX = x - 1.5f;
      break;
    }
  }
  m_dockPos = {m_center.x + dockLocalX, 1.2f, m_center.z};
  m_shipStopPos = {m_dockPos.x + 18.0f, 3.0f, m_dockPos.z};

  if (m_dockLoaded && m_dockTriMesh) {
    Quaternion dockRot = QuaternionFromEuler(0.0f, 90.0f * DEG2RAD, 0.0f);
    m_dockColliderObj = std::make_shared<GameObject>();
    m_dockColliderObj->name = "ISLAND_DOCK";
    m_dockColliderObj->position = m_dockPos;
    m_dockColliderObj->rotation = dockRot;

    btBvhTriangleMeshShape *dockShape =
        new btBvhTriangleMeshShape(m_dockTriMesh, true);
    dockShape->setLocalScaling(btVector3(0.01f, 0.01f, 0.01f));

    m_dockColliderObj->AddComponent<PhysicsComponent>(
        &m_engine->GetPhysicsSystem(), dockShape, PhysicsShapeType::MESH, 0.0f,
        m_dockPos, dockRot);
    m_engine->GetGameObjectManager().AddGameObject(m_dockColliderObj);
  }

  Vector3 anchorWorld;
  if (!IsSpotFlatAndClear(m_activeLayout.settlementLocalCenter,
                          m_activeLayout.minClearance,
                          m_activeLayout.maxSlopeDelta, anchorWorld)) {
    TryFindFlatSpot(
        m_activeLayout.minFlatSearchRadius, m_activeLayout.maxFlatSearchRadius,
        m_activeLayout.minClearance, m_activeLayout.maxSlopeDelta, anchorWorld);
  }
  Vector3 layoutOrigin = {
      anchorWorld.x - m_activeLayout.settlementLocalCenter.x, 0.0f,
      anchorWorld.z - m_activeLayout.settlementLocalCenter.z};

  int totalStructuresPlaced = 0;

  for (const auto &slot : m_activeLayout.structures) {
    if (chosenProfile == IslandProfileType::WILDERNESS &&
        totalStructuresPlaced >= m_activeLayout.maxStructures) {
      break;
    }

    bool mustPlace = slot.required;
    if (chosenProfile == IslandProfileType::WILDERNESS &&
        totalStructuresPlaced < m_activeLayout.minStructures) {
      mustPlace = true;
    }

    if (!mustPlace && rand01() > slot.spawnChance) {
      continue;
    }

    Vector3 desiredLocal = Vector3Add(layoutOrigin, slot.localOffset);
    Vector3 placedPos;
    if (!IsSpotFlatAndClear(desiredLocal, m_activeLayout.minClearance,
                            m_activeLayout.maxSlopeDelta, placedPos)) {
      if (!TryFindFlatSpot(m_activeLayout.minFlatSearchRadius,
                           m_activeLayout.maxFlatSearchRadius,
                           m_activeLayout.minClearance,
                           m_activeLayout.maxSlopeDelta, placedPos)) {
        continue;
      }
    }

    float jitterYaw = ((rand01() * 2.0f) - 1.0f) * 8.0f;
    SpawnStructureColliderAndInstance(slot, placedPos, slot.yawDeg + jitterYaw);
    totalStructuresPlaced++;
  }

  for (const auto &wbAnchor : m_activeLayout.workbenchAnchors) {
    for (const auto &inst : m_structures) {
      if (!inst.isWorkbench && inst.roleKey == wbAnchor.ownerRoleKey) {
        SpawnWorkbenchAtAnchor(inst, wbAnchor);
        break;
      }
    }
  }

  auto spawnCampfireCluster = [&](Vector3 fireWorldPos) {
    if (IsPointInsideBuildingFootprint(fireWorldPos, 3.0f))
      return;
    float fy = GetHeightAt(fireWorldPos.x, fireWorldPos.z);
    if (fy <= 2.0f)
      return;

    StructureSlotConfig fireSlot;
    fireSlot.roleKey = "campfire";
    fireSlot.colliderHalfExtents = {1.1f, 0.5f, 1.1f};
    fireSlot.colliderLocalOffset = {0.0f, 0.5f, 0.0f};
    Vector3 centeredFire = {fireWorldPos.x, fy + 0.08f, fireWorldPos.z};
    SpawnStructureColliderAndInstance(fireSlot, centeredFire,
                                      rand01() * 360.0f);

    int corpseCount = 4 + (rand() % 3);
    for (int c = 0; c < corpseCount; ++c) {
      float ang =
          (2.0f * PI * c / (float)corpseCount) + (rand01() - 0.5f) * 0.5f;
      float dist = 3.4f + rand01() * 4.2f;
      float cx = centeredFire.x + cosf(ang) * dist;
      float cz = centeredFire.z + sinf(ang) * dist;
      if (IsPointInsideBuildingFootprint({cx, 0.0f, cz}, 1.0f))
        continue;
      float cy = GetHeightAt(cx, cz);
      if (cy > 2.0f) {
        StructureSlotConfig corpseSlot;
        corpseSlot.roleKey = "corpse";
        corpseSlot.colliderHalfExtents = {0.75f, 0.35f, 0.45f};
        corpseSlot.colliderLocalOffset = {0.0f, 0.35f, 0.0f};
        SpawnStructureColliderAndInstance(corpseSlot, {cx, cy + 0.12f, cz},
                                          rand01() * 360.0f);
      }
    }
  };

  if (m_activeLayout.hasCampfire) {
    spawnCampfireCluster({m_center.x + m_activeLayout.campfireLocalPos.x, 0.0f,
                          m_center.z + m_activeLayout.campfireLocalPos.z});
  }

  for (int e = 0; e < m_activeLayout.extraCampfires; ++e) {
    float ang = rand01() * 2.0f * PI;
    float dist = 42.0f + rand01() * 85.0f;
    float wx =
        m_center.x + m_activeLayout.settlementLocalCenter.x + cosf(ang) * dist;
    float wz =
        m_center.z + m_activeLayout.settlementLocalCenter.z + sinf(ang) * dist;
    spawnCampfireCluster({wx, 0.0f, wz});
  }

  for (const auto &cz : m_activeLayout.corpseZones) {
    int count =
        cz.minCorpses + (cz.maxCorpses > cz.minCorpses
                             ? (rand() % (cz.maxCorpses - cz.minCorpses + 1))
                             : 0);
    for (int c = 0; c < count; ++c) {
      float ang = rand01() * 2.0f * PI;
      float dist = rand01() * cz.radius;
      float cx = m_center.x + cz.localCenter.x + cosf(ang) * dist;
      float czW = m_center.z + cz.localCenter.z + sinf(ang) * dist;
      if (IsPointInsideBuildingFootprint({cx, 0.0f, czW}, 1.0f))
        continue;
      float cy = GetHeightAt(cx, czW);
      if (cy > 2.0f) {
        StructureSlotConfig corpseSlot;
        corpseSlot.roleKey = "corpse";
        corpseSlot.colliderHalfExtents = {0.75f, 0.35f, 0.45f};
        corpseSlot.colliderLocalOffset = {0.0f, 0.35f, 0.0f};
        SpawnStructureColliderAndInstance(corpseSlot, {cx, cy + 0.12f, czW},
                                          rand01() * 360.0f);
      }
    }
  }

  for (const auto &enc : m_activeLayout.encounters) {
    EncounterZoneConfig wEnc = enc;
    wEnc.localCenter = {m_center.x + enc.localCenter.x,
                        GetHeightAt(m_center.x + enc.localCenter.x,
                                    m_center.z + enc.localCenter.z),
                        m_center.z + enc.localCenter.z};
    m_encounterZonesWorld.push_back(wEnc);
  }

  ProgressionLootContext progCtx;
  progCtx.islandIndex = islandIndex;
  progCtx.fishingRodUnlockedInProgression =
      ioRodUnlockedInProgression ? *ioRodUnlockedInProgression : false;

  for (const auto &la : m_activeLayout.lootAnchors) {
    const ZoneLootTable &tbl = IslandLootTables::GetTableForZone(la.zoneTag);
    int extraBonus =
        (chosenProfile == IslandProfileType::ABANDONED_SETTLEMENT) ? 2 : 1;
    int rolls = tbl.minRolls + extraBonus +
                (tbl.maxRolls > tbl.minRolls
                     ? (rand() % (tbl.maxRolls - tbl.minRolls + 1))
                     : 0);

    for (int r = 0; r < rolls; ++r) {
      float ang = rand01() * 2.0f * PI;
      float dist = rand01() * la.radius;
      float lx = la.localOffset.x + cosf(ang) * dist;
      float lz = la.localOffset.z + sinf(ang) * dist;
      if (IsPointOnPath({lx, 0.0f, lz}, 0.5f))
        continue;

      float wx = m_center.x + lx;
      float wz = m_center.z + lz;
      float wy = GetHeightAt(wx, wz);
      if (wy > 2.0f) {
        std::string itemId = IslandLootTables::RollItemForZone(
            la.zoneTag, progCtx, rand01(), rand01());
        m_lootSpawns.push_back(
            {itemId, {wx, wy + la.minHeightAboveGround, wz}});
      }
    }
  }

  if (ioRodUnlockedInProgression) {
    *ioRodUnlockedInProgression = progCtx.fishingRodUnlockedInProgression;
  }

  if (m_natureLoaded && m_naturePack.meshCount > 0) {
    const float minTreeSpacing = 7.5f;
    const float minTreeSpacingSq = minTreeSpacing * minTreeSpacing;

    std::unordered_map<long long, std::vector<Vector3>> treeGrid;
    auto getCellKey = [](int cx, int cz) -> long long {
      return ((long long)cx << 32) ^ (unsigned int)cz;
    };

    int targetTrees = std::max(treeCount, 2400);
    int attempts = 0;
    while ((int)m_trees.size() < targetTrees && attempts < targetTrees * 20) {
      attempts++;
      float angle = rand01() * 2.0f * PI;
      float r = sqrtf(rand01()) * (m_radius * 0.92f);
      float lx = cosf(angle) * r;
      float lz = sinf(angle) * r;

      float distFromSettlement =
          Vector2Distance({lx, lz}, {m_activeLayout.settlementLocalCenter.x,
                                     m_activeLayout.settlementLocalCenter.z});

      if (distFromSettlement < m_activeLayout.clearingRadius + 24.0f) {
        if (rand01() > m_activeLayout.centerTreeDensityMult)
          continue;
      } else if (distFromSettlement < m_activeLayout.outskirtsRadiusStart) {
        if (rand01() > 0.75f)
          continue;
      }

      if (IsPointOnPath({lx, 0.0f, lz}, 1.5f))
        continue;

      float h = SampleHeightLocal(lx, lz);
      if (h < 2.2f)
        continue;

      float exactY = GetHeightAt(m_center.x + lx, m_center.z + lz);
      Vector3 worldPos = {m_center.x + lx, exactY - 0.08f, m_center.z + lz};

      if (Vector3Distance(worldPos, m_dockPos) < 18.0f)
        continue;
      if (IsPointInsideBuildingFootprint(worldPos, 3.0f))
        continue;

      int cx = (int)floorf(worldPos.x / minTreeSpacing);
      int cz = (int)floorf(worldPos.z / minTreeSpacing);
      bool tooClose = false;
      for (int ox = -1; ox <= 1 && !tooClose; ++ox) {
        for (int oz = -1; oz <= 1 && !tooClose; ++oz) {
          auto it = treeGrid.find(getCellKey(cx + ox, cz + oz));
          if (it == treeGrid.end())
            continue;
          for (const Vector3 &other : it->second) {
            float dx = worldPos.x - other.x;
            float dz = worldPos.z - other.z;
            if (dx * dx + dz * dz < minTreeSpacingSq) {
              tooClose = true;
              break;
            }
          }
        }
      }
      if (tooClose)
        continue;

      treeGrid[getCellKey(cx, cz)].push_back(worldPos);

      TreeInstance t;
      t.meshIndex = rand() % m_naturePack.meshCount;
      t.position = worldPos;
      t.scale = 0.85f + rand01() * 0.75f;
      t.rotY = rand01() * 360.0f;
      t.harvested = false;
      t.chopHits = 0;
      m_trees.push_back(t);

      Vector3 rawSize = m_meshSizes[t.meshIndex];
      float w = rawSize.x * t.scale;
      float propH = rawSize.y * t.scale;
      float d = rawSize.z * t.scale;

      if (propH > 0.6f || fmaxf(w, d) > 1.0f) {
        btCollisionShape *propShape = nullptr;
        PhysicsShapeType shapeType = PhysicsShapeType::BOX;

        float canopyRadius = fmaxf(w, d) * 0.5f;
        float trunkRadius = m_meshTrunkRadii[t.meshIndex] * t.scale;
        bool isTree = (propH > 3.0f) ||
                      (propH > 1.7f && trunkRadius < canopyRadius * 0.55f);

        if (isTree) {
          float rad = Clamp(trunkRadius * 0.85f, 0.25f, 0.85f);
          propShape = new btCylinderShape(btVector3(rad, propH * 0.5f, rad));
          shapeType = PhysicsShapeType::CAPSULE;
        } else {
          propShape = new btBoxShape(btVector3(fmaxf(w * 0.42f, 0.25f),
                                               fmaxf(propH * 0.42f, 0.25f),
                                               fmaxf(d * 0.42f, 0.25f)));
          shapeType = PhysicsShapeType::BOX;
        }

        Vector3 colliderPos = {t.position.x, t.position.y + propH * 0.5f,
                               t.position.z};
        Quaternion colliderRot =
            QuaternionFromEuler(0.0f, t.rotY * DEG2RAD, 0.0f);

        auto propObj = std::make_shared<GameObject>();
        propObj->name = "ISLAND_PROP_COLLIDER";
        propObj->position = colliderPos;
        propObj->rotation = colliderRot;

        propObj->AddComponent<PhysicsComponent>(&m_engine->GetPhysicsSystem(),
                                                propShape, shapeType, 0.0f,
                                                colliderPos, colliderRot);

        m_engine->GetGameObjectManager().AddGameObject(propObj);
        m_treeColliderObjs.push_back(propObj);
      }
    }
  }

  m_generated = true;
}

static void DrawModelShadowAware(const Model &model, Vector3 position,
                                 Vector3 rotAxis, float rotAngleDeg,
                                 Vector3 scale, bool useDepthShader,
                                 Shader depthShader) {
  if (!useDepthShader) {
    DrawModelEx(model, position, rotAxis, rotAngleDeg, scale, WHITE);
    return;
  }

  Matrix matScale = MatrixScale(scale.x, scale.y, scale.z);
  Matrix matRotation = MatrixRotate(rotAxis, rotAngleDeg * DEG2RAD);
  Matrix matTranslation = MatrixTranslate(position.x, position.y, position.z);
  Matrix matTransform =
      MatrixMultiply(MatrixMultiply(matScale, matRotation), matTranslation);
  Matrix worldTransform = MatrixMultiply(model.transform, matTransform);

  for (int i = 0; i < model.meshCount; ++i) {
    int matIdx = model.meshMaterial ? model.meshMaterial[i] : 0;
    Material tempMat = model.materials[matIdx];
    tempMat.shader = depthShader;
    DrawMesh(model.meshes[i], tempMat, worldTransform);
  }
}

void ProceduralIsland::Draw() {
  if (!m_generated || m_visualScale <= 0.01f)
    return;

  float s = m_visualScale;
  Vector3 camPos = m_engine->GetCamera().position;
  auto &renderer = m_engine->GetRenderer();
  const bool useDepthShader =
      renderer.IsInShadowPass() && renderer.GetShadowDepthShader().id > 0;
  Shader depthShader = renderer.GetShadowDepthShader();

  if (m_islandModelLoaded) {
    DrawModelShadowAware(m_islandModel, m_center, Vector3{0.0f, 1.0f, 0.0f},
                         0.0f, Vector3{s, s, s}, useDepthShader, depthShader);
  }

  if (m_dockLoaded) {
    Vector3 scaledDockPos = Vector3Add(
        m_center, Vector3Scale(Vector3Subtract(m_dockPos, m_center), s));
    DrawModelShadowAware(m_dockModel, scaledDockPos,
                         Vector3{0.0f, 1.0f, 0.0f}, 90.0f,
                         Vector3{0.01f * s, 0.01f * s, 0.01f * s},
                         useDepthShader, depthShader);
  }

  for (const auto &inst : m_structures) {
    auto it = m_structureAssets.find(inst.assetKey);
    if (it == m_structureAssets.end() || !it->second.loaded)
      continue;

    Vector3 scaledPos = Vector3Add(
        m_center, Vector3Scale(Vector3Subtract(inst.position, m_center), s));
    Vector3 finalScale = {inst.scale.x * s, inst.scale.y * s, inst.scale.z * s};

    DrawModelShadowAware(it->second.model, scaledPos,
                         Vector3{0.0f, 1.0f, 0.0f}, inst.rotY, finalScale,
                         useDepthShader, depthShader);
  }

  if (m_natureLoaded) {
    const float maxTreeDrawDistSq = 420.0f * 420.0f;
    for (const auto &t : m_trees) {
      if (t.harvested)
        continue;

      Vector3 scaledTreePos = Vector3Add(
          m_center, Vector3Scale(Vector3Subtract(t.position, m_center), s));

      float dx = scaledTreePos.x - camPos.x;
      float dz = scaledTreePos.z - camPos.z;
      if (dx * dx + dz * dz > maxTreeDrawDistSq)
        continue;

      Vector3 p = m_meshPivots[t.meshIndex];
      Matrix m = MatrixTranslate(-p.x, -p.y, -p.z);
      m = MatrixMultiply(m, MatrixScale(t.scale * s, t.scale * s, t.scale * s));
      m = MatrixMultiply(m, MatrixRotateY(t.rotY * DEG2RAD));
      m = MatrixMultiply(m, MatrixTranslate(scaledTreePos.x, scaledTreePos.y,
                                            scaledTreePos.z));

      Material mat =
          m_naturePack.materials[m_naturePack.meshMaterial[t.meshIndex]];
      const bool isRock = (t.meshIndex >= 6 && t.meshIndex <= 9);
      if (isRock) {
        if (useDepthShader) {
          mat.shader = depthShader;
        }
      } else {
        VegetationWindCategory cat = VegetationWindCategory::Tree;
        if (t.meshIndex <= 3) {
          cat = VegetationWindCategory::Grass;
        } else if (t.meshIndex <= 5) {
          cat = VegetationWindCategory::Bush;
        }
        mat.shader = useDepthShader ? renderer.GetVegetationShadowDepthShader()
                                    : renderer.GetVegetationShader();
        renderer.BeginVegetationCategory(cat, useDepthShader);
        renderer.RecordVegetationDraw(
            static_cast<uint64_t>(m_naturePack.meshes[t.meshIndex].triangleCount));
      }
      DrawMesh(m_naturePack.meshes[t.meshIndex], mat, m);
    }
  }
}

void ProceduralIsland::Unload() {
  ClearCurrentIsland();
  if (m_natureLoaded) {
    UnloadModel(m_naturePack);
    m_natureLoaded = false;
  }
  if (m_dockLoaded) {
    UnloadModel(m_dockModel);
    m_dockLoaded = false;
  }
  if (m_dockTriMesh) {
    delete m_dockTriMesh;
    m_dockTriMesh = nullptr;
  }
  for (auto &pair : m_structureAssets) {
    if (pair.second.loaded)
      UnloadModel(pair.second.model);
    if (pair.second.sharedMeshShape) {
      delete pair.second.sharedMeshShape;
      pair.second.sharedMeshShape = nullptr;
    }
    if (pair.second.triMesh) {
      delete pair.second.triMesh;
      pair.second.triMesh = nullptr;
    }
  }
  m_structureAssets.clear();
}
