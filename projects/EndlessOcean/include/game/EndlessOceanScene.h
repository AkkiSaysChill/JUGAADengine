#pragma once

#include "engine/Scene3D.h"
#include "game/InventorySystem.h"
#include "game/ItemDatabase.h"
#include "game/Player.h"
#include "game/ProceduralIsland.h"
#include "game/ToonOcean.h"
#include "raylib.h"
#include <memory>
#include <string>
#include <vector>

class GameObject;

enum class VoyageState {
  SAILING,   // Ship is roaming through the Bermuda Triangle toward an island
  EXPLORING, // Ship is docked; countdown timer is running
  DEPARTING
};

enum class ShipCondition {
  HEALTHY,  // 500 - 350: Normal sailing
  DAMAGED,  // 349 - 200: Reduced movement speed
  CRITICAL, // 199 - 1:   Ship completely stops
  DESTROYED // 0:         Ship sinks, game over
};

struct WorldPickup {
  std::string itemId;
  Vector3 position;
  float interactRadius = 1.8f;
  bool collected = false;
};

class EndlessOceanScene : public Scene3D {
public:
  EndlessOceanScene();
  ~EndlessOceanScene() override;

  void Initialize(Engine *engine) override;
  void Update(float deltaTime) override;
  void DrawOpaque3D() override;
  void Draw3D() override;
  void Draw() override;
  void Shutdown() override;

private:
  Engine *m_engine = nullptr;
  std::shared_ptr<GameObject> m_sampleObject;
  Model m_sampleModel = {0};
  bool m_modelLoaded = false;

  std::vector<WorldPickup> m_worldPickups;
  int m_hoveredPickupIdx = -1;
  int m_hoveredTreeIdx = -1;
  std::vector<int> m_treeChopHits;
  float m_chopFeedbackTimer = 0.0f;

  std::shared_ptr<GameObject> m_boatObject = nullptr;
  Model m_boatModel = {0};
  bool m_boatLoaded = false;
  btTriangleMesh *m_boatTriMesh = nullptr;

  Player m_player;
  InventorySystem m_inventory;
  bool m_inventoryOpen = false;
  int m_selectedInventorySlot = -1;

  ToonOcean m_ocean;

  ProceduralIsland m_island;
  VoyageState m_voyageState = VoyageState::SAILING;
  float m_shipSpeed = 14.0f;
  float m_scoutTimer = 120.0f;
  unsigned int m_islandSeed = 1001;
  int m_islandIndex = 0;
  int m_debugProfileCycle = 1;
  bool m_rodUnlockedInProgression = false;

  bool m_canBoardShip = false;

  float m_boatBaseY = -3.0f;
  float m_shipYaw = 0.0f;
  float m_departTargetYaw = 0.0f;
  float m_islandRadius = 435.0f;
  float m_islandMaxHeight = 42.0f;
  int m_islandTreeCount = 2600;

  ShipCondition GetShipCondition() const;

  float m_shipHealth = 500.0f;
  float m_shipMaxHealth = 500.0f;
  float m_sinkOffset = 0.0f;
  bool m_gameOver = false;

  void SyncIslandLoot();
  std::string m_nearbyWorkbench;
  bool m_craftingOpen = false;

  bool CanCraftRecipe(const CraftingRecipe &recipe) const;
  bool CraftRecipe(const CraftingRecipe &recipe);
  void DrawInventoryOverlay();
  void DrawCraftingOverlay();
  bool m_showIslandDebug = true;

  bool m_playerOnShip = true;
  Vector3 m_shipLocalPos = {2.0f, 7.2f,
                            2.0f}; // Player's position in boat-local space
  float m_shipLocalVelY = 0.0f;
};
