// World + Net suites together: one match, many phones. Real NetSession
// frames drive two WorldEditors the way the app will drive them over MQTT,
// and the state hashes must never drift — that equality is the product. A
// view concern (which seat is MINE) must not leak into the simulation, and a
// silent phone must hand its kid to the AI on every screen at once.
#include <kimia/NetSession.h>
#include <world_test_helpers.h>

#include <cmath>
#include <memory>
#include <string>
#include <vector>

using namespace kimia::test::world;  // the shared World-suite helpers

namespace {

using kimia::f32;
using kimia::f64;
using kimia::i32;
using kimia::u32;
using kimia::u8;
using kimia::usize;
using kimia::Vec3;
using kimia::WorldEditor;
using kimia::net::NetSession;
using kimia::net::NetSessionConfig;
using kimia::net::PlayerInput;
using kimia::net::SessionRole;
using kimia::net::TickFrame;
using kimia::test::near3;

constexpr f64 kStep = 1.0 / 60.0;

NetSessionConfig matchConfig(SessionRole role, u8 seat, u8 seatCount, std::vector<u8> humans) {
  NetSessionConfig config;
  config.role = role;
  config.seat = seat;
  config.seatCount = seatCount;
  config.inputDelayTicks = 2U;
  config.botTakeoverTicks = 6U;
  config.hashEveryTicks = 30U;
  for (u8 i = 0U; i < seatCount; ++i) {
    bool human = false;
    for (u8 h : humans) {
      if (h == i) human = true;
    }
    if (!human) config.botSeats.push_back(i);
  }
  return config;
}

PlayerInput hostInput(u32 tick) {
  PlayerInput input;
  input.moveX = static_cast<f32>(std::sin(static_cast<f64>(tick) * 0.05));
  input.moveY = static_cast<f32>(std::cos(static_cast<f64>(tick) * 0.04));
  input.buttons = (tick % 30U == 0U) ? kimia::net::kButtonKick : 0U;
  return input;
}

PlayerInput guestInput(u32 tick) {
  PlayerInput input;
  input.moveX = static_cast<f32>(std::cos(static_cast<f64>(tick) * 0.03));
  input.moveY = static_cast<f32>(std::sin(static_cast<f64>(tick) * 0.06));
  return input;
}

// A street with the usual kick-off: the profile's squads, PLAY, nothing else.
void matchWorld(WorldEditor& editor) {
  createWorldFor(editor, "street");
  editor.choose(3);  // PLAY
}

}  // namespace

KIMIA_TEST(net_match_two_phones_play_one_identical_match) {
  // The phase-0 shape in miniature: two friends' phones, one ledger, one
  // match. Every 30 ticks the whole simulation is compared — and at the end
  // the GUEST'S player really moved, so the frame carried a human, not a
  // statue on both sides.
  WorldEditor hostWorld;
  WorldEditor guestWorld;
  matchWorld(hostWorld);
  matchWorld(guestWorld);
  const u8 seatCount = static_cast<u8>(hostWorld.teamSize() * 2U);
  KIMIA_REQUIRE(seatCount >= 2U);
  NetSession hostSession(matchConfig(SessionRole::Host, 0U, seatCount, {0U, 1U}));
  NetSession guestSession(matchConfig(SessionRole::Client, 1U, seatCount, {0U, 1U}));
  hostWorld.setNetSeat(0);
  guestWorld.setNetSeat(1);  // a VIEW difference only — the hash must not care

  const Vec3 guestStart = guestWorld.squadPosition(guestWorld.netCharacterOf(1));
  for (u32 tick = 0; tick < 300U; ++tick) {
    TickFrame hostFrame;
    if (hostSession.step(hostInput(tick), hostFrame)) {
      hostWorld.applyNetTick(hostFrame);
      hostWorld.update(kStep);
    }
    for (std::vector<u8> packet : hostSession.drainPackets()) guestSession.receive(packet);
    // The guest plays every tick the host has released — one update per
    // executed tick is the lockstep contract, on both phones.
    TickFrame guestFrame;
    while (guestSession.step(guestInput(tick), guestFrame)) {
      guestWorld.applyNetTick(guestFrame);
      guestWorld.update(kStep);
    }
    for (std::vector<u8> packet : guestSession.drainPackets()) hostSession.receive(packet);
    if (tick % 30U == 29U) {
      KIMIA_REQUIRE(hostWorld.stateHash() == guestWorld.stateHash());
    }
  }
  KIMIA_REQUIRE(!hostSession.desynced() && !guestSession.desynced());
  KIMIA_REQUIRE(hostSession.ledgerHash() == guestSession.ledgerHash());
  const Vec3 guestEnd = guestWorld.squadPosition(guestWorld.netCharacterOf(1));
  const f64 moved = std::abs(guestEnd.x - guestStart.x) + std::abs(guestEnd.z - guestStart.z);
  KIMIA_REQUIRE(moved > 0.5);  // the human's hand was on those feet
}

KIMIA_TEST(net_match_the_map_from_seats_to_kids_is_positional) {
  // Seat 0 is the primary character, then the squads in creation order — the
  // same answer on every phone, which is the only reason the ledger's frames
  // mean the same thing everywhere.
  WorldEditor world;
  matchWorld(world);
  const u8 seatCount = static_cast<u8>(world.teamSize() * 2U);
  KIMIA_REQUIRE(world.netCharacterOf(0) == 1U);  // kPrimaryCharacter
  std::vector<u32> ids = world.squadIds();
  KIMIA_REQUIRE(ids.size() == seatCount);
  for (u8 seat = 0U; seat < seatCount; ++seat) {
    const u32 id = world.netCharacterOf(seat);
    KIMIA_REQUIRE(id != 0U);
    // Roster rule: the first half of the seats is team 1, the rest team 2.
    KIMIA_REQUIRE(world.squadTeam(id) == (seat < world.teamSize() ? 1U : 2U));
  }
  KIMIA_REQUIRE(world.netCharacterOf(seatCount) == 0U);  // no such kid
  KIMIA_REQUIRE(!world.netMode());
  KIMIA_REQUIRE(world.localCharacter() == 1U);
  world.setNetSeat(2);
  KIMIA_REQUIRE(world.netMode());
  KIMIA_REQUIRE(world.localCharacter() == ids[2]);
  // The local view answers where MY kid stands, nothing else changes.
  KIMIA_REQUIRE(near3(world.playerPosition(), world.squadPosition(ids[2]), 1e-9));
}

KIMIA_TEST(net_match_a_silent_phone_hands_its_kid_to_the_ai) {
  // The guest's inputs stop arriving mid-match (a lift, a tunnel, a sibling
  // watching videos). Every phone must make the SAME decision at the same
  // tick — the AI plays seat 1 — and the hashes prove they did. When the
  // inputs come back, the human has the feet again.
  WorldEditor hostWorld;
  WorldEditor guestWorld;
  matchWorld(hostWorld);
  matchWorld(guestWorld);
  const u8 seatCount = static_cast<u8>(hostWorld.teamSize() * 2U);
  NetSession hostSession(matchConfig(SessionRole::Host, 0U, seatCount, {0U, 1U}));
  NetSession guestSession(matchConfig(SessionRole::Client, 1U, seatCount, {0U, 1U}));
  hostWorld.setNetSeat(0);
  guestWorld.setNetSeat(1);
  u32 botTicks = 0U;
  u32 humanTicksAfter = 0U;
  for (u32 tick = 0; tick < 300U; ++tick) {
    const bool silent = tick >= 60U && tick < 180U;
    TickFrame hostFrame;
    if (hostSession.step(hostInput(tick), hostFrame)) {
      hostWorld.applyNetTick(hostFrame);
      hostWorld.update(kStep);
      if (hostFrame.players[1].bot) {
        ++botTicks;
        KIMIA_REQUIRE(hostFrame.tick >= 60U);
      }
    }
    for (std::vector<u8> packet : hostSession.drainPackets()) guestSession.receive(packet);
    TickFrame guestFrame;
    while (guestSession.step(guestInput(tick), guestFrame)) {
      guestWorld.applyNetTick(guestFrame);
      guestWorld.update(kStep);
      if (!silent && tick >= 180U && !guestFrame.players[1].bot) ++humanTicksAfter;
    }
    for (std::vector<u8> packet : guestSession.drainPackets()) {
      // The link eats the guest's INPUT but keeps its HASH claims — the
      // handshake must stay quiet while the takeover runs.
      if (!silent || packet[0] != static_cast<u8>('I')) hostSession.receive(packet);
    }
    if (tick % 30U == 29U) {
      KIMIA_REQUIRE(hostWorld.stateHash() == guestWorld.stateHash());
    }
  }
  KIMIA_REQUIRE(botTicks > 30U);   // the AI really took over
  KIMIA_REQUIRE(botTicks < 240U);  // and really gave the kid back
  KIMIA_REQUIRE(humanTicksAfter > 30U);
  KIMIA_REQUIRE(!hostSession.desynced() && !guestSession.desynced());
}

KIMIA_TEST(net_match_the_boot_reaches_the_shared_ball) {
  // The ball is ONE object across the room: the guest's kid walks into it
  // and both phones see the same kick. Before the ledger, each phone had its
  // own ball — this test is the difference in one assertion.
  WorldEditor hostWorld;
  WorldEditor guestWorld;
  matchWorld(hostWorld);
  matchWorld(guestWorld);
  const u8 seatCount = static_cast<u8>(hostWorld.teamSize() * 2U);
  NetSession hostSession(matchConfig(SessionRole::Host, 0U, seatCount, {0U, 1U}));
  NetSession guestSession(matchConfig(SessionRole::Client, 1U, seatCount, {0U, 1U}));
  hostWorld.setNetSeat(0);
  guestWorld.setNetSeat(1);

  // Park the ball just ahead of the guest's kid, on both phones identically.
  const Vec3 guestStart = hostWorld.squadPosition(hostWorld.netCharacterOf(1));
  const Vec3 ballSpot{guestStart.x + 0.6, hostWorld.world().ball.radius, guestStart.z};
  for (WorldEditor* editor : {&hostWorld, &guestWorld}) {
    editor->setBallPosition(ballSpot);
    editor->setBallVelocity(Vec3{0.0, 0.0, 0.0});
  }
  const Vec3 ballStart = hostWorld.ballPosition();
  for (u32 tick = 0; tick < 60U; ++tick) {
    PlayerInput walk{};  // the host stands still
    PlayerInput shove = guestInput(tick);
    shove.moveX = 1.0F;  // the guest walks into the ball
    shove.moveY = 0.0F;
    TickFrame hostFrame;
    if (hostSession.step(walk, hostFrame)) {
      hostWorld.applyNetTick(hostFrame);
      hostWorld.update(kStep);
    }
    for (std::vector<u8> packet : hostSession.drainPackets()) guestSession.receive(packet);
    TickFrame guestFrame;
    while (guestSession.step(shove, guestFrame)) {
      guestWorld.applyNetTick(guestFrame);
      guestWorld.update(kStep);
    }
    for (std::vector<u8> packet : guestSession.drainPackets()) hostSession.receive(packet);
    KIMIA_REQUIRE(near3(hostWorld.ballPosition(), guestWorld.ballPosition(), 1e-9));
  }
  const Vec3 ballEnd = hostWorld.ballPosition();
  const f64 travelled = std::abs(ballEnd.x - ballStart.x) + std::abs(ballEnd.z - ballStart.z);
  KIMIA_REQUIRE(travelled > 0.5);  // one boot, one ball, both screens
  KIMIA_REQUIRE(hostWorld.stateHash() == guestWorld.stateHash());
}

KIMIA_TEST(net_match_bot_supports_a_human_teammate_with_the_ball) {
  WorldEditor editor;
  streetAtTheFeet(editor);
  editor.setAiSkill(1.0);
  editor.setNetSeat(0);
  const u32 remote = editor.netCharacterOf(1U);
  KIMIA_REQUIRE(remote != 0U && editor.squadTeam(remote) == 1U);
  for (const u32 id : editor.squadIds()) {
    if (id == remote) continue;
    editor.setSquadPosition(id, editor.squadTeam(id) == 1U ? Vec3{-4.0, 0.5, 7.0}
                                                           : Vec3{-4.0, 0.5, -7.0});
  }
  editor.setSquadPosition(remote, Vec3{0.0, 0.5, 0.6});
  editor.setBallPosition(Vec3{0.0, editor.world().ball.radius, 0.0});
  editor.setBallVelocity(Vec3{0.0, 0.0, 0.0});
  TickFrame frame;
  frame.players.resize(editor.squadCount());
  for (auto& seat : frame.players) seat.bot = true;
  frame.players[1].bot = false;
  editor.applyNetTick(frame);
  editor.update(kStep);
  KIMIA_REQUIRE(editor.aiRole(remote) == WorldEditor::AiRole::Idle);
  KIMIA_REQUIRE(editor.aiChaser(1U) != remote);
  KIMIA_REQUIRE(editor.aiKeeper(1U) != remote);
  KIMIA_REQUIRE(editor.aiHasPossession(1U));
  const u32 support = editor.aiChaser(1U);
  KIMIA_REQUIRE(support != 0U);
  KIMIA_REQUIRE(editor.aiRole(support) == WorldEditor::AiRole::Support);

  // The seat becomes AI-driven again on a takeover tick.
  frame.players[1].bot = true;
  editor.applyNetTick(frame);
  editor.update(kStep);
  KIMIA_REQUIRE(editor.aiChaser(1U) == remote);
  KIMIA_REQUIRE(editor.aiRole(remote) == WorldEditor::AiRole::Attack);
}
