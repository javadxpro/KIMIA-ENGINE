#include <kimia/Armor.h>
#include <kimia_test.h>

using kimia::u32;

KIMIA_TEST(armor_damage_splits_integer_damage_and_depletes_durability) {
  u32 armor=20;
  KIMIA_REQUIRE(kimia::armorDamage(17,armor,50)==9U && armor==12U);
  KIMIA_REQUIRE(kimia::armorDamage(30,armor,50)==18U && armor==0U);
  KIMIA_REQUIRE(kimia::armorDamage(30,armor,50)==30U && armor==0U);
}

KIMIA_TEST(armor_damage_boundaries_and_invalid_percentage) {
  u32 armor=100;
  KIMIA_REQUIRE(kimia::armorDamage(1,armor,50)==1U && armor==100U);
  KIMIA_REQUIRE(kimia::armorDamage(7,armor,0)==7U && armor==100U);
  KIMIA_REQUIRE(kimia::armorDamage(7,armor,101)==7U && armor==100U);
  KIMIA_REQUIRE(kimia::armorDamage(7,armor,100)==0U && armor==93U);
  const u32 maximum=~u32{0}; armor=maximum;
  KIMIA_REQUIRE(kimia::armorDamage(maximum,armor,100)==0U && armor==0U);
}

KIMIA_TEST(armor_pickup_keeps_remaining_stack_and_respects_capacity) {
  u32 armor=80, stack=50;
  KIMIA_REQUIRE(kimia::collectArmor(armor,stack,100)==20U);
  KIMIA_REQUIRE(armor==100U && stack==30U);
  KIMIA_REQUIRE(kimia::collectArmor(armor,stack,100)==0U && stack==30U);
  armor=101;KIMIA_REQUIRE(kimia::collectArmor(armor,stack,100)==0U);
  KIMIA_REQUIRE(armor==101U && stack==30U);
  const u32 maximum=~u32{0}; armor=maximum-1;stack=maximum;
  KIMIA_REQUIRE(kimia::collectArmor(armor,stack,maximum)==1U && armor==maximum && stack==maximum-1U);
}

KIMIA_TEST(armor_pickup_rejects_aliased_storage) {
  u32 value=10;
  KIMIA_REQUIRE(kimia::collectArmor(value,value,100)==0U && value==10U);
}
