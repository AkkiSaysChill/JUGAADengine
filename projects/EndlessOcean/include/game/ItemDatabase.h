#pragma once
#include "engine/asset_loader.hpp"
#include "game/tinyxml2.h"
#include "raylib.h"
#include <string>
#include <unordered_map>
#include <vector>

enum class ItemType { MATERIAL, CONSUMABLE, TOOL, WEAPON, MELEE, BAG };

struct ItemDef {
  std::string id;
  std::string name;
  std::string description;
  std::string modelFile;
  ItemType type = ItemType::MATERIAL;
  float scale = 1.0f;
  int space = 1;
  int stackSize = 3;
  bool unique = false;
  int healAmount = 25;
  int repairAmount = 100;
  int bonusCapacity = 0;
  Model model = {0};
  bool modelLoaded = false;
  bool isFallbackMesh = false;
};

struct CraftingIngredient {
  std::string itemId;
  int count = 1;
};

struct CraftingRecipe {
  std::string resultId;
  int resultCount = 1;
  std::string station = "wb_tools";
  std::vector<CraftingIngredient> ingredients;
};

class ItemDatabase {
public:
  static ItemDatabase &GetInstance() {
    static ItemDatabase instance;
    return instance;
  }

  bool LoadFromAssetLoader(AssetPacking::AssetLoader &assetLoader,
                           Shader shadowShader) {
    Unload();

    auto xmlData = assetLoader.getAssetData("items.xml");
    if (xmlData.empty()) {
      TraceLog(LOG_WARNING, "[ItemDatabase] items.xml not found in items.bin!");
      return false;
    }

    tinyxml2::XMLDocument doc;
    if (doc.Parse(xmlData.data(), xmlData.size()) != tinyxml2::XML_SUCCESS) {
      TraceLog(LOG_ERROR, "[ItemDatabase] Failed to parse items.xml!");
      return false;
    }

    auto *root = doc.FirstChildElement("ItemDatabase");
    if (!root)
      return false;

    if (auto *itemsNode = root->FirstChildElement("Items")) {
      for (auto *el = itemsNode->FirstChildElement("Item"); el != nullptr;
           el = el->NextSiblingElement("Item")) {
        ItemDef def;
        def.id = el->Attribute("id") ? el->Attribute("id") : "";
        def.name = el->Attribute("name") ? el->Attribute("name") : "Unknown";
        def.description =
            el->Attribute("description") ? el->Attribute("description") : "";
        def.modelFile = el->Attribute("model") ? el->Attribute("model") : "";
        def.scale = el->FloatAttribute("scale", 1.0f);
        def.space = el->IntAttribute("space", 1);
        def.unique = el->BoolAttribute("unique", false);
        int defaultStack = def.unique ? 1 : 3;
        def.stackSize = el->IntAttribute("stackSize", defaultStack);
        if (def.unique)
          def.stackSize = 1;
        def.healAmount = el->IntAttribute("healAmount", 25);
        def.repairAmount = el->IntAttribute("repairAmount", 100);
        def.bonusCapacity = el->IntAttribute("bonusCapacity", 0);

        std::string typeStr =
            el->Attribute("type") ? el->Attribute("type") : "";
        if (typeStr == "BAG")
          def.type = ItemType::BAG;
        else if (typeStr == "TOOL")
          def.type = ItemType::TOOL;
        else if (typeStr == "WEAPON")
          def.type = ItemType::WEAPON;
        else if (typeStr == "MELEE")
          def.type = ItemType::MELEE;
        else if (typeStr == "CONSUMABLE")
          def.type = ItemType::CONSUMABLE;
        else
          def.type = ItemType::MATERIAL;

        if (!def.modelFile.empty()) {
          auto modelData = assetLoader.getAssetData(def.modelFile);
          if (!modelData.empty()) {
            def.model = assetLoader.LoadModelFromAssetData(modelData, ".glb");
            for (int i = 0; i < def.model.materialCount; ++i) {
              def.model.materials[i].shader = shadowShader;
            }
            def.modelLoaded = true;
          }
        }

        if (!def.modelLoaded) {
          Mesh cube = GenMeshCube(0.45f, 0.45f, 0.45f);
          def.model = LoadModelFromMesh(cube);
          def.model.materials[0].shader = shadowShader;
          def.modelLoaded = true;
          def.isFallbackMesh = true;
        }

        if (!def.id.empty()) {
          m_items[def.id] = def;
        }
      }
    }

    m_recipes.clear();
    if (auto *recipesNode = root->FirstChildElement("Recipes")) {
      for (auto *el = recipesNode->FirstChildElement("Recipe"); el != nullptr;
           el = el->NextSiblingElement("Recipe")) {
        CraftingRecipe recipe;
        recipe.resultId =
            el->Attribute("resultId") ? el->Attribute("resultId") : "";
        recipe.resultCount = el->IntAttribute("resultCount", 1);
        recipe.station =
            el->Attribute("station") ? el->Attribute("station") : "wb_tools";

        for (auto *ing = el->FirstChildElement("Ingredient"); ing != nullptr;
             ing = ing->NextSiblingElement("Ingredient")) {
          CraftingIngredient ci;
          ci.itemId = ing->Attribute("id") ? ing->Attribute("id") : "";
          ci.count = ing->IntAttribute("count", 1);
          if (!ci.itemId.empty())
            recipe.ingredients.push_back(ci);
        }

        if (!recipe.resultId.empty())
          m_recipes.push_back(recipe);
      }
    }

    TraceLog(LOG_INFO, "[ItemDatabase] Loaded %d items and %d recipes.",
             (int)m_items.size(), (int)m_recipes.size());
    return true;
  }

  const ItemDef *GetItem(const std::string &id) const {
    auto it = m_items.find(id);
    return (it != m_items.end()) ? &it->second : nullptr;
  }

  const std::unordered_map<std::string, ItemDef> &GetAllItems() const {
    return m_items;
  }

  const std::vector<CraftingRecipe> &GetRecipes() const { return m_recipes; }

  void Unload() {
    for (auto &pair : m_items) {
      if (pair.second.modelLoaded) {
        UnloadModel(pair.second.model);
        pair.second.modelLoaded = false;
      }
    }
    m_items.clear();
    m_recipes.clear();
  }

private:
  ItemDatabase() = default;
  std::unordered_map<std::string, ItemDef> m_items;
  std::vector<CraftingRecipe> m_recipes;
};
