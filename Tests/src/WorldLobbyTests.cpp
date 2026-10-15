// World suite: the alley lobby (Street Iran, phase 0). A room's roster
// becomes kids sitting on the curbs of the world, taps become wishes for the
// transport, and the match starts in the same street.
#include <world_test_helpers.h>
#include <kimia/Skeleton.h>

#include <cmath>
#include <string>
#include <vector>

using namespace kimia::test::world;  // the shared World-suite helpers

namespace {

using kimia::FigureBone;
using kimia::FigureLimb;
using kimia::FigureMotion;
using kimia::Skeleton;
using kimia::Transform3D;
using kimia::Vec3;
using kimia::WorldEditor;
using kimia::f64;
using kimia::u32;
using kimia::u8;
using kimia::usize;
using kimia::net::Roster;
using kimia::net::Seat;
using kimia::net::SeatKind;

// A 2-a-side room: the host and a bot on the left curb, a guest and an
// empty seat on the right.
Roster smallRoom() {
  Roster roster;
  roster.room = "K7H3PX";
  roster.hostId = "kimia-HOSTHOST";
  roster.teamSize = 2;
  roster.revision = 3;
  roster.seats.resize(4);
  for (usize i = 0; i < 4; ++i) roster.seats[i].team = i < 2 ? 1 : 2;
  roster.seats[0].kind = SeatKind::Human;
  roster.seats[0].clientId = roster.hostId;
  roster.seats[0].name = "میزبان";
  roster.seats[1].kind = SeatKind::Bot;
  roster.seats[1].name = "علی";
  roster.seats[2].kind = SeatKind::Human;
  roster.seats[2].clientId = "kimia-GUESTONE";
  roster.seats[2].name = "رضا";
  return roster;
}

WorldEditor streetInLobby(const Roster& roster, const std::string& me, bool host) {
  WorldEditor editor;
  createWorldFor(editor, "street");
  editor.showLobby(roster, me, host);
  return editor;
}

}  // namespace

KIMIA_TEST(lobby_roster_becomes_kids_seated_on_both_curbs) {
  const Roster roster = smallRoom();
  WorldEditor editor = streetInLobby(roster, roster.hostId, true);
  KIMIA_REQUIRE(editor.inLobby());
  KIMIA_REQUIRE(!editor.playing());
  KIMIA_REQUIRE(editor.lobbyHost());
  KIMIA_REQUIRE(editor.lobbyRoster().revision == 3U);

  // Three taken seats, three seated figures — the human's own included —
  // and no stray squad member from an earlier screen.
  usize seated = 0;
  usize left = 0;
  usize right = 0;
  for (const u32 id : editor.squadIds()) {
    const Seat* seat = editor.squadSeat(id);
    if (seat == nullptr) continue;
    KIMIA_REQUIRE(editor.squadSeated(id));  // nobody is ready yet: everyone sits
    ++seated;
    const Vec3 at = editor.squadPosition(id);
    // Team 1 on the -x curb facing +x, team 2 the other way round; both
    // outside the touchline, on the strip the walls leave.
    if (seat->team == 1U) {
      ++left;
      KIMIA_REQUIRE(at.x < -editor.world().halfWidth());
      KIMIA_REQUIRE(std::abs(editor.squadFacing(id) - 1.5707963) < 1e-3);
    } else {
      ++right;
      KIMIA_REQUIRE(at.x > editor.world().halfWidth());
      KIMIA_REQUIRE(std::abs(editor.squadFacing(id) + 1.5707963) < 1e-3);
    }
    KIMIA_REQUIRE(editor.squadTeam(id) == seat->team);
  }
  KIMIA_REQUIRE(seated == 3U);
  KIMIA_REQUIRE(left == 2U);
  KIMIA_REQUIRE(right == 1U);
  // The seats are distinct spots along the curb, centred on the halfway line.
  const Vec3 a = editor.lobbySeatPosition(0);
  const Vec3 b = editor.lobbySeatPosition(1);
  KIMIA_REQUIRE(a.x == b.x);
  KIMIA_REQUIRE(std::abs((a.z + b.z) * 0.5) < 1e-9);
  KIMIA_REQUIRE(std::abs(a.z - b.z) > 0.5);
}

KIMIA_TEST(lobby_ready_kids_stand_up_and_the_caption_names_everyone) {
  Roster roster = smallRoom();
  WorldEditor editor = streetInLobby(roster, "kimia-GUESTONE", false);
  KIMIA_REQUIRE(!editor.lobbyHost());
  const std::string before = editor.menuTitle();
  KIMIA_REQUIRE(before.find("K7H3PX") != std::string::npos);
  KIMIA_REQUIRE(before.find("میزبان") != std::string::npos);
  KIMIA_REQUIRE(before.find("علی (ربات)") != std::string::npos);
  KIMIA_REQUIRE(before.find("رضا") != std::string::npos);
  KIMIA_REQUIRE(before.find("✓") == std::string::npos);

  // The host confirms the guest is ready: a new roster, the guest's figure
  // on its feet, everyone else still sitting.
  roster.seats[2].ready = true;
  roster.revision = 4;
  editor.showLobby(roster, "kimia-GUESTONE", false);
  usize standing = 0;
  usize sitting = 0;
  for (const u32 id : editor.squadIds()) {
    const Seat* seat = editor.squadSeat(id);
    if (seat == nullptr) continue;
    (editor.squadSeated(id) ? sitting : standing) += 1U;
    if (!editor.squadSeated(id)) KIMIA_REQUIRE(seat->clientId == "kimia-GUESTONE");
  }
  KIMIA_REQUIRE(standing == 1U);
  KIMIA_REQUIRE(sitting == 2U);
  KIMIA_REQUIRE(editor.menuTitle().find("رضا ✓") != std::string::npos);
  // The first button flips with my own state.
  KIMIA_REQUIRE(editor.optionLabels().at(0) == "صبر کن");
  KIMIA_REQUIRE(editor.optionLabels().at(1) == "عوض کردن تیم");
}

KIMIA_TEST(lobby_taps_become_wishes_for_the_transport_and_never_change_seats) {
  const Roster roster = smallRoom();
  WorldEditor host = streetInLobby(roster, roster.hostId, true);
  KIMIA_REQUIRE(host.optionLabels().at(1) == "ربات بیار");
  KIMIA_REQUIRE(host.optionLabels().at(2) == "شروع");
  host.choose(0);  // آماده‌ام
  host.choose(1);  // ربات بیار
  host.choose(2);  // شروع
  const std::vector<WorldEditor::LobbyWish> wishes = host.drainLobbyWishes();
  KIMIA_REQUIRE(wishes.size() == 3U);
  KIMIA_REQUIRE(wishes[0] == WorldEditor::LobbyWish::Ready);
  KIMIA_REQUIRE(wishes[1] == WorldEditor::LobbyWish::AddBots);
  KIMIA_REQUIRE(wishes[2] == WorldEditor::LobbyWish::Start);
  KIMIA_REQUIRE(host.drainLobbyWishes().empty());  // drained means drained
  // A tap is a wish, not a fact: the seat only changes when the host's
  // roster comes back.
  KIMIA_REQUIRE(host.optionLabels().at(0) == "آماده‌ام");
  KIMIA_REQUIRE(host.inLobby());

  WorldEditor guest = streetInLobby(roster, "kimia-GUESTONE", false);
  guest.choose(1);  // عوض کردن تیم
  guest.choose(2);  // a guest has no third button: nothing
  const std::vector<WorldEditor::LobbyWish> asked = guest.drainLobbyWishes();
  KIMIA_REQUIRE(asked.size() == 1U);
  KIMIA_REQUIRE(asked[0] == WorldEditor::LobbyWish::SwitchTeam);
}

KIMIA_TEST(lobby_leave_empties_the_curbs_and_start_plays_in_the_same_street) {
  const Roster roster = smallRoom();
  WorldEditor editor = streetInLobby(roster, "kimia-GUESTONE", false);
  editor.choose(3);  // خروج
  KIMIA_REQUIRE(!editor.inLobby());
  KIMIA_REQUIRE(!editor.playing());
  const std::vector<WorldEditor::LobbyWish> wishes = editor.drainLobbyWishes();
  KIMIA_REQUIRE(wishes.size() == 1U);
  KIMIA_REQUIRE(wishes[0] == WorldEditor::LobbyWish::Leave);
  for (const u32 id : editor.squadIds()) KIMIA_REQUIRE(editor.squadSeat(id) == nullptr);
  KIMIA_REQUIRE(editor.squadCount() == 1U);  // just the human's own body

  // Back in, then the host starts: play begins in this street with the
  // profile's full squads on the pitch, and nobody left sitting.
  KIMIA_REQUIRE(!editor.startLobbyMatch());  // not in a lobby: nothing happens
  editor.showLobby(roster, "kimia-GUESTONE", false);
  KIMIA_REQUIRE(editor.inLobby());
  KIMIA_REQUIRE(editor.startLobbyMatch());
  KIMIA_REQUIRE(editor.playing());
  KIMIA_REQUIRE(!editor.inLobby());
  KIMIA_REQUIRE(editor.squadCount() == 2U * editor.teamSize());
  for (const u32 id : editor.squadIds()) {
    KIMIA_REQUIRE(!editor.squadSeated(id));
    KIMIA_REQUIRE(editor.squadSeat(id) == nullptr);
  }
  // And the game runs: sixty frames without a complaint.
  for (int i = 0; i < 60; ++i) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.playing());
}

KIMIA_TEST(lobby_seated_figure_sits_low_with_feet_on_the_street) {
  // The engine's own figure, sat down: hips near the ground, head still
  // above the hips, feet on the street, and lower than the same figure
  // standing — the pose that makes a seat read as a seat.
  const Skeleton rig = kimia::makeFigureRig(1.7);
  std::vector<Transform3D> standing;
  std::vector<Transform3D> seated;
  kimia::poseFigure(rig, FigureMotion{}, standing);
  FigureMotion motion;
  motion.seated = true;
  motion.speed = 5.0;  // sitting wins over any speed the body reports
  kimia::poseFigure(rig, motion, seated);
  std::vector<FigureLimb> limbs;
  kimia::figureLimbs(rig, seated, Vec3{0.0, 0.0, 0.0}, 0.0, limbs);
  KIMIA_REQUIRE(limbs.size() >= 10U);
  const FigureLimb& torso = limbs[0];
  const FigureLimb& leftShin = limbs[7];
  const FigureLimb& rightShin = limbs[9];
  const f64 standingHips = standing[static_cast<usize>(FigureBone::Hips)].position.y;
  KIMIA_REQUIRE(torso.from.y < standingHips * 0.5);  // low on the curb
  KIMIA_REQUIRE(torso.to.y > torso.from.y + 0.3);    // but upright
  KIMIA_REQUIRE(std::abs(leftShin.to.y) < 0.02);     // feet on the street
  KIMIA_REQUIRE(std::abs(rightShin.to.y) < 0.02);
  KIMIA_REQUIRE(leftShin.from.z > 0.2);  // knees up and forward
  // The legs do not swing: the same pose a second later.
  motion.time = 1.0;
  std::vector<Transform3D> later;
  kimia::poseFigure(rig, motion, later);
  for (usize i = 0; i < later.size(); ++i) {
    KIMIA_REQUIRE(std::abs(later[i].position.y - seated[i].position.y) < 1e-12);
  }
}
