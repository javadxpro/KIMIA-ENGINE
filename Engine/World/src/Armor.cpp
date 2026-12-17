#include <kimia/Armor.h>

#include <algorithm>

namespace kimia {

u32 collectArmor(u32& durability, u32& pickup, u32 capacity) {
  if (&durability == &pickup || durability > capacity) return 0U;
  const u32 transferred = std::min(pickup, capacity - durability);
  durability += transferred;
  pickup -= transferred;
  return transferred;
}

u32 armorDamage(u32 damage, u32& durability, u32 percent) {
  if (percent > 100U) return damage;
  const u32 desired = static_cast<u32>(static_cast<u64>(damage) * percent / 100U);
  const u32 blocked = std::min(desired, durability);
  durability -= blocked;
  return damage - blocked;
}

}  // namespace kimia
