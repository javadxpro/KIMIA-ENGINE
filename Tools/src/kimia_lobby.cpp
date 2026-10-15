// kimia_lobby: a match room from the command line, over any MQTT broker.
//
// The same LobbyHost/LobbyClient the game uses, without the game: run one
// as the host and a few as guests (on Termux, on a laptop, against the
// phone's own kimia_broker or a VPS) and watch the seats fill. It is how a
// broker is checked before friends sit down, and how the protocol is
// exercised against brokers that are not ours.
//
//   kimia_lobby --broker HOST[:PORT] --host NAME [--team N] [--bots] [--start N] [--seconds S]
//   kimia_lobby --broker HOST[:PORT] --join CODE --name NAME [--side 1|2] [--ready] [--seconds S]
//
// --bots fills every empty seat with bots; --start N kicks off as soon as N
// people (the host included) are seated and every one of them is ready;
// --seconds quits after that long (for scripts).
// Exit code 0 when the room worked (host: started or ran out of time with
// people seated; guest: seated, and started if the host started).
#include <kimia/Lobby.h>
#include <kimia/Tcp.h>
#include <kimia/Version.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <thread>

namespace {

using kimia::f64;
using kimia::u8;
using kimia::u16;
using kimia::u64;
using kimia::usize;
using kimia::net::LobbyClient;
using kimia::net::LobbyConfig;
using kimia::net::LobbyEvent;
using kimia::net::LobbyEventKind;
using kimia::net::LobbyHost;
using kimia::net::Roster;
using kimia::net::Seat;
using kimia::net::SeatKind;

void usage() {
  std::printf("kimia_lobby %s — a match room over MQTT\n", kimia::kEngineVersion);
  std::printf("  --broker HOST[:PORT]   the broker (default port 1883)\n");
  std::printf("  --host NAME            create a room and print its code\n");
  std::printf("  --join CODE --name N   take a seat in a room\n");
  std::printf("  --team N               host: players per side (default 5)\n");
  std::printf("  --side 1|2             guest: preferred side\n");
  std::printf("  --bots                 host: fill the empty seats with bots\n");
  std::printf("  --start N              host: start once N people are seated and all are ready\n");
  std::printf("  --ready                guest: ready as soon as seated\n");
  std::printf("  --seconds S            quit after S seconds (default: run until Ctrl-C)\n");
}

const char* kindName(LobbyEventKind kind) {
  switch (kind) {
    case LobbyEventKind::Joined: return "joined";
    case LobbyEventKind::Left: return "left";
    case LobbyEventKind::Ready: return "ready";
    case LobbyEventKind::Unready: return "not ready";
    case LobbyEventKind::TeamChanged: return "changed side";
    case LobbyEventKind::BotAdded: return "bot sat down";
    case LobbyEventKind::BotRemoved: return "bot left";
    case LobbyEventKind::Started: return "STARTED";
    case LobbyEventKind::Full: return "room full";
    case LobbyEventKind::HostGone: return "host gone";
  }
  return "?";
}

void printRoster(const Roster& roster) {
  std::printf("room %s  rev %llu  %s\n", roster.room.c_str(),
              static_cast<unsigned long long>(roster.revision), roster.started ? "(started)" : "");
  for (usize i = 0; i < roster.seats.size(); ++i) {
    const Seat& seat = roster.seats[i];
    const char* kind = seat.kind == SeatKind::Human ? "human"
                       : seat.kind == SeatKind::Bot ? "bot  "
                                                    : "empty";
    std::printf("  seat %2zu  team %u  %s  %s%s\n", i, static_cast<unsigned>(seat.team), kind,
                seat.name.c_str(), seat.kind == SeatKind::Human ? (seat.ready ? "  [ready]" : "") : "");
  }
  std::fflush(stdout);
}

u64 randomSeed() {
  std::random_device device;
  return (static_cast<u64>(device()) << 32U) ^ static_cast<u64>(device());
}

}  // namespace

int main(int argc, char** argv) {
  std::string broker;
  std::string hostName;
  std::string joinCode;
  std::string name;
  unsigned teamSize = 5;
  unsigned side = 0;
  bool bots = false;
  unsigned startAt = 0;  // 0 = never start from here
  bool ready = false;
  f64 seconds = -1.0;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    const bool hasValue = i + 1 < argc;
    if (arg == "--broker" && hasValue)
      broker = argv[++i];
    else if (arg == "--host" && hasValue)
      hostName = argv[++i];
    else if (arg == "--join" && hasValue)
      joinCode = argv[++i];
    else if (arg == "--name" && hasValue)
      name = argv[++i];
    else if (arg == "--team" && hasValue)
      teamSize = static_cast<unsigned>(std::atoi(argv[++i]));
    else if (arg == "--side" && hasValue)
      side = static_cast<unsigned>(std::atoi(argv[++i]));
    else if (arg == "--seconds" && hasValue)
      seconds = std::atof(argv[++i]);
    else if (arg == "--start" && hasValue)
      startAt = static_cast<unsigned>(std::atoi(argv[++i]));
    else if (arg == "--bots")
      bots = true;
    else if (arg == "--ready")
      ready = true;
    else {
      usage();
      return arg == "--help" || arg == "-h" ? 0 : 1;
    }
  }
  if (broker.empty() || (hostName.empty() == joinCode.empty()) || (!joinCode.empty() && name.empty())) {
    usage();
    return 1;
  }
  std::string host = broker;
  u16 port = 1883;
  const usize colon = broker.rfind(':');
  if (colon != std::string::npos && broker.find(']') == std::string::npos) {  // host:port (not a bare IPv6)
    host = broker.substr(0, colon);
    port = static_cast<u16>(std::atoi(broker.c_str() + colon + 1U));
  }

  LobbyConfig config;
  config.clientId = kimia::net::makeClientId(randomSeed());
  config.teamSize = teamSize == 0U ? 5U : teamSize;
  config.wantedTeam = static_cast<u8>(side);
  if (!hostName.empty()) {
    config.room = kimia::net::makeRoomCode(randomSeed());
    config.name = hostName;
  } else {
    config.room = joinCode;
    config.name = name;
  }

  std::string error;
  std::unique_ptr<kimia::net::TcpStream> socket = kimia::net::TcpStream::connect(host, port, error);
  if (!socket) {
    std::fprintf(stderr, "%s\n", error.c_str());
    return 2;
  }
  kimia::net::MqttClient mqtt;
  kimia::net::ConnectOptions options;
  options.clientId = config.clientId;
  options.keepAliveSeconds = 15;
  options.hasWill = true;
  options.will = kimia::net::presenceWill(config);
  const auto begin = std::chrono::steady_clock::now();
  auto clock = [&begin]() {
    return std::chrono::duration<f64>(std::chrono::steady_clock::now() - begin).count();
  };
  mqtt.connect(std::move(socket), options, clock());

  std::unique_ptr<LobbyHost> lobbyHost;
  std::unique_ptr<LobbyClient> lobbyGuest;
  if (!hostName.empty()) {
    lobbyHost = std::make_unique<LobbyHost>(mqtt, config);
    std::printf("room code: %s\n", config.room.c_str());
  } else {
    lobbyGuest = std::make_unique<LobbyClient>(mqtt, config);
  }
  std::fflush(stdout);

  bool announced = false;
  bool filled = false;
  bool readied = false;
  u64 shownRevision = 0;
  bool started = false;
  for (;;) {
    const f64 now = clock();
    mqtt.poll(now);
    if (lobbyHost) lobbyHost->poll(now);
    if (lobbyGuest) lobbyGuest->poll(now);
    mqtt.poll(now);
    if (mqtt.state() == kimia::net::ClientState::Closed) {
      std::fprintf(
          stderr, "connection closed (%s)\n",
          mqtt.closeReason() == kimia::net::CloseReason::Refused ? "refused by broker" : "transport/timeout");
      return 3;
    }
    if (mqtt.connected() && !announced) {
      std::printf("connected to %s:%u as %s\n", host.c_str(), static_cast<unsigned>(port),
                  config.clientId.c_str());
      announced = true;
    }
    const Roster* roster = nullptr;
    std::vector<LobbyEvent> events;
    if (lobbyHost) {
      roster = &lobbyHost->roster();
      events = lobbyHost->drainEvents();
      if (lobbyHost->online() && bots && !filled) {
        lobbyHost->fillWithBots();
        filled = true;
      }
      // start() refuses until every guest is ready, so asking every frame
      // once enough people sit is the "as soon as" the flag promises.
      if (lobbyHost->online() && startAt > 0U && !roster->started && roster->humans() >= startAt)
        lobbyHost->start();
    } else {
      roster = &lobbyGuest->roster();
      events = lobbyGuest->drainEvents();
      if (lobbyGuest->seated() && ready && !readied) {
        lobbyGuest->setReady(true);
        readied = true;
      }
      if (lobbyGuest->phase() == LobbyClient::Phase::Rejected) {
        std::printf("no seat: %s\n", lobbyGuest->rejection().c_str());
        return 4;
      }
      if (lobbyGuest->phase() == LobbyClient::Phase::HostGone) {
        std::printf("the host left\n");
        return 5;
      }
    }
    for (const LobbyEvent& event : events) {
      std::printf("* %s %s%s\n", event.name.c_str(), kindName(event.kind),
                  event.team != 0U ? (event.team == 1U ? " (team 1)" : " (team 2)") : "");
    }
    if (roster->revision != shownRevision && !roster->seats.empty()) {
      shownRevision = roster->revision;
      printRoster(*roster);
    }
    if (roster->started && !started) {
      started = true;
      std::printf("match started\n");
      std::fflush(stdout);
      if (lobbyHost) return 0;
    }
    if (lobbyGuest && started && lobbyGuest->started()) return 0;
    if (seconds >= 0.0 && now >= seconds) {
      if (lobbyHost) return roster->humans() > 1U || roster->bots() > 0U ? 0 : 6;
      return lobbyGuest->seated() ? 0 : 6;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(16));
  }
}
