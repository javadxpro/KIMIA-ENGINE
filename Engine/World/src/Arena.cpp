// Arena mode: the last-one-standing game the profile can switch on.
//
// Split out of World.cpp with no behaviour change. Health and ammo are STATE
// (the queries at the top of the file), the rest is the round: who shoots,
// when a reload finishes, who is left standing, and the line the HUD shows.
//
// The AI that fights in this mode is not here — it is the same computer
// players every other mode uses (Engine/World/src/Ai.cpp); a profile only
// changes what they aim at.
#include "WorldInternal.h"

#include <kimia/World.h>
#include <kimia/SafeZone.h>
#include <kimia/Armor.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace kimia {

using namespace worldinternal;  // the World module's own toolbox (see the header)

u32 WorldEditor::health(u32 id) const {
  if (!arenaMode()) return 0U;
  const auto found = arenaHealth_.find(id);
  return found == arenaHealth_.end() ? 0U : found->second;
}

u32 WorldEditor::ammo(u32 id) const {
  if (!arenaMode()) return 0U;
  const auto found = arenaAmmo_.find(id);
  return found == arenaAmmo_.end() ? 0U : found->second;
}

bool WorldEditor::reloading(u32 id) const {
  if (!arenaMode()) return false;
  const auto found = arenaReload_.find(id);
  return found != arenaReload_.end() && found->second > 0.0;
}

u32 WorldEditor::arenaScore(u32 team) const {
  if (team == 1U) return arenaKills1_;
  if (team == 2U) return arenaKills2_;
  return 0U;
}

u32 WorldEditor::arenaAlive(u32 team) const {
  if (!arenaMode() || (team!=1U && team!=2U)) return 0U;
  u32 count=0;
  for (const u32 id:physics_.characterIds()) {
    const auto* body=physics_.characterById(id);
    if (body && body->team==team && health(id)>0U) ++count;
  }
  return count;
}

u32 WorldEditor::arenaWinner() const {
  if (!roundOver() || !eliminationMode()) return 0U;
  const u32 one=arenaAlive(1U),two=arenaAlive(2U);
  return one>two?1U:(two>one?2U:0U);
}

bool WorldEditor::safeZoneActive() const {
  return eliminationMode() && playing() && world_.profile.safeZone.enabled && validSafeZone(world_.profile.safeZone);
}
f64 WorldEditor::safeZoneRadius() const {
  return safeZoneActive() ? kimia::safeZoneRadius(world_.profile.safeZone,safeZoneElapsed_) : 0.0;
}
bool WorldEditor::outsideSafeZone(u32 id) const {
  const auto* body=physics_.characterById(id);
  return safeZoneActive() && body && std::hypot(body->position.x,body->position.z)>safeZoneRadius();
}
void WorldEditor::updateSafeZone(f64 seconds) {
  if (!safeZoneActive() || roundOver() || !std::isfinite(seconds) || seconds<=0.0) return;
  const auto& zone=world_.profile.safeZone;
  const f64 from=safeZoneElapsed_,to=from+seconds;
  for (const u32 id:physics_.characterIds()) {
    const auto* body=physics_.characterById(id);
    auto hp=arenaHealth_.find(id);
    if (!body || hp==arenaHealth_.end() || hp->second==0U) continue;
    const f64 distance=std::hypot(body->position.x,body->position.z);
    const f64 exposure=safeZoneOutsideSeconds(zone,distance,from,to);
    f64& remainder=safeZoneDamageRemainder_[id];
    const f64 damage=remainder+exposure*zone.damagePerSecond;
    if (damage>=static_cast<f64>(hp->second)) {hp->second=0U;remainder=0.0;dropEliminatedInventory(id);}
    else {
      const u32 whole=static_cast<u32>(std::floor(damage+1e-9));
      hp->second-=whole;remainder=std::max(0.0,damage-static_cast<f64>(whole));
    }
  }
  safeZoneElapsed_=std::min(to,zone.waitSeconds+zone.shrinkSeconds);
  if (arenaAlive(1U)==0U || arenaAlive(2U)==0U) {
    matchOver_=true;screen_=Screen::RoundEnd;events_.push_back(GameEvent::RoundOver);
  }
}

LootLimits WorldEditor::lootLimits() const {
  const u32 mag = world_.profile.magazine;
  const u32 cap = mag > std::numeric_limits<u32>::max()/3U ? std::numeric_limits<u32>::max() : mag*3U;
  return LootLimits{cap, 3U, 40U};
}
LootInventory WorldEditor::lootInventory(u32 id) const {
  const auto found=lootInventories_.find(id);
  return lootMode() && found!=lootInventories_.end() ? found->second : LootInventory{};
}
u32 WorldEditor::armor(u32 id) const {
  const auto found=armorDurability_.find(id);
  return armorMode() && found!=armorDurability_.end() ? found->second : 0U;
}
bool WorldEditor::lootPickup(EntityHandle handle) const {
  return lootMode() && (lootPickups_.find(handle)!=lootPickups_.end() ||
                        (armorMode() && armorPickups_.find(handle)!=armorPickups_.end()));
}
u32 WorldEditor::lootRemaining(EntityHandle handle) const {
  const auto found=lootPickups_.find(handle);
  if (lootMode() && found!=lootPickups_.end()) return found->second.amount;
  const auto armorFound=armorPickups_.find(handle);
  return armorMode() && armorFound!=armorPickups_.end() ? armorFound->second : 0U;
}
bool WorldEditor::useMedkit() {
  if (!lootMode() || !playing() || roundOver() || paused_ || netPlay_ || netMode()) return false;
  auto inventory=lootInventories_.find(kPrimaryCharacter);
  auto hp=arenaHealth_.find(kPrimaryCharacter);
  return inventory!=lootInventories_.end() && hp!=arenaHealth_.end() &&
      useLootMedkit(inventory->second,hp->second,world_.profile.health,lootLimits());
}
void WorldEditor::dropEliminatedInventory(u32 id) {
  if (!lootDropsMode() || arenaLootDrops_.count(id)!=0U) return;
  auto inventory=lootInventories_.find(id);
  const auto* body=physics_.characterById(id);
  if (inventory==lootInventories_.end() || !body) return;
  const LootInventory contents=makeLootDrop(inventory->second);
  if (contents.reserve || contents.medkits) arenaLootDrops_.emplace(id,ArenaLootDrop{body->position,contents});
}

void WorldEditor::updateLoot() {
  if (!lootMode() || !playing() || roundOver()) return;
  // Stable character and scene handle order makes competition deterministic.
  for (u32 id:physics_.characterIds()) {
    const auto* body=physics_.characterById(id);
    auto inventory=lootInventories_.find(id);
    if (!body || !health(id) || inventory==lootInventories_.end()) continue;
    for (auto& item:lootPickups_) {
      const auto* entity=world_.scene.get(item.first);
      if (!entity || !item.second.amount) continue;
      const Vec3 delta=body->position-entity->transform.position;
      if (std::abs(delta.y)<=1.5 && std::hypot(delta.x,delta.z)<=1.25)
        collectLoot(inventory->second,item.second,lootLimits());
    }
    if (lootDropsMode()) {
      for (auto item=arenaLootDrops_.begin();item!=arenaLootDrops_.end();) {
        const Vec3 delta=body->position-item->second.position;
        if (std::abs(delta.y)<=1.5 && std::hypot(delta.x,delta.z)<=1.25)
          collectLootDrop(inventory->second,item->second.contents,lootLimits());
        if (!item->second.contents.reserve && !item->second.contents.medkits) item=arenaLootDrops_.erase(item);
        else ++item;
      }
    }
    if (armorMode()) for (auto& item:armorPickups_) {
      const auto* entity=world_.scene.get(item.first);
      if (!entity || !item.second) continue;
      const Vec3 delta=body->position-entity->transform.position;
      if (std::abs(delta.y)<=1.5 && std::hypot(delta.x,delta.z)<=1.25)
        collectArmor(armorDurability_[id],item.second,100U);
    }
  }
}

void WorldEditor::ageArenaEffects(f64 seconds) {
  if (!arenaMode() || !playing() || !std::isfinite(seconds) || seconds<=0.0) return;
  shotTracerTime_=std::max(0.0,shotTracerTime_-seconds);
  hitFeedbackTime_=std::max(0.0,hitFeedbackTime_-seconds);
}

std::string WorldEditor::hitFeedbackText() const {
  switch (hitFeedback()) {
    case HitFeedback::Hit: return "HIT";
    case HitFeedback::ArmorHit: return "ARMOR HIT";
    case HitFeedback::Elimination: return "ELIMINATED";
    case HitFeedback::None: return {};
  }
  return {};
}

void WorldEditor::arenaReset() {
  safeZoneElapsed_=0.0;safeZoneDamageRemainder_.clear();
  shotTracerTime_=0.0;hitFeedbackTime_=0.0;hitFeedback_=HitFeedback::None;
  lastShotFrom_=Vec3{};lastShotTo_=Vec3{};lastShotHit_=false;
  lootInventories_.clear();
  lootPickups_.clear();
  armorDurability_.clear();
  armorPickups_.clear();
  arenaLootDrops_.clear();
  arenaHealth_.clear();
  arenaAmmo_.clear();
  arenaReload_.clear();
  arenaCooldown_.clear();
  arenaRespawn_.clear();
  if (!arenaMode()) return;
  for (const u32 id : physics_.characterIds()) {
    arenaHealth_[id] = world_.profile.health;
    arenaAmmo_[id] = world_.profile.magazine;
    if (lootMode()) lootInventories_[id] = LootInventory{world_.profile.magazine, 0U};
    if (armorMode()) armorDurability_[id] = 0U;
  }
  if (lootMode()) world_.scene.forEach([this](EntityHandle handle,const EntityData& entity) {
    const int type=pickupType(entity,armorMode());
    if (type==1 || type==2) lootPickups_[handle] = LootStack{type==1 ? LootKind::Ammo : LootKind::Medkit,
                                                             type==1 ? world_.profile.magazine : 1U};
    if (type==3) armorPickups_[handle]=50U;
  });
}

std::string WorldEditor::arenaHudText() const {
  if (!arenaMode()) return std::string();
  const u32 hp = health(kPrimaryCharacter);
  if (hp == 0U) return "DOWN";
  if (reloading(kPrimaryCharacter) && !lootMode()) return "HP " + std::to_string(hp) + "  RELOADING";
  if (lootMode()) {
    const auto inventory=lootInventory(kPrimaryCharacter);
    const std::string weapon=reloading(kPrimaryCharacter) ? "  RELOADING" :
        "  AMMO " + std::to_string(ammo(kPrimaryCharacter)) + "/" + std::to_string(world_.profile.magazine);
    const std::string protection=armorMode() ? "  ARMOR " + std::to_string(armor(kPrimaryCharacter)) : "";
    return "HP " + std::to_string(hp) + weapon + "  RESERVE " + std::to_string(inventory.reserve) +
        "  MEDKIT " + std::to_string(inventory.medkits) + protection;
  }
  return "HP " + std::to_string(hp) + "  AMMO " + std::to_string(ammo(kPrimaryCharacter)) + "/" +
         std::to_string(world_.profile.magazine);
}

// One fighter pulls the trigger along `aim`. Everything a shot needs to be
// fair is checked here, so the human and the computer use the identical
// path — no special cases that quietly favour one of them.
bool WorldEditor::arenaShoot(u32 id, const Vec3& aim) {
  if (!arenaMode() || !playing() || roundOver() || (lootMode() && paused_)) return false;
  if (health(id) == 0U) return false;      // downed fighters do not shoot
  if (reloading(id)) return false;         // nor mid-reload
  if (arenaAmmo_[id] == 0U) return false;  // nor with an empty magazine
  const auto cooldown = arenaCooldown_.find(id);
  if (cooldown != arenaCooldown_.end() && cooldown->second > 0.0) return false;  // rate of fire

  const CharacterBody* body = physics_.characterById(id);
  if (body == nullptr) return false;
  const f64 length = std::sqrt(aim.x * aim.x + aim.y * aim.y + aim.z * aim.z);
  if (!isFinite(aim) || !std::isfinite(length) || length < kMoveEpsilon) return false;
  const Vec3 direction{aim.x / length, aim.y / length, aim.z / length};
  const Vec3 muzzle{body->position.x, body->position.y + kArenaMuzzleHeight, body->position.z};

  --arenaAmmo_[id];
  arenaCooldown_[id] = 1.0 / world_.profile.fireRate;

  std::vector<u32> eliminated;
  if (eliminationMode()) for (const auto& fighter:arenaHealth_) if (fighter.second==0U) eliminated.push_back(fighter.first);
  const PhysicsWorld::RayHit shot = physics_.raycast(muzzle, direction, world_.profile.range, id, eliminated);
  lastShotFrom_ = muzzle;
  lastShotTo_ = shot.hit ? shot.point : muzzle + direction * world_.profile.range;
  lastShotHit_ = false;
  shotTracerTime_=0.12;
  if (id==kPrimaryCharacter) {hitFeedbackTime_=0.0;hitFeedback_=HitFeedback::None;}

  if (shot.hit && shot.character != 0U) {
    const CharacterBody* target = physics_.characterById(shot.character);
    // Friendly fire does no damage: teams would shred each other in the
    // scramble and the match would be decided by accidents.
    if (target != nullptr && target->team != body->team) {
      u32& hp = arenaHealth_[shot.character];
      const u32 armorBefore=armor(shot.character);
      const u32 damage=armorMode() ? armorDamage(world_.profile.damage,armorDurability_[shot.character],50U) : world_.profile.damage;
      hp = hp > damage ? hp - damage : 0U;
      lastShotHit_ = true;
      if (id==kPrimaryCharacter) {
        hitFeedback_=hp==0U ? HitFeedback::Elimination :
            (armor(shot.character)<armorBefore ? HitFeedback::ArmorHit : HitFeedback::Hit);
        hitFeedbackTime_=0.65;
      }
      if (hp == 0U) {
        dropEliminatedInventory(shot.character);
        arenaRespawn_[shot.character] = kArenaRespawnTime;
        if (body->team == 1U) {
          ++arenaKills1_;
        } else {
          ++arenaKills2_;
        }
        events_.push_back(GameEvent::Goal);  // a downed opponent is the score here
      } else {
        events_.push_back(GameEvent::Tackle);  // the hit marker
      }
    }
  }
  events_.push_back(GameEvent::Shot);
  return true;
}

bool WorldEditor::fire() { return arenaShoot(kPrimaryCharacter, aimDirection()); }

bool WorldEditor::reload() {
  if (!arenaMode() || health(kPrimaryCharacter) == 0U) return false;
  if (lootMode() && (!playing() || roundOver() || paused_ || lootInventory(kPrimaryCharacter).reserve==0U)) return false;
  if (reloading(kPrimaryCharacter)) return false;
  if (arenaAmmo_[kPrimaryCharacter] >= world_.profile.magazine) return false;  // already full
  arenaReload_[kPrimaryCharacter] = world_.profile.reloadTime;
  return true;
}

void WorldEditor::updateArena(f64 seconds) {
  if (!arenaMode() || seconds <= 0.0) return;
  updateLoot();
  // Late joiners (a character spawned after the reset) start whole.
  for (const u32 id : physics_.characterIds()) {
    if (arenaHealth_.find(id) == arenaHealth_.end()) {
      arenaHealth_[id] = world_.profile.health;
      arenaAmmo_[id] = world_.profile.magazine;
      if (lootMode()) lootInventories_[id] = LootInventory{world_.profile.magazine,0U};
      if (armorMode()) armorDurability_[id] = 0U;
    }
  }

  for (const u32 id : physics_.characterIds()) {
    // Rate of fire.
    f64& cooldown = arenaCooldown_[id];
    if (cooldown > 0.0) cooldown = cooldown > seconds ? cooldown - seconds : 0.0;

    // A killed fighter cannot finish a finite-ammo reload.
    if (lootMode() && arenaHealth_[id]==0U) { arenaReload_[id]=0.0; continue; }

    // Reloads.
    f64& reloadLeft = arenaReload_[id];
    if (reloadLeft > 0.0) {
      reloadLeft -= seconds;
      if (reloadLeft <= 0.0) {
        reloadLeft = 0.0;
        if (lootMode()) reloadLootWeapon(lootInventories_[id],arenaAmmo_[id],world_.profile.magazine);
        else arenaAmmo_[id] = world_.profile.magazine;
      }
    }

    // Respawns: a downed fighter comes back at their own end, whole again.
    if (arenaHealth_[id] == 0U) {
      if (eliminationMode()) continue;
      f64& respawn = arenaRespawn_[id];
      respawn -= seconds;
      if (respawn <= 0.0) {
        respawn = 0.0;
        arenaHealth_[id] = world_.profile.health;
        arenaAmmo_[id] = world_.profile.magazine;
        CharacterBody* body = physics_.characterById(id);
        if (body != nullptr) {
          const f64 ownEnd =
              body->team == 1U ? world_.halfLength() - kPlayerMargin : -(world_.halfLength() - kPlayerMargin);
          body->position.z = ownEnd;
          body->velocity = Vec3{0.0, 0.0, 0.0};
          if (id == kPrimaryCharacter) playerPos_ = body->position;
        }
      }
      continue;  // no shooting while down
    }

    // A bot spends its kit only when it can recover at least half its health.
    if (lootMode() && id!=kPrimaryCharacter && aiActive() &&
        static_cast<f64>(arenaHealth_[id])<=0.5*world_.profile.health)
      useLootMedkit(lootInventories_[id],arenaHealth_[id],world_.profile.health,lootLimits());

    // An empty magazine reloads itself: nobody stands in a firefight
    // holding an empty rifle waiting to be told.
    if (arenaAmmo_[id] == 0U && reloadLeft <= 0.0 &&
        (!lootMode() || lootInventories_[id].reserve > 0U)) {
      arenaReload_[id] = world_.profile.reloadTime;
      continue;
    }

    if (id == kPrimaryCharacter) {
      // The human's held trigger fires at the weapon's rate.
      if (fireHeld_) arenaShoot(id, aimDirection());
      continue;
    }

    // --- Computer fighters ---
    if (!aiActive()) continue;
    const CharacterBody* body = physics_.characterById(id);
    if (body == nullptr) continue;
    // Shoot at the nearest standing opponent that is roughly in front.
    u32 target = 0U;
    f64 bestDistance = 0.0;
    for (const u32 other : physics_.characterIds()) {
      const CharacterBody* enemy = physics_.characterById(other);
      if (enemy == nullptr || enemy->team == body->team) continue;
      if (arenaHealth_[other] == 0U) continue;  // do not shoot the downed
      const f64 dx = enemy->position.x - body->position.x;
      const f64 dz = enemy->position.z - body->position.z;
      const f64 distance = std::sqrt(dx * dx + dz * dz);
      if (distance > world_.profile.range) continue;
      if (target == 0U || distance < bestDistance) {
        target = other;
        bestDistance = distance;
      }
    }
    if (target == 0U) continue;
    const CharacterBody* enemy = physics_.characterById(target);
    if (enemy == nullptr) continue;
    Vec3 aim{enemy->position.x - body->position.x, 0.0, enemy->position.z - body->position.z};
    const f64 aimLength = std::sqrt(aim.x * aim.x + aim.z * aim.z);
    if (aimLength < kMoveEpsilon) continue;
    aim.x /= aimLength;
    aim.z /= aimLength;
    // Skill spoils the aim: a perfect AI would be a dead shot at any range
    // and no human could ever win. The wobble is deterministic — derived
    // from the ids — so a replay of the same match plays out the same way.
    const f64 spread = kArenaAiSpread * (1.0 - world_.profile.aiSkill * characterAiPower(id));
    const f64 wobble = spread * (static_cast<f64>((id * 7U + target * 13U) % 11U) / 5.0 - 1.0);
    const f64 sin = std::sin(wobble);
    const f64 cos = std::cos(wobble);
    const Vec3 spread_aim{aim.x * cos - aim.z * sin, 0.0, aim.x * sin + aim.z * cos};
    arenaShoot(id, spread_aim);
  }
  if (eliminationMode() && (arenaAlive(1U)==0U || arenaAlive(2U)==0U)) {
    matchOver_=true;
    screen_=Screen::RoundEnd;
    events_.push_back(GameEvent::RoundOver);
  }
}

}  // namespace kimia
