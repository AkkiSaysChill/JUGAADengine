#pragma once
#include "raylib.h"
#include <string>
#include <vector>

enum class IslandProfileType {
  WILDERNESS,
  ABANDONED_SETTLEMENT,
  SPECIAL_ISLAND
};

struct StructureSlotConfig {
  std::string roleKey;
  std::string assetFilename;
  Vector3 localOffset = {0.0f, 0.0f, 0.0f};
  float yawDeg = 0.0f;
  Vector3 colliderHalfExtents = {3.5f, 2.5f, 3.5f};
  Vector3 colliderLocalOffset = {0.0f, 2.5f, 0.0f};
  bool useMeshCollider = false;
  bool enterable = false;
  bool required = true;
  float spawnChance = 1.0f;
};

struct WorkbenchAnchorConfig {
  std::string stationKey;
  std::string ownerRoleKey;
  Vector3 localAnchor = {0.0f, 0.0f, 0.0f};
  float yawOffsetDeg = 0.0f;
};

struct LootAnchorConfig {
  std::string zoneTag;
  Vector3 localOffset = {0.0f, 0.0f, 0.0f};
  float radius = 3.0f;
  float minHeightAboveGround = 0.45f;
};

struct CorpseZoneConfig {
  Vector3 localCenter = {0.0f, 0.0f, 0.0f};
  float radius = 5.0f;
  int minCorpses = 3;
  int maxCorpses = 5;
};

struct PathSegmentConfig {
  Vector3 startLocal = {0.0f, 0.0f, 0.0f};
  Vector3 endLocal = {0.0f, 0.0f, 0.0f};
  float halfWidth = 2.6f;
};

struct ExclusionZoneConfig {
  Vector3 localCenter = {0.0f, 0.0f, 0.0f};
  float radius = 14.0f;
};

struct EncounterZoneConfig {
  std::string tag;
  Vector3 localCenter = {0.0f, 0.0f, 0.0f};
  float radius = 18.0f;
  int intensity = 1;
};

struct IslandLayoutConfig {
  std::string name;
  IslandProfileType profile = IslandProfileType::ABANDONED_SETTLEMENT;

  Vector3 settlementLocalCenter = {-120.0f, 0.0f, 0.0f};
  float clearingRadius = 16.0f;
  float minFlatSearchRadius = 45.0f;
  float maxFlatSearchRadius = 360.0f;
  float maxSlopeDelta = 2.4f;
  float minClearance = 34.0f;

  bool hasCampfire = true;
  Vector3 campfireLocalPos = {-120.0f, 0.0f, 0.0f};
  int extraCampfires = 3;

  int minStructures = 1;
  int maxStructures = 3;
  int minHouses = 0;
  int maxHouses = 0;

  float centerTreeDensityMult = 0.12f;
  float outskirtsTreeDensityMult = 2.15f;
  float outskirtsRadiusStart = 180.0f;

  std::vector<StructureSlotConfig> structures;
  std::vector<WorkbenchAnchorConfig> workbenchAnchors;
  std::vector<LootAnchorConfig> lootAnchors;
  std::vector<CorpseZoneConfig> corpseZones;
  std::vector<PathSegmentConfig> paths;
  std::vector<ExclusionZoneConfig> treeExclusions;
  std::vector<EncounterZoneConfig> encounters;
};

class IslandLayoutLibrary {
public:
  static IslandLayoutConfig BuildPreset(IslandProfileType profile,
                                        unsigned int variantSeed);
};
