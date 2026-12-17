#pragma once

#include <kimia/Types.h>

namespace kimia {

// Transfer durability into armor, retaining unused units in the pickup.
// Invalid or aliased storage is left unchanged.
u32 collectArmor(u32& durability, u32& pickup, u32 capacity);

// Return damage reaching health; the rest consumes the same number of armor
// units. Reduction is floor(damage * percent / 100), capped by durability.
// Percent above 100 is invalid and leaves durability unchanged.
u32 armorDamage(u32 damage, u32& durability, u32 percent);

}  // namespace kimia
