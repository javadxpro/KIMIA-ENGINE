#include <kimia/Lobby.h>

#include <kimia/TextFormat.h>

#include <algorithm>
#include <cstdlib>
#include <sstream>

namespace kimia::net {

namespace {

constexpr const char* kRosterFormat = "kimia-lobby 1";
constexpr u32 kMaxTeamSize = 11U;
constexpr f64 kJoinRetrySeconds = 3.0;  // a join sent before the host was listening is sent again

const char* seatKindName(SeatKind kind) {
  switch (kind) {
    case SeatKind::Empty: return "empty";
    case SeatKind::Bot: return "bot";
    case SeatKind::Human: return "human";
  }
  return "empty";
}

bool parseSeatKind(const std::string& text, SeatKind& out) {
  if (text == "empty")
    out = SeatKind::Empty;
  else if (text == "bot")
    out = SeatKind::Bot;
  else if (text == "human")
    out = SeatKind::Human;
  else
    return false;
  return true;
}

// "kimia/<game>/<room>/<kind>[/<id>]" -> kind, id. False for any other topic.
bool splitRoomTopic(const std::string& topic, const std::string& prefix, std::string& kind, std::string& id) {
  if (topic.rfind(prefix, 0) != 0) return false;
  const std::string leaf = topic.substr(prefix.size());
  const usize slash = leaf.find('/');
  kind = leaf.substr(0, slash);
  id = slash == std::string::npos ? std::string() : leaf.substr(slash + 1U);
  return !kind.empty();
}

std::string payloadText(const Message& message) {
  return std::string(message.payload.begin(), message.payload.end());
}

// "<first-word> <rest>" split at the first space.
void splitFirstWord(const std::string& text, std::string& first, std::string& rest) {
  const usize space = text.find(' ');
  first = text.substr(0, space);
  rest = space == std::string::npos ? std::string() : text.substr(space + 1U);
}

// Deterministic 64-bit mixer (splitmix64) for codes and ids.
u64 mix(u64& state) {
  state += 0x9E3779B97F4A7C15ULL;
  u64 z = state;
  z = (z ^ (z >> 30U)) * 0xBF58476D1CE4E5B9ULL;
  z = (z ^ (z >> 27U)) * 0x94D049BB133111EBULL;
  return z ^ (z >> 31U);
}

constexpr const char* kCodeAlphabet = "ABCDEFGHJKMNPQRSTUVWXYZ23456789";  // 31 symbols, no look-alikes

std::string codeOf(u64 seed, usize length) {
  std::string code;
  u64 state = seed;
  for (usize i = 0; i < length; ++i) code += kCodeAlphabet[mix(state) % 31U];
  return code;
}

}  // namespace

// --- Roster -------------------------------------------------------------------

usize Roster::humans() const {
  return static_cast<usize>(
      std::count_if(seats.begin(), seats.end(), [](const Seat& s) { return s.kind == SeatKind::Human; }));
}

usize Roster::bots() const {
  return static_cast<usize>(
      std::count_if(seats.begin(), seats.end(), [](const Seat& s) { return s.kind == SeatKind::Bot; }));
}

usize Roster::empties() const {
  return static_cast<usize>(
      std::count_if(seats.begin(), seats.end(), [](const Seat& s) { return s.kind == SeatKind::Empty; }));
}

usize Roster::seatOf(const std::string& clientId) const {
  for (usize i = 0; i < seats.size(); ++i) {
    if (seats[i].kind == SeatKind::Human && seats[i].clientId == clientId) return i;
  }
  return seats.size();
}

bool Roster::everyHumanReady() const {
  return std::all_of(seats.begin(), seats.end(),
                     [](const Seat& s) { return s.kind != SeatKind::Human || s.ready; });
}

std::string encodeRoster(const Roster& roster) {
  std::ostringstream out;
  out << kRosterFormat << '\n';
  out << "room " << roster.room << '\n';
  out << "host " << roster.hostId << '\n';
  out << "team " << roster.teamSize << '\n';
  out << "rev " << roster.revision << '\n';
  out << "started " << (roster.started ? 1 : 0) << '\n';
  for (usize i = 0; i < roster.seats.size(); ++i) {
    const Seat& seat = roster.seats[i];
    out << "seat " << i << ' ' << static_cast<u32>(seat.team) << ' ' << seatKindName(seat.kind) << ' '
        << (seat.clientId.empty() ? "-" : seat.clientId) << ' ' << (seat.ready ? 1 : 0) << ' '
        << escapeLineText(seat.name) << '\n';
  }
  return out.str();
}

bool decodeRoster(const std::string& text, Roster& out) {
  std::istringstream in(text);
  std::string line;
  if (!std::getline(in, line) || trimmed(line) != kRosterFormat) return false;
  Roster roster;
  bool sized = false;
  while (std::getline(in, line)) {
    std::string key;
    std::string rest;
    splitFirstWord(trimmed(line), key, rest);
    if (key.empty()) continue;
    if (key == "room") {
      roster.room = rest;
    } else if (key == "host") {
      roster.hostId = rest;
    } else if (key == "team") {
      const u64 size = std::strtoull(rest.c_str(), nullptr, 10);
      if (size == 0U || size > kMaxTeamSize) return false;
      roster.teamSize = static_cast<u32>(size);
      roster.seats.assign(static_cast<usize>(roster.teamSize) * 2U, Seat{});
      for (usize i = 0; i < roster.seats.size(); ++i) roster.seats[i].team = i < roster.teamSize ? 1U : 2U;
      sized = true;
    } else if (key == "rev") {
      roster.revision = std::strtoull(rest.c_str(), nullptr, 10);
    } else if (key == "started") {
      roster.started = rest == "1";
    } else if (key == "seat") {
      if (!sized) return false;
      std::istringstream fields(rest);
      usize index = 0;
      u32 team = 0;
      std::string kindText;
      std::string clientId;
      u32 ready = 0;
      if (!(fields >> index >> team >> kindText >> clientId >> ready)) return false;
      if (index >= roster.seats.size() || (team != 1U && team != 2U)) return false;
      Seat& seat = roster.seats[index];
      if (!parseSeatKind(kindText, seat.kind)) return false;
      seat.team = static_cast<u8>(team);
      seat.clientId = clientId == "-" ? std::string() : clientId;
      seat.ready = ready != 0U;
      std::string name;
      std::getline(fields, name);
      seat.name = unescapeLineText(trimmed(name));
    }
  }
  if (!sized || roster.room.empty() || roster.hostId.empty()) return false;
  out = roster;
  return true;
}

std::string makeRoomCode(u64 seed) { return codeOf(seed ^ 0x524F4F4DULL, 6U); }

std::string makeClientId(u64 seed) { return "kimia-" + codeOf(seed ^ 0x434C49454E54ULL, 8U); }

const std::vector<std::string>& botNames() {
  static const std::vector<std::string> names = {"علی",  "رضا",  "حسن",  "امیر", "مهدی",  "سجاد",
                                                 "محمد", "حسین", "عباس", "یاسر", "میلاد", "پویا"};
  return names;
}

std::string roomTopic(const std::string& game, const std::string& room, const std::string& leaf) {
  return "kimia/" + game + "/" + room + "/" + leaf;
}

WillMessage presenceWill(const LobbyConfig& config) {
  WillMessage will;
  will.topic = roomTopic(config.game, config.room, "presence/" + config.clientId);
  will.payload = {'0'};
  will.qos = 1;
  will.retain = true;
  return will;
}

// --- Host -----------------------------------------------------------------------

LobbyHost::LobbyHost(MqttClient& client, LobbyConfig config) : client_(client), config_(std::move(config)) {
  config_.teamSize = std::max(1U, std::min(kMaxTeamSize, config_.teamSize));
  roster_.room = config_.room;
  roster_.hostId = config_.clientId;
  roster_.teamSize = config_.teamSize;
  roster_.seats.assign(static_cast<usize>(roster_.teamSize) * 2U, Seat{});
  for (usize i = 0; i < roster_.seats.size(); ++i) roster_.seats[i].team = i < roster_.teamSize ? 1U : 2U;
  Seat& own = roster_.seats[0];
  own.kind = SeatKind::Human;
  own.clientId = config_.clientId;
  own.name = config_.name;
  dirty_ = true;
}

void LobbyHost::publishRoster() {
  ++roster_.revision;
  client_.publish(roomTopic(config_.game, config_.room, "roster"), encodeRoster(roster_), 1, true);
  dirty_ = false;
}

void LobbyHost::close() {
  if (!client_.connected()) return;
  client_.publish(roomTopic(config_.game, config_.room, "presence/" + config_.clientId), "0", 1, true);
  // An empty retained payload deletes the retained message (MQTT 3.1.1 §3.3.1.3).
  client_.publish(roomTopic(config_.game, config_.room, "roster"), "", 1, true);
  client_.publish(roomTopic(config_.game, config_.room, "start"), "", 1, true);
  subscribed_ = false;
}

void LobbyHost::poll(f64 now, std::vector<Message>* extra) {
  static_cast<void>(now);
  if (client_.state() == ClientState::Closed) {
    subscribed_ = false;  // the app reconnects; we re-subscribe on the new session
    return;
  }
  if (!client_.connected()) return;
  if (!subscribed_) {
    client_.subscribe(roomTopic(config_.game, config_.room, "join/+"), 1);
    client_.subscribe(roomTopic(config_.game, config_.room, "cmd/+"), 1);
    client_.subscribe(roomTopic(config_.game, config_.room, "presence/+"), 1);
    client_.publish(roomTopic(config_.game, config_.room, "presence/" + config_.clientId),
                    "1 " + config_.name, 1, true);
    subscribed_ = true;
    dirty_ = true;
  }
  const std::string prefix = roomTopic(config_.game, config_.room, "");
  for (const Message& message : client_.drainMessages()) {
    std::string kind;
    std::string id;
    if (!splitRoomTopic(message.topic, prefix, kind, id)) continue;
    if (kind == "join")
      handleJoin(id, payloadText(message));
    else if (kind == "cmd")
      handleCommand(id, payloadText(message));
    else if (kind == "presence")
      handlePresence(id, payloadText(message));
    else if (extra != nullptr)
      extra->push_back(message);
  }
  if (dirty_) publishRoster();
}

usize LobbyHost::firstFree(u8 team, bool takeBot) const {
  for (usize i = 0; i < roster_.seats.size(); ++i) {
    if (roster_.seats[i].team == team && roster_.seats[i].kind == SeatKind::Empty) return i;
  }
  if (takeBot) {
    for (usize i = 0; i < roster_.seats.size(); ++i) {
      if (roster_.seats[i].team == team && roster_.seats[i].kind == SeatKind::Bot) return i;
    }
  }
  return roster_.seats.size();
}

u8 LobbyHost::teamWithRoom(u8 wanted) const {
  if ((wanted == 1U || wanted == 2U) && firstFree(wanted, true) < roster_.seats.size()) return wanted;
  usize humans[3] = {0U, 0U, 0U};
  for (const Seat& seat : roster_.seats) {
    if (seat.kind == SeatKind::Human) ++humans[seat.team];
  }
  // The side with fewer people first, so the second friend faces the host.
  const u8 first = humans[2] < humans[1] ? 2U : 1U;
  const u8 second = static_cast<u8>(3U - first);
  if (firstFree(first, true) < roster_.seats.size()) return first;
  if (firstFree(second, true) < roster_.seats.size()) return second;
  return 0U;
}

std::string LobbyHost::freeBotName() const {
  for (const std::string& name : botNames()) {
    const bool used = std::any_of(roster_.seats.begin(), roster_.seats.end(), [&name](const Seat& s) {
      return s.kind != SeatKind::Empty && s.name == name;
    });
    if (!used) return name;
  }
  return "ربات " + std::to_string(roster_.bots() + 1U);
}

void LobbyHost::vacate(usize seat, bool keepAsBot) {
  Seat& s = roster_.seats[seat];
  s.clientId.clear();
  s.ready = keepAsBot;
  s.kind = keepAsBot ? SeatKind::Bot : SeatKind::Empty;
  s.name = keepAsBot ? freeBotName() : std::string();
  dirty_ = true;
}

void LobbyHost::handleJoin(const std::string& clientId, const std::string& payload) {
  if (clientId.empty() || clientId == config_.clientId) return;
  std::string teamText;
  std::string name;
  splitFirstWord(payload, teamText, name);
  name = trimmed(name);
  if (name.empty()) name = clientId;
  const usize existing = roster_.seatOf(clientId);
  if (existing < roster_.seats.size()) {  // a repeated join (the first roster was missed): same seat
    if (roster_.seats[existing].name != name) {
      roster_.seats[existing].name = name;
      dirty_ = true;
    } else {
      publishRoster();  // the asker needs to see the roster again
    }
    return;
  }
  if (roster_.started) {
    client_.publish(roomTopic(config_.game, config_.room, "reply/" + clientId), "started", 1, false);
    return;
  }
  const u64 wanted = std::strtoull(teamText.c_str(), nullptr, 10);
  const u8 team = teamWithRoom(wanted <= 2U ? static_cast<u8>(wanted) : 0U);
  const usize seat = team == 0U ? roster_.seats.size() : firstFree(team, true);
  if (seat >= roster_.seats.size()) {
    client_.publish(roomTopic(config_.game, config_.room, "reply/" + clientId), "full", 1, false);
    events_.push_back(LobbyEvent{LobbyEventKind::Full, name, 0U});
    return;
  }
  Seat& s = roster_.seats[seat];
  s.kind = SeatKind::Human;
  s.clientId = clientId;
  s.name = name;
  s.ready = false;
  dirty_ = true;
  events_.push_back(LobbyEvent{LobbyEventKind::Joined, name, team});
}

void LobbyHost::handleCommand(const std::string& clientId, const std::string& payload) {
  const usize seat = roster_.seatOf(clientId);
  if (seat >= roster_.seats.size() || clientId == config_.clientId) return;
  std::string verb;
  std::string argument;
  splitFirstWord(trimmed(payload), verb, argument);
  Seat& s = roster_.seats[seat];
  if (verb == "ready") {
    const bool ready = argument == "1";
    if (s.ready != ready) {
      s.ready = ready;
      dirty_ = true;
      events_.push_back(LobbyEvent{ready ? LobbyEventKind::Ready : LobbyEventKind::Unready, s.name, s.team});
    }
  } else if (verb == "team") {
    const u64 wanted = std::strtoull(argument.c_str(), nullptr, 10);
    if ((wanted != 1U && wanted != 2U) || wanted == s.team || roster_.started) return;
    const usize target = firstFree(static_cast<u8>(wanted), true);
    if (target >= roster_.seats.size()) return;
    Seat moved = s;
    moved.team = static_cast<u8>(wanted);
    moved.ready = false;  // a new side is a new decision
    vacate(seat, false);
    roster_.seats[target] = moved;
    dirty_ = true;
    events_.push_back(LobbyEvent{LobbyEventKind::TeamChanged, moved.name, moved.team});
  } else if (verb == "leave") {
    const std::string name = s.name;
    const u8 team = s.team;
    vacate(seat, false);
    events_.push_back(LobbyEvent{LobbyEventKind::Left, name, team});
  }
}

void LobbyHost::handlePresence(const std::string& clientId, const std::string& payload) {
  if (clientId == config_.clientId) return;
  const usize seat = roster_.seatOf(clientId);
  if (seat >= roster_.seats.size()) return;
  if (trimmed(payload) == "0") {
    // Gone without a word: in the lobby the seat frees up; in a match the
    // AI takes the player over so the team stays whole.
    const std::string name = roster_.seats[seat].name;
    const u8 team = roster_.seats[seat].team;
    vacate(seat, roster_.started);
    events_.push_back(LobbyEvent{LobbyEventKind::Left, name, team});
  }
}

bool LobbyHost::addBot(u8 team) {
  u8 chosen = team;
  if (chosen != 1U && chosen != 2U) {
    usize occupied[3] = {0U, 0U, 0U};
    for (const Seat& seat : roster_.seats) {
      if (seat.kind != SeatKind::Empty) ++occupied[seat.team];
    }
    chosen = occupied[2] < occupied[1] ? 2U : 1U;
    if (firstFree(chosen, false) >= roster_.seats.size()) chosen = static_cast<u8>(3U - chosen);
  }
  const usize seat = firstFree(chosen, false);
  if (seat >= roster_.seats.size()) return false;
  Seat& s = roster_.seats[seat];
  s.kind = SeatKind::Bot;
  s.clientId.clear();
  s.name = freeBotName();
  s.ready = true;
  dirty_ = true;
  events_.push_back(LobbyEvent{LobbyEventKind::BotAdded, s.name, s.team});
  return true;
}

void LobbyHost::fillWithBots() {
  while (addBot(0U)) {
  }
}

bool LobbyHost::removeSeat(usize seat) {
  if (seat >= roster_.seats.size()) return false;
  Seat& s = roster_.seats[seat];
  if (s.kind == SeatKind::Empty || s.clientId == config_.clientId) return false;
  const std::string name = s.name;
  const u8 team = s.team;
  const bool wasBot = s.kind == SeatKind::Bot;
  vacate(seat, false);
  events_.push_back(LobbyEvent{wasBot ? LobbyEventKind::BotRemoved : LobbyEventKind::Left, name, team});
  return true;
}

void LobbyHost::setReady(bool ready) {
  const usize seat = roster_.seatOf(config_.clientId);
  if (seat >= roster_.seats.size() || roster_.seats[seat].ready == ready) return;
  roster_.seats[seat].ready = ready;
  dirty_ = true;
}

bool LobbyHost::start(bool force) {
  if (roster_.started || !subscribed_) return false;
  // Pressing start is the host's own "ready"; everyone else must have said so.
  const usize seat = roster_.seatOf(config_.clientId);
  if (seat < roster_.seats.size()) roster_.seats[seat].ready = true;
  if (!force && !roster_.everyHumanReady()) return false;
  // A street game never kicks off a man short: every seat still empty at
  // the whistle is a bot's, so a 5-a-side room with three friends is still
  // five against five.
  fillWithBots();
  roster_.started = true;
  publishRoster();
  client_.publish(roomTopic(config_.game, config_.room, "start"), "start " + std::to_string(roster_.revision),
                  1, true);
  events_.push_back(LobbyEvent{LobbyEventKind::Started, config_.name, 0U});
  return true;
}

std::vector<LobbyEvent> LobbyHost::drainEvents() {
  std::vector<LobbyEvent> out;
  out.swap(events_);
  return out;
}

// --- Guest ----------------------------------------------------------------------

LobbyClient::LobbyClient(MqttClient& client, LobbyConfig config)
    : client_(client), config_(std::move(config)) {}

void LobbyClient::sendCommand(const std::string& text) {
  client_.publish(roomTopic(config_.game, config_.room, "cmd/" + config_.clientId), text, 1, false);
}

void LobbyClient::noteRosterChange(const Roster& before, const Roster& after) {
  if (before.seats.size() != after.seats.size()) return;  // first roster: nothing to compare against
  for (usize i = 0; i < after.seats.size(); ++i) {
    const Seat& a = before.seats[i];
    const Seat& b = after.seats[i];
    if (a.kind == b.kind && a.name == b.name && a.ready == b.ready) continue;
    if (a.kind != SeatKind::Human && b.kind == SeatKind::Human) {
      events_.push_back(LobbyEvent{LobbyEventKind::Joined, b.name, b.team});
    } else if (a.kind == SeatKind::Human && b.kind != SeatKind::Human) {
      events_.push_back(LobbyEvent{LobbyEventKind::Left, a.name, a.team});
    } else if (a.kind != SeatKind::Bot && b.kind == SeatKind::Bot) {
      events_.push_back(LobbyEvent{LobbyEventKind::BotAdded, b.name, b.team});
    } else if (a.kind == SeatKind::Bot && b.kind == SeatKind::Empty) {
      events_.push_back(LobbyEvent{LobbyEventKind::BotRemoved, a.name, a.team});
    } else if (b.kind == SeatKind::Human && a.ready != b.ready) {
      events_.push_back(
          LobbyEvent{b.ready ? LobbyEventKind::Ready : LobbyEventKind::Unready, b.name, b.team});
    }
  }
}

void LobbyClient::poll(f64 now, std::vector<Message>* extra) {
  if (client_.state() == ClientState::Closed) {
    subscribed_ = false;
    return;
  }
  if (!client_.connected()) return;
  if (phase_ == Phase::Left) return;
  if (!subscribed_) {
    client_.subscribe(roomTopic(config_.game, config_.room, "roster"), 1);
    client_.subscribe(roomTopic(config_.game, config_.room, "start"), 1);
    client_.subscribe(roomTopic(config_.game, config_.room, "reply/" + config_.clientId), 1);
    client_.subscribe(roomTopic(config_.game, config_.room, "presence/+"), 1);
    client_.publish(roomTopic(config_.game, config_.room, "presence/" + config_.clientId),
                    "1 " + config_.name, 1, true);
    subscribed_ = true;
    if (phase_ == Phase::Connecting) phase_ = Phase::Joining;
    joinSentAt_ = -1.0;
  }
  if (phase_ == Phase::Joining && (joinSentAt_ < 0.0 || now - joinSentAt_ >= kJoinRetrySeconds)) {
    client_.publish(roomTopic(config_.game, config_.room, "join/" + config_.clientId),
                    std::to_string(static_cast<u32>(config_.wantedTeam)) + " " + config_.name, 1, false);
    joinSentAt_ = now;
  }
  const std::string prefix = roomTopic(config_.game, config_.room, "");
  for (const Message& message : client_.drainMessages()) {
    std::string kind;
    std::string id;
    if (!splitRoomTopic(message.topic, prefix, kind, id)) continue;
    if (kind == "roster") {
      Roster incoming;
      if (!decodeRoster(payloadText(message), incoming) || incoming.revision < roster_.revision) continue;
      noteRosterChange(roster_, incoming);
      roster_ = incoming;
      const bool mine = roster_.seatOf(config_.clientId) < roster_.seats.size();
      if (mine) {
        phase_ = Phase::Seated;
      } else if (phase_ == Phase::Seated) {
        phase_ = Phase::Rejected;  // the host removed us
        rejection_ = "kicked";
      }
      if (roster_.started && !started_) {
        started_ = true;
        events_.push_back(LobbyEvent{LobbyEventKind::Started, std::string(), 0U});
      }
    } else if (kind == "start") {
      if (!started_) {
        started_ = true;
        events_.push_back(LobbyEvent{LobbyEventKind::Started, std::string(), 0U});
      }
    } else if (kind == "reply" && id == config_.clientId) {
      if (phase_ == Phase::Joining) {
        phase_ = Phase::Rejected;
        rejection_ = trimmed(payloadText(message));
        events_.push_back(LobbyEvent{LobbyEventKind::Full, config_.name, 0U});
      }
    } else if (kind == "presence") {
      if (!roster_.hostId.empty() && id == roster_.hostId && trimmed(payloadText(message)) == "0") {
        phase_ = Phase::HostGone;
        events_.push_back(LobbyEvent{LobbyEventKind::HostGone, std::string(), 0U});
      }
    } else if (extra != nullptr) {
      extra->push_back(message);
    }
  }
}

void LobbyClient::setReady(bool ready) {
  if (phase_ == Phase::Seated) sendCommand(ready ? "ready 1" : "ready 0");
}

void LobbyClient::switchTeam(u8 team) {
  if (phase_ == Phase::Seated && (team == 1U || team == 2U)) sendCommand("team " + std::to_string(team));
}

void LobbyClient::leave() {
  if (phase_ == Phase::Seated || phase_ == Phase::Joining) sendCommand("leave");
  if (client_.connected()) {
    client_.publish(roomTopic(config_.game, config_.room, "presence/" + config_.clientId), "0", 1, true);
  }
  phase_ = Phase::Left;
}

std::vector<LobbyEvent> LobbyClient::drainEvents() {
  std::vector<LobbyEvent> out;
  out.swap(events_);
  return out;
}

}  // namespace kimia::net
