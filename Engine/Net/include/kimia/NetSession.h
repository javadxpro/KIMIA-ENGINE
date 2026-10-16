#pragma once

#include <kimia/Types.h>

#include <map>
#include <string>
#include <utility>
#include <vector>

// The match itself, as a lockstep ledger: the part of networking that is NOT
// about radios. No sockets, no MQTT, no clock — just the agreement that every
// phone executes the same frames in the same order, and the proof that it did.
//
// The model, in one sentence: every tick ALL players' inputs are nailed down
// before anyone plays that tick, and the phone that falls behind plays with
// the AI instead of holding the table hostage.
//
// How a tick is nailed down. Each session runs `step()` once per tick (the
// game's frame rate — a tick IS a frame of the match). The local human's
// intent is aimed `inputDelayTicks` ticks into the future, which is the
// window every other phone's input needs to travel the network and land. The
// host assembles the tick from whatever has landed by then and broadcasts it.
// An input that misses its window does not stall the match — the AI plays
// that player for that tick (`PlayerTick::bot`), and control returns the
// moment a fresh input lands. That is the whole failure policy: the alley
// game keeps moving on a bad mobile link, at the price of a few AI touches.
//
// Delay in ticks must cover the round trip: an input aimed at tick T is made
// when the maker has executed T - delay, and it must arrive before the host
// releases T. That means `inputDelayTicks >= RTT measured in ticks` (2 ticks
// on a hotspot, 3–5 over the internet; the wiring tunes it later).
//
// Proof of agreement. Every executed tick feeds a rolling hash over the exact
// bytes of the tick's aggregate; every `hashEveryTicks` a session publishes
// that hash and checks the ones its peers publish. Same hash = the phones are
// playing one match. A mismatch raises `desynced()` and the design (later
// stages) falls back to a snapshot. The hash is over QUANTISED input bytes,
// and the local input is quantised before it is even stored — so every phone
// applies bit-identical f32 values.
//
// The session hands out opaque packets (`drainPackets`) and accepts packets
// (`receive`) — the transport (MQTT topics in Engine/Net's wiring, pipes in
// tests) moves bytes and nothing else. Three packet kinds:
//
//   'I' INPUT   tick, seat, quantised input      client -> host, one per step
//   'T' TICK    tick, all seats + bot flags      host -> all, one per tick
//   'H' HASH    tick, ledger hash                all -> all, at checkpoints
//
// Assumptions about the transport, honest and few: TICK and HASH arrive in
// order and do arrive (MQTT QoS 1 over TCP gives both); INPUT may be lost,
// delayed or duplicated — the ledger tolerates all three. Mid-match joins
// need a snapshot and are not in this stage; everyone is in from `firstTick`.
namespace kimia::net {

// One player's intent for one tick. Axes are -1..1; the codec quantises them
// to i8, and the QUANTISED value is what every phone executes.
struct PlayerInput {
  f32 moveX = 0.0F;
  f32 moveY = 0.0F;
  u8 buttons = 0U;  // jump, dribble, sprint; higher bits reserved
};

// Tick buttons: one-shots (jump) and held intents (dribble, sprint) are all
// explicit data, never a local key state. The legacy `Kick`/`Pass` names stay
// as aliases for old harnesses; on the street's kick-by-contact controller,
// the ball is kicked by walking into it, while bit 0 is the hop and bit 1 is
// the dribble hold.
inline constexpr u8 kButtonJump = 1U << 0U;
inline constexpr u8 kButtonDribble = 1U << 1U;
inline constexpr u8 kButtonSprint = 1U << 2U;
inline constexpr u8 kButtonKick = kButtonJump;
inline constexpr u8 kButtonPass = kButtonDribble;

// 3 bytes: [x, y, buttons], axes as i8.
std::vector<u8> encodeInput(const PlayerInput& input);
bool decodeInput(const u8* data, usize size, PlayerInput& out);
// The value every phone ends up executing: quantise and come back.
PlayerInput quantizeInput(const PlayerInput& input);

enum class SessionRole : u8 { Host, Client };

struct NetSessionConfig {
  SessionRole role = SessionRole::Client;
  u8 seat = 0U;       // the local human's seat
  u8 seatCount = 2U;  // players in the ledger (humans + bots)
  // Seats the AI always drives (a bot in the lobby). Their inputs are never
  // on the wire; they show up as `bot = true` from the very first tick.
  std::vector<u8> botSeats;
  // How many ticks ahead the local input is aimed. >= RTT in ticks.
  u32 inputDelayTicks = 2U;
  // A human input older than this many ticks means the AI drives that seat
  // (self-healing: the next fresh input hands control back).
  u32 botTakeoverTicks = 6U;
  // Hash handshake every N ticks; 0 turns detection off.
  u32 hashEveryTicks = 30U;
  // The host holds the FIRST tick until every human seat has sent an input.
  // A player's first INPUT travels the same connection after its SUBSCRIBE,
  // so the broker has provably registered the subscription before tick 0
  // goes out — nobody joins the stream a tick too late and waits for a tick
  // that never comes. Step() calls, bounded: after this many the room plays
  // without the missing one (the takeover rule takes that seat).
  u32 startBarrierTicks = 600U;
  u32 firstTick = 0U;
};

// What one tick looks like when the game plays it.
struct PlayerTick {
  PlayerInput input;
  bool bot = false;  // the AI drives this seat this tick
};

struct TickFrame {
  u32 tick = 0;
  std::vector<PlayerTick> players;  // seatCount entries, index = seat
};

class NetSession {
 public:
  explicit NetSession(const NetSessionConfig& config);

  // Once per tick, at the tick rate. `local` is the human's intent now; it is
  // aimed at `nextTick() + inputDelayTicks` (later steps may overwrite it).
  // When the return is true, `out` is THE tick to play — exactly one, in
  // order, on every phone. False means no tick is ready (a client waiting for
  // the host's TICK); the input was still sent.
  bool step(const PlayerInput& local, TickFrame& out);

  // Packets the transport must carry. The host emits TICK/HASH, a client
  // emits INPUT/HASH. Opaque payloads: publish them, do not parse them.
  std::vector<std::vector<u8>> drainPackets();
  // A packet that arrived from the transport. Malformed packets are ignored.
  void receive(const std::vector<u8>& packet);

  u32 nextTick() const { return execTick_; }   // the tick step() would play
  u64 ledgerHash() const { return ledger_; }   // rolling hash of played ticks
  bool desynced() const { return desynced_; }  // a peer's hash disagreed
  const NetSessionConfig& config() const { return config_; }

 private:
  struct Slot {
    PlayerInput input;
    bool has = false;
  };

  bool isBotSeat(u8 seat) const;
  // The host's one place that decides what a tick IS: every seat's input (or
  // held input, or AI) and the canonical bytes both the wire and the hash
  // chain over.
  void assemble(u32 tick, TickFrame& out, std::vector<u8>& body) const;
  // Hash `body` in, open a checkpoint at the right ticks, and settle any
  // peer claim this tick answers.
  void execute(u32 tick, const std::vector<u8>& body);
  void settleClaim(u32 tick, u64 hash);
  void prune();

  NetSessionConfig config_;
  bool host_ = false;

  // tick -> per-seat inputs that have landed (the host only; a client's own
  // input leaves in an INPUT packet and its frames come back as TICKs).
  std::map<u32, std::vector<Slot>> table_;
  // Per seat: the newest input ever seen and the tick it was aimed at — the
  // freshness the takeover rule reads.
  std::vector<PlayerInput> lastInput_;
  std::vector<u32> lastInputTick_;
  std::vector<bool> hasInput_;

  u32 execTick_ = 0;
  u32 barrierWaits_ = 0;                 // step()s spent holding the first tick for stragglers
  u64 ledger_ = 1469598103934665603ULL;  // FNV-1a offset basis
  bool desynced_ = false;

  std::vector<std::vector<u8>> outbox_;
  // A client's shelf of the host's ticks, keyed by tick. The body rides along
  // so a client hashes exactly the bytes the host hashed.
  struct PendingTick {
    TickFrame frame;
    std::vector<u8> body;
  };
  std::map<u32, PendingTick> inbox_;
  // Hash handshakes: my ledger at checkpoints, and what peers claimed.
  std::vector<std::pair<u32, u64>> ownCheckpoints_;
  std::vector<std::pair<u32, u64>> peerClaims_;
};

}  // namespace kimia::net
