#include <kimia/Loot.h>

#include <algorithm>

namespace kimia {

u32 collectLoot(LootInventory& inventory, LootStack& stack, const LootLimits& limits) {
  if (inventory.reserve > limits.reserve || inventory.medkits > limits.medkits) return 0U;
  u32* current = nullptr;
  u32 capacity = 0U;
  if (stack.kind == LootKind::Ammo) {
    current = &inventory.reserve;
    capacity = limits.reserve;
  } else if (stack.kind == LootKind::Medkit) {
    current = &inventory.medkits;
    capacity = limits.medkits;
  } else {
    return 0U;
  }
  const u32 taken = std::min(stack.amount, capacity - *current);
  *current += taken;
  stack.amount -= taken;
  return taken;
}

u32 reloadLootWeapon(LootInventory& inventory, u32& magazine, u32 magazineCapacity) {
  // Overlapping storage is not a magazine separate from the inventory.
  if (&magazine == &inventory.reserve || &magazine == &inventory.medkits || magazine > magazineCapacity) return 0U;
  const u32 taken = std::min(inventory.reserve, magazineCapacity - magazine);
  magazine += taken;
  inventory.reserve -= taken;
  return taken;
}

bool useLootMedkit(LootInventory& inventory, u32& health, u32 maxHealth, const LootLimits& limits) {
  if (&health == &inventory.reserve || &health == &inventory.medkits || inventory.reserve > limits.reserve ||
      inventory.medkits > limits.medkits || inventory.medkits == 0U || health == 0U || health >= maxHealth ||
      limits.medkitHeal == 0U) return false;
  health += std::min(limits.medkitHeal, maxHealth - health);
  --inventory.medkits;
  return true;
}

LootInventory makeLootDrop(LootInventory& inventory) {
  const LootInventory contents = inventory;
  inventory = LootInventory{};
  return contents;
}

bool collectLootDrop(LootInventory& receiver, LootInventory& drop, const LootLimits& limits) {
  if (&receiver == &drop || receiver.reserve > limits.reserve || receiver.medkits > limits.medkits) return false;
  LootStack ammo{LootKind::Ammo, drop.reserve};
  LootStack kits{LootKind::Medkit, drop.medkits};
  const u32 ammoTaken = collectLoot(receiver, ammo, limits);
  const u32 kitsTaken = collectLoot(receiver, kits, limits);
  drop.reserve = ammo.amount;
  drop.medkits = kits.amount;
  return ammoTaken != 0U || kitsTaken != 0U;
}

}  // namespace kimia
