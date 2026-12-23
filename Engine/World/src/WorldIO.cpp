#include <kimia/WorldIO.h>

#include <kimia/SceneIO.h>
#include <kimia/TextFormat.h>

#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <set>
#include <sstream>

namespace kimia {

namespace {

constexpr const char* kProfilePrefix = "# profile ";  // + one ProfileIO body line

// Old files carry no field size: the ground plane they saved is the field.
// Any world without a `# profile field` line takes its size from the ground
// so a 20 x 20 sandbox file still plays on 20 x 20.
void fieldFromGround(WorldData& world) {
  const EntityData* ground = world.scene.get(world.scene.find("Ground"));
  if (ground == nullptr || ground->mesh != MeshKind::Plane) return;
  const f64 width = ground->transform.scale.x;
  const f64 length = ground->transform.scale.z;
  if (width >= kProfileFieldMin && width <= kProfileFieldMax) world.profile.fieldWidth = width;
  if (length >= kProfileFieldMin && length <= kProfileFieldMax) world.profile.fieldLength = length;
}

}  // namespace

namespace {

// Rule lines pack several values onto one line, so a value containing a
// space has to survive being split apart again. escapeLineText only
// guards newlines and backslashes, which is right for a whole-line value
// and wrong here — a rule called "on goal" arrived back as "on".
std::string escapeWord(const std::string& text) {
  if (text.empty()) return "-";
  std::string out = escapeLineText(text);
  std::string packed;
  packed.reserve(out.size());
  for (const char c : out) {
    if (c == ' ') {
      packed += "\\s";
    } else {
      packed += c;
    }
  }
  return packed;
}

std::string unescapeWord(const std::string& token) {
  if (token == "-") return std::string();
  std::string spaced;
  spaced.reserve(token.size());
  for (usize i = 0; i < token.size(); ++i) {
    if (token[i] == '\\' && i + 1U < token.size() && token[i + 1U] == 's') {
      spaced += ' ';
      ++i;
      continue;
    }
    spaced += token[i];
  }
  return unescapeLineText(spaced);
}

// Splits on spaces. Rule text is escaped on the way out, so a name with a
// space in it survives as one token.
std::vector<std::string> splitWords(const std::string& line) {
  std::vector<std::string> parts;
  std::istringstream stream(line);
  std::string word;
  while (stream >> word) parts.push_back(word);
  return parts;
}

f64 parseNumber(const std::string& token) {
  try {
    const f64 value = std::stod(token);
    // "inf" and "nan" are corrupt numbers too: std::stod reads them, nothing
    // downstream can hold them.
    return std::isfinite(value) ? value : 0.0;
  } catch (...) {
    return 0.0;  // a corrupt number reads as zero rather than refusing the file
  }
}

}  // namespace

bool WorldIO::save(const WorldData& world, std::string& out) {
  if (world.profile.safeZone.enabled && !validSafeZone(world.profile.safeZone)) return false;
  std::set<std::string> levelIds;
  if (world.architectureLevels.size()>architecture::kMaxLevels) return false;
  for (const auto& level:world.architectureLevels)
    if (!architecture::validLevel(level) || !levelIds.insert(level.id).second) return false;
  std::string sceneText;
  if (!SceneIO::save(world.scene, sceneText)) return false;
  std::ostringstream stream;
  // The file declares the version of what it CONTAINS: the scene's own header
  // decides. (A world used to write v1 here and drop the scene's header, so a
  // world whose scene carried entity ids claimed to be v1 and lost them in any
  // reader that trusted the header.) A scene without ids still says v1, so
  // every world on disk today stays byte-identical.
  const usize sceneHeaderEnd = sceneText.find('\n');
  if (world.profile.aiSeed.has_value() || !world.characterAiPowers.empty()) {
    stream << "# KIMIA scene v" << SceneIO::kAiVersion << '\n';
  } else if ((world.profile.ballDensity > 0.0 || world.profile.crateDensity > 0.0) &&
             sceneText.rfind("# KIMIA scene v5", 0U) != 0U) {
    // Old readers must refuse a world whose profile changes the mass law,
    // even when none of its individual entities carries a density field.
    stream << "# KIMIA scene v" << SceneIO::kDensityVersion << '\n';
  } else {
    stream << (sceneHeaderEnd == std::string::npos ? std::string("# KIMIA scene v1")
                                                   : sceneText.substr(0U, sceneHeaderEnd))
           << '\n';
  }
  for (const auto& power : world.characterAiPowers) {
    stream << "# ai-power " << power.first << ' ' << std::setprecision(17) << power.second << '\n';
  }
  stream << "# world name " << escapeLineText(world.name) << '\n';
  for (const auto& level:world.architectureLevels)
    stream << "# architecture-level " << level.id << ' ' << std::setprecision(std::numeric_limits<f64>::max_digits10)
           << level.elevation << ' ' << escapeLineText(level.name) << '\n';
  for (const std::string& line : ProfileIO::lines(world.profile)) stream << kProfilePrefix << line << '\n';
  stream << "# player speed " << formatFixed6(world.player.speed) << " color "
         << formatFixed6(world.player.color.x) << ' ' << formatFixed6(world.player.color.y) << ' '
         << formatFixed6(world.player.color.z) << '\n';
  stream << "# ball type " << ballTypeName(world.ball.type) << '\n';
  {
    // The ball color line is written only when the world skinned the ball
    // away from its type's default: every shipped world round-trips byte for
    // byte, and a custom look still survives a save.
    BallConfig defaults;
    applyBallType(defaults, world.ball.type);
    if (world.ball.color.x != defaults.color.x || world.ball.color.y != defaults.color.y ||
        world.ball.color.z != defaults.color.z) {
      stream << "# ball color " << formatFixed6(world.ball.color.x) << ' ' << formatFixed6(world.ball.color.y)
             << ' ' << formatFixed6(world.ball.color.z) << '\n';
    }
  }
  stream << "# env " << environmentName(world.environment) << '\n';
  stream << "# score " << world.score << '\n';
  // Match score: only written for a match in progress, so no existing world
  // file grew a line.
  if (world.scoreTeam1 > 0U || world.scoreTeam2 > 0U) {
    stream << "# match " << world.scoreTeam1 << ' ' << world.scoreTeam2 << '\n';
  }
  // The personal record on this course (hole scoring). Written only once a
  // round has been finished, so files of worlds that were never played stay
  // byte-identical to the ones older versions wrote.
  if (world.bestRound > 0U) stream << "# best " << world.bestRound << '\n';

  // Visual logic. Written only when the world actually has rules, so every
  // file made before logic existed still saves byte-identically.
  for (const Variable& variable : world.logic.variables) {
    stream << "# var " << escapeWord(variable.name) << ' ' << (variable.isText ? "text" : "number") << ' '
           << (variable.isText ? escapeWord(variable.text) : formatFixed6(variable.number)) << '\n';
  }
  // The user's own interface. Written only when there is one, so a world
  // made before panels existed still saves byte-identically.
  for (const Panel& panel : world.hud.panels) {
    stream << "# panel " << escapeWord(panel.name) << ' ' << panelKindName(panel.kind) << ' '
           << (panel.visible ? "on" : "off") << ' ' << formatFixed6(panel.x) << ' ' << formatFixed6(panel.y)
           << ' ' << formatFixed6(panel.width) << ' ' << formatFixed6(panel.height) << ' '
           << escapeWord(panel.text) << ' ' << escapeWord(panel.variable) << ' '
           << formatFixed6(panel.maximum) << ' ' << escapeWord(panel.event) << ' '
           << formatFixed6(panel.color.x) << ' ' << formatFixed6(panel.color.y) << ' '
           << formatFixed6(panel.color.z) << ' ' << formatFixed6(panel.background.x) << ' '
           << formatFixed6(panel.background.y) << ' ' << formatFixed6(panel.background.z) << ' '
           << formatFixed6(panel.opacity) << ' ' << panel.scale << '\n';
  }
  // Particle recipes. Written only when the game has any.
  for (const Emitter& emitter : world.emitters.emitters) {
    stream << "# emitter " << escapeWord(emitter.name) << ' ' << emitter.count << ' '
           << formatFixed6(emitter.life) << ' ' << formatFixed6(emitter.speed) << ' '
           << formatFixed6(emitter.spread) << ' ' << formatFixed6(emitter.direction.x) << ' '
           << formatFixed6(emitter.direction.y) << ' ' << formatFixed6(emitter.direction.z) << ' '
           << formatFixed6(emitter.gravity) << ' ' << formatFixed6(emitter.size) << ' '
           << formatFixed6(emitter.shrink) << ' ' << formatFixed6(emitter.colorStart.x) << ' '
           << formatFixed6(emitter.colorStart.y) << ' ' << formatFixed6(emitter.colorStart.z) << ' '
           << formatFixed6(emitter.colorEnd.x) << ' ' << formatFixed6(emitter.colorEnd.y) << ' '
           << formatFixed6(emitter.colorEnd.z) << ' ' << formatFixed6(emitter.drag) << '\n';
  }
  // The game's controls. One line per control, then one per binding.
  if (world.input.showStick) {
    stream << "# stick " << formatFixed6(world.input.stickSpot.x) << ' '
           << formatFixed6(world.input.stickSpot.y) << ' ' << formatFixed6(world.input.stickSpot.size)
           << '\n';
  }
  for (const Control& control : world.input.controls) {
    stream << "# control " << escapeWord(control.name) << ' ' << formatFixed6(control.spot.x) << ' '
           << formatFixed6(control.spot.y) << ' ' << formatFixed6(control.spot.size) << ' '
           << escapeWord(control.spot.label) << ' ' << escapeWord(control.clipFile) << ' '
           << escapeWord(control.clip) << ' ' << escapeWord(control.sound) << ' '
           << escapeWord(control.target) << '\n';
    for (const Binding& binding : control.bindings) {
      stream << "# bind " << sourceName(binding.source) << ' ' << escapeWord(binding.code) << '\n';
    }
  }
  for (const Rule& rule : world.logic.rules) {
    // One line per rule, then one per condition and action belonging to
    // it. Flat lines survive hand-editing far better than nesting does.
    stream << "# rule " << escapeWord(rule.name) << ' ' << (rule.enabled ? "on" : "off") << ' '
           << triggerName(rule.trigger) << ' ' << escapeWord(rule.subject) << ' ' << escapeWord(rule.other)
           << ' ' << formatFixed6(rule.number) << '\n';
    for (const Condition& condition : rule.conditions) {
      stream << "# if " << escapeWord(condition.variable) << ' ' << compareName(condition.compare) << ' '
             << (condition.useText ? "text" : "number") << ' '
             << (condition.useText ? escapeWord(condition.text) : formatFixed6(condition.number)) << '\n';
    }
    for (const Action& action : rule.actions) {
      stream << "# do " << actName(action.act) << ' ' << escapeWord(action.target) << ' '
             << escapeWord(action.text) << ' ' << formatFixed6(action.number) << ' '
             << formatFixed6(action.amount.x) << ' ' << formatFixed6(action.amount.y) << ' '
             << formatFixed6(action.amount.z) << '\n';
    }
  }
  // Entity lines: everything after the v1 header line.
  const usize headerEnd = sceneText.find('\n');
  if (headerEnd != std::string::npos) stream << sceneText.substr(headerEnd + 1U);
  out = stream.str();
  return true;
}

bool WorldIO::saveToFile(const WorldData& world, const std::string& path, std::string& error) {
  std::string text;
  if (!save(world, text)) {
    error = "failed to serialize world";
    return false;
  }
  std::ofstream file(path, std::ios::binary);
  if (!file) {
    error = "failed to write world file: " + path;
    return false;
  }
  file << text;
  return static_cast<bool>(file);
}

bool WorldIO::load(const std::string& text, WorldData& out, std::string& error) {
  Scene scene;
  if (!SceneIO::load(text, scene, error)) return false;
  out = WorldData{};
  out.scene = std::move(scene);
  // Scan the comment lines for our metadata; anything unknown is ignored
  // (tolerant load — old v1 files simply use the defaults).
  bool hasField = false;
  std::set<std::string> levelIds;
  std::istringstream stream(text);
  std::string line;
  while (std::getline(stream, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.rfind("# world name ", 0) == 0) {
      out.name = unescapeLineText(line.substr(13U));
    } else if (line.rfind("# name ", 0) == 0) {
      // The spelling the two oldest worlds in the tree use
      // (Worlds/anim_demo.kimia, Worlds/kimia_poster.kimia). Nothing ever
      // read it, so those files quietly loaded as "MyWorld"; a word this
      // specific in a world file can only mean the world's name, so it is
      // read now (and a file saved back uses the current spelling).
      out.name = unescapeLineText(line.substr(7U));
    } else if (line.rfind("# architecture-level ", 0) == 0) {
      std::istringstream fields(line.substr(21U));
      std::string id,elevationToken,encodedName;
      f64 elevation=0;
      if (!(fields >> id >> elevationToken) || !std::getline(fields,encodedName) || encodedName.empty() ||
          encodedName.front()!=' ' || !parseF64Token(elevationToken,elevation)) {
        error="invalid architecture level";return false;
      }
      architecture::Level level{id,unescapeLineText(encodedName.substr(1U)),elevation};
      if (out.architectureLevels.size()>=architecture::kMaxLevels || !architecture::validLevel(level) ||
          !levelIds.insert(id).second) {
        error="invalid or duplicate architecture level";return false;
      }
      out.architectureLevels.push_back(std::move(level));
    } else if (line.rfind("# ai-power ", 0) == 0) {
      std::istringstream values(line.substr(11U));
      std::string keyToken, powerToken, extra;
      f64 power = 0.0;
      if (!(values >> keyToken >> powerToken) || values >> extra || keyToken.size() > 10U ||
          keyToken.find_first_not_of("0123456789") != std::string::npos ||
          !parseF64Token(powerToken, power) || power < 0.0 || power > 1.0) {
        error = "invalid character AI power";
        return false;
      }
      const auto key = std::stoull(keyToken);
      if (key > 0xffffffffULL) {
        error = "invalid character AI identity";
        return false;
      }
      out.characterAiPowers[static_cast<u32>(key)] = power;
    } else if (line.rfind(kProfilePrefix, 0) == 0) {
      const std::string body = line.substr(10U);
      const bool parsed=ProfileIO::parseLine(body, out.profile);
      if (!parsed && (body=="zone" || body.rfind("zone ",0U)==0U)) {
        error="invalid safe zone";return false;
      }
      if (!parsed) {
        std::istringstream words(body);std::string key;words >> key;
        if (key=="loot") {error="invalid loot setting";return false;}
        if (key=="armor") {error="invalid armor setting";return false;}
        if (key=="loot-drops") {error="invalid loot-drops setting";return false;}
      }
      if (parsed && body.rfind("field ", 0) == 0) hasField = true;
    } else if (line.rfind("# player speed ", 0) == 0) {
      std::istringstream tokens(line.substr(15U));
      std::string speedToken;
      tokens >> speedToken;
      f64 speed = kWorldPlayerNormal;
      if (parseF64Token(speedToken, speed)) out.player.speed = speed;
      std::string keyword;
      std::string tr;
      std::string tg;
      std::string tb;
      f64 r = 0.0;
      f64 g = 0.0;
      f64 b = 0.0;
      if (tokens >> keyword >> tr >> tg >> tb && keyword == "color" && parseF64Token(tr, r) &&
          parseF64Token(tg, g) && parseF64Token(tb, b)) {
        out.player.color = Vec3{r, g, b};
      }
    } else if (line.rfind("# ball type ", 0) == 0) {
      BallType type = BallType::Accurate;
      ballTypeFromName(line.substr(12U), type);
      applyBallType(out.ball, type);
    } else if (line.rfind("# ball color ", 0) == 0) {
      // An optional skin on top of the ball type: the type owns the physics,
      // the color is presentation (a street ball reads white, not purple).
      std::istringstream tokens(line.substr(13U));
      f64 r = 0.0;
      f64 g = 0.0;
      f64 b = 0.0;
      if (tokens >> r >> g >> b) out.ball.color = Vec3{r, g, b};
    } else if (line.rfind("# env ", 0) == 0) {
      EnvironmentKind kind = EnvironmentKind::Grass;
      environmentFromName(line.substr(6U), kind);
      out.environment = kind;
    } else if (line.rfind("# score ", 0) == 0) {
      const std::string token = line.substr(8U);
      try {
        usize consumed = 0;
        const unsigned long long value = std::stoull(token, &consumed);
        if (consumed == token.size()) out.score = static_cast<u32>(value);
      } catch (...) {
      }
    } else if (line.rfind("# match ", 0) == 0) {
      std::istringstream tokens(line.substr(8U));
      unsigned long long first = 0ULL;
      unsigned long long second = 0ULL;
      if (tokens >> first >> second) {
        out.scoreTeam1 = static_cast<u32>(first);
        out.scoreTeam2 = static_cast<u32>(second);
      }
    } else if (line.rfind("# best ", 0) == 0) {
      const std::string token = line.substr(7U);
      try {
        usize consumed = 0;
        const unsigned long long value = std::stoull(token, &consumed);
        if (consumed == token.size()) out.bestRound = static_cast<u32>(value);
      } catch (...) {
      }
    } else if (line.rfind("# var ", 0) == 0) {
      const std::vector<std::string> parts = splitWords(line.substr(6U));
      if (parts.size() >= 3U) {
        Variable variable;
        variable.name = unescapeWord(parts[0]);
        variable.isText = parts[1] == "text";
        if (variable.isText) {
          variable.text = unescapeWord(parts[2]);
        } else {
          variable.number = parseNumber(parts[2]);
        }
        out.logic.variables.push_back(variable);
      }
    } else if (line.rfind("# panel ", 0) == 0) {
      const std::vector<std::string> parts = splitWords(line.substr(8U));
      if (parts.size() >= 18U) {
        Panel panel;
        panel.name = unescapeWord(parts[0]);
        if (!panelKindFromName(parts[1], panel.kind)) panel.kind = PanelKind::Label;
        panel.visible = parts[2] != "off";
        panel.x = parseNumber(parts[3]);
        panel.y = parseNumber(parts[4]);
        panel.width = parseNumber(parts[5]);
        panel.height = parseNumber(parts[6]);
        panel.text = unescapeWord(parts[7]);
        panel.variable = unescapeWord(parts[8]);
        panel.maximum = parseNumber(parts[9]);
        panel.event = unescapeWord(parts[10]);
        panel.color = Vec3{parseNumber(parts[11]), parseNumber(parts[12]), parseNumber(parts[13])};
        panel.background = Vec3{parseNumber(parts[14]), parseNumber(parts[15]), parseNumber(parts[16])};
        panel.opacity = parseNumber(parts[17]);
        if (parts.size() >= 19U) panel.scale = static_cast<i32>(parseNumber(parts[18]));
        out.hud.panels.push_back(panel);
      }
    } else if (line.rfind("# emitter ", 0) == 0) {
      const std::vector<std::string> parts = splitWords(line.substr(10U));
      if (parts.size() >= 18U) {
        Emitter emitter;
        emitter.name = unescapeWord(parts[0]);
        emitter.count = static_cast<u32>(parseNumber(parts[1]));
        emitter.life = parseNumber(parts[2]);
        emitter.speed = parseNumber(parts[3]);
        emitter.spread = parseNumber(parts[4]);
        emitter.direction = Vec3{parseNumber(parts[5]), parseNumber(parts[6]), parseNumber(parts[7])};
        emitter.gravity = parseNumber(parts[8]);
        emitter.size = parseNumber(parts[9]);
        emitter.shrink = parseNumber(parts[10]);
        emitter.colorStart = Vec3{parseNumber(parts[11]), parseNumber(parts[12]), parseNumber(parts[13])};
        emitter.colorEnd = Vec3{parseNumber(parts[14]), parseNumber(parts[15]), parseNumber(parts[16])};
        emitter.drag = parseNumber(parts[17]);
        out.emitters.emitters.push_back(emitter);
      }
    } else if (line.rfind("# stick ", 0) == 0) {
      const std::vector<std::string> parts = splitWords(line.substr(8U));
      if (parts.size() >= 3U) {
        out.input.showStick = true;
        out.input.stickSpot.x = parseNumber(parts[0]);
        out.input.stickSpot.y = parseNumber(parts[1]);
        out.input.stickSpot.size = parseNumber(parts[2]);
      }
    } else if (line.rfind("# control ", 0) == 0) {
      const std::vector<std::string> parts = splitWords(line.substr(10U));
      if (parts.size() >= 8U) {
        Control control;
        control.name = unescapeWord(parts[0]);
        control.spot.x = parseNumber(parts[1]);
        control.spot.y = parseNumber(parts[2]);
        control.spot.size = parseNumber(parts[3]);
        control.spot.label = unescapeWord(parts[4]);
        control.clipFile = unescapeWord(parts[5]);
        control.clip = unescapeWord(parts[6]);
        control.sound = unescapeWord(parts[7]);
        if (parts.size() >= 9U) control.target = unescapeWord(parts[8]);
        out.input.controls.push_back(control);
      }
    } else if (line.rfind("# bind ", 0) == 0) {
      // Belongs to the control above it; a stray one is dropped rather
      // than inventing a control to hang it on.
      const std::vector<std::string> parts = splitWords(line.substr(7U));
      if (parts.size() >= 2U && !out.input.controls.empty()) {
        Binding binding;
        if (!sourceFromName(parts[0], binding.source)) binding.source = Source::Key;
        binding.code = unescapeWord(parts[1]);
        out.input.controls.back().bindings.push_back(binding);
      }
    } else if (line.rfind("# rule ", 0) == 0) {
      const std::vector<std::string> parts = splitWords(line.substr(7U));
      if (parts.size() >= 5U) {
        Rule rule;
        rule.name = unescapeWord(parts[0]);
        rule.enabled = parts[1] != "off";
        if (!triggerFromName(parts[2], rule.trigger)) rule.trigger = Trigger::Start;
        rule.subject = unescapeWord(parts[3]);
        rule.other = unescapeWord(parts[4]);
        if (parts.size() >= 6U) rule.number = parseNumber(parts[5]);
        out.logic.rules.push_back(rule);
      }
    } else if (line.rfind("# if ", 0) == 0) {
      // Belongs to the rule above it; a stray one with no rule is dropped
      // rather than inventing a rule to hang it on.
      const std::vector<std::string> parts = splitWords(line.substr(5U));
      if (parts.size() >= 4U && !out.logic.rules.empty()) {
        Condition condition;
        condition.variable = unescapeWord(parts[0]);
        if (!compareFromName(parts[1], condition.compare)) condition.compare = Compare::Equal;
        condition.useText = parts[2] == "text";
        if (condition.useText) {
          condition.text = unescapeWord(parts[3]);
        } else {
          condition.number = parseNumber(parts[3]);
        }
        out.logic.rules.back().conditions.push_back(condition);
      }
    } else if (line.rfind("# do ", 0) == 0) {
      const std::vector<std::string> parts = splitWords(line.substr(5U));
      if (parts.size() >= 7U && !out.logic.rules.empty()) {
        Action action;
        if (!actFromName(parts[0], action.act)) action.act = Act::SetVariable;
        action.target = unescapeWord(parts[1]);
        action.text = unescapeWord(parts[2]);
        action.number = parseNumber(parts[3]);
        action.amount = Vec3{parseNumber(parts[4]), parseNumber(parts[5]), parseNumber(parts[6])};
        out.logic.rules.back().actions.push_back(action);
      }
    }
  }
  if (!hasField) fieldFromGround(out);
  return true;
}

bool WorldIO::loadFromFile(const std::string& path, WorldData& out, std::string& error) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    error = "failed to open world file: " + path;
    return false;
  }
  std::ostringstream buffer;
  buffer << file.rdbuf();
  if (file.bad()) {
    error = "failed to read world file: " + path;
    return false;
  }
  return load(buffer.str(), out, error);
}

}  // namespace kimia
