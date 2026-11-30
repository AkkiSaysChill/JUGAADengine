#include "game/InventorySystem.h"
#include <algorithm>

InventorySystem::InventorySystem() : m_slots(MAX_TOTAL_SLOTS) {}

void InventorySystem::SetBackpackEquipped(bool equipped) {
  m_backpackEquipped = equipped;
  if (!m_backpackEquipped) {
    for (int i = QUICK_SLOTS; i < MAX_TOTAL_SLOTS; ++i) {
      if (!m_slots[i].IsEmpty()) {
        if (m_slots[i].itemId == m_equippedItemId) {
          m_equippedItemId.clear();
        }
        m_slots[i].Clear();
      }
    }
  }
}

int InventorySystem::GetActiveSlotCount() const {
  return m_backpackEquipped ? MAX_TOTAL_SLOTS : QUICK_SLOTS;
}

void InventorySystem::SelectQuickSlot(int index) {
  if (index < 0 || index >= QUICK_SLOTS)
    return;
  m_selectedQuickSlot = index;
  if (!m_slots[index].IsEmpty()) {
    m_equippedItemId = m_slots[index].itemId;
  } else {
    m_equippedItemId.clear();
  }
}

void InventorySystem::EquipSlot(int slotIndex) {
  int activeCount = GetActiveSlotCount();
  if (slotIndex < 0 || slotIndex >= activeCount)
    return;
  if (m_slots[slotIndex].IsEmpty())
    return;

  m_equippedItemId = m_slots[slotIndex].itemId;
  if (slotIndex < QUICK_SLOTS) {
    m_selectedQuickSlot = slotIndex;
  }
  m_lastStatus = "Equipped " + m_slots[slotIndex].itemId;
}

void InventorySystem::UnequipItem() { m_equippedItemId.clear(); }

const InventorySlot &InventorySystem::GetSlot(int index) const {
  static InventorySlot empty;
  if (index < 0 || index >= MAX_TOTAL_SLOTS)
    return empty;
  return m_slots[index];
}

int InventorySystem::ResolveMaxStack(const std::string &itemId,
                                     bool &outUnique) const {
  const ItemDef *def = ItemDatabase::GetInstance().GetItem(itemId);
  if (def) {
    outUnique = def->unique || (def->type == ItemType::TOOL) ||
                (def->type == ItemType::MELEE) ||
                (def->type == ItemType::WEAPON);
    return outUnique ? 1 : std::max(1, def->stackSize);
  }
  outUnique = false;
  return 3;
}

int InventorySystem::CountItem(const std::string &itemId) const {
  int total = 0;
  int activeCount = GetActiveSlotCount();
  for (int i = 0; i < activeCount; ++i) {
    if (!m_slots[i].IsEmpty() && m_slots[i].itemId == itemId) {
      total += m_slots[i].count;
    }
  }
  return total;
}

bool InventorySystem::HasUniqueItem(const std::string &itemId) const {
  for (int i = 0; i < MAX_TOTAL_SLOTS; ++i) {
    if (!m_slots[i].IsEmpty() && m_slots[i].itemId == itemId) {
      return true;
    }
  }
  return false;
}

int InventorySystem::CanAcceptAmount(const std::string &itemId,
                                     int amount) const {
  if (amount <= 0 || itemId.empty())
    return 0;

  bool isUnique = false;
  int maxStack = ResolveMaxStack(itemId, isUnique);
  if (isUnique && HasUniqueItem(itemId)) {
    return 0;
  }

  int capacity = 0;
  int activeCount = GetActiveSlotCount();
  for (int i = 0; i < activeCount; ++i) {
    if (m_slots[i].IsEmpty()) {
      capacity += maxStack;
    } else if (!isUnique && m_slots[i].itemId == itemId &&
               m_slots[i].count < maxStack) {
      capacity += (maxStack - m_slots[i].count);
    }
  }
  return std::min(amount, capacity);
}

bool InventorySystem::AddItem(const std::string &itemId, int amount,
                              int *outAdded) {
  if (outAdded)
    *outAdded = 0;
  if (amount <= 0 || itemId.empty())
    return false;

  bool isUnique = false;
  int maxStack = ResolveMaxStack(itemId, isUnique);

  if (isUnique && HasUniqueItem(itemId)) {
    m_lastStatus = "Already carrying unique item.";
    return false;
  }

  int accepted = CanAcceptAmount(itemId, amount);
  if (accepted <= 0) {
    m_lastStatus = "Inventory full.";
    return false;
  }

  int remaining = accepted;
  int activeCount = GetActiveSlotCount();

  // First merge into existing partial stacks
  if (!isUnique) {
    for (int i = 0; i < activeCount && remaining > 0; ++i) {
      if (!m_slots[i].IsEmpty() && m_slots[i].itemId == itemId &&
          m_slots[i].count < maxStack) {
        int spaceLeft = maxStack - m_slots[i].count;
        int addHere = std::min(spaceLeft, remaining);
        m_slots[i].count += addHere;
        remaining -= addHere;
      }
    }
  }

  // Then fill empty active slots
  for (int i = 0; i < activeCount && remaining > 0; ++i) {
    if (m_slots[i].IsEmpty()) {
      int putHere = isUnique ? 1 : std::min(maxStack, remaining);
      m_slots[i].itemId = itemId;
      m_slots[i].count = putHere;
      m_slots[i].maxStack = maxStack;
      m_slots[i].unique = isUnique;
      remaining -= putHere;
    }
  }

  int actuallyAdded = accepted - remaining;
  if (outAdded)
    *outAdded = actuallyAdded;
  return actuallyAdded > 0;
}

bool InventorySystem::RemoveItem(const std::string &itemId, int amount) {
  if (amount <= 0 || CountItem(itemId) < amount)
    return false;

  int remaining = amount;
  int activeCount = GetActiveSlotCount();
  for (int i = activeCount - 1; i >= 0 && remaining > 0; --i) {
    if (!m_slots[i].IsEmpty() && m_slots[i].itemId == itemId) {
      int take = std::min(m_slots[i].count, remaining);
      m_slots[i].count -= take;
      remaining -= take;
      if (m_slots[i].count <= 0) {
        if (m_slots[i].itemId == m_equippedItemId && CountItem(itemId) == 0) {
          m_equippedItemId.clear();
        }
        m_slots[i].Clear();
      }
    }
  }
  return remaining == 0;
}

bool InventorySystem::RemoveFromSlot(int slotIndex, int amount) {
  int activeCount = GetActiveSlotCount();
  if (slotIndex < 0 || slotIndex >= activeCount || amount <= 0)
    return false;
  if (m_slots[slotIndex].IsEmpty() || m_slots[slotIndex].count < amount)
    return false;

  std::string id = m_slots[slotIndex].itemId;
  m_slots[slotIndex].count -= amount;
  if (m_slots[slotIndex].count <= 0) {
    m_slots[slotIndex].Clear();
    if (CountItem(id) == 0 && m_equippedItemId == id) {
      m_equippedItemId.clear();
    }
  }
  return true;
}

bool InventorySystem::MoveSlot(int fromIdx, int toIdx) {
  int activeCount = GetActiveSlotCount();
  if (fromIdx < 0 || fromIdx >= activeCount || toIdx < 0 ||
      toIdx >= activeCount || fromIdx == toIdx) {
    return false;
  }
  if (m_slots[fromIdx].IsEmpty())
    return false;

  if (!m_slots[toIdx].IsEmpty() &&
      m_slots[fromIdx].itemId == m_slots[toIdx].itemId &&
      !m_slots[fromIdx].unique) {
    return MergeSlots(fromIdx, toIdx);
  }

  std::swap(m_slots[fromIdx], m_slots[toIdx]);
  return true;
}

bool InventorySystem::MergeSlots(int fromIdx, int toIdx) {
  int activeCount = GetActiveSlotCount();
  if (fromIdx < 0 || fromIdx >= activeCount || toIdx < 0 ||
      toIdx >= activeCount || fromIdx == toIdx) {
    return false;
  }
  InventorySlot &src = m_slots[fromIdx];
  InventorySlot &dst = m_slots[toIdx];
  if (src.IsEmpty() || dst.IsEmpty() || src.itemId != dst.itemId ||
      src.unique) {
    return false;
  }

  int space = dst.maxStack - dst.count;
  if (space <= 0)
    return false;

  int moveAmt = std::min(space, src.count);
  dst.count += moveAmt;
  src.count -= moveAmt;
  if (src.count <= 0) {
    src.Clear();
  }
  return moveAmt > 0;
}

bool InventorySystem::SplitSlot(int slotIndex, int splitCount) {
  int activeCount = GetActiveSlotCount();
  if (slotIndex < 0 || slotIndex >= activeCount || splitCount <= 0)
    return false;

  InventorySlot &src = m_slots[slotIndex];
  if (src.IsEmpty() || src.unique || src.count <= splitCount)
    return false;

  int emptyIdx = -1;
  for (int i = 0; i < activeCount; ++i) {
    if (m_slots[i].IsEmpty()) {
      emptyIdx = i;
      break;
    }
  }
  if (emptyIdx == -1) {
    m_lastStatus = "No free slot to split stack.";
    return false;
  }

  src.count -= splitCount;
  m_slots[emptyIdx] = {src.itemId, splitCount, src.maxStack, false};
  return true;
}

bool InventorySystem::DiscardSlot(int slotIndex, int count) {
  int activeCount = GetActiveSlotCount();
  if (slotIndex < 0 || slotIndex >= activeCount)
    return false;
  InventorySlot &slot = m_slots[slotIndex];
  if (slot.IsEmpty())
    return false;

  int dropAmt = (count <= 0 || count > slot.count) ? slot.count : count;
  return RemoveFromSlot(slotIndex, dropAmt);
}
