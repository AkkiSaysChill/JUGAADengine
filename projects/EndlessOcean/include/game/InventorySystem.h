#pragma once
#include "game/ItemDatabase.h"
#include <string>
#include <vector>

struct InventorySlot {
  std::string itemId;
  int count = 0;
  int maxStack = 1;
  bool unique = false;

  bool IsEmpty() const { return itemId.empty() || count <= 0; }
  void Clear() {
    itemId.clear();
    count = 0;
    maxStack = 1;
    unique = false;
  }
};

class InventorySystem {
public:
  static constexpr int QUICK_SLOTS = 4;
  static constexpr int BACKPACK_SLOTS = 8;
  static constexpr int MAX_TOTAL_SLOTS = QUICK_SLOTS + BACKPACK_SLOTS;

  InventorySystem();

  void SetBackpackEquipped(bool equipped);
  bool HasBackpackEquipped() const { return m_backpackEquipped; }
  int GetActiveSlotCount() const;

  int GetSelectedQuickSlot() const { return m_selectedQuickSlot; }
  void SelectQuickSlot(int index);

  const std::string &GetEquippedItemId() const { return m_equippedItemId; }
  bool IsItemEquipped(const std::string &itemId) const {
    return m_equippedItemId == itemId;
  }
  void EquipSlot(int slotIndex);
  void UnequipItem();

  const InventorySlot &GetSlot(int index) const;
  const std::vector<InventorySlot> &GetSlots() const { return m_slots; }

  int CountItem(const std::string &itemId) const;
  bool HasUniqueItem(const std::string &itemId) const;
  int CanAcceptAmount(const std::string &itemId, int amount) const;

  bool AddItem(const std::string &itemId, int amount, int *outAdded = nullptr);
  bool RemoveItem(const std::string &itemId, int amount);
  bool RemoveFromSlot(int slotIndex, int amount);

  bool MoveSlot(int fromIdx, int toIdx);
  bool MergeSlots(int fromIdx, int toIdx);
  bool SplitSlot(int slotIndex, int splitCount);
  bool DiscardSlot(int slotIndex, int count);

  const std::string &GetLastStatus() const { return m_lastStatus; }
  void SetStatus(const std::string &msg) { m_lastStatus = msg; }

private:
  int ResolveMaxStack(const std::string &itemId, bool &outUnique) const;

  std::vector<InventorySlot> m_slots;
  bool m_backpackEquipped = false;
  int m_selectedQuickSlot = 0;
  std::string m_equippedItemId;
  std::string m_lastStatus;
};
