#include <kimia/Loot.h>
#include <kimia_test.h>

using kimia::LootInventory;
using kimia::LootKind;
using kimia::LootLimits;
using kimia::LootStack;

KIMIA_TEST(loot_collects_only_available_capacity_and_keeps_remainder) {
  LootInventory inventory{80,2};const LootLimits limits{90,3,40};
  LootStack ammo{LootKind::Ammo,30};
  KIMIA_REQUIRE(kimia::collectLoot(inventory,ammo,limits)==10U);
  KIMIA_REQUIRE(inventory.reserve==90U && ammo.amount==20U);
  KIMIA_REQUIRE(kimia::collectLoot(inventory,ammo,limits)==0U && ammo.amount==20U);
  LootStack kits{LootKind::Medkit,2};
  KIMIA_REQUIRE(kimia::collectLoot(inventory,kits,limits)==1U);
  KIMIA_REQUIRE(inventory.medkits==3U && kits.amount==1U);
}

KIMIA_TEST(loot_reload_transfers_only_available_rounds_and_never_creates_ammo) {
  LootInventory inventory{7,0};
  kimia::u32 magazine=8;
  KIMIA_REQUIRE(kimia::reloadLootWeapon(inventory,magazine,10)==2U);
  KIMIA_REQUIRE(magazine==10U && inventory.reserve==5U);
  magazine=0;KIMIA_REQUIRE(kimia::reloadLootWeapon(inventory,magazine,10)==5U);
  KIMIA_REQUIRE(magazine==5U && inventory.reserve==0U);
  KIMIA_REQUIRE(kimia::reloadLootWeapon(inventory,magazine,10)==0U);
}

KIMIA_TEST(loot_medkit_never_revives_or_wastes_a_full_health_kit) {
  LootInventory inventory{0,2};const LootLimits limits{90,3,40};
  kimia::u32 health=0;
  KIMIA_REQUIRE(!kimia::useLootMedkit(inventory,health,100,limits));
  health=100;KIMIA_REQUIRE(!kimia::useLootMedkit(inventory,health,100,limits));
  health=75;KIMIA_REQUIRE(kimia::useLootMedkit(inventory,health,100,limits));
  KIMIA_REQUIRE(health==100U && inventory.medkits==1U);
  health=10;KIMIA_REQUIRE(kimia::useLootMedkit(inventory,health,100,limits));
  KIMIA_REQUIRE(health==50U && inventory.medkits==0U);
}

KIMIA_TEST(loot_invalid_state_never_changes_values) {
  LootInventory inventory{91,1};const LootLimits limits{90,3,40};
  LootStack ammo{LootKind::Ammo,10};
  KIMIA_REQUIRE(kimia::collectLoot(inventory,ammo,limits)==0U);
  KIMIA_REQUIRE(inventory.reserve==91U && ammo.amount==10U);
  kimia::u32 magazine=11;KIMIA_REQUIRE(kimia::reloadLootWeapon(inventory,magazine,10)==0U);
  KIMIA_REQUIRE(magazine==11U && inventory.reserve==91U);
  kimia::u32 health=101;KIMIA_REQUIRE(!kimia::useLootMedkit(inventory,health,100,limits));
  KIMIA_REQUIRE(health==101U && inventory.medkits==1U);
}

KIMIA_TEST(loot_handles_maximum_unsigned_values_and_unknown_kind) {
  const kimia::u32 maximum=~kimia::u32{0};
  LootInventory inventory{maximum-1U,0}; const LootLimits limits{maximum,3,maximum};
  LootStack ammo{LootKind::Ammo,maximum};
  KIMIA_REQUIRE(kimia::collectLoot(inventory,ammo,limits)==1U);
  KIMIA_REQUIRE(inventory.reserve==maximum && ammo.amount==maximum-1U);
  LootStack unknown{static_cast<LootKind>(99),4};
  KIMIA_REQUIRE(kimia::collectLoot(inventory,unknown,limits)==0U && unknown.amount==4U);
  inventory.medkits=1;kimia::u32 hp=maximum-1U;
  KIMIA_REQUIRE(kimia::useLootMedkit(inventory,hp,maximum,limits) && hp==maximum);
}

KIMIA_TEST(loot_rejects_aliased_magazine_or_health_without_modifying_inventory) {
  LootInventory inventory{5,2};const LootLimits limits{90,3,40};
  KIMIA_REQUIRE(kimia::reloadLootWeapon(inventory,inventory.reserve,10)==0U);
  KIMIA_REQUIRE(kimia::reloadLootWeapon(inventory,inventory.medkits,10)==0U);
  KIMIA_REQUIRE(!kimia::useLootMedkit(inventory,inventory.reserve,100,limits));
  KIMIA_REQUIRE(!kimia::useLootMedkit(inventory,inventory.medkits,100,limits));
  KIMIA_REQUIRE(inventory.reserve==5U && inventory.medkits==2U);
}

KIMIA_TEST(loot_drop_transfers_inventory_once_and_collects_partially) {
  LootInventory victim{50,2};
  LootInventory drop=kimia::makeLootDrop(victim);
  KIMIA_REQUIRE(victim.reserve==0U && victim.medkits==0U && drop.reserve==50U && drop.medkits==2U);
  LootInventory receiver{80,2};const LootLimits limits{100,3,40};
  KIMIA_REQUIRE(kimia::collectLootDrop(receiver,drop,limits));
  KIMIA_REQUIRE(receiver.reserve==100U && receiver.medkits==3U && drop.reserve==30U && drop.medkits==1U);
  KIMIA_REQUIRE(!kimia::collectLootDrop(receiver,drop,limits));
  receiver.reserve=0;receiver.medkits=0;
  KIMIA_REQUIRE(kimia::collectLootDrop(receiver,drop,limits));
  KIMIA_REQUIRE(receiver.reserve==30U && receiver.medkits==1U && drop.reserve==0U && drop.medkits==0U);
}

KIMIA_TEST(loot_drop_rejects_aliasing_and_invalid_receiver_atomically) {
  LootInventory contents{5,2};const LootLimits limits{90,3,40};
  KIMIA_REQUIRE(!kimia::collectLootDrop(contents,contents,limits));
  KIMIA_REQUIRE(contents.reserve==5U && contents.medkits==2U);
  LootInventory invalid{91,0};KIMIA_REQUIRE(!kimia::collectLootDrop(invalid,contents,limits));
  KIMIA_REQUIRE(invalid.reserve==91U && contents.reserve==5U && contents.medkits==2U);
}
