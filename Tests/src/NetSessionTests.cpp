// Net suite: the lockstep ledger (NetSession) and the proof it exists for —
// two phones that execute the same ticks must end up with bit-identical
// worlds. The session is driven without any radio: tests move its opaque
// packets by hand, so drops, jitter and corruption are all deliberate.
#include <kimia/NetSession.h>
#include <kimia_test.h>
#include <world_test_helpers.h>

#include <cmath>
#include <memory>
#include <limits>
#include <string>
#include <vector>

using namespace kimia::test::world;  // the shared World-suite helpers

namespace {

using kimia::f32;
using kimia::f64;
using kimia::i32;
using kimia::u32;
using kimia::u64;
using kimia::u8;
using kimia::usize;
using kimia::WorldEditor;
using kimia::net::NetSession;
using kimia::net::NetSessionConfig;
using kimia::net::PlayerInput;
using kimia::net::PlayerTick;
using kimia::net::SessionRole;
using kimia::net::TickFrame;
using kimia::net::decodeInput;
using kimia::net::encodeInput;
using kimia::net::quantizeInput;

// A deterministic pseudo-random source: "20% packet loss" is the same 20% on
// every run, so a failing test can be replayed exactly.
struct Lcg {
  u64 state;
  explicit Lcg(u64 seed) : state(seed) {}
  u32 next() {
    state = state * 6364136223846793005ULL + 1442695040888963407ULL;
    return static_cast<u32>(state >> 33U);
  }
  u32 below(u32 bound) { return next() % bound; }
  bool chance(u32 percent) { return below(100U) < percent; }
};

// One wire between two phones: a FIFO with a per-packet due time. It never
// reorders — the transport (TCP) does not reorder either.
struct Link {
  struct Item {
    u32 due = 0;
    std::vector<u8> packet;
  };
  std::vector<Item> fifo;

  void send(u32 now, u32 delaySteps, std::vector<u8> packet) {
    fifo.push_back({now + delaySteps, std::move(packet)});
  }
  void deliver(u32 now, NetSession& to) {
    while (!fifo.empty() && fifo.front().due <= now) {
      to.receive(fifo.front().packet);
      fifo.erase(fifo.begin());
    }
  }
};

// A phone: the session plus the ticks it has played.
struct Phone {
  NetSession session;
  std::vector<TickFrame> played;
  explicit Phone(const NetSessionConfig& config) : session(config) {}
};

// A little room: one host and N guests, wired like the MQTT topics will wire
// them (INPUT up to the host, TICK/HASH down to everyone). Loss and jitter
// apply to INPUT only — QoS 1 carries the rest.
struct Room {
  Phone host;
  std::vector<std::unique_ptr<Phone>> guests;
  std::vector<Link> up;                    // guest i -> host
  std::vector<Link> down;                  // host -> guest i
  std::vector<std::vector<u8>> lastMoved;  // every packet that moved last step
  Lcg rng{0x5EED5EEDULL};
  u32 now = 0;
  u32 inputLossPercent = 0;
  u32 inputJitterSteps = 0;

  Room(const NetSessionConfig& hostConfig, const std::vector<NetSessionConfig>& guestConfigs)
      : host(hostConfig) {
    for (const NetSessionConfig& config : guestConfigs) {
      guests.push_back(std::make_unique<Phone>(config));
    }
    up.resize(guests.size());
    down.resize(guests.size());
  }

  // One tick of the table: everyone steps, then the wires move. Returns
  // whether the host released a tick (the start barrier may hold the first).
  bool step(const PlayerInput& hostInput, const std::vector<PlayerInput>& guestInputs) {
    TickFrame frame;
    const bool released = host.session.step(hostInput, frame);
    if (released) host.played.push_back(frame);
    for (usize i = 0; i < guests.size(); ++i) {
      TickFrame guestFrame;
      if (guests[i]->session.step(guestInputs[i], guestFrame)) {
        guests[i]->played.push_back(guestFrame);
      }
    }
    movePackets();
    ++now;
    return released;
  }

  void movePackets() {
    lastMoved.clear();
    const std::vector<std::vector<u8>> fromHost = host.session.drainPackets();
    for (usize i = 0; i < guests.size(); ++i) {
      for (std::vector<u8>& packet : guests[i]->session.drainPackets()) {
        lastMoved.push_back(packet);
        if (packet[0] == static_cast<u8>('I') && rng.chance(inputLossPercent)) continue;  // lost
        const u32 delay = packet[0] == static_cast<u8>('I') ? rng.below(inputJitterSteps + 1U) : 0U;
        up[i].send(now, delay, std::move(packet));
      }
      for (const std::vector<u8>& packet : fromHost) {
        // The host's own copy is already in its ledger; every guest gets one.
        lastMoved.push_back(packet);
        down[i].send(now, 0U, packet);
      }
    }
    for (usize i = 0; i < guests.size(); ++i) {
      up[i].deliver(now, host.session);
      down[i].deliver(now, guests[i]->session);
    }
  }

  // Lets the guests play every tick the host has already released (a guest
  // runs one tick behind the pipeline) and every packet land. The match is
  // over at this point, so the catch-up hands stay empty.
  void catchUp() {
    for (int guard = 0; guard < 64; ++guard) {
      bool any = false;
      for (std::unique_ptr<Phone>& guest : guests) {
        TickFrame frame;
        if (guest->session.step(PlayerInput{}, frame)) {
          guest->played.push_back(frame);
          any = true;
        }
      }
      movePackets();
      ++now;
      if (!any) break;
    }
  }
};

// The scripted hands at the table: two humans with their own little dances.
PlayerInput hostInput(u32 tick) {
  PlayerInput input;
  input.moveX = static_cast<f32>(std::sin(static_cast<f64>(tick) * 0.05));
  input.moveY = static_cast<f32>(std::cos(static_cast<f64>(tick) * 0.04));
  input.buttons = (tick % 30U == 0U) ? kimia::net::kButtonKick : 0U;
  return input;
}

PlayerInput guestInput(u32 tick, u32 salt) {
  PlayerInput input;
  input.moveX = static_cast<f32>(std::cos(static_cast<f64>(tick) * 0.03 + static_cast<f64>(salt)));
  input.moveY = static_cast<f32>(std::sin(static_cast<f64>(tick) * 0.06 + static_cast<f64>(salt)));
  input.buttons = (tick % 45U == 0U) ? kimia::net::kButtonPass : 0U;
  return input;
}

bool sameFrame(const TickFrame& a, const TickFrame& b) {
  if (a.tick != b.tick || a.players.size() != b.players.size()) return false;
  for (usize i = 0; i < a.players.size(); ++i) {
    const std::vector<u8> left = encodeInput(a.players[i].input);
    const std::vector<u8> right = encodeInput(b.players[i].input);
    if (left != right || a.players[i].bot != b.players[i].bot) return false;
  }
  return true;
}

NetSessionConfig twoSeatConfig(SessionRole role, u8 seat) {
  NetSessionConfig config;
  config.role = role;
  config.seat = seat;
  config.seatCount = 2U;
  config.inputDelayTicks = 2U;
  config.botTakeoverTicks = 6U;
  config.hashEveryTicks = 30U;
  return config;
}

}  // namespace

// --- The input codec: the wire cannot afford opinions ---------------------

KIMIA_TEST(net_input_codec_round_trips_the_quantised_bytes) {
  const PlayerInput input{0.5F, -1.0F, kimia::net::kButtonKick | kimia::net::kButtonSprint};
  const std::vector<u8> bytes = encodeInput(input);
  KIMIA_REQUIRE(bytes.size() == 3U);
  PlayerInput back;
  KIMIA_REQUIRE(decodeInput(bytes.data(), bytes.size(), back));
  KIMIA_REQUIRE(encodeInput(back) == bytes);
  KIMIA_REQUIRE(back.buttons == input.buttons);
  KIMIA_REQUIRE(!decodeInput(bytes.data(), 2U, back));  // too short, refused
  // Extreme axes saturate instead of wrapping.
  const std::vector<u8> edge = encodeInput({-9.0F, 9.0F, 0U});
  KIMIA_REQUIRE(static_cast<i32>(static_cast<signed char>(edge[0])) == -127);
  KIMIA_REQUIRE(static_cast<i32>(static_cast<signed char>(edge[1])) == 127);
}

KIMIA_TEST(net_quantize_is_idempotent) {
  const PlayerInput raw{0.31F, -0.72F, 3U};
  const PlayerInput once = quantizeInput(raw);
  const PlayerInput twice = quantizeInput(once);
  KIMIA_REQUIRE(encodeInput(once) == encodeInput(twice));
  KIMIA_REQUIRE(once.moveX == twice.moveX && once.moveY == twice.moveY);
}

// --- The ledger itself ----------------------------------------------------

KIMIA_TEST(net_host_and_guests_play_identical_frames) {
  Room room(twoSeatConfig(SessionRole::Host, 0), {twoSeatConfig(SessionRole::Client, 1)});
  u32 tick = 0U;
  while (room.host.played.size() < 300U && tick < 600U) {
    room.step(hostInput(tick), {guestInput(tick, 1U)});
    ++tick;
  }
  room.catchUp();
  KIMIA_REQUIRE(room.host.played.size() == 300U);
  KIMIA_REQUIRE(room.guests[0]->played.size() == 300U);
  for (usize i = 0; i < room.host.played.size(); ++i) {
    KIMIA_REQUIRE(sameFrame(room.host.played[i], room.guests[0]->played[i]));
  }
  KIMIA_REQUIRE(room.host.session.ledgerHash() == room.guests[0]->session.ledgerHash());
  KIMIA_REQUIRE(!room.host.session.desynced());
  KIMIA_REQUIRE(!room.guests[0]->session.desynced());
}

KIMIA_TEST(net_the_delay_aims_the_local_input_into_the_future) {
  // The first INPUT a guest sends must be for firstTick + inputDelayTicks:
  // that head start is what covers the round trip.
  NetSessionConfig config = twoSeatConfig(SessionRole::Client, 1);
  config.inputDelayTicks = 4U;
  config.firstTick = 100U;
  Phone guest(config);
  TickFrame frame;
  guest.session.step(hostInput(0U), frame);
  const std::vector<std::vector<u8>> packets = guest.session.drainPackets();
  KIMIA_REQUIRE(packets.size() == 1U);
  KIMIA_REQUIRE(packets[0][0] == static_cast<u8>('I'));
  const u8* bytes = packets[0].data();
  const u32 tick = static_cast<u32>(bytes[1]) | (static_cast<u32>(bytes[2]) << 8U) |
                   (static_cast<u32>(bytes[3]) << 16U) | (static_cast<u32>(bytes[4]) << 24U);
  KIMIA_REQUIRE(tick == 104U);
}

KIMIA_TEST(net_late_inputs_hand_the_kid_to_the_ai_and_back) {
  Room room(twoSeatConfig(SessionRole::Host, 0), {twoSeatConfig(SessionRole::Client, 1)});
  // Healthy, then the guest's inputs are lost for a while, then they return.
  u32 botTicks = 0U;
  u32 humanTicks = 0U;
  for (u32 tick = 0; tick < 160U; ++tick) {
    const bool silent = tick >= 30U && tick < 80U;
    room.inputLossPercent = silent ? 100U : 0U;
    if (!room.step(hostInput(tick), {guestInput(tick, 2U)})) continue;
    const TickFrame& frame = room.host.played.back();
    if (frame.players[1].bot) {
      ++botTicks;
      KIMIA_REQUIRE(frame.tick >= 30U);  // never the AI while inputs are landing
    } else {
      ++humanTicks;
    }
  }
  room.catchUp();
  KIMIA_REQUIRE(botTicks > 0U);    // silence was punished
  KIMIA_REQUIRE(humanTicks > 0U);  // and forgiven
  // The guest executes whatever the host decided — same words on both sides.
  for (usize i = 0; i < room.host.played.size(); ++i) {
    KIMIA_REQUIRE(sameFrame(room.host.played[i], room.guests[0]->played[i]));
  }
  KIMIA_REQUIRE(!room.host.session.desynced() && !room.guests[0]->session.desynced());
}

KIMIA_TEST(net_twenty_percent_loss_with_jitter_stays_in_sync) {
  // The phase-0 acceptance shape: two friends on a bad link. Inputs go
  // missing and late; the ledger does not care, and the hashes prove it.
  Room room(twoSeatConfig(SessionRole::Host, 0),
            {twoSeatConfig(SessionRole::Client, 1), twoSeatConfig(SessionRole::Client, 2)});
  room.inputLossPercent = 20U;
  room.inputJitterSteps = 3U;
  u32 tick = 0U;
  while (room.host.played.size() < 2000U && tick < 4000U) {
    room.step(hostInput(tick), {guestInput(tick, 1U), guestInput(tick, 2U)});
    ++tick;
  }
  room.catchUp();
  KIMIA_REQUIRE(room.guests[0]->played.size() == 2000U);
  KIMIA_REQUIRE(room.guests[1]->played.size() == 2000U);
  for (usize i = 0; i < room.host.played.size(); ++i) {
    KIMIA_REQUIRE(sameFrame(room.host.played[i], room.guests[0]->played[i]));
    KIMIA_REQUIRE(sameFrame(room.host.played[i], room.guests[1]->played[i]));
  }
  KIMIA_REQUIRE(room.host.session.ledgerHash() == room.guests[0]->session.ledgerHash());
  KIMIA_REQUIRE(room.host.session.ledgerHash() == room.guests[1]->session.ledgerHash());
  KIMIA_REQUIRE(!room.host.session.desynced() && !room.guests[0]->session.desynced() &&
                !room.guests[1]->session.desynced());
  // The AI really did pinch-hit (inputs were lost) and really did hand the
  // kid back (the same kid kept playing).
  u32 botTicks = 0U;
  for (const TickFrame& frame : room.host.played) {
    if (frame.players[1].bot) ++botTicks;
  }
  KIMIA_REQUIRE(botTicks > 0U);
  KIMIA_REQUIRE(botTicks < 2000U);
}

KIMIA_TEST(net_a_corrupted_tick_raises_the_desync_flag) {
  // One phone receives a mangled frame: the very next hash handshake must
  // catch it. Both sides ring — a mutual handshake says the TABLE disagrees,
  // not who is lying; a snapshot decides that later.
  NetSessionConfig hostConfig = twoSeatConfig(SessionRole::Host, 0);
  hostConfig.hashEveryTicks = 10U;
  NetSessionConfig guestConfig = twoSeatConfig(SessionRole::Client, 1);
  guestConfig.hashEveryTicks = 10U;
  Phone host(hostConfig);
  Phone guest(guestConfig);
  TickFrame frame;
  for (u32 tick = 0; tick < 30U; ++tick) {
    host.session.step(hostInput(tick), frame);
    for (std::vector<u8> packet : host.session.drainPackets()) {
      if (packet[0] == static_cast<u8>('T') && tick == 5U) {
        packet[packet.size() - 1U] ^= 0x10U;  // a bot flag flips in flight
      }
      guest.session.receive(packet);
    }
    TickFrame guestFrame;
    if (guest.session.step(guestInput(tick, 3U), guestFrame)) {
      guest.played.push_back(guestFrame);
    }
    for (std::vector<u8> packet : guest.session.drainPackets()) {
      host.session.receive(packet);
    }
  }
  KIMIA_REQUIRE(guest.session.desynced());
  KIMIA_REQUIRE(host.session.desynced());
}

KIMIA_TEST(net_duplicate_and_stale_packets_are_harmless) {
  // Retries and leftovers happen; the ledger must shrug them off and end up
  // exactly where the clean room ended up.
  auto run = [](bool duplicate) {
    Room room(twoSeatConfig(SessionRole::Host, 0), {twoSeatConfig(SessionRole::Client, 1)});
    for (u32 tick = 0; tick < 120U; ++tick) {
      room.step(hostInput(tick), {guestInput(tick, 7U)});
      if (duplicate) {
        // Re-deliver every packet that moved this step, once more.
        for (const std::vector<u8>& packet : room.lastMoved) {
          if (packet[0] == static_cast<u8>('I')) {
            room.host.session.receive(packet);
          } else {
            for (std::unique_ptr<Phone>& guest : room.guests) guest->session.receive(packet);
          }
        }
      }
    }
    room.catchUp();
    return room.host.session.ledgerHash();
  };
  const u64 clean = run(false);
  const u64 doubled = run(true);
  KIMIA_REQUIRE(clean == doubled);
  // And an INPUT aimed at a long-gone tick does not poison the freshness.
  Room room(twoSeatConfig(SessionRole::Host, 0), {twoSeatConfig(SessionRole::Client, 1)});
  TickFrame frame;
  room.host.session.step(hostInput(0U), frame);
  std::vector<u8> stale;
  stale.push_back(static_cast<u8>('I'));
  for (u32 shift = 0; shift < 32U; shift += 8U) stale.push_back(0U);  // tick 0
  stale.push_back(1U);                                                // seat 1
  stale.push_back(0U);
  stale.push_back(0U);
  stale.push_back(0U);
  room.host.session.receive(stale);
  room.host.session.step(hostInput(1U), frame);
  KIMIA_REQUIRE(!frame.players[1].bot);  // heard-from recently via the stale ping
}

KIMIA_TEST(net_bot_seats_are_the_ai_from_the_first_tick) {
  NetSessionConfig config = twoSeatConfig(SessionRole::Host, 0);
  config.seatCount = 3U;
  config.botSeats = {1U, 2U};
  Phone host(config);
  TickFrame frame;
  for (u32 tick = 0; tick < 20U; ++tick) {
    host.session.step(hostInput(tick), frame);
    KIMIA_REQUIRE(frame.players[1].bot && frame.players[2].bot);
    KIMIA_REQUIRE(!frame.players[0].bot);
    KIMIA_REQUIRE(frame.players[1].input.moveX == 0.0F);
  }
}

KIMIA_TEST(net_the_host_holds_the_first_tick_until_everyone_speaks) {
  // The smoke-test failure this guards: a guest's SUBSCRIBE and the host's
  // tick 0 race on the wire, and a guest that first sees tick 500 waits for
  // a tick that never comes. So the host waits for each human's first INPUT
  // — which the broker processes after that client's SUBSCRIBE, same
  // connection, in order — before the first tick leaves.
  NetSessionConfig hostConfig = twoSeatConfig(SessionRole::Host, 0);
  NetSessionConfig guestConfig = twoSeatConfig(SessionRole::Client, 1);
  Phone host(hostConfig);
  Phone guest(guestConfig);
  TickFrame frame;
  KIMIA_REQUIRE(!host.session.step(hostInput(0U), frame));  // alone: no tick
  std::vector<std::vector<u8>> delayed;                     // the guest speaks; the packets are slow
  TickFrame guestFrame;
  guest.session.step(guestInput(0U, 1U), guestFrame);
  for (std::vector<u8>& packet : guest.session.drainPackets()) delayed.push_back(std::move(packet));
  KIMIA_REQUIRE(!host.session.step(hostInput(1U), frame));  // still waiting
  for (const std::vector<u8>& packet : delayed) host.session.receive(packet);
  KIMIA_REQUIRE(host.session.step(hostInput(2U), frame));  // the room is here
  KIMIA_REQUIRE(frame.tick == 0U);
  // That first input is aimed two ticks ahead; the host may know it exists,
  // but must not play it early on tick 0.
  KIMIA_REQUIRE(frame.players[1].input.moveX == 0.0F);
  for (std::vector<u8> packet : host.session.drainPackets()) guest.session.receive(packet);
  KIMIA_REQUIRE(guest.session.step(guestInput(1U, 1U), guestFrame));
  KIMIA_REQUIRE(guestFrame.tick == 0U);
  KIMIA_REQUIRE(host.session.ledgerHash() == guest.session.ledgerHash());
}

KIMIA_TEST(net_the_start_barrier_gives_up_on_a_silent_phone) {
  // The bound: one phone that never speaks must not freeze the room — after
  // the barrier the takeover rule owns its seat, as everywhere else.
  NetSessionConfig hostConfig = twoSeatConfig(SessionRole::Host, 0);
  hostConfig.startBarrierTicks = 5U;
  Phone host(hostConfig);
  TickFrame frame;
  for (u32 i = 0U; i < 5U; ++i) KIMIA_REQUIRE(!host.session.step(hostInput(i), frame));
  KIMIA_REQUIRE(host.session.step(hostInput(5U), frame));
  KIMIA_REQUIRE(frame.tick == 0U);
}

KIMIA_TEST(net_hash_detection_can_be_turned_off) {
  NetSessionConfig hostConfig = twoSeatConfig(SessionRole::Host, 0);
  hostConfig.hashEveryTicks = 0U;
  NetSessionConfig guestConfig = twoSeatConfig(SessionRole::Client, 1);
  guestConfig.hashEveryTicks = 0U;
  Phone host(hostConfig);
  Phone guest(guestConfig);
  TickFrame frame;
  for (u32 tick = 0; tick < 20U; ++tick) {
    host.session.step(hostInput(tick), frame);
    for (std::vector<u8> packet : host.session.drainPackets()) {
      KIMIA_REQUIRE(packet[0] != static_cast<u8>('H'));  // no handshakes at all
      guest.session.receive(packet);
    }
    TickFrame guestFrame;
    if (guest.session.step(guestInput(tick, 4U), guestFrame)) guest.played.push_back(guestFrame);
    for (std::vector<u8> packet : guest.session.drainPackets()) {
      KIMIA_REQUIRE(packet[0] != static_cast<u8>('H'));
      host.session.receive(packet);
    }
  }
  KIMIA_REQUIRE(!host.session.desynced() && !guest.session.desynced());
}

// --- Why any of it exists: two phones, one match --------------------------

KIMIA_TEST(net_worlds_driven_by_identical_frames_stay_bit_identical) {
  // The host's frames and the guest's frames are the same words (the tests
  // above prove that). Two editors fed those frames — the same move inputs,
  // the same updates — must never drift apart, and one different input must
  // show up in the state hash. That hash is what the phones will compare.
  Room room(twoSeatConfig(SessionRole::Host, 0), {twoSeatConfig(SessionRole::Client, 1)});
  u32 run = 0U;
  while (room.host.played.size() < 300U && run < 600U) {
    room.step(hostInput(run), {guestInput(run, 5U)});
    ++run;
  }
  room.catchUp();
  KIMIA_REQUIRE(room.host.played.size() == 300U);
  KIMIA_REQUIRE(room.guests[0]->played.size() == 300U);

  WorldEditor hostWorld;
  WorldEditor guestWorld;
  WorldEditor strayWorld;
  for (WorldEditor* editor : {&hostWorld, &guestWorld, &strayWorld}) {
    createWorldFor(*editor, "street");
    editor->choose(3);  // PLAY
  }
  for (u32 tick = 0; tick < 300U; ++tick) {
    const PlayerTick& hostTick = room.host.played[tick].players[0];
    const PlayerTick& guestTick = room.guests[0]->played[tick].players[0];
    KIMIA_REQUIRE(sameFrame(room.host.played[tick], room.guests[0]->played[tick]));
    hostWorld.setMoveInput(static_cast<f64>(hostTick.input.moveX), static_cast<f64>(hostTick.input.moveY));
    guestWorld.setMoveInput(static_cast<f64>(guestTick.input.moveX), static_cast<f64>(guestTick.input.moveY));
    // The stray world drifts: one wrong step in the whole match.
    const f64 strayX = tick == 100U ? 1.0 : static_cast<f64>(hostTick.input.moveX);
    strayWorld.setMoveInput(strayX, static_cast<f64>(hostTick.input.moveY));
    hostWorld.update(1.0 / 60.0);
    guestWorld.update(1.0 / 60.0);
    strayWorld.update(1.0 / 60.0);
  }
  KIMIA_REQUIRE(hostWorld.stateHash() == guestWorld.stateHash());
  KIMIA_REQUIRE(hostWorld.stateHash() != strayWorld.stateHash());
}

KIMIA_TEST(net_decode_axis_stays_in_contract_regression) {
  const u8 encoded[] = {128U, 128U, 0U};
  PlayerInput input;
  KIMIA_REQUIRE(decodeInput(encoded, 3U, input));
  KIMIA_REQUIRE(input.moveX == -1.0F && input.moveY == -1.0F);
}

KIMIA_TEST(net_far_future_input_cannot_bypass_start_barrier_regression) {
  NetSessionConfig config;
  config.role = SessionRole::Host; config.seat = 0U; config.seatCount = 2U;
  NetSession host(config);
  // I packet for seat 1, tick 10000: invalid input must not mark the seat ready.
  const std::vector<u8> packet = {'I', 16U, 39U, 0U, 0U, 1U, 0U, 0U, 0U};
  host.receive(packet);
  TickFrame frame;
  KIMIA_REQUIRE(!host.step(PlayerInput{}, frame));
  KIMIA_REQUIRE(host.nextTick() == 0U);
}

KIMIA_TEST(net_nonfinite_axes_are_neutral_regression) {
  PlayerInput input;
  input.moveX = std::numeric_limits<f32>::quiet_NaN();
  input.moveY = std::numeric_limits<f32>::infinity();
  const auto quantized = quantizeInput(input);
  KIMIA_REQUIRE(quantized.moveX == 0.0F);
  KIMIA_REQUIRE(quantized.moveY == 0.0F);
}
