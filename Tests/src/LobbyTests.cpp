// Net suite: the match room. A host and guests on one in-process broker,
// stepped by hand: seats, bots, readiness, a dropped phone, kick-off.
#include <kimia/Lobby.h>
#include <kimia_test.h>

#include <memory>
#include <string>
#include <vector>

using kimia::u8;
using kimia::usize;
using kimia::f64;
using kimia::net::ConnectOptions;
using kimia::net::LobbyClient;
using kimia::net::LobbyConfig;
using kimia::net::LobbyEvent;
using kimia::net::LobbyEventKind;
using kimia::net::LobbyHost;
using kimia::net::MqttBroker;
using kimia::net::MqttClient;
using kimia::net::PipePair;
using kimia::net::Roster;
using kimia::net::Seat;
using kimia::net::SeatKind;
using kimia::net::decodeRoster;
using kimia::net::encodeRoster;
using kimia::net::makeClientId;
using kimia::net::makePipe;
using kimia::net::makeRoomCode;
using kimia::net::presenceWill;

namespace {

// One phone: an MQTT session plus either the host or a guest role.
struct Phone {
  MqttClient mqtt;
  LobbyConfig config;
  std::unique_ptr<LobbyHost> host;
  std::unique_ptr<LobbyClient> guest;
  void poll(f64 now) {
    mqtt.poll(now);
    if (host) host->poll(now);
    if (guest) guest->poll(now);
    mqtt.poll(now);
  }
};

struct Alley {
  MqttBroker broker;
  f64 now = 0.0;
  std::string room = makeRoomCode(7U);

  void connect(Phone& phone) {
    PipePair pipe = makePipe();
    broker.attach(std::move(pipe.a), now);
    ConnectOptions options;
    options.clientId = phone.config.clientId;
    options.keepAliveSeconds = 10;
    options.hasWill = true;
    options.will = presenceWill(phone.config);
    phone.mqtt.connect(std::move(pipe.b), options, now);
  }
  Phone& host(Phone& phone, const std::string& name, kimia::u32 teamSize = 5U) {
    phone.config.room = room;
    phone.config.clientId = makeClientId(1U);
    phone.config.name = name;
    phone.config.teamSize = teamSize;
    phone.host = std::make_unique<LobbyHost>(phone.mqtt, phone.config);
    connect(phone);
    return phone;
  }
  Phone& guest(Phone& phone, const std::string& name, kimia::u64 seed, u8 wantedTeam = 0U) {
    phone.config.room = room;
    phone.config.clientId = makeClientId(seed);
    phone.config.name = name;
    phone.config.wantedTeam = wantedTeam;
    phone.guest = std::make_unique<LobbyClient>(phone.mqtt, phone.config);
    connect(phone);
    return phone;
  }
  // A few frames: enough for subscribe, join, roster, and acks to settle.
  void settle(std::vector<Phone*> phones, int frames = 8) {
    for (int i = 0; i < frames; ++i) {
      now += 1.0 / 60.0;
      broker.poll(now);
      for (Phone* phone : phones) phone->poll(now);
    }
  }
};

bool sawEvent(const std::vector<LobbyEvent>& events, LobbyEventKind kind, const std::string& name = "") {
  for (const LobbyEvent& event : events) {
    if (event.kind == kind && (name.empty() || event.name == name)) return true;
  }
  return false;
}

}  // namespace

KIMIA_TEST(lobby_room_codes_and_client_ids_are_readable_and_seeded) {
  const std::string code = makeRoomCode(42U);
  KIMIA_REQUIRE(code.size() == 6U && code == makeRoomCode(42U) && code != makeRoomCode(43U));
  for (const char c : code) {
    KIMIA_REQUIRE(c != '0' && c != 'O' && c != '1' && c != 'I' && c != 'L');
  }
  const std::string id = makeClientId(42U);
  KIMIA_REQUIRE(id.rfind("kimia-", 0) == 0 && id.size() == 14U && id != makeClientId(43U));
}

KIMIA_TEST(lobby_roster_round_trips_through_its_text_form) {
  Roster roster;
  roster.room = "K7H3PX";
  roster.hostId = "kimia-AAAAAAAA";
  roster.teamSize = 2;
  roster.revision = 9;
  roster.seats.assign(4U, Seat{});
  roster.seats[0] = Seat{1U, SeatKind::Human, "kimia-AAAAAAAA", "امیر حسین", true};
  roster.seats[1] = Seat{1U, SeatKind::Bot, "", "علی", true};
  roster.seats[2] = Seat{2U, SeatKind::Human, "kimia-BBBBBBBB", "a\\b\nc", false};
  roster.seats[3].team = 2U;
  const std::string text = encodeRoster(roster);
  Roster back;
  KIMIA_REQUIRE(decodeRoster(text, back));
  KIMIA_REQUIRE(back.room == "K7H3PX" && back.hostId == roster.hostId && back.teamSize == 2U);
  KIMIA_REQUIRE(back.revision == 9U && !back.started && back.seats.size() == 4U);
  KIMIA_REQUIRE(back.seats[0].kind == SeatKind::Human && back.seats[0].name == "امیر حسین" &&
                back.seats[0].ready);
  KIMIA_REQUIRE(back.seats[1].kind == SeatKind::Bot && back.seats[1].name == "علی" &&
                back.seats[1].clientId.empty());
  KIMIA_REQUIRE(back.seats[2].name == "a\\b\nc" && back.seats[2].team == 2U && !back.seats[2].ready);
  KIMIA_REQUIRE(back.seats[3].kind == SeatKind::Empty && back.seats[3].team == 2U);
  KIMIA_REQUIRE(!decodeRoster("not a roster", back));
  KIMIA_REQUIRE(!decodeRoster("kimia-lobby 1\nteam 99\n", back));
  KIMIA_REQUIRE(!decodeRoster(
      "kimia-lobby 1\nroom K7H3PX\nhost kimia-AAAAAAAA\nteam 2\n"
      "seat 18446744073709551615 1 empty - 0\n",
      back));
}

KIMIA_TEST(lobby_host_seats_itself_and_the_room_is_on_the_broker) {
  Alley alley;
  Phone hostPhone;
  alley.host(hostPhone, "میزبان");
  const Roster& roster = hostPhone.host->roster();
  KIMIA_REQUIRE(roster.seats.size() == 10U && roster.seats[0].kind == SeatKind::Human);
  KIMIA_REQUIRE(roster.seats[0].name == "میزبان" && roster.seats[0].team == 1U && roster.seats[4].team == 1U);
  KIMIA_REQUIRE(roster.seats[5].team == 2U && roster.humans() == 1U && roster.empties() == 9U);
  alley.settle({&hostPhone});
  KIMIA_REQUIRE(hostPhone.host->online());
  KIMIA_REQUIRE(alley.broker.retainedCount() == 2U);  // roster + the host's presence
}

KIMIA_TEST(lobby_guests_take_seats_facing_the_host_and_can_switch_sides) {
  Alley alley;
  Phone hostPhone;
  Phone reza;
  Phone sara;
  alley.host(hostPhone, "میزبان");
  alley.guest(reza, "رضا", 2U);
  alley.guest(sara, "سارا", 3U);
  alley.settle({&hostPhone, &reza, &sara});
  KIMIA_REQUIRE(reza.guest->seated() && sara.guest->seated());
  const Roster& roster = hostPhone.host->roster();
  KIMIA_REQUIRE(roster.humans() == 3U);
  // The host sits on team 1, so the first guest faces them on team 2, and
  // the second evens the sides out again on team 1.
  const usize rezaSeat = roster.seatOf(reza.config.clientId);
  const usize saraSeat = roster.seatOf(sara.config.clientId);
  KIMIA_REQUIRE(roster.seats[rezaSeat].team == 2U && roster.seats[saraSeat].team == 1U);
  // Guests mirror the same roster, revision and all.
  KIMIA_REQUIRE(reza.guest->roster().revision == roster.revision);
  KIMIA_REQUIRE(sara.guest->roster().seatOf(reza.config.clientId) == rezaSeat);
  const std::vector<LobbyEvent> hostEvents = hostPhone.host->drainEvents();
  KIMIA_REQUIRE(sawEvent(hostEvents, LobbyEventKind::Joined, "رضا") &&
                sawEvent(hostEvents, LobbyEventKind::Joined, "سارا"));
  // Sara wants to play with Reza: she asks for team 2 and moves.
  sara.guest->switchTeam(2U);
  alley.settle({&hostPhone, &reza, &sara});
  const usize moved = roster.seatOf(sara.config.clientId);
  KIMIA_REQUIRE(roster.seats[moved].team == 2U && !roster.seats[moved].ready);
  KIMIA_REQUIRE(roster.seats[saraSeat].kind == SeatKind::Empty);
  KIMIA_REQUIRE(sawEvent(reza.guest->drainEvents(), LobbyEventKind::Joined, "سارا"));
}

KIMIA_TEST(lobby_bots_fill_the_empty_seats_and_give_them_up_to_people) {
  Alley alley;
  Phone hostPhone;
  alley.host(hostPhone, "میزبان", 3U);
  alley.settle({&hostPhone});
  KIMIA_REQUIRE(hostPhone.host->addBot(2U));
  hostPhone.host->fillWithBots();
  const Roster& roster = hostPhone.host->roster();
  KIMIA_REQUIRE(roster.empties() == 0U && roster.bots() == 5U && roster.humans() == 1U);
  KIMIA_REQUIRE(roster.seats[3].name == "علی");  // the first bot got the first kid's name
  KIMIA_REQUIRE(!hostPhone.host->addBot(0U));    // no seat left
  alley.settle({&hostPhone});
  // A friend arrives into a full-of-bots room: a bot stands up for them.
  Phone late;
  alley.guest(late, "نیما", 9U);
  alley.settle({&hostPhone, &late});
  KIMIA_REQUIRE(late.guest->seated());
  KIMIA_REQUIRE(roster.bots() == 4U && roster.humans() == 2U);
  KIMIA_REQUIRE(roster.seats[roster.seatOf(late.config.clientId)].team == 2U);
  // Removing a bot frees its seat; the host cannot remove itself.
  KIMIA_REQUIRE(hostPhone.host->removeSeat(1U) && roster.seats[1].kind == SeatKind::Empty);
  KIMIA_REQUIRE(!hostPhone.host->removeSeat(0U));
}

KIMIA_TEST(lobby_a_full_room_turns_a_guest_away) {
  Alley alley;
  Phone hostPhone;
  Phone a;
  Phone b;
  alley.host(hostPhone, "میزبان", 1U);  // 1v1: two seats
  alley.guest(a, "الف", 2U);
  alley.settle({&hostPhone, &a});
  KIMIA_REQUIRE(a.guest->seated());
  alley.guest(b, "ب", 3U);
  alley.settle({&hostPhone, &a, &b});
  KIMIA_REQUIRE(!b.guest->seated() && b.guest->phase() == LobbyClient::Phase::Rejected);
  KIMIA_REQUIRE(b.guest->rejection() == "full");
  KIMIA_REQUIRE(hostPhone.host->roster().humans() == 2U);
}

KIMIA_TEST(lobby_match_starts_when_every_human_is_ready_or_the_host_insists) {
  Alley alley;
  Phone hostPhone;
  Phone a;
  alley.host(hostPhone, "میزبان", 2U);
  alley.guest(a, "الف", 2U);
  alley.settle({&hostPhone, &a});
  hostPhone.host->fillWithBots();
  KIMIA_REQUIRE(!hostPhone.host->start());  // the guest is not ready
  a.guest->setReady(true);
  alley.settle({&hostPhone, &a});
  KIMIA_REQUIRE(sawEvent(hostPhone.host->drainEvents(), LobbyEventKind::Ready, "الف"));
  KIMIA_REQUIRE(hostPhone.host->start());
  alley.settle({&hostPhone, &a});
  KIMIA_REQUIRE(a.guest->started() && a.guest->roster().started);
  KIMIA_REQUIRE(sawEvent(a.guest->drainEvents(), LobbyEventKind::Started));
  // A latecomer after kick-off is told so.
  Phone late;
  alley.guest(late, "دیر", 5U);
  alley.settle({&hostPhone, &a, &late});
  KIMIA_REQUIRE(late.guest->phase() == LobbyClient::Phase::Rejected && late.guest->rejection() == "started");
  // And `force` starts over an unready guest.
  Alley other;
  Phone h2;
  Phone g2;
  other.host(h2, "x", 1U);
  other.guest(g2, "y", 2U);
  other.settle({&h2, &g2});
  KIMIA_REQUIRE(!h2.host->start() && h2.host->start(true));
}

KIMIA_TEST(lobby_a_phone_that_vanishes_frees_its_seat_before_kickoff_and_becomes_a_bot_after) {
  Alley alley;
  Phone hostPhone;
  alley.host(hostPhone, "میزبان", 2U);
  {
    Phone flaky;
    alley.guest(flaky, "قطعی", 2U);
    alley.settle({&hostPhone, &flaky});
    KIMIA_REQUIRE(hostPhone.host->roster().humans() == 2U);
  }  // the phone dies: no DISCONNECT, the broker fires its will
  alley.settle({&hostPhone});
  const Roster& roster = hostPhone.host->roster();
  KIMIA_REQUIRE(roster.humans() == 1U && roster.bots() == 0U);  // lobby: seat simply frees
  KIMIA_REQUIRE(sawEvent(hostPhone.host->drainEvents(), LobbyEventKind::Left, "قطعی"));
  // After kick-off the same drop leaves a bot in the seat, so the team
  // stays whole and the match goes on.
  Phone steady;
  alley.guest(steady, "پایدار", 3U);
  alley.settle({&hostPhone, &steady});
  steady.guest->setReady(true);
  alley.settle({&hostPhone, &steady});
  KIMIA_REQUIRE(hostPhone.host->start());
  alley.settle({&hostPhone, &steady});
  const usize seat = roster.seatOf(steady.config.clientId);
  steady.mqtt.publish(kimia::net::roomTopic("street", alley.room, "presence/" + steady.config.clientId),
                      std::string("0"), 1, true);  // the broker would write exactly this as the will
  alley.settle({&hostPhone, &steady});
  KIMIA_REQUIRE(roster.seats[seat].kind == SeatKind::Bot && roster.seats[seat].ready);
  KIMIA_REQUIRE(roster.humans() == 1U);
}

KIMIA_TEST(lobby_guest_sees_the_host_leave_and_leaving_is_polite) {
  Alley alley;
  Phone a;
  {
    Phone hostPhone;
    alley.host(hostPhone, "میزبان", 2U);
    alley.guest(a, "الف", 2U);
    alley.settle({&hostPhone, &a});
    KIMIA_REQUIRE(a.guest->seated());
    // A polite leave empties the seat and withdraws the presence.
    Phone b;
    alley.guest(b, "ب", 3U);
    alley.settle({&hostPhone, &a, &b});
    KIMIA_REQUIRE(hostPhone.host->roster().humans() == 3U);
    b.guest->leave();
    alley.settle({&hostPhone, &a, &b});
    KIMIA_REQUIRE(hostPhone.host->roster().humans() == 2U);
    KIMIA_REQUIRE(sawEvent(a.guest->drainEvents(), LobbyEventKind::Left, "ب"));
  }  // the host's phone dies
  alley.settle({&a});
  KIMIA_REQUIRE(a.guest->phase() == LobbyClient::Phase::HostGone);
}

KIMIA_TEST(lobby_guest_that_arrives_before_the_host_still_gets_a_seat) {
  Alley alley;
  Phone early;
  alley.guest(early, "زود", 2U);
  alley.settle({&early}, 20);
  KIMIA_REQUIRE(early.guest->phase() == LobbyClient::Phase::Joining);
  Phone hostPhone;
  alley.host(hostPhone, "میزبان", 2U);
  alley.settle({&hostPhone, &early}, 4 * 60);  // the join is repeated every few seconds
  KIMIA_REQUIRE(early.guest->seated());
  KIMIA_REQUIRE(hostPhone.host->roster().humans() == 2U);
}
