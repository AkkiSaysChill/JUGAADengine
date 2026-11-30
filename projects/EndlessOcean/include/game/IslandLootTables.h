#pragma once
#include <string>
#include <vector>

struct WeightedLootEntry {
  std::string itemId;
  float weight = 1.0f;
  int minCount = 1;
  int maxCount = 1;
};

struct ZoneLootTable {
  std::string zoneTag;
  int minRolls = 1;
  int maxRolls = 2;
  std::vector<WeightedLootEntry> entries;
};

struct ProgressionLootContext {
  int islandIndex = 0; // 0 = first island
  bool axeSpawnedThisIsland = false;
  bool fishingRodSpawnedThisIsland = false;
  bool fishingRodUnlockedInProgression = false;
};

class IslandLootTables {
public:
  static const ZoneLootTable &GetTableForZone(const std::string &zoneTag);
  static std::string RollItemForZone(const std::string &zoneTag,
                                     ProgressionLootContext &prog, float roll01,
                                     float pick01);
};
