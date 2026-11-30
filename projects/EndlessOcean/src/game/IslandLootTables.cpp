#include "game/IslandLootTables.h"

namespace {
const ZoneLootTable &HouseTable() {
  static const ZoneLootTable t = {"house",
                                  1,
                                  3,
                                  {{"fiber", 0.28f, 1, 1},
                                   {"rope", 0.24f, 1, 1},
                                   {"scrap_metal", 0.22f, 1, 1},
                                   {"alcohol", 0.16f, 1, 1},
                                   {"bandage", 0.10f, 1, 1}}};
  return t;
}

const ZoneLootTable &WorkshopTable() {
  static const ZoneLootTable t = {"workshop",
                                  2,
                                  3,
                                  {{"scrap_metal", 0.34f, 1, 1},
                                   {"wood", 0.32f, 1, 1},
                                   {"rope", 0.20f, 1, 1},
                                   {"ship_spare_part", 0.14f, 1, 1}}};
  return t;
}

const ZoneLootTable &MedicalTable() {
  static const ZoneLootTable t = {
      "medical", 1, 2, {{"bandage", 0.55f, 1, 1}, {"alcohol", 0.45f, 1, 1}}};
  return t;
}

const ZoneLootTable &StorageTable() {
  static const ZoneLootTable t = {"storage",
                                  2,
                                  3,
                                  {{"wood", 0.28f, 1, 1},
                                   {"scrap_metal", 0.28f, 1, 1},
                                   {"rope", 0.20f, 1, 1},
                                   {"ship_spare_part", 0.14f, 1, 1},
                                   {"fishing_rod", 0.05f, 1, 1},
                                   {"axe", 0.05f, 1, 1}}};
  return t;
}

const ZoneLootTable &CampfireTable() {
  static const ZoneLootTable t = {"campfire",
                                  2,
                                  4,
                                  {{"wood", 0.28f, 1, 1},
                                   {"scrap_metal", 0.24f, 1, 1},
                                   {"fiber", 0.22f, 1, 1},
                                   {"rope", 0.14f, 1, 1},
                                   {"alcohol", 0.08f, 1, 1},
                                   {"bandage", 0.04f, 1, 1}}};
  return t;
}

const ZoneLootTable &DefaultZoneTable() {
  static const ZoneLootTable t = {"wilderness",
                                  1,
                                  2,
                                  {{"wood", 0.30f, 1, 1},
                                   {"fiber", 0.26f, 1, 1},
                                   {"rope", 0.20f, 1, 1},
                                   {"scrap_metal", 0.16f, 1, 1},
                                   {"alcohol", 0.08f, 1, 1}}};
  return t;
}
} // namespace

const ZoneLootTable &
IslandLootTables::GetTableForZone(const std::string &zoneTag) {
  if (zoneTag == "house" || zoneTag == "cabin")
    return HouseTable();
  if (zoneTag == "workshop")
    return WorkshopTable();
  if (zoneTag == "medical" || zoneTag == "medical_room")
    return MedicalTable();
  if (zoneTag == "storage")
    return StorageTable();
  if (zoneTag == "campfire" || zoneTag == "corpse")
    return CampfireTable();
  return DefaultZoneTable();
}

std::string IslandLootTables::RollItemForZone(const std::string &zoneTag,
                                              ProgressionLootContext &prog,
                                              float roll01, float pick01) {
  // Guarantee an axe on the first island to prevent gathering softlocks
  if (prog.islandIndex <= 0 && !prog.axeSpawnedThisIsland &&
      (zoneTag == "workshop" || zoneTag == "storage" || zoneTag == "campfire" ||
       zoneTag == "wilderness" || zoneTag == "special")) {
    prog.axeSpawnedThisIsland = true;
    return "axe";
  }

  // Ensure a fishing rod appears early enough (island 0 or 1), rare on later
  // islands
  if (!prog.fishingRodUnlockedInProgression && prog.islandIndex <= 1 &&
      !prog.fishingRodSpawnedThisIsland &&
      (zoneTag == "storage" || zoneTag == "workshop" || zoneTag == "special")) {
    prog.fishingRodSpawnedThisIsland = true;
    prog.fishingRodUnlockedInProgression = true;
    return "fishing_rod";
  }

  // Rare tool spawns on later islands
  float rareThreshold = (prog.islandIndex <= 1) ? 0.08f : 0.025f;
  if (roll01 < rareThreshold) {
    if (pick01 < 0.55f) {
      prog.fishingRodSpawnedThisIsland = true;
      prog.fishingRodUnlockedInProgression = true;
      return "fishing_rod";
    } else if (!prog.axeSpawnedThisIsland) {
      prog.axeSpawnedThisIsland = true;
      return "axe";
    }
  }

  const ZoneLootTable &tbl = GetTableForZone(zoneTag);
  float totalW = 0.0f;
  for (const auto &e : tbl.entries)
    totalW += e.weight;
  if (totalW <= 0.0f)
    return "wood";

  float cursor = pick01 * totalW;
  for (const auto &e : tbl.entries) {
    cursor -= e.weight;
    if (cursor <= 0.0f)
      return e.itemId;
  }
  return tbl.entries.back().itemId;
}
