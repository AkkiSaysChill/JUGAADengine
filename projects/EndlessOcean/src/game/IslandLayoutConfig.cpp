#include "game/IslandLayoutConfig.h"
#include <cmath>

IslandLayoutConfig IslandLayoutLibrary::BuildPreset(IslandProfileType profile,
                                                    unsigned int variantSeed) {
  IslandLayoutConfig cfg;
  int variant = (int)(variantSeed % 3u);

  if (profile == IslandProfileType::WILDERNESS) {
    cfg.name = "Wilderness";
    cfg.profile = IslandProfileType::WILDERNESS;
    cfg.settlementLocalCenter = {-95.0f, 0.0f, (variant - 1) * 35.0f};
    cfg.clearingRadius = 10.0f;
    cfg.minFlatSearchRadius = 35.0f;
    cfg.maxFlatSearchRadius = 340.0f;
    cfg.maxSlopeDelta = 2.5f;
    cfg.minClearance = 24.0f;
    cfg.hasCampfire = true;
    cfg.campfireLocalPos = cfg.settlementLocalCenter;
    cfg.extraCampfires = 1;
    cfg.minStructures = 1;
    cfg.maxStructures = 3;
    cfg.minHouses = 0;
    cfg.maxHouses = 0;
    cfg.centerTreeDensityMult = 0.65f;
    cfg.outskirtsTreeDensityMult = 2.20f;
    cfg.outskirtsRadiusStart = 150.0f;

    cfg.structures = {{"cabin",
                       "abandoned_coastal_cabin.glb",
                       {-12.0f, 0.0f, 10.0f},
                       25.0f,
                       {3.2f, 2.2f, 3.2f},
                       {0.0f, 2.2f, 0.0f},
                       false,
                       false,
                       true,
                       1.0f},
                      {"watchtower",
                       "abandoned_coastal_watchtower.glb",
                       {-75.0f, 0.0f, 32.0f},
                       -40.0f,
                       {2.6f, 4.5f, 2.6f},
                       {0.0f, 4.5f, 0.0f},
                       false,
                       false,
                       false,
                       0.50f}};

    cfg.corpseZones = {{{-98.0f, 0.0f, 5.0f}, 5.5f, 2, 4},
                       {{-125.0f, 0.0f, -14.0f}, 6.0f, 2, 4}};

    cfg.lootAnchors = {{"campfire", {-95.0f, 0.0f, 0.0f}, 6.5f, 0.45f},
                       {"wilderness", {-108.0f, 0.0f, 12.0f}, 7.0f, 0.45f},
                       {"wilderness", {-135.0f, 0.0f, -18.0f}, 7.5f, 0.45f}};

    cfg.encounters = {{"wilderness_stalker", {-95.0f, 0.0f, 0.0f}, 24.0f, 1}};

    return cfg;
  }

  if (profile == IslandProfileType::SPECIAL_ISLAND) {
    cfg.name = "SpecialIsland";
    cfg.profile = IslandProfileType::SPECIAL_ISLAND;
    cfg.settlementLocalCenter = {-130.0f, 0.0f, (variant - 1) * 20.0f};
    cfg.clearingRadius = 15.0f;
    cfg.minFlatSearchRadius = 45.0f;
    cfg.maxFlatSearchRadius = 350.0f;
    cfg.maxSlopeDelta = 2.4f;
    cfg.minClearance = 34.0f;
    cfg.hasCampfire = true;
    cfg.campfireLocalPos = {-130.0f, 0.0f, 26.0f};
    cfg.extraCampfires = 2;
    cfg.minStructures = 2;
    cfg.maxStructures = 4;
    cfg.minHouses = 0;
    cfg.maxHouses = 0;
    cfg.centerTreeDensityMult = 0.18f;
    cfg.outskirtsTreeDensityMult = 2.20f;
    cfg.outskirtsRadiusStart = 175.0f;

    cfg.structures = {{"village_district",
                       "abandoned_village.glb",
                       {0.0f, 0.0f, 0.0f},
                       0.0f,
                       {18.0f, 4.0f, 18.0f},
                       {0.0f, 4.0f, 0.0f},
                       true,
                       false,
                       true,
                       1.0f},
                      {"watchtower",
                       "abandoned_coastal_watchtower.glb",
                       {-38.0f, 0.0f, 28.0f},
                       55.0f,
                       {2.6f, 4.5f, 2.6f},
                       {0.0f, 4.5f, 0.0f},
                       false,
                       false,
                       true,
                       1.0f},
                      {"workshop",
                       "abandoned_coastal_workshop.glb",
                       {36.0f, 0.0f, 26.0f},
                       -75.0f,
                       {4.4f, 2.6f, 4.4f},
                       {0.0f, 2.6f, 0.0f},
                       false,
                       true,
                       false,
                       0.80f}};

    cfg.workbenchAnchors = {
        {"wb_ship", "workshop", {-1.0f, 0.15f, -0.8f}, 0.0f}};

    cfg.corpseZones = {{{-96.0f, 0.0f, -22.0f}, 6.0f, 4, 6},
                       {{-130.0f, 0.0f, 30.0f}, 5.5f, 3, 5},
                       {{-165.0f, 0.0f, -8.0f}, 6.5f, 3, 5}};

    cfg.paths = {{{220.0f, 0.0f, 0.0f}, {-130.0f, 0.0f, 0.0f}, 3.0f},
                 {{-130.0f, 0.0f, 0.0f}, {-96.0f, 0.0f, -26.0f}, 2.4f},
                 {{-130.0f, 0.0f, 0.0f}, {-94.0f, 0.0f, 26.0f}, 2.4f}};

    cfg.treeExclusions = {{{-130.0f, 0.0f, 0.0f}, 52.0f}};

    cfg.lootAnchors = {{"campfire", {-130.0f, 0.0f, 26.0f}, 7.5f, 0.45f},
                       {"special", {-96.0f, 0.0f, -22.0f}, 6.5f, 0.45f},
                       {"workshop", {-94.0f, 0.0f, 26.0f}, 6.0f, 0.45f},
                       {"house", {-130.0f, 0.0f, 0.0f}, 14.0f, 0.45f}};

    cfg.encounters = {{"signal_anomaly", {-96.0f, 0.0f, -26.0f}, 26.0f, 2}};

    return cfg;
  }

  // ABANDONED_SETTLEMENT: places abandoned_village.glb (which already contains
  // roads & houses) plus workshop, medical room, storage depot, optional
  // watchtower, campfires, corpses & loot
  float rotShift = (variant == 1) ? 15.0f : ((variant == 2) ? -15.0f : 0.0f);
  cfg.name = "AbandonedSettlement";
  cfg.profile = IslandProfileType::ABANDONED_SETTLEMENT;
  cfg.settlementLocalCenter = {-120.0f, 0.0f, (variant - 1) * 25.0f};
  cfg.clearingRadius = 16.0f;
  cfg.minFlatSearchRadius = 45.0f;
  cfg.maxFlatSearchRadius = 360.0f;
  cfg.maxSlopeDelta = 2.4f;
  cfg.minClearance = 34.0f;
  cfg.hasCampfire = true;
  cfg.campfireLocalPos = {-120.0f, 0.0f, 34.0f};
  cfg.extraCampfires = 3;
  cfg.minHouses = 0;
  cfg.maxHouses = 0;
  cfg.centerTreeDensityMult = 0.12f;
  cfg.outskirtsTreeDensityMult = 2.15f;
  cfg.outskirtsRadiusStart = 180.0f;

  cfg.structures = {// Pre-laid-out village district model (roads & houses
                    // already inside abandoned_village.glb)
                    {"village_district",
                     "abandoned_village.glb",
                     {0.0f, 0.0f, 0.0f},
                     rotShift,
                     {18.0f, 4.0f, 18.0f},
                     {0.0f, 4.0f, 0.0f},
                     true,
                     false,
                     true,
                     1.0f},
                    // 1. Enterable Workshop
                    {"workshop",
                     "abandoned_coastal_workshop.glb",
                     {36.0f, 0.0f, -24.0f},
                     -35.0f + rotShift,
                     {4.4f, 2.6f, 4.4f},
                     {0.0f, 2.6f, 0.0f},
                     false,
                     true,
                     true,
                     1.0f},
                    // 2. Broken Medical Room
                    {"medical_room",
                     "abandoned_medical_room.glb",
                     {-38.0f, 0.0f, -24.0f},
                     35.0f + rotShift,
                     {3.8f, 2.4f, 3.8f},
                     {0.0f, 2.4f, 0.0f},
                     false,
                     false,
                     true,
                     1.0f},
                    // 3. Storage Depot
                    {"storage",
                     "abandoned_coastal_storage_depot.glb",
                     {36.0f, 0.0f, 28.0f},
                     145.0f + rotShift,
                     {4.2f, 2.6f, 4.2f},
                     {0.0f, 2.6f, 0.0f},
                     false,
                     false,
                     true,
                     1.0f},
                    // Optional Watchtower
                    {"watchtower",
                     "abandoned_coastal_watchtower.glb",
                     {-44.0f, 0.0f, 28.0f},
                     70.0f + rotShift,
                     {2.6f, 4.5f, 2.6f},
                     {0.0f, 4.5f, 0.0f},
                     false,
                     false,
                     false,
                     0.75f}};

  cfg.workbenchAnchors = {
      {"wb_ship", "workshop", {-1.0f, 0.15f, -0.8f}, 0.0f},
      {"wb_medical", "medical_room", {-0.8f, 0.15f, 0.6f}, 0.0f},
      {"wb_tools", "storage", {0.9f, 0.15f, -0.7f}, 0.0f}};

  cfg.corpseZones = {{{-120.0f, 0.0f, 38.0f}, 6.5f, 4, 6},
                     {{-158.0f, 0.0f, -20.0f}, 6.5f, 4, 6},
                     {{-84.0f, 0.0f, 24.0f}, 6.5f, 4, 5},
                     {{-120.0f, 0.0f, -34.0f}, 6.0f, 3, 5}};

  cfg.paths = {{{240.0f, 0.0f, 0.0f}, {-120.0f, 0.0f, 0.0f}, 3.0f},
               {{-120.0f, 0.0f, 0.0f}, {-84.0f, 0.0f, -24.0f}, 2.4f},
               {{-120.0f, 0.0f, 0.0f}, {-158.0f, 0.0f, -24.0f}, 2.4f},
               {{-120.0f, 0.0f, 0.0f}, {-84.0f, 0.0f, 28.0f}, 2.4f}};

  cfg.treeExclusions = {{{-120.0f, 0.0f, 0.0f}, 56.0f}};

  cfg.lootAnchors = {{"campfire", {-120.0f, 0.0f, 34.0f}, 8.0f, 0.45f},
                     {"campfire", {-148.0f, 0.0f, 18.0f}, 7.0f, 0.45f},
                     {"house", {-120.0f, 0.0f, 0.0f}, 15.0f, 0.45f},
                     {"workshop", {-84.0f, 0.0f, -24.0f}, 6.5f, 0.45f},
                     {"medical", {-158.0f, 0.0f, -24.0f}, 6.0f, 0.45f},
                     {"storage", {-84.0f, 0.0f, 28.0f}, 6.5f, 0.45f}};

  cfg.encounters = {{"settlement_lurker", {-120.0f, 0.0f, 0.0f}, 28.0f, 2},
                    {"med_ward_echo", {-158.0f, 0.0f, -24.0f}, 18.0f, 1}};

  return cfg;
}
