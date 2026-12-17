#pragma once

#include <kimia/Types.h>

namespace kimia {

// Small, renderer-independent inventory primitives. Items remain on the
// ground if the inventory can only take part of a stack.
enum class LootKind { Ammo, Medkit };
struct LootStack { LootKind kind = LootKind::Ammo; u32 amount = 0U; };
struct LootInventory { u32 reserve = 0U; u32 medkits = 0U; };
struct LootLimits { u32 reserve = 0U; u32 medkits = 0U; u32 medkitHeal = 0U; };

// Return the quantity transferred. Invalid inventory/kind leaves all inputs
// unchanged. Caller owns the stack and its persistence/lifetime.
u32 collectLoot(LootInventory& inventory, LootStack& stack, const LootLimits& limits);
// Transfer reserve to a separate magazine, capped by its capacity; returns rounds moved.
// An aliased inventory member is invalid and is never modified.
u32 reloadLootWeapon(LootInventory& inventory, u32& magazine, u32 magazineCapacity);
// A kit never revives or wastes itself at full/invalid health. Health must be
// stored separately from both inventory members.
bool useLootMedkit(LootInventory& inventory, u32& health, u32 maxHealth, const LootLimits& limits);

// Move a fighter's reserve and kits into a runtime drop. Equipped magazine
// rounds are deliberately separate and are not included in this operation.
LootInventory makeLootDrop(LootInventory& inventory);
// Collect what fits; a partially collected drop retains the rest. Returns
// false and changes nothing for an invalid receiver or aliased inventories.
bool collectLootDrop(LootInventory& receiver, LootInventory& drop, const LootLimits& limits);

}  // namespace kimia
