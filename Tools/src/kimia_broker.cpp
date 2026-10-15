// kimia_broker: the engine's MQTT broker as a stand-alone program.
//
// The hotspot case needs a broker on the host's phone with no internet in
// sight; the development case needs one on a laptop to watch a room's
// traffic. This is that broker: one thread, a 2 ms poll loop, every PUBLISH
// optionally printed. It is the same MqttBroker the host embeds, so what
// works here works there.
//
//   kimia_broker [--port 1883] [--bind 0.0.0.0] [--verbose]
#include <kimia/Mqtt.h>
#include <kimia/Tcp.h>
#include <kimia/Version.h>

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

namespace {

std::atomic<bool> gStop{false};

void onSignal(int) { gStop = true; }

void usage() {
  std::printf("kimia_broker %s — MQTT 3.1.1 broker for match rooms\n", kimia::kEngineVersion);
  std::printf("  --port N      TCP port (default 1883)\n");
  std::printf("  --bind ADDR   address to listen on (default 0.0.0.0 = every interface)\n");
  std::printf("  --verbose     print every PUBLISH (topic, size, flags)\n");
}

std::string printable(const std::vector<kimia::u8>& bytes) {
  std::string out;
  for (const kimia::u8 b : bytes) {
    if (out.size() >= 60U) {
      out += "…";
      break;
    }
    out += (b >= 32U && b < 127U) ? static_cast<char>(b) : '.';
  }
  return out;
}

}  // namespace

int main(int argc, char** argv) {
  int port = 1883;
  std::string bind = "0.0.0.0";
  bool verbose = false;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--port" && i + 1 < argc) {
      port = std::atoi(argv[++i]);
    } else if (arg == "--bind" && i + 1 < argc) {
      bind = argv[++i];
    } else if (arg == "--verbose" || arg == "-v") {
      verbose = true;
    } else {
      usage();
      return arg == "--help" || arg == "-h" ? 0 : 1;
    }
  }
  if (port <= 0 || port > 65535) {
    std::fprintf(stderr, "bad port %d\n", port);
    return 1;
  }
  kimia::net::TcpListener listener;
  std::string error;
  if (!listener.listen(bind, static_cast<kimia::u16>(port), error)) {
    std::fprintf(stderr, "%s\n", error.c_str());
    return 1;
  }
  std::signal(SIGINT, onSignal);
  std::signal(SIGTERM, onSignal);
  std::printf("kimia_broker %s listening on %s:%u\n", kimia::kEngineVersion, bind.c_str(),
              static_cast<unsigned>(listener.port()));
  std::fflush(stdout);

  kimia::net::MqttBroker broker;
  if (verbose) {
    broker.setTrace([](const std::string& clientId, const kimia::net::Message& message) {
      std::printf("%-20s %s  (%zu bytes%s%s) %s\n", clientId.c_str(), message.topic.c_str(),
                  message.payload.size(), message.retain ? ", retain" : "", message.qos > 0U ? ", qos1" : "",
                  printable(message.payload).c_str());
      std::fflush(stdout);
    });
  }
  const auto start = std::chrono::steady_clock::now();
  kimia::usize lastCount = 0;
  while (!gStop) {
    const kimia::f64 now =
        std::chrono::duration<kimia::f64>(std::chrono::steady_clock::now() - start).count();
    while (std::unique_ptr<kimia::net::TcpStream> accepted = listener.accept()) {
      if (verbose) std::printf("+ connection from %s\n", accepted->peerName().c_str());
      broker.attach(std::move(accepted), now);
    }
    broker.poll(now);
    if (broker.connectionCount() != lastCount) {
      lastCount = broker.connectionCount();
      std::printf("clients: %zu\n", lastCount);
      std::fflush(stdout);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  std::printf("\nbye\n");
  return 0;
}
