#pragma once
#include "engine/Engine.h"
#include "engine/GameObject.h"
#include "engine/PhysicsComponent.h"
#include "game/IslandLayoutConfig.h"
#include "game/IslandLootTables.h"
#include "raylib.h"
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

struct TreeInstance {
  int meshIndex = 0;
  Vector3 position = {0.0f, 0.0f, 0.0f};
  float scale = 1.0f;
  float rotY = 0.0f;
  bool harvested = false;
  int chopHits = 0;
};

struct StructureAsset {
  Model model = {0};
  bool loaded = false;
  float defaultScale = 1.0f;
  Vector3 pivot = {0.0f, 0.0f, 0.0f};
  btTriangleMesh *triMesh = nullptr;
  btBvhTriangleMeshShape *sharedMeshShape = nullptr;
};

struct StructureInstance {
  std::string roleKey;
  std::string assetKey;
  Vector3 position = {0.0f, 0.0f, 0.0f};
  Vector3 scale = {1.0f, 1.0f, 1.0f};
  float rotY = 0.0f;
  bool enterable = false;
  bool isWorkbench = false;
};

struct LootSpawn {
  std::string itemId;
  Vector3 position = {0.0f, 0.0f, 0.0f};
};

class ProceduralIsland {
public:
  void Initialize(Engine *engine);
  void Generate(Vector3 centerPos, unsigned int seed, float radius = 435.0f,
                float maxHeight = 42.0f, int treeCount = 2600,
                int islandIndex = 0, bool *ioRodUnlockedInProgression = nullptr,
                int forcedProfile = -1);
  void Draw();
  void Unload();

  float GetHeightAt(float worldX, float worldZ) const;
  Vector3 GetCenter() const { return m_center; }
  Vector3 GetDockWorldPos() const { return m_dockPos; }
  Vector3 GetShipStopPos() const { return m_shipStopPos; }
  bool IsGenerated() const { return m_generated; }
  IslandProfileType GetProfile() const { return m_activeLayout.profile; }

  const std::vector<StructureInstance> &GetStructures() const {
    return m_structures;
  }
  const std::vector<TreeInstance> &GetTrees() const { return m_trees; }
  const std::vector<LootSpawn> &GetLootSpawns() const { return m_lootSpawns; }
  const std::vector<EncounterZoneConfig> &GetEncounterZones() const {
    return m_encounterZonesWorld;
  }

  void SetVisualScale(float scale) { m_visualScale = Clamp(scale, 0.0f, 1.0f); }
  void HarvestTreeAndSpawnWood(size_t treeIndex, int woodCount);

  const std::string &GetLayoutName() const { return m_activeLayout.name; }

private:
  float SampleHeightLocal(float lx, float lz) const;
  void ClearCurrentIsland();
  void LoadStructureAsset(const std::string &key, const std::string &filename,
                          float defaultScale, bool buildMeshCollider);
  bool IsSpotFlatAndClear(Vector3 localCenter, float minClearance,
                          float maxSlopeDelta, Vector3 &outWorldPos) const;
  bool TryFindFlatSpot(float minRadius, float maxRadius, float minClearance,
                       float maxSlopeDelta, Vector3 &outPos) const;
  void SpawnStructureColliderAndInstance(const StructureSlotConfig &slotCfg,
                                         Vector3 worldPos, float rotY);
  void SpawnWorkbenchAtAnchor(const StructureInstance &ownerInst,
                              const WorkbenchAnchorConfig &anchorCfg);
  bool IsPointOnPath(Vector3 localPos, float extraMargin) const;
  bool IsPointInsideBuildingFootprint(Vector3 worldPos, float margin) const;

  Engine *m_engine = nullptr;

  IslandLayoutConfig m_activeLayout;
  std::vector<LootSpawn> m_lootSpawns;
  std::vector<EncounterZoneConfig> m_encounterZonesWorld;

  Model m_naturePack = {0};
  bool m_natureLoaded = false;
  std::vector<Vector3> m_meshPivots;
  std::vector<Vector3> m_meshSizes;
  std::vector<float> m_meshTrunkRadii;

  Model m_dockModel = {0};
  bool m_dockLoaded = false;
  btTriangleMesh *m_dockTriMesh = nullptr;

  std::unordered_map<std::string, StructureAsset> m_structureAssets;
  std::vector<StructureInstance> m_structures;
  std::vector<std::shared_ptr<GameObject>> m_structureColliderObjs;

  Model m_islandModel = {0};
  bool m_islandModelLoaded = false;
  std::shared_ptr<GameObject> m_islandColliderObj = nullptr;
  btTriangleMesh *m_islandTriMesh = nullptr;
  std::shared_ptr<GameObject> m_dockColliderObj = nullptr;

  std::vector<TreeInstance> m_trees;
  std::vector<std::shared_ptr<GameObject>> m_treeColliderObjs;

  Vector3 m_center = {0.0f, 0.0f, 0.0f};
  Vector3 m_dockPos = {0.0f, 0.0f, 0.0f};
  Vector3 m_shipStopPos = {0.0f, 3.0f, 0.0f};

  unsigned int m_seed = 1337;
  float m_radius = 435.0f;
  float m_maxHeight = 42.0f;
  bool m_generated = false;
  float m_visualScale = 1.0f;
};
