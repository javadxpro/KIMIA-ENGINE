#include <kimia/GameplayEvents.h>

#include <kimia/Audio.h>

namespace kimia {

namespace {

// The one list. Order matches the enum in World.h, and the unit test walks
// every value so a new event with no cue fails the build's test run rather
// than going silent in the game. (It had already drifted once: a pass and a
// keeper's save were both fired and both silent, because nothing checked the
// list against the enum — the coverage test is what makes that impossible now.)
const GameplayEventInfo kEvents[] = {
    {WorldEditor::GameEvent::Shot, "shot", "shot"},
    {WorldEditor::GameEvent::Kick, "kick", "kick"},
    {WorldEditor::GameEvent::Pass, "pass", "pass"},
    {WorldEditor::GameEvent::Save, "save", "save"},
    {WorldEditor::GameEvent::Holed, "holed", "holed"},
    {WorldEditor::GameEvent::Goal, "goal", "goal"},
    {WorldEditor::GameEvent::RoundOver, "roundover", "round"},
    {WorldEditor::GameEvent::Whistle, "whistle", "whistle"},
    {WorldEditor::GameEvent::Tackle, "tackle", "tackle"},
    {WorldEditor::GameEvent::Trick, "trick", "trick"},
};

const GameplayEventInfo* infoFor(WorldEditor::GameEvent event) {
  for (const GameplayEventInfo& info : kEvents) {
    if (info.event == event) return &info;
  }
  return nullptr;
}

}  // namespace

const std::vector<GameplayEventInfo>& gameplayEvents() {
  static const std::vector<GameplayEventInfo> table(std::begin(kEvents), std::end(kEvents));
  return table;
}

const char* soundCueFor(WorldEditor::GameEvent event) {
  const GameplayEventInfo* info = infoFor(event);
  return info != nullptr ? info->cue : "";
}

const char* triggerFor(WorldEditor::GameEvent event) {
  const GameplayEventInfo* info = infoFor(event);
  return info != nullptr ? info->trigger : "";
}

std::vector<const char*> pumpGameplayEvents(WorldEditor& editor) {
  std::vector<const char*> cues;
  for (const WorldEditor::GameEvent event : editor.drainEvents()) {
    const char* trigger = triggerFor(event);
    // A component bound to this trigger fires here, without any game code
    // knowing the component exists. An empty trigger is never fired: an
    // unbound "" would match every component with an empty trigger field.
    if (trigger != nullptr && trigger[0] != '\0') editor.fireTrigger(trigger);
    const char* cue = soundCueFor(event);
    if (cue != nullptr && cue[0] != '\0') cues.push_back(cue);
  }
  return cues;
}

const char* musicPhaseFor(const WorldEditor& editor) {
  // A tournament between fixtures plays the tournament theme instead of the
  // menu's — the ladder screen is part of the competition.
  if (editor.tournamentActive() && (!editor.playing() || editor.matchOver())) return "tournament";
  if (!editor.playing() || !editor.matchMode() || editor.matchOver()) return "menu";
  if (editor.goldenGoalActive()) return "overtime";
  return editor.matchClock() > editor.world().profile.matchSeconds * 0.5 ? "first" : "second";
}

std::vector<std::pair<std::string, AudioBuffer>> gameplaySoundBuffers() {
  std::vector<std::pair<std::string, AudioBuffer>> bank;
  // Procedural cues: no asset files, so a published game has sound with
  // nothing next to the binary.
  bank.emplace_back("shot", AudioBuffer::thock(0.12, 1400.0));
  bank.emplace_back("kick", AudioBuffer::thock(0.16, 700.0));
  // A pass is a shorter, higher tap than a shot: the same boot, half the
  // commitment. A save is the dullest thud on the pitch — a body in the way.
  bank.emplace_back("pass", AudioBuffer::thock(0.09, 1050.0));
  bank.emplace_back("save", AudioBuffer::thock(0.24, 260.0));
  bank.emplace_back(
      "holed",
      AudioBuffer::concat(AudioBuffer::tone(660.0, 0.12), AudioBuffer::tone(990.0, 0.25)));
  bank.emplace_back("goal", AudioBuffer::tone(440.0, 0.5, 0.6, 880.0));
  bank.emplace_back("round", AudioBuffer::concat(AudioBuffer::concat(AudioBuffer::tone(523.25, 0.15),
                                                                     AudioBuffer::tone(659.25, 0.15)),
                                                 AudioBuffer::tone(783.99, 0.35))
                                 );
  // A referee's whistle is a shrill held note; a tackle is a duller, lower
  // thock than a clean kick; a completed trick is a bright rising flourish.
  bank.emplace_back("whistle", AudioBuffer::tone(2100.0, 0.30, 0.5, 2400.0));
  bank.emplace_back("tackle", AudioBuffer::thock(0.20, 320.0));
  bank.emplace_back(
      "trick",
      AudioBuffer::concat(AudioBuffer::tone(880.0, 0.09), AudioBuffer::tone(1318.5, 0.16)));
  // A menu button: the quietest tap, so pressing options has a voice too.
  bank.emplace_back("click", AudioBuffer::thock(0.05, 2200.0));
  return bank;
}

std::vector<std::pair<std::string, std::vector<u8>>> gameplaySoundBank() {
  std::vector<std::pair<std::string, std::vector<u8>>> bank;
  for (const auto& [name, buffer] : gameplaySoundBuffers()) {
    bank.emplace_back(name, buffer.encodeWAV());
  }
  return bank;
}

const std::vector<GameplaySoundFile>& gameplaySoundFiles() {
  // The IFS SoundEffects pack, one entry per (cue, file): entries that share
  // a cue are mixed together at load. A goal is the horn over the crowd.
  static const std::vector<GameplaySoundFile> table = {
      {"kick", "Kick_01.wav", 1.0},   {"shot", "Kick_05.wav", 1.0},
      {"pass", "Kick_03.wav", 1.0},   {"save", "PostHit.wav", 1.0},
      {"goal", "GoalHorn.wav", 0.9},  {"goal", "CrowdCheer_01.wav", 0.8},
      {"whistle", "Whistle_Start.wav", 1.0}, {"round", "Whistle_End.wav", 1.0},
      {"tackle", "Slide_01.wav", 1.0}, {"click", "ButtonClick.wav", 1.0},
  };
  return table;
}

}  // namespace kimia
