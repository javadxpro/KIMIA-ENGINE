#include <kimia/GameProfile.h>

#include <kimia/TextFormat.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>

namespace kimia {

bool validSafeZone(const SafeZoneSpec& spec) {
  return std::isfinite(spec.startRadius) && std::isfinite(spec.endRadius) &&
         std::isfinite(spec.waitSeconds) && std::isfinite(spec.shrinkSeconds) &&
         std::isfinite(spec.damagePerSecond) && spec.startRadius>0.0 && spec.startRadius<=1000000.0 &&
         spec.endRadius>0.0 && spec.endRadius<=spec.startRadius && spec.waitSeconds>=0.0 &&
         spec.waitSeconds<=86400.0 && spec.shrinkSeconds>=0.001 && spec.shrinkSeconds<=86400.0 &&
         spec.damagePerSecond>=0.0 && spec.damagePerSecond<=1000.0;
}

namespace {

constexpr const char* kHeader = "# KIMIA profile v1";

std::string densityText(f64 value) {
  std::ostringstream stream;
  stream << std::setprecision(std::numeric_limits<f64>::max_digits10) << value;
  return stream.str();
}

// Jump apex limits: 0 disables jumping, 5 m is already a superhero.
constexpr f64 kJumpMin = 0.0;
constexpr f64 kJumpMax = 5.0;
constexpr f64 kSpeedMin = 0.5;
constexpr f64 kSpeedMax = 20.0;
constexpr f64 kKickMin = 0.0;
constexpr f64 kKickMax = 40.0;
constexpr f64 kParMin = 1.0;
constexpr f64 kParMax = 20.0;

f64 clampF64(f64 value, f64 low, f64 high) { return std::min(high, std::max(low, value)); }

bool isIdentifier(const std::string& token) {
  if (token.empty()) return false;
  for (const char c : token) {
    const bool ok =
        (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
    if (!ok) return false;
  }
  return true;
}

bool hasProfileExtension(const std::string& name) {
  static const char* kExt = ".kimiaprofile";
  const usize extLength = 13U;
  if (name.size() <= extLength) return false;
  for (usize i = 0; i < extLength; ++i) {
    char c = name[name.size() - extLength + i];
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    if (c != kExt[i]) return false;
  }
  return true;
}

// Trailing '\r' from files edited on Windows must not break the last value.
std::string stripCR(std::string line) {
  while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
  return line;
}

}  // namespace

const char* ballTypeName(BallType type) { return type == BallType::Fantasy ? "fantasy" : "accurate"; }

bool ballTypeFromName(const std::string& name, BallType& out) {
  if (name == "fantasy") {
    out = BallType::Fantasy;
    return true;
  }
  if (name == "accurate") {
    out = BallType::Accurate;
    return true;
  }
  return false;
}

const char* environmentName(EnvironmentKind kind) {
  switch (kind) {
    case EnvironmentKind::Sand: return "sand";
    case EnvironmentKind::Night: return "night";
    case EnvironmentKind::Asphalt: return "asphalt";
    default: return "grass";
  }
}

// --- Surface materials (stage 35) ---
//
// Real-world order of magnitude, as multipliers over the per-body numbers:
//
//   material   grip  bounce   what it plays like
//   grass      1.00    1.00   the neutral pitch: everything before this existed
//   asphalt    0.62    1.18   hard and slick — the ball runs, a street cage
//   concrete   0.55    1.25   harder still, no give at all
//   metal      0.40    1.45   a drain cover: least grip, most bounce
//   wood       0.80    1.10   a boarded floor: a little slicker than grass
//   rubber    1.55    1.30   a court: grabs AND bounces
//   sand       2.60    0.55   the ball dies in it
//
// Wetness multiplies on top (a wet pitch is slicker than the same pitch dry),
// so `weather 0 0.6` on asphalt is slicker than asphalt, and on sand it is
// still sand.
const char* surfaceName(SurfaceKind kind) {
  switch (kind) {
    case SurfaceKind::Asphalt: return "asphalt";
    case SurfaceKind::Concrete: return "concrete";
    case SurfaceKind::Metal: return "metal";
    case SurfaceKind::Wood: return "wood";
    case SurfaceKind::Rubber: return "rubber";
    case SurfaceKind::Sand: return "sand";
    case SurfaceKind::Grass:
    default: return "grass";
  }
}

bool surfaceFromName(const std::string& name, SurfaceKind& out) {
  if (name == "grass") {
    out = SurfaceKind::Grass;
  } else if (name == "asphalt") {
    out = SurfaceKind::Asphalt;
  } else if (name == "concrete") {
    out = SurfaceKind::Concrete;
  } else if (name == "metal") {
    out = SurfaceKind::Metal;
  } else if (name == "wood") {
    out = SurfaceKind::Wood;
  } else if (name == "rubber") {
    out = SurfaceKind::Rubber;
  } else if (name == "sand") {
    out = SurfaceKind::Sand;
  } else {
    return false;
  }
  return true;
}

SurfaceTuning surfaceTuning(SurfaceKind kind) {
  switch (kind) {
    case SurfaceKind::Asphalt: return SurfaceTuning{0.62, 1.18};
    case SurfaceKind::Concrete: return SurfaceTuning{0.55, 1.25};
    case SurfaceKind::Metal: return SurfaceTuning{0.40, 1.45};
    case SurfaceKind::Wood: return SurfaceTuning{0.80, 1.10};
    case SurfaceKind::Rubber: return SurfaceTuning{1.55, 1.30};
    case SurfaceKind::Sand: return SurfaceTuning{2.60, 0.55};
    case SurfaceKind::Grass:
    default: return SurfaceTuning{1.0, 1.0};  // the neutral material
  }
}

SurfaceKind surfaceForEnvironment(EnvironmentKind environment) {
  switch (environment) {
    case EnvironmentKind::Asphalt:
    case EnvironmentKind::Night: return SurfaceKind::Asphalt;
    case EnvironmentKind::Sand: return SurfaceKind::Sand;
    case EnvironmentKind::Grass:
    default: return SurfaceKind::Grass;
  }
}

bool environmentFromName(const std::string& name, EnvironmentKind& out) {
  if (name == "grass") {
    out = EnvironmentKind::Grass;
  } else if (name == "sand") {
    out = EnvironmentKind::Sand;
  } else if (name == "night") {
    out = EnvironmentKind::Night;
  } else if (name == "asphalt") {
    out = EnvironmentKind::Asphalt;
  } else {
    return false;
  }
  return true;
}

const char* playModeName(PlayMode mode) { return mode == PlayMode::Shot ? "shot" : "kick"; }

bool playModeFromName(const std::string& name, PlayMode& out) {
  if (name == "kick") {
    out = PlayMode::Kick;
    return true;
  }
  if (name == "shot") {
    out = PlayMode::Shot;
    return true;
  }
  return false;
}

const char* cameraStyleName(CameraStyle style) {
  switch (style) {
    case CameraStyle::Chase: return "chase";
    case CameraStyle::Broadcast: return "broadcast";
    case CameraStyle::Orbit: break;
  }
  return "orbit";
}

bool cameraStyleFromName(const std::string& name, CameraStyle& out) {
  if (name == "orbit") {
    out = CameraStyle::Orbit;
    return true;
  }
  if (name == "chase") {
    out = CameraStyle::Chase;
    return true;
  }
  if (name == "broadcast") {
    out = CameraStyle::Broadcast;
    return true;
  }
  return false;
}

const char* scoringName(Scoring scoring) { return scoring == Scoring::Hole ? "hole" : "gate"; }

bool scoringFromName(const std::string& name, Scoring& out) {
  if (name == "gate") {
    out = Scoring::Gate;
    return true;
  }
  if (name == "hole") {
    out = Scoring::Hole;
    return true;
  }
  return false;
}

const char* squadRoleName(SquadRole role) {
  switch (role) {
    case SquadRole::Keeper: return "GK";
    case SquadRole::Defender: return "DF";
    case SquadRole::Middle: return "MF";
    case SquadRole::Forward: break;
  }
  return "FW";
}

bool squadRoleFromName(const std::string& name, SquadRole& out) {
  if (name == "GK") {
    out = SquadRole::Keeper;
    return true;
  }
  if (name == "DF") {
    out = SquadRole::Defender;
    return true;
  }
  if (name == "MF") {
    out = SquadRole::Middle;
    return true;
  }
  if (name == "FW") {
    out = SquadRole::Forward;
    return true;
  }
  return false;
}

std::vector<GameProfile> builtinProfiles() {
  std::vector<GameProfile> profiles;

  // گلف — game #1: learn and stress the engine. No runner: aim, charge,
  // shoot the accurate ball from where it rests into a cup. The launch
  // numbers are the reference golf's (2.5 + power * 13.5, no pop).
  GameProfile golf;
  golf.name = "golf";
  golf.title = "گلف کیمیا";
  golf.fieldLength = 24.0;
  golf.fieldWidth = 10.0;
  golf.environment = EnvironmentKind::Grass;
  golf.playerSpeed = kWorldPlayerNormal;
  golf.jumpHeight = 0.0;
  golf.ballDefault = BallType::Accurate;
  golf.ballChoice = false;
  golf.kickBase = 2.5;
  golf.kickSpeedScale = 13.5;
  golf.kickUp = 0.0;
  golf.camera = CameraStyle::Chase;  // the aim-following shot camera
  golf.mode = PlayMode::Shot;
  golf.scoring = Scoring::Hole;
  golf.par = 3U;
  golf.hour = 9.0;  // a calm, dry morning round
  profiles.push_back(golf);

  // فوتبال خیابونی ایران: کوی ابوذر — a tight 5v5 court between walls, a
  // bouncy ball that begs for tricks, a fast player with a high jump.
  GameProfile street;
  street.name = "street";
  street.title = "فوتبال خیابونی ایران: کوی ابوذر";
  street.fieldLength = 16.0;
  street.fieldWidth = 5.0;
  street.environment = EnvironmentKind::Asphalt;
  street.playerSpeed = 5.0;
  street.jumpHeight = 1.8;
  street.ballDefault = BallType::Fantasy;
  street.ballChoice = false;
  street.kickBase = 3.0;
  street.kickSpeedScale = 0.6;
  street.kickUp = 2.0;
  street.teamSize = 5U;         // ۵ در برابر ۵
  street.matchSeconds = 300.0;  // ۵ دقیقه
  street.tricks = true;         // the alley is where showboating belongs
  street.camera = CameraStyle::Broadcast;
  street.aiSkill = 0.6;  // alley opposition: keen, not professional
  // A street game after school: late afternoon, and the alley is still
  // damp from earlier rain even though it has stopped.
  street.hour = 17.0;
  street.wetness = 0.25;
  // No offside in the alley — see the field's comment.
  street.offside = false;
  // ۵ در برابر ۵ on a 16×5 court — and NO authored shape, on purpose. The
  // format is there (`slot GK 0 -0.9` and so on) and a world built from a
  // profile that writes it lines up in a formation; the alley itself stays a
  // row, because the pitch is 3.8 m between the boards. Five players cannot
  // hold lines in a corridor: with a 1-2-1 authored here, six of the AI's own
  // behaviour gates went red (two players parked on the ball, the chase never
  // arriving, the clearance going backwards), and the alley's real shape is the
  // one kids play — everyone within an arm's length of the ball. The grass
  // profile, which has a pitch wide enough for wings, does author one.
  // See Documentation/StreetIran.md for the numbers.
  profiles.push_back(street);

  // زمین چمن: کوی ابوذر — the professional 11v11 game: a real ball, a real
  // pitch, no fantasy.
  GameProfile grass;
  grass.name = "grass";
  grass.title = "زمین چمن: کوی ابوذر";
  grass.fieldLength = 40.0;
  grass.fieldWidth = 25.0;
  grass.environment = EnvironmentKind::Grass;
  grass.playerSpeed = 4.0;
  grass.jumpHeight = 0.6;
  grass.ballDefault = BallType::Accurate;
  grass.ballChoice = false;
  grass.kickBase = 4.0;
  grass.kickSpeedScale = 0.8;
  grass.kickUp = 0.8;
  grass.teamSize = 11U;        // ۱۱ در برابر ۱۱
  grass.matchSeconds = 600.0;  // ۱۰ دقیقه
  grass.camera = CameraStyle::Broadcast;
  grass.rules = true;    // a real fixture: throw-ins, offside, fouls
  grass.stamina = 0.55;  // 90 minutes tells on the legs
  grass.aiSkill = 0.85;  // a serious fixture: they close you down
  // A proper evening fixture under lights, with a bit of drizzle: the
  // ball runs on off a wet pitch.
  grass.hour = 19.5;
  grass.rain = 0.35;
  grass.wetness = 0.5;
  // A fixture lines up: back four, three in the middle, three forward — and
  // the last one, through the middle, is you. Eleven authored places for
  // eleven players, so nobody is "whoever happens to be nearest the ball".
  grass.squad = {
      {SquadRole::Keeper, 0.0, -0.92},
      {SquadRole::Defender, -0.75, -0.55},
      {SquadRole::Defender, -0.28, -0.62},
      {SquadRole::Defender, 0.28, -0.62},
      {SquadRole::Defender, 0.75, -0.55},
      {SquadRole::Middle, -0.55, -0.05},
      {SquadRole::Middle, 0.0, 0.12},
      {SquadRole::Middle, 0.55, -0.05},
      {SquadRole::Forward, -0.50, 0.60},
      {SquadRole::Forward, 0.50, 0.60},
      {SquadRole::Forward, 0.0, 0.72},
  };
  profiles.push_back(grass);

  // مسابقه واقعی: بتل گراند — PUBG-like, 4-player squads; this 40 x 40 field
  // is the Arena mode. Not pay-to-win.
  GameProfile battleground;
  battleground.name = "battleground";
  battleground.title = "مسابقه واقعی: بتل گراند";
  battleground.fieldLength = 40.0;
  battleground.fieldWidth = 40.0;
  battleground.environment = EnvironmentKind::Sand;
  battleground.playerSpeed = 4.5;
  battleground.jumpHeight = 1.0;
  battleground.ballDefault = BallType::Accurate;
  battleground.ballChoice = false;
  battleground.kickBase = 2.0;
  battleground.kickSpeedScale = 0.5;
  battleground.kickUp = 1.2;
  battleground.teamSize = 4U;         // تیم‌های ۴ نفره
  battleground.matchSeconds = 420.0;  // ۷ دقیقه
  battleground.arena = true;          // the shooter, not football
  battleground.fireRate = 6.0;
  battleground.damage = 17U;  // six hits: a one-second time-to-kill
  battleground.camera = CameraStyle::Chase;
  battleground.aiSkill = 0.7;
  battleground.hour = 20.5;  // dusk raid
  profiles.push_back(battleground);

  // زمین آزاد — the sandbox: exactly the editor's original behaviour.
  profiles.push_back(GameProfile{});
  return profiles;
}

std::vector<GameProfile> loadProfiles(const std::string& dir) {
  std::vector<GameProfile> profiles = builtinProfiles();
  std::vector<std::string> files;
  namespace fs = std::filesystem;
  std::error_code fsError;
  fs::directory_iterator iterator;
  if (!dir.empty()) iterator = fs::directory_iterator(fs::path(dir), fsError);
  if (!fsError && !dir.empty()) {
    const fs::directory_iterator end;
    for (; iterator != end; iterator.increment(fsError)) {
      if (fsError) {
        fsError.clear();
        continue;
      }
      const fs::directory_entry& entry = *iterator;
      std::error_code entryError;
      if (!entry.is_regular_file(entryError) || entryError) continue;
      const std::string name = entry.path().filename().string();
      if (hasProfileExtension(name)) files.push_back(name);
    }
  }
  std::sort(files.begin(), files.end());
  for (const std::string& file : files) {
    const std::string path = (!dir.empty() && dir.back() != '/') ? dir + "/" + file : dir + file;
    GameProfile loaded;
    std::string error;
    if (!ProfileIO::loadFromFile(path, loaded, error)) continue;  // unreadable files never break the menu
    const auto same = std::find_if(profiles.begin(), profiles.end(),
                                   [&loaded](const GameProfile& p) { return p.name == loaded.name; });
    if (same != profiles.end()) {
      *same = loaded;
    } else {
      profiles.push_back(loaded);
    }
  }
  return profiles;
}

std::vector<std::string> ProfileIO::lines(const GameProfile& profile) {
  std::vector<std::string> out;
  out.push_back("name " + profile.name);
  out.push_back("title " + escapeLineText(profile.title));
  out.push_back("field " + formatFixed6(profile.fieldLength) + ' ' + formatFixed6(profile.fieldWidth));
  out.push_back(std::string("environment ") + environmentName(profile.environment));
  out.push_back("player speed " + formatFixed6(profile.playerSpeed) + " jump " +
                formatFixed6(profile.jumpHeight));
  out.push_back(std::string("ball ") + ballTypeName(profile.ballDefault) + " choice " +
                (profile.ballChoice ? "on" : "off"));
  if (profile.ballDensity > 0.0 || profile.crateDensity > 0.0)
    out.push_back("density " + densityText(profile.ballDensity) + ' ' + densityText(profile.crateDensity));
  out.push_back("kick " + formatFixed6(profile.kickBase) + ' ' + formatFixed6(profile.kickSpeedScale) + ' ' +
                formatFixed6(profile.kickUp));
  out.push_back(std::string("mode ") + playModeName(profile.mode));
  out.push_back(std::string("scoring ") + scoringName(profile.scoring));
  out.push_back("par " + std::to_string(profile.par));
  out.push_back("wind " + formatFixed6(profile.windSpeed) + ' ' + formatFixed6(profile.windDirection));
  out.push_back("team " + std::to_string(profile.teamSize));
  // The shape, one line per player, in the order the profile gave them. Only
  // when the profile has one at all: a world that never asked for a formation
  // keeps exactly the bytes it had (the rule `golden` and `surface` follow).
  for (const SquadSlot& slot : profile.squad) {
    out.push_back(std::string("slot ") + squadRoleName(slot.role) + ' ' + formatFixed6(slot.x) + ' ' +
                  formatFixed6(slot.depth));
  }
  if (!profile.offside) out.push_back("offside off");
  // And the shape's one tuning number, written only when it is not the default
  // — the same reason as above: a profile that never asked for a formation must
  // read and write exactly the bytes it already had.
  if (profile.shapeHold != kProfileShapeHoldDefault) {
    out.push_back("shape hold " + formatFixed6(profile.shapeHold));
  }
  out.push_back("match " + formatFixed6(profile.matchSeconds));
  out.push_back("weather " + formatFixed6(profile.rain) + ' ' + formatFixed6(profile.wetness));
  out.push_back("time " + formatFixed6(profile.hour));
  out.push_back(std::string("tricks ") + (profile.tricks ? "on" : "off"));
  out.push_back("ai " + formatFixed6(profile.aiSkill));
  if (profile.aiSeed.has_value()) out.push_back("ai-seed " + std::to_string(*profile.aiSeed));
  out.push_back(std::string("camera ") + cameraStyleName(profile.camera));
  out.push_back(std::string("rules ") + (profile.rules ? "on" : "off"));
  out.push_back("stamina " + formatFixed6(profile.stamina));
  // Only when it is ON, like `surface`: a world that never asked for golden
  // goal keeps exactly the bytes it had.
  if (profile.goldenGoal) out.push_back("golden on");
  // Contact play, and only when it is ON: a profile that never asked for a duel
  // reads and writes exactly the bytes it already had (the `golden` rule again).
  if (profile.contactPhysics) out.push_back("contact on");
  out.push_back(std::string("arena ") + (profile.arena ? "on" : "off"));
  if (profile.elimination) out.push_back("elimination on");
  if (profile.loot) out.push_back("loot on");
  if (profile.armor) out.push_back("armor on");
  if (profile.lootDrops) out.push_back("loot-drops on");
  if (profile.safeZone.enabled && validSafeZone(profile.safeZone)) {
    const auto& zone=profile.safeZone;
    out.push_back("zone " + densityText(zone.startRadius) + ' ' + densityText(zone.endRadius) + ' ' +
                  densityText(zone.waitSeconds) + ' ' + densityText(zone.shrinkSeconds) + ' ' +
                  densityText(zone.damagePerSecond));
  }
  out.push_back("weapon " + std::to_string(profile.health) + ' ' + std::to_string(profile.magazine) + ' ' +
                formatFixed6(profile.fireRate) + ' ' + std::to_string(profile.damage) + ' ' +
                formatFixed6(profile.range) + ' ' + formatFixed6(profile.reloadTime));
  // Written only when it is NOT the neutral material, so the file of a world
  // that never asked for one keeps exactly the bytes it had (the same rule the
  // match score and the personal best follow).
  if (profile.surface != SurfaceKind::Grass) {
    out.push_back(std::string("surface ") + surfaceName(profile.surface));
  }
  return out;
}

bool ProfileIO::parseLine(const std::string& rawLine, GameProfile& out) {
  const std::string line = stripCR(rawLine);
  std::istringstream tokens(line);
  std::string key;
  if (!(tokens >> key)) return false;
  if (key == "name") {
    std::string value;
    std::string extra;
    if (!(tokens >> value) || !isIdentifier(value)) return false;
    if (tokens >> extra) return false;  // the id is exactly one token
    out.name = value;
    return true;
  }
  if (key == "title") {
    const usize at = line.find("title ");
    if (at == std::string::npos || at + 6U >= line.size()) return false;
    out.title = unescapeLineText(line.substr(at + 6U));
    return true;
  }
  if (key == "field") {
    std::string a;
    std::string b;
    f64 length = 0.0;
    f64 width = 0.0;
    if (!(tokens >> a >> b) || !parseF64Token(a, length) || !parseF64Token(b, width)) return false;
    out.fieldLength = clampF64(length, kProfileFieldMin, kProfileFieldMax);
    out.fieldWidth = clampF64(width, kProfileFieldMin, kProfileFieldMax);
    return true;
  }
  if (key == "surface") {
    std::string value;
    SurfaceKind kind = SurfaceKind::Grass;
    if (!(tokens >> value) || !surfaceFromName(value, kind)) return false;
    out.surface = kind;
    return true;
  }
  if (key == "environment") {
    std::string value;
    EnvironmentKind kind = EnvironmentKind::Grass;
    if (!(tokens >> value) || !environmentFromName(value, kind)) return false;
    out.environment = kind;
    return true;
  }
  if (key == "player") {
    std::string speedKey;
    std::string speedToken;
    std::string jumpKey;
    std::string jumpToken;
    f64 speed = 0.0;
    f64 jump = 0.0;
    if (!(tokens >> speedKey >> speedToken >> jumpKey >> jumpToken) || speedKey != "speed" ||
        jumpKey != "jump" || !parseF64Token(speedToken, speed) || !parseF64Token(jumpToken, jump)) {
      return false;
    }
    out.playerSpeed = clampF64(speed, kSpeedMin, kSpeedMax);
    out.jumpHeight = clampF64(jump, kJumpMin, kJumpMax);
    return true;
  }
  if (key == "ball") {
    std::string typeToken;
    std::string choiceKey;
    std::string choiceToken;
    BallType type = BallType::Accurate;
    if (!(tokens >> typeToken >> choiceKey >> choiceToken) || !ballTypeFromName(typeToken, type) ||
        choiceKey != "choice" || (choiceToken != "on" && choiceToken != "off")) {
      return false;
    }
    out.ballDefault = type;
    out.ballChoice = choiceToken == "on";
    return true;
  }
  if (key == "kick") {
    std::string a;
    std::string b;
    std::string c;
    f64 base = 0.0;
    f64 scale = 0.0;
    f64 up = 0.0;
    if (!(tokens >> a >> b >> c) || !parseF64Token(a, base) || !parseF64Token(b, scale) ||
        !parseF64Token(c, up)) {
      return false;
    }
    out.kickBase = clampF64(base, kKickMin, kKickMax);
    out.kickSpeedScale = clampF64(scale, kKickMin, kKickMax);
    out.kickUp = clampF64(up, kKickMin, kKickMax);
    return true;
  }
  if (key == "mode") {
    std::string value;
    PlayMode mode = PlayMode::Kick;
    if (!(tokens >> value) || !playModeFromName(value, mode)) return false;
    out.mode = mode;
    return true;
  }
  if (key == "scoring") {
    std::string value;
    Scoring scoring = Scoring::Gate;
    if (!(tokens >> value) || !scoringFromName(value, scoring)) return false;
    out.scoring = scoring;
    return true;
  }
  if (key == "par") {
    std::string value;
    f64 par = 0.0;
    if (!(tokens >> value) || !parseF64Token(value, par)) return false;
    out.par = static_cast<u32>(clampF64(std::floor(par), kParMin, kParMax));
    return true;
  }
  if (key == "density") {
    std::string ballToken;
    std::string crateToken;
    f64 ball = 0.0;
    f64 crate = 0.0;
    if (!(tokens >> ballToken >> crateToken) || !parseF64Token(ballToken, ball) ||
        !parseF64Token(crateToken, crate) || ball < 0.0 || crate < 0.0 || ball > 1000000.0 ||
        crate > 1000000.0)
      return false;
    out.ballDensity = ball;
    out.crateDensity = crate;
    return true;
  }
  if (key == "wind") {
    // `wind <speed> <direction>` — a line missing either value is ignored
    // as a whole (never half-applied), like every other key here.
    std::string speedToken;
    std::string directionToken;
    f64 speed = 0.0;
    f64 direction = 0.0;
    if (!(tokens >> speedToken >> directionToken) || !parseF64Token(speedToken, speed) ||
        !parseF64Token(directionToken, direction)) {
      return false;
    }
    out.windSpeed = clampF64(speed, 0.0, kProfileWindMax);
    out.windDirection = direction;
    return true;
  }
  if (key == "match") {
    std::string value;
    f64 seconds = 0.0;
    if (!(tokens >> value) || !parseF64Token(value, seconds)) return false;
    out.matchSeconds = clampF64(seconds, 0.0, kProfileMatchMax);
    return true;
  }
  if (key == "weather") {
    // `weather <rain> <wetness>` — both or neither, like `wind`.
    std::string rainToken;
    std::string wetToken;
    f64 rain = 0.0;
    f64 wet = 0.0;
    if (!(tokens >> rainToken >> wetToken) || !parseF64Token(rainToken, rain) ||
        !parseF64Token(wetToken, wet)) {
      return false;
    }
    out.rain = clampF64(rain, 0.0, kProfileRainMax);
    out.wetness = clampF64(wet, 0.0, kProfileWetMax);
    return true;
  }
  if (key == "time") {
    std::string value;
    f64 hour = 0.0;
    if (!(tokens >> value) || !parseF64Token(value, hour)) return false;
    out.hour = clampF64(hour, 0.0, kProfileHourMax);
    return true;
  }
  if (key == "arena") {
    std::string value;
    if (!(tokens >> value)) return false;
    if (value != "on" && value != "off") return false;
    out.arena = value == "on";
    return true;
  }
  if (key == "loot-drops") {
    std::string value, extra;
    if (!(tokens >> value) || (value != "on" && value != "off") || (tokens >> extra)) return false;
    out.lootDrops = value == "on";
    return true;
  }
  if (key == "armor") {
    std::string value, extra;
    if (!(tokens >> value) || (value != "on" && value != "off") || (tokens >> extra)) return false;
    out.armor = value == "on";
    return true;
  }
  if (key == "loot") {
    std::string value, extra;
    if (!(tokens >> value) || (value != "on" && value != "off") || (tokens >> extra)) return false;
    out.loot = value == "on";
    return true;
  }
  if (key == "zone") {
    std::string a,b,c,d,e,extra;
    if (!(tokens >> a)) return false;
    if (a=="off") {
      if (tokens >> extra) return false;
      out.safeZone.enabled=false;return true;
    }
    SafeZoneSpec zone;zone.enabled=true;
    if (!(tokens >> b >> c >> d >> e) || (tokens >> extra) ||
        !parseF64Token(a,zone.startRadius) || !parseF64Token(b,zone.endRadius) ||
        !parseF64Token(c,zone.waitSeconds) || !parseF64Token(d,zone.shrinkSeconds) ||
        !parseF64Token(e,zone.damagePerSecond) || !validSafeZone(zone)) return false;
    out.safeZone=zone;return true;
  }
  if (key == "elimination") {
    std::string value, extra;
    if (!(tokens >> value) || (value != "on" && value != "off") || (tokens >> extra)) return false;
    out.elimination = value == "on";
    return true;
  }
  if (key == "weapon") {
    // All six numbers or none: a half-written weapon line is ignored whole
    // rather than leaving a rifle with someone else's reload time.
    std::string a1, a2, a3, a4, a5, a6;
    f64 health = 0.0, magazine = 0.0, fireRate = 0.0, damage = 0.0, range = 0.0, reload = 0.0;
    if (!(tokens >> a1 >> a2 >> a3 >> a4 >> a5 >> a6)) return false;
    if (!parseF64Token(a1, health) || !parseF64Token(a2, magazine) || !parseF64Token(a3, fireRate) ||
        !parseF64Token(a4, damage) || !parseF64Token(a5, range) || !parseF64Token(a6, reload)) {
      return false;
    }
    out.health = static_cast<u32>(clampF64(std::floor(health), 1.0, static_cast<f64>(kProfileHealthMax)));
    out.magazine =
        static_cast<u32>(clampF64(std::floor(magazine), 1.0, static_cast<f64>(kProfileMagazineMax)));
    out.fireRate = clampF64(fireRate, 0.1, kProfileFireRateMax);
    out.damage = static_cast<u32>(clampF64(std::floor(damage), 1.0, static_cast<f64>(kProfileDamageMax)));
    out.range = clampF64(range, 1.0, kProfileRangeMax);
    out.reloadTime = clampF64(reload, 0.1, kProfileReloadMax);
    return true;
  }
  if (key == "rules") {
    std::string value;
    if (!(tokens >> value)) return false;
    if (value != "on" && value != "off") return false;
    out.rules = value == "on";
    return true;
  }
  if (key == "stamina") {
    std::string value;
    f64 stamina = 0.0;
    if (!(tokens >> value) || !parseF64Token(value, stamina)) return false;
    out.stamina = clampF64(stamina, 0.0, kProfileStaminaMax);
    return true;
  }
  if (key == "golden") {
    std::string value;
    if (!(tokens >> value)) return false;
    if (value != "on" && value != "off") return false;
    out.goldenGoal = value == "on";
    return true;
  }
  if (key == "contact") {
    std::string value;
    if (!(tokens >> value)) return false;
    if (value != "on" && value != "off") return false;
    out.contactPhysics = value == "on";
    return true;
  }
  if (key == "camera") {
    std::string value;
    CameraStyle style = CameraStyle::Orbit;
    if (!(tokens >> value) || !cameraStyleFromName(value, style)) return false;
    out.camera = style;
    return true;
  }
  if (key == "ai-seed") {
    std::string token;
    if (!(tokens >> token) || token.empty() || token.size() > 10U ||
        token.find_first_not_of("0123456789") != std::string::npos) return false;
    const unsigned long long value = std::stoull(token);
    if (value > std::numeric_limits<u32>::max()) return false;
    out.aiSeed = static_cast<u32>(value);
    return true;
  }
  if (key == "ai") {
    std::string value;
    f64 skill = 0.0;
    if (!(tokens >> value) || !parseF64Token(value, skill)) return false;
    out.aiSkill = clampF64(skill, 0.0, kProfileAiMax);
    return true;
  }
  if (key == "tricks") {
    std::string value;
    if (!(tokens >> value)) return false;
    if (value != "on" && value != "off") return false;
    out.tricks = value == "on";
    return true;
  }
  if (key == "team") {
    std::string value;
    f64 team = 0.0;
    if (!(tokens >> value) || !parseF64Token(value, team)) return false;
    out.teamSize = static_cast<u32>(
        clampF64(std::floor(team), static_cast<f64>(kProfileTeamMin), static_cast<f64>(kProfileTeamMax)));
    return true;
  }
  if (key == "slot") {
    // `slot <role> <x> <depth>` — one line per player of a side. A line with a
    // role the engine does not know, or a missing number, is dropped whole
    // (like every other key here) rather than leaving a striker standing where
    // a keeper should.
    std::string roleToken;
    std::string xToken;
    std::string depthToken;
    f64 x = 0.0;
    f64 depth = 0.0;
    if (!(tokens >> roleToken >> xToken >> depthToken) || !parseF64Token(xToken, x) ||
        !parseF64Token(depthToken, depth)) {
      return false;
    }
    SquadRole role = SquadRole::Middle;
    if (!squadRoleFromName(roleToken, role)) return false;
    SquadSlot slot;
    slot.role = role;
    slot.x = clampF64(x, kProfileSlotMin, kProfileSlotMax);
    slot.depth = clampF64(depth, kProfileSlotMin, kProfileSlotMax);
    out.squad.push_back(slot);
    return true;
  }
  if (key == "offside") {
    std::string value;
    if (!(tokens >> value) || (value != "on" && value != "off")) return false;
    out.offside = value == "on";
    return true;
  }
  if (key == "shape") {
    // `shape hold 0.4`: how much of their authored depth a computer side keeps
    // while the ball is in play. Clamped like `field` and `slot` rather than
    // refused, so a profile that says 3 gets "keep your lines" and not a
    // silently dropped line.
    std::string what;
    f64 value = kProfileShapeHoldDefault;
    if (!(tokens >> what >> value) || what != "hold") return false;
    out.shapeHold = std::min(kProfileShapeHoldMax, std::max(kProfileShapeHoldMin, value));
    return true;
  }
  return false;
}

std::string ProfileIO::save(const GameProfile& profile) {
  if (profile.safeZone.enabled && !validSafeZone(profile.safeZone)) return {};
  std::string out = std::string(kHeader) + '\n';
  for (const std::string& line : lines(profile)) out += line + '\n';
  return out;
}

bool ProfileIO::saveToFile(const GameProfile& profile, const std::string& path, std::string& error) {
  if (profile.safeZone.enabled && !validSafeZone(profile.safeZone)) {error="invalid safe zone";return false;}
  std::ofstream file(path, std::ios::binary);
  if (!file) {
    error = "failed to write profile file: " + path;
    return false;
  }
  file << save(profile);
  if (!file) {
    error = "failed to write profile file: " + path;
    return false;
  }
  return true;
}

bool ProfileIO::load(const std::string& text, GameProfile& out, std::string& error) {
  GameProfile parsed;
  bool named = false;
  std::istringstream stream(text);
  std::string line;
  while (std::getline(stream, line)) {
    line = stripCR(line);
    if (line.empty() || line[0] == '#') continue;
    const bool wasName = line.rfind("name ", 0) == 0;
    const bool valid=parseLine(line, parsed);
    if (!valid && (line=="zone" || line.rfind("zone ",0U)==0U)) {error="invalid safe zone";return false;}
    if (!valid) {
      std::istringstream words(line);std::string key;words >> key;
      if (key=="loot") {error="invalid loot setting";return false;}
      if (key=="armor") {error="invalid armor setting";return false;}
      if (key=="loot-drops") {error="invalid loot-drops setting";return false;}
    }
    if (valid && wasName) named = true;
  }
  if (!named) {
    error = "profile has no name line";
    return false;
  }
  out = parsed;
  return true;
}

bool ProfileIO::loadFromFile(const std::string& path, GameProfile& out, std::string& error) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    error = "failed to open profile file: " + path;
    return false;
  }
  std::ostringstream buffer;
  buffer << file.rdbuf();
  if (file.bad()) {
    error = "failed to read profile file: " + path;
    return false;
  }
  return load(buffer.str(), out, error);
}

}  // namespace kimia
