#pragma once

#include <kimia/Mqtt.h>

#include <string>
#include <vector>

// The match room before kick-off, as a protocol over MQTT.
//
// The picture is an alley with the kids sitting along the two walls: every
// seat is a place in one of the two teams, and whoever arrives — a friend's
// phone or a bot the host added — takes a seat. The host's phone owns the
// seating plan (the ROSTER) and publishes it as a retained message, so a
// phone that connects late reads the whole room in one message. Everyone
// else only asks: "a seat, please", "I'm ready", "other team", "I'm off".
//
// Topics, all under kimia/<game>/<ROOM>/:
//   roster            retained, host -> all      the seating plan, every change
//   start             retained, host -> all      the match began (with the roster revision)
//   presence/<id>     retained, each -> host     "1 <name>" alive; the WILL writes "0"
//   join/<id>         each -> host               "<team> <name>" (team 0 = whichever)
//   cmd/<id>          each -> host               "ready 1|0", "team 1|2", "leave"
//   reply/<id>        host -> one                "full", "started"
//
// Why a will: a phone that loses signal sends nothing. Its will — written
// by the broker — is how the host learns the seat is unattended, and in a
// running match that is the cue for the AI to take the player over.
namespace kimia::net {

enum class SeatKind : u8 { Empty, Bot, Human };

struct Seat {
  u8 team = 1;  // 1 or 2
  SeatKind kind = SeatKind::Empty;
  std::string clientId;  // humans only
  std::string name;      // display name; bots get a kid's name
  bool ready = false;    // humans; a bot is always ready
};

struct Roster {
  std::string room;
  std::string hostId;
  u32 teamSize = 5;
  u64 revision = 0;
  bool started = false;
  std::vector<Seat> seats;  // 2 * teamSize; [0, teamSize) is team 1

  usize humans() const;
  usize bots() const;
  usize empties() const;
  // Index of the seat `clientId` sits on, or seats.size().
  usize seatOf(const std::string& clientId) const;
  bool everyHumanReady() const;
};

// Line text, UTF-8; names last on their line so they may contain spaces.
std::string encodeRoster(const Roster& roster);
bool decodeRoster(const std::string& text, Roster& out);

// A room code: 6 characters from an alphabet without look-alikes (no 0/O,
// 1/I/L), so it survives being read out loud across a courtyard. Pure in
// the seed, so a test can predict it; the app seeds it from random_device.
std::string makeRoomCode(u64 seed);
// An MQTT client id, "kimia-" + 8 such characters.
std::string makeClientId(u64 seed);
// The names bots sit under, in order of use.
const std::vector<std::string>& botNames();

std::string roomTopic(const std::string& game, const std::string& room, const std::string& leaf);

struct LobbyConfig {
  std::string game = "street";
  std::string room;      // code; the host makes one, a guest types it
  std::string clientId;  // this phone's MQTT id
  std::string name;      // this player's display name
  u32 teamSize = 5;      // host only
  u8 wantedTeam = 0;     // guest only: 0 = whichever has room
};

// The will every participant connects with, so the host sees a vanished
// phone. Pass it in ConnectOptions before MqttClient::connect().
WillMessage presenceWill(const LobbyConfig& config);

enum class LobbyEventKind {
  Joined,
  Left,
  Ready,
  Unready,
  TeamChanged,
  BotAdded,
  BotRemoved,
  Started,
  Full,
  HostGone
};

struct LobbyEvent {
  LobbyEventKind kind = LobbyEventKind::Joined;
  std::string name;
  u8 team = 0;
};

// The host side: owns the roster, seats whoever asks, publishes every
// change. Poll it once per frame after the MqttClient it was given.
class LobbyHost {
 public:
  LobbyHost(MqttClient& client, LobbyConfig config);

  // Anything under the room prefix that is not lobby business (the match's
  // net packets, say) lands in `extra` instead of being dropped.
  void poll(f64 now, std::vector<Message>* extra = nullptr);
  const Roster& roster() const { return roster_; }
  const LobbyConfig& config() const { return config_; }
  // Subscribed and the roster is on the broker.
  bool online() const { return subscribed_; }

  // Host actions. Bots fill from the first free seat of `team` (0 = the
  // team with fewer players). Removing a human's seat kicks them.
  bool addBot(u8 team = 0);
  void fillWithBots();
  bool removeSeat(usize seat);
  void setReady(bool ready);  // the host's own seat
  // Starts when every human is ready, or regardless with `force`; the seats
  // still empty at the whistle are filled with bots first.
  bool start(bool force = false);
  // The host walks away: presence "0" so every guest learns it at once, and
  // the retained roster / start wiped so the code does not haunt the broker.
  void close();

  std::vector<LobbyEvent> drainEvents();

 private:
  void publishRoster();
  void handleJoin(const std::string& clientId, const std::string& payload);
  void handleCommand(const std::string& clientId, const std::string& payload);
  void handlePresence(const std::string& clientId, const std::string& payload);
  usize firstFree(u8 team, bool takeBot) const;
  u8 teamWithRoom(u8 wanted) const;
  std::string freeBotName() const;
  void vacate(usize seat, bool keepAsBot);

  MqttClient& client_;
  LobbyConfig config_;
  Roster roster_;
  bool subscribed_ = false;
  bool dirty_ = false;
  std::vector<LobbyEvent> events_;
};

// A guest: asks for a seat, mirrors the roster, reports readiness.
class LobbyClient {
 public:
  enum class Phase { Connecting, Joining, Seated, Rejected, Left, HostGone };

  LobbyClient(MqttClient& client, LobbyConfig config);

  // Anything under the room prefix that is not lobby business (the match's
  // net packets, say) lands in `extra` instead of being dropped.
  void poll(f64 now, std::vector<Message>* extra = nullptr);
  Phase phase() const { return phase_; }
  const Roster& roster() const { return roster_; }
  bool seated() const { return phase_ == Phase::Seated; }
  bool started() const { return started_; }
  // The reason a join did not stick: "full" or "started".
  const std::string& rejection() const { return rejection_; }

  void setReady(bool ready);
  void switchTeam(u8 team);
  void leave();

  std::vector<LobbyEvent> drainEvents();

 private:
  void sendCommand(const std::string& text);
  void noteRosterChange(const Roster& before, const Roster& after);

  MqttClient& client_;
  LobbyConfig config_;
  Roster roster_;
  Phase phase_ = Phase::Connecting;
  bool subscribed_ = false;
  bool started_ = false;
  std::string rejection_;
  f64 joinSentAt_ = -1.0;
  std::vector<LobbyEvent> events_;
};

}  // namespace kimia::net
