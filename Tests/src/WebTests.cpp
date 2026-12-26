#include <kimia/WebViewer.h>
#include <kimia_test.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace {

using kimia::u8;
using kimia::u16;
using kimia::usize;

struct HttpResponse {
  int status = 0;
  std::map<std::string, std::string> headers;
  std::string body;
};

// Minimal raw-socket HTTP client (no browser involved, per the engine spec).
// `headers` is the raw header block to send instead of the usual Host line
// (each line CRLF-terminated), so a test can speak as a browser would.
HttpResponse requestWithHeaders(u16 port, const std::string& method, const std::string& target,
                                const std::string& headers) {
  HttpResponse response;
  const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) return response;
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_port = htons(port);
  ::inet_pton(AF_INET, "127.0.0.1", &address.sin_addr);
  if (::connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) {
    ::close(fd);
    return response;
  }
  const std::string requestText =
      method + " " + target + " HTTP/1.1\r\n" + headers + "Connection: close\r\n\r\n";
  usize sent = 0;
  while (sent < requestText.size()) {
    const ssize_t n = ::send(fd, requestText.data() + sent, requestText.size() - sent, 0);
    if (n <= 0) {
      ::close(fd);
      return response;
    }
    sent += static_cast<usize>(n);
  }
  std::string raw;
  char buffer[4096];
  for (;;) {
    const ssize_t n = ::recv(fd, buffer, sizeof(buffer), 0);
    if (n <= 0) break;
    raw.append(buffer, static_cast<usize>(n));
  }
  ::close(fd);

  const usize headerEnd = raw.find("\r\n\r\n");
  if (headerEnd == std::string::npos) return response;
  const usize firstLineEnd = raw.find("\r\n");
  if (firstLineEnd == std::string::npos) return response;
  response.status = std::atoi(raw.substr(9, 3).c_str());
  usize lineStart = firstLineEnd + 2U;
  while (lineStart < headerEnd) {
    const usize lineEnd = raw.find("\r\n", lineStart);
    // The final header line ends exactly where the blank line starts, so
    // lineEnd == headerEnd is a normal line, not a reason to stop; the old
    // comparison silently dropped whichever header came last.
    if (lineEnd == std::string::npos || lineEnd > headerEnd) break;
    const std::string line = raw.substr(lineStart, lineEnd - lineStart);
    const usize colon = line.find(':');
    if (colon != std::string::npos) {
      std::string name = line.substr(0, colon);
      for (char& c : name) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
      }
      response.headers[name] = line.substr(colon + 2U);
    }
    lineStart = lineEnd + 2U;
  }
  response.body = raw.substr(headerEnd + 4U);
  return response;
}

HttpResponse request(u16 port, const std::string& method, const std::string& target) {
  return requestWithHeaders(port, method, target, "Host: 127.0.0.1\r\n");
}

// Same as request(), plus a Range header — exactly what a browser sends
// when it streams a video.
HttpResponse rangeRequest(u16 port, const std::string& target, const std::string& range) {
  return requestWithHeaders(port, "GET", target, "Host: 127.0.0.1\r\nRange: " + range + "\r\n");
}

std::string makeTestPage() {
  return std::string("<html><head><title>KIMIA WEB TEST</title></head><body>page</body></html>");
}

}  // namespace

KIMIA_TEST(web_get_root_returns_html_page) {
  kimia::web::Server server;
  KIMIA_REQUIRE(server.start(0, makeTestPage()));
  KIMIA_REQUIRE(server.port() > 0);
  KIMIA_REQUIRE(server.running());
  const HttpResponse response = request(server.port(), "GET", "/");
  KIMIA_REQUIRE(response.status == 200);
  KIMIA_REQUIRE(response.headers.find("content-type") != response.headers.end());
  KIMIA_REQUIRE(response.headers.at("content-type").find("text/html") != std::string::npos);
  KIMIA_REQUIRE(response.body.find("KIMIA WEB TEST") != std::string::npos);
  server.stop();
}

KIMIA_TEST(web_frame_jpg_503_before_first_publish) {
  kimia::web::Server server;
  KIMIA_REQUIRE(server.start(0, makeTestPage()));
  const HttpResponse before = request(server.port(), "GET", "/frame.jpg");
  KIMIA_REQUIRE(before.status == 503);
  server.stop();
}

KIMIA_TEST(web_frame_jpg_200_after_publish_with_exact_bytes) {
  kimia::web::Server server;
  KIMIA_REQUIRE(server.start(0, makeTestPage()));
  std::vector<u8> jpg = {0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x10, 0x4A, 0x46, 0x49, 0x46, 1, 2, 3, 4};
  server.publishFrame(jpg, "frame 1");
  const HttpResponse response = request(server.port(), "GET", "/frame.jpg");
  KIMIA_REQUIRE(response.status == 200);
  KIMIA_REQUIRE(response.headers.at("content-type").find("image/jpeg") != std::string::npos);
  KIMIA_REQUIRE(response.body.size() == jpg.size());
  KIMIA_REQUIRE(std::memcmp(response.body.data(), jpg.data(), jpg.size()) == 0);
  server.stop();
}

KIMIA_TEST(web_stats_returns_last_stats_line) {
  kimia::web::Server server;
  KIMIA_REQUIRE(server.start(0, makeTestPage()));
  server.publishFrame({1, 2, 3}, "KIMIA GOLF | EDIT | stroke 2");
  const HttpResponse response = request(server.port(), "GET", "/stats");
  KIMIA_REQUIRE(response.status == 200);
  KIMIA_REQUIRE(response.body.find("KIMIA GOLF | EDIT | stroke 2") != std::string::npos);
  server.stop();
}

KIMIA_TEST(web_held_keys_drain_as_level) {
  kimia::web::Server server;
  KIMIA_REQUIRE(server.start(0, makeTestPage()));
  KIMIA_REQUIRE(request(server.port(), "POST", "/input?key=a&down=1").status == 200);
  kimia::web::DrainedInput first = server.drain();
  KIMIA_REQUIRE(first.held.at("a") == true);
  kimia::web::DrainedInput second = server.drain();  // level: still held
  KIMIA_REQUIRE(second.held.at("a") == true);
  KIMIA_REQUIRE(request(server.port(), "POST", "/input?key=a&down=0").status == 200);
  kimia::web::DrainedInput third = server.drain();
  KIMIA_REQUIRE(third.held.at("a") == false);
  server.stop();
}

KIMIA_TEST(web_taps_drain_as_edges_once) {
  kimia::web::Server server;
  KIMIA_REQUIRE(server.start(0, makeTestPage()));
  KIMIA_REQUIRE(request(server.port(), "POST", "/input?tap=return&down=1").status == 200);
  kimia::web::DrainedInput first = server.drain();
  KIMIA_REQUIRE(first.taps.size() == 1U);
  KIMIA_REQUIRE(first.taps[0] == "return");
  kimia::web::DrainedInput second = server.drain();  // edge: cleared
  KIMIA_REQUIRE(second.taps.empty());
  server.stop();
}

KIMIA_TEST(web_look_and_zoom_accumulate_as_edges) {
  kimia::web::Server server;
  KIMIA_REQUIRE(server.start(0, makeTestPage()));
  KIMIA_REQUIRE(request(server.port(), "POST", "/input?lookX=1.5&lookY=-2.25").status == 200);
  KIMIA_REQUIRE(request(server.port(), "POST", "/input?zoom=0.5").status == 200);
  kimia::web::DrainedInput first = server.drain();
  KIMIA_REQUIRE(first.lookX == 1.5);
  KIMIA_REQUIRE(first.lookY == -2.25);
  KIMIA_REQUIRE(first.zoom == 0.5);
  kimia::web::DrainedInput second = server.drain();  // edges: cleared
  KIMIA_REQUIRE(second.lookX == 0.0 && second.lookY == 0.0 && second.zoom == 0.0);
  // "nan" and "inf" are not look deltas. They used to ride the += into the
  // camera (and a NaN yaw never comes back); now they are ignored like any
  // other token that is not a number, and the real delta beside them lands.
  KIMIA_REQUIRE(request(server.port(), "POST", "/input?lookX=nan&lookY=inf&zoom=-inf").status == 200);
  KIMIA_REQUIRE(request(server.port(), "POST", "/input?lookX=0.25").status == 200);
  kimia::web::DrainedInput third = server.drain();
  KIMIA_REQUIRE(third.lookX == 0.25 && third.lookY == 0.0 && third.zoom == 0.0);
  server.stop();
}

KIMIA_TEST(web_sound_cues_are_sequenced_and_served_as_wav) {
  kimia::web::Server server;
  KIMIA_REQUIRE(server.start(0, makeTestPage()));
  // Nothing registered: sequence 0, no name, unknown sfx is 404.
  KIMIA_REQUIRE(server.soundSequence() == 0U);
  HttpResponse sound = request(server.port(), "GET", "/sound");
  KIMIA_REQUIRE(sound.status == 200);
  KIMIA_REQUIRE(sound.body == "0 ");
  KIMIA_REQUIRE(request(server.port(), "GET", "/sfx/holed").status == 404);
  // Cueing an unregistered name is ignored (no sequence bump).
  server.playSound("holed");
  KIMIA_REQUIRE(server.soundSequence() == 0U);
  // Register two cues; the bytes come back exactly with audio/wav.
  const std::vector<u8> holed = {'R', 'I', 'F', 'F', 1, 2, 3, 4};
  const std::vector<u8> shot = {'R', 'I', 'F', 'F', 9, 9};
  server.registerSound("holed", holed);
  server.registerSound("shot", shot);
  const HttpResponse wav = request(server.port(), "GET", "/sfx/holed");
  KIMIA_REQUIRE(wav.status == 200);
  KIMIA_REQUIRE(wav.headers.at("content-type").find("audio/wav") != std::string::npos);
  KIMIA_REQUIRE(wav.body.size() == holed.size());
  KIMIA_REQUIRE(std::memcmp(wav.body.data(), holed.data(), holed.size()) == 0);
  // Each cue bumps the sequence and names the latest sound.
  server.playSound("shot");
  KIMIA_REQUIRE(server.soundSequence() == 1U);
  KIMIA_REQUIRE(request(server.port(), "GET", "/sound").body == "1 shot");
  server.playSound("shot");
  server.playSound("holed");
  KIMIA_REQUIRE(server.soundSequence() == 3U);
  KIMIA_REQUIRE(request(server.port(), "GET", "/sound").body == "3 holed");
  // Re-registering replaces the bytes.
  server.registerSound("shot", {7});
  KIMIA_REQUIRE(request(server.port(), "GET", "/sfx/shot").body == std::string(1, '\x07'));
  server.stop();
}

KIMIA_TEST(web_unknown_route_is_404) {
  kimia::web::Server server;
  KIMIA_REQUIRE(server.start(0, makeTestPage()));
  KIMIA_REQUIRE(request(server.port(), "GET", "/nope").status == 404);
  server.stop();
}

KIMIA_TEST(web_server_errors_share_the_studio_json_shape) {
  // The studio answers every refused /api call with {"ok":false,"error":..};
  // the server's own refusals (no API handler, upload with the wrong verb)
  // used to say {"error":..} — a page had to check two shapes. One shape.
  kimia::web::Server server;
  KIMIA_REQUIRE(server.start(0, makeTestPage()));
  const HttpResponse noApi = request(server.port(), "GET", "/api/anything");
  KIMIA_REQUIRE(noApi.status == 404);
  KIMIA_REQUIRE(noApi.body == "{\"ok\":false,\"error\":\"no api\"}");
  const HttpResponse wrongVerb = request(server.port(), "GET", "/api/asset/upload");
  KIMIA_REQUIRE(wrongVerb.status == 405);
  KIMIA_REQUIRE(wrongVerb.body == "{\"ok\":false,\"error\":\"upload with POST\"}");
  KIMIA_REQUIRE(request(server.port(), "GET", "/api/architecture/import-world").status == 405);
  server.stop();
}

KIMIA_TEST(web_token_bootstrap_never_shifts_or_truncates_the_body) {
  // The ?token= bootstrap is the one request that carries the secret in the
  // URL; its answer moves the secret into an HttpOnly cookie by inserting a
  // header line. Inserting that line WITH its own trailing CRLF put three
  // CRLFs in a row into the response, and a client splits headers at the
  // FIRST blank line: two stray bytes joined the body and the body's last two
  // bytes fell past Content-Length. The shipped page survived because only
  // its very first request used ?token=; a probe using it everywhere read
  // truncated JSON. This test is that probe.
  kimia::web::Server server;
  kimia::web::ServerOptions options;
  options.authToken = "sekret";
  KIMIA_REQUIRE(server.start(0, makeTestPage(), options));
  server.setApiHandler([](const std::string& path, const std::map<std::string, std::string>&) {
    return std::string("{\"path\":\"") + path + "\",\"ok\":true,\"n\":1234567890}";
  });

  const HttpResponse bootstrap = request(server.port(), "GET", "/api/thing?token=sekret");
  KIMIA_REQUIRE(bootstrap.status == 200);
  KIMIA_REQUIRE(bootstrap.headers.count("set-cookie") == 1U);
  // Byte-exact: no stray CRLF in front, nothing cut off the end. A shifted
  // body fails this, and so does a Content-Length-truncated one.
  KIMIA_REQUIRE(bootstrap.body == "{\"path\":\"/api/thing\",\"ok\":true,\"n\":1234567890}");

  // The bootstrap is the only mercy: a wrong token is still refused.
  KIMIA_REQUIRE(request(server.port(), "GET", "/api/thing?token=wrong").status == 401);
  // So is a token that merely starts the same, is the real one plus a byte,
  // or is the real one minus a byte: the constant-time compare still
  // answers by the whole string.
  KIMIA_REQUIRE(request(server.port(), "GET", "/api/thing?token=sekre").status == 401);
  KIMIA_REQUIRE(request(server.port(), "GET", "/api/thing?token=sekret1").status == 401);
  KIMIA_REQUIRE(request(server.port(), "GET", "/api/thing?token=").status == 401);
  KIMIA_REQUIRE(requestWithHeaders(server.port(), "GET", "/api/thing",
                                   "Host: 127.0.0.1\r\nAuthorization: Bearer sekret\r\n")
                    .status == 200);
  KIMIA_REQUIRE(requestWithHeaders(server.port(), "GET", "/api/thing",
                                   "Host: 127.0.0.1\r\nAuthorization: Bearer sekreT\r\n")
                    .status == 401);
  KIMIA_REQUIRE(requestWithHeaders(server.port(), "GET", "/api/thing",
                                   "Host: 127.0.0.1\r\nCookie: a=b; kimia_token=sekret\r\n")
                    .status == 200);
  KIMIA_REQUIRE(requestWithHeaders(server.port(), "GET", "/api/thing",
                                   "Host: 127.0.0.1\r\nCookie: kimia_token=sekre\r\n")
                    .status == 401);
  server.stop();
}

KIMIA_TEST(web_no_auth_opt_in_serves_a_public_bind_and_host) {
  // A preview proxy (the Arena/E2B gateway) reaches the game on a public
  // host name, and there is no token to type into that page: the proxy in
  // front owns authentication. The engine still refuses that shape by
  // default — a LAN bind with no token never starts, and a loopback bind
  // with no token refuses a public Host. KIMIA_WEB_NO_AUTH=1 is the
  // explicit opt-in that lifts both, for that deployment only.
  ::unsetenv("KIMIA_WEB_NO_AUTH");
  {
    kimia::web::Server refused;
    kimia::web::ServerOptions options;
    options.bindAddress = "0.0.0.0";
    KIMIA_REQUIRE(!refused.start(0, makeTestPage(), options));
  }
  ::setenv("KIMIA_WEB_NO_AUTH", "1", 1);
  {
    kimia::web::Server server;
    kimia::web::ServerOptions options;
    options.bindAddress = "0.0.0.0";
    KIMIA_REQUIRE(server.start(0, makeTestPage(), options));
    // The gateway's public host name is served like any local page now.
    KIMIA_REQUIRE(requestWithHeaders(server.port(), "GET", "/",
                                     "Host: 8128-test.e2b.app\r\n").status == 200);
    KIMIA_REQUIRE(requestWithHeaders(server.port(), "GET", "/menu",
                                     "Host: 8128-test.e2b.app\r\n").status == 200);
    server.stop();
  }
  ::unsetenv("KIMIA_WEB_NO_AUTH");
}

KIMIA_TEST(web_another_pages_request_cannot_drive_the_api) {
  // The API mutates on GET and the browser attaches the auth cookie to any
  // request for this origin, so a page from ANYWHERE could have driven the
  // editor — "<img src=http://127.0.0.1:8080/api/object/delete?name=X>" —
  // through the user's own browser. A browser labels such requests: the
  // Sec-Fetch-Site header says where the page came from, and a fetch or a
  // POST carries the page's Origin. Routes that change state refuse both;
  // the engine's own pages are same-origin and never notice.
  kimia::web::Server server;
  KIMIA_REQUIRE(server.start(0, makeTestPage()));
  int apiCalls = 0;
  server.setApiHandler([&apiCalls](const std::string&, const std::map<std::string, std::string>&) {
    ++apiCalls;
    return std::string("{\"ok\":true}");
  });
  server.setUploadHandler([](const std::string&, const std::map<std::string, std::string>&,
                             const std::string&) { return std::string("{\"ok\":true}"); });
  const u16 port = server.port();
  const std::string host = "Host: 127.0.0.1:" + std::to_string(port) + "\r\n";

  // What the Workbench itself sends: a same-origin fetch, and a navigation.
  KIMIA_REQUIRE(
      requestWithHeaders(port, "GET", "/api/rack", host + "Sec-Fetch-Site: same-origin\r\n").status == 200);
  KIMIA_REQUIRE(requestWithHeaders(port, "GET", "/api/rack", host + "Sec-Fetch-Site: none\r\n").status ==
                200);
  KIMIA_REQUIRE(requestWithHeaders(port, "GET", "/api/rack", host).status == 200);  // curl, no labels at all
  KIMIA_REQUIRE(requestWithHeaders(port, "POST", "/api/asset/upload?name=a.obj",
                                   host + "Origin: http://127.0.0.1:" + std::to_string(port) +
                                       "\r\nSec-Fetch-Site: same-origin\r\nContent-Length: 0\r\n")
                    .status == 200);
  KIMIA_REQUIRE(requestWithHeaders(port, "POST", "/input?tap=space",
                                   host + "Origin: http://127.0.0.1:" + std::to_string(port) + "\r\n")
                    .status == 200);
  KIMIA_REQUIRE(apiCalls == 3);
  KIMIA_REQUIRE(server.drain().taps.size() == 1U);  // the same-origin tap landed

  // What another page's request looks like: refused before the handler.
  const HttpResponse crossSite =
      requestWithHeaders(port, "GET", "/api/object/delete?name=X", host + "Sec-Fetch-Site: cross-site\r\n");
  KIMIA_REQUIRE(crossSite.status == 403);
  KIMIA_REQUIRE(crossSite.body.find("cross-site") != std::string::npos);
  KIMIA_REQUIRE(
      requestWithHeaders(port, "GET", "/api/object/delete?name=X", host + "Sec-Fetch-Site: same-site\r\n")
          .status == 403);  // another port on this machine is another page too
  KIMIA_REQUIRE(
      requestWithHeaders(port, "GET", "/api/object/delete?name=X", host + "Origin: http://evil.example\r\n")
          .status == 403);
  KIMIA_REQUIRE(
      requestWithHeaders(port, "GET", "/api/object/delete?name=X", host + "Origin: null\r\n").status == 403);
  KIMIA_REQUIRE(
      requestWithHeaders(port, "POST", "/input?tap=space", host + "Origin: http://evil.example\r\n").status ==
      403);
  KIMIA_REQUIRE(requestWithHeaders(port, "POST", "/api/asset/upload?name=a.obj",
                                   host + "Origin: http://evil.example\r\nContent-Length: 0\r\n")
                    .status == 403);
  KIMIA_REQUIRE(requestWithHeaders(port, "POST", "/api/architecture/import-world",
                                   host + "Origin: http://evil.example\r\nContent-Length: 0\r\n").status == 403);
  KIMIA_REQUIRE(apiCalls == 3);                // none of those reached the handler
  KIMIA_REQUIRE(server.drain().taps.empty());  // and the foreign tap did not land

  // Read-only routes are not state, and a cross-site page cannot read their
  // answers anyway: they stay reachable (the frame is embedded as an image).
  KIMIA_REQUIRE(requestWithHeaders(port, "GET", "/stats", host + "Sec-Fetch-Site: cross-site\r\n").status ==
                200);
  KIMIA_REQUIRE(requestWithHeaders(port, "GET", "/", host + "Sec-Fetch-Site: cross-site\r\n").status == 200);
  server.stop();
}

KIMIA_TEST(web_a_loopback_server_without_a_token_refuses_a_foreign_host_name) {
  // Loopback trust means "whoever reaches 127.0.0.1 is local". DNS rebinding
  // breaks that: a public name is pointed at 127.0.0.1 after the attacker's
  // page has loaded, and the page then calls "its own" origin, which is this
  // server. The one trace is the Host header, so a loopback server without a
  // token answers only to loopback names. With a token the token decides.
  kimia::web::Server server;
  KIMIA_REQUIRE(server.start(0, makeTestPage()));
  const std::string port = std::to_string(server.port());
  const std::vector<std::string> local = {"127.0.0.1",         "127.0.0.1:" + port, "localhost",
                                          "LocalHost:" + port, "[::1]:" + port,     "127.0.0.2"};
  for (const std::string& host : local) {
    KIMIA_REQUIRE(requestWithHeaders(server.port(), "GET", "/stats", "Host: " + host + "\r\n").status == 200);
  }
  KIMIA_REQUIRE(requestWithHeaders(server.port(), "GET", "/stats", "").status == 200);  // HTTP/1.0: no Host
  const std::vector<std::string> foreign = {"evil.example", "evil.example:" + port, "127.0.0.1.evil.example",
                                            "192.168.1.9:" + port, "localhost.evil.example"};
  for (const std::string& host : foreign) {
    const HttpResponse refused = requestWithHeaders(server.port(), "GET", "/stats", "Host: " + host + "\r\n");
    KIMIA_REQUIRE(refused.status == 403);
  }
  server.stop();

  kimia::web::ServerOptions options;
  options.authToken = "sekret";
  KIMIA_REQUIRE(server.start(0, makeTestPage(), options));
  KIMIA_REQUIRE(
      requestWithHeaders(server.port(), "GET", "/stats?token=sekret", "Host: evil.example\r\n").status ==
      200);
  server.stop();
}

KIMIA_TEST(web_server_caps_the_connections_it_serves_at_once) {
  // One thread per connection with no ceiling is an invitation: whoever can
  // reach the port can make the process spawn threads until it dies. Over
  // the ceiling a connection is told 503 on the accept thread and closed.
  //
  // The 64 slots are filled with requests whose API handler BLOCKS until the
  // test lets go, so the test decides exactly how long they are held and the
  // check does not race the server's own receive timeout.
  kimia::web::Server server;
  KIMIA_REQUIRE(server.start(0, makeTestPage()));
  std::mutex gate;
  std::condition_variable opened;
  bool released = false;
  std::atomic<int> waiting{0};
  server.setApiHandler([&](const std::string&, const std::map<std::string, std::string>&) {
    std::unique_lock<std::mutex> lock(gate);
    ++waiting;
    opened.wait(lock, [&] { return released; });
    return std::string("{\"ok\":true}");
  });
  std::vector<int> held;
  for (int i = 0; i < 64; ++i) {
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    KIMIA_REQUIRE(fd >= 0);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(server.port());
    ::inet_pton(AF_INET, "127.0.0.1", &address.sin_addr);
    KIMIA_REQUIRE(::connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0);
    const char* full = "GET /api/slow HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n";
    KIMIA_REQUIRE(::send(fd, full, std::strlen(full), 0) > 0);
    held.push_back(fd);
  }
  // All 64 are inside the handler: every slot is taken, for as long as we say.
  for (int attempt = 0; attempt < 1000 && waiting.load() < 64; ++attempt) ::usleep(10000);
  KIMIA_REQUIRE(waiting.load() == 64);

  const HttpResponse refused = request(server.port(), "GET", "/stats");
  KIMIA_REQUIRE(refused.status == 503);
  KIMIA_REQUIRE(refused.body.find("too many connections") != std::string::npos);

  // Let them go: the slots come back and the server serves again.
  {
    std::lock_guard<std::mutex> lock(gate);
    released = true;
  }
  opened.notify_all();
  for (const int fd : held) ::close(fd);
  bool recovered = false;
  for (int attempt = 0; attempt < 1000 && !recovered; ++attempt) {
    recovered = request(server.port(), "GET", "/stats").status == 200;
    if (!recovered) ::usleep(10000);
  }
  KIMIA_REQUIRE(recovered);
  server.stop();
}

KIMIA_TEST(web_make_page_contains_title_buttons_and_keymap) {
  const std::vector<kimia::web::PadButton> buttons = {{"Shoot", "space", true}, {"Place", "return", false}};
  const std::string page =
      kimia::web::makePageHtml("KIMIA Golf", buttons, "var keymap = {'a':'h:a'};", "hint text");
  KIMIA_REQUIRE(page.find("KIMIA Golf") != std::string::npos);
  KIMIA_REQUIRE(page.find("Shoot") != std::string::npos);
  KIMIA_REQUIRE(page.find("Place") != std::string::npos);
  KIMIA_REQUIRE(page.find("keymap") != std::string::npos);
  KIMIA_REQUIRE(page.find("hint text") != std::string::npos);
  KIMIA_REQUIRE(page.find("/frame.jpg") != std::string::npos);
  KIMIA_REQUIRE(page.find("/stats") != std::string::npos);
  // The sound poller and the gesture unlock are part of every page.
  KIMIA_REQUIRE(page.find("/sound") != std::string::npos);
  KIMIA_REQUIRE(page.find("'/sfx/'") != std::string::npos);
  KIMIA_REQUIRE(page.find("pointerdown") != std::string::npos);
}

KIMIA_TEST(web_menu_default_empty) {
  kimia::web::Server server;
  KIMIA_REQUIRE(server.start(0, makeTestPage()));
  const HttpResponse response = request(server.port(), "GET", "/menu");
  KIMIA_REQUIRE(response.status == 200);
  const auto contentType = response.headers.find("content-type");
  KIMIA_REQUIRE(contentType != response.headers.end());
  KIMIA_REQUIRE(contentType->second.find("application/json") != std::string::npos);
  KIMIA_REQUIRE(response.body.find("\"title\":\"\"") != std::string::npos);
  KIMIA_REQUIRE(response.body.find("\"holds\":[]") != std::string::npos);
  KIMIA_REQUIRE(response.body.find("\"taps\":[]") != std::string::npos);
  server.stop();
}

KIMIA_TEST(web_menu_kind_and_game_fields_round_trip) {
  kimia::web::Server server;
  KIMIA_REQUIRE(server.start(0, makeTestPage()));
  kimia::web::Menu menu;
  menu.title = "x";
  menu.kind = "title";
  menu.game = "\xD9\x84\xDB\x8C\xDA\xAF \xD8\xAE\xDB\x8C\xD8\xA7\xD8\xA8\xD8\xA7\xD9\x86\xDB\x8C";  // «لیگ خیابانی»
  server.setMenu(menu);
  const HttpResponse response = request(server.port(), "GET", "/menu");
  KIMIA_REQUIRE(response.status == 200);
  KIMIA_REQUIRE(response.body.find("\"kind\":\"title\"") != std::string::npos);
  KIMIA_REQUIRE(response.body.find("\xD9\x84\xDB\x8C\xDA\xAF") != std::string::npos);  // UTF-8 game name verbatim
  // The old fields keep their shape: kind/game come after taps, never inside.
  KIMIA_REQUIRE(response.body.find("\"holds\":[]") != std::string::npos);
  server.setMenu(kimia::web::Menu{});
  const HttpResponse cleared = request(server.port(), "GET", "/menu");
  KIMIA_REQUIRE(cleared.body.find("\"kind\":\"\"") != std::string::npos);
  server.stop();
}

KIMIA_TEST(web_emblem_routes_serve_svg_or_404) {
  kimia::web::Server server;
  KIMIA_REQUIRE(server.start(0, makeTestPage()));
  KIMIA_REQUIRE(request(server.port(), "GET", "/emblem/kimia.svg").status == 404);
  KIMIA_REQUIRE(request(server.port(), "GET", "/emblem/studio.svg").status == 404);
  const std::string svg = "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 8 8\"></svg>";
  server.setEmblems(svg, svg);
  const HttpResponse kimia = request(server.port(), "GET", "/emblem/kimia.svg");
  KIMIA_REQUIRE(kimia.status == 200);
  KIMIA_REQUIRE(kimia.headers.find("content-type")->second.find("image/svg+xml") != std::string::npos);
  KIMIA_REQUIRE(kimia.body == svg);
  KIMIA_REQUIRE(request(server.port(), "GET", "/emblem/studio.svg").status == 200);
  server.stop();
}

KIMIA_TEST(web_street_menu_page_is_rtl_persian_with_both_marks) {
  // The published game's page: Persian RTL, the street menu's furniture,
  // and the two SVG emblem slots. The plain page must NOT change shape.
  const std::string page = kimia::web::makePageHtml(
      "\xD9\x84\xDB\x8C\xDA\xAF \xD8\xAE\xDB\x8C\xD8\xA7\xD8\xA8\xD8\xA7\xD9\x86\xDB\x8C", {}, "", "", false, true,
      true);
  KIMIA_REQUIRE(page.find("dir=\"rtl\"") != std::string::npos);
  KIMIA_REQUIRE(page.find("lang=\"fa\"") != std::string::npos);
  KIMIA_REQUIRE(page.find("id=\"streetui\"") != std::string::npos);
  KIMIA_REQUIRE(page.find("/emblem/kimia.svg") != std::string::npos);
  KIMIA_REQUIRE(page.find("/emblem/studio.svg") != std::string::npos);
  KIMIA_REQUIRE(page.find("V2ZAS STUDIO") != std::string::npos);
  KIMIA_REQUIRE(page.find("/ui-font-bold.ttf") != std::string::npos);
  // The pad machinery every test depends on is still in the page, and the
  // street dresser is a separate poller after it.
  KIMIA_REQUIRE(page.find("id=\"pad\"") != std::string::npos);
  KIMIA_REQUIRE(page.find("setInterval(showMenu,300)") != std::string::npos);
  KIMIA_REQUIRE(page.find("sm-play") != std::string::npos);
  // The plain page (the editor, the examples) keeps lang=en and no street ui.
  const std::string plain = kimia::web::makePageHtml("KIMIA World", {}, "", "");
  KIMIA_REQUIRE(plain.find("lang=\"en\"") != std::string::npos);
  KIMIA_REQUIRE(plain.find("streetui") == std::string::npos);
  KIMIA_REQUIRE(plain.find("dir=\"rtl\"") == std::string::npos);
}

KIMIA_TEST(web_menu_roundtrip_with_persian_labels) {
  kimia::web::Server server;
  KIMIA_REQUIRE(server.start(0, makeTestPage()));
  kimia::web::Menu menu;
  menu.title =
      "\xD8\xAA\xD9\x88\xD9\xBE\x3A \xD8\xAF\xD9\x82\xDB\x8C\xD9\x82 "  // "توپ: دقیق "
      "\xD8\xA8\xD8\xA7\xD8\xB4\xD9\x87 \xDB\x8C\xD8\xA7 "
      "\xD9\x81\xD8\xA7\xD9\x86\xD8\xAA\xD8\xB2\xDB\x8C\x3F";                         // "باشه یا فانتزی؟"
  menu.taps.push_back({"\xD8\xAF\xD9\x82\xDB\x8C\xD9\x82", "num1"});                  // دقیق
  menu.taps.push_back({"\xD9\x81\xD8\xA7\xD9\x86\xD8\xAA\xD8\xB2\xDB\x8C", "num2"});  // فانتزی
  menu.holds.push_back({"\xD8\xA8\xD8\xA7\xD9\x84\xD8\xA7", "up"});                   // بالا
  server.setMenu(menu);
  const HttpResponse response = request(server.port(), "GET", "/menu");
  KIMIA_REQUIRE(response.status == 200);
  // UTF-8 labels pass through verbatim inside the JSON strings.
  KIMIA_REQUIRE(response.body.find("\xD8\xAF\xD9\x82\xDB\x8C\xD9\x82") != std::string::npos);
  KIMIA_REQUIRE(response.body.find("\xD9\x81\xD8\xA7\xD9\x86\xD8\xAA\xD8\xB2\xDB\x8C") != std::string::npos);
  KIMIA_REQUIRE(response.body.find("\"num1\"") != std::string::npos);
  KIMIA_REQUIRE(response.body.find("\"num2\"") != std::string::npos);
  KIMIA_REQUIRE(response.body.find("\"up\"") != std::string::npos);
  KIMIA_REQUIRE(response.body.find("\"holds\":[") != std::string::npos);
  KIMIA_REQUIRE(response.body.find("\"taps\":[") != std::string::npos);
  // Clearing the menu hides it again.
  server.setMenu(kimia::web::Menu{});
  const HttpResponse cleared = request(server.port(), "GET", "/menu");
  KIMIA_REQUIRE(cleared.body.find("\"title\":\"\"") != std::string::npos);
  server.stop();
}

KIMIA_TEST(web_make_page_includes_menu_machinery) {
  const std::string page = kimia::web::makePageHtml("KIMIA World", {}, "", "");
  KIMIA_REQUIRE(page.find("id=\"menutitle\"") != std::string::npos);
  KIMIA_REQUIRE(page.find("id=\"pad\"") != std::string::npos);
  KIMIA_REQUIRE(page.find("id=\"staticpad\"") != std::string::npos);
  KIMIA_REQUIRE(page.find("/menu") != std::string::npos);
  KIMIA_REQUIRE(page.find("showMenu") != std::string::npos);
  KIMIA_REQUIRE(page.find("bindPad") != std::string::npos);
}

KIMIA_TEST(web_restart_and_ephemeral_port) {
  kimia::web::Server server;
  KIMIA_REQUIRE(server.start(0, makeTestPage()));
  const u16 firstPort = server.port();
  KIMIA_REQUIRE(firstPort > 0);
  KIMIA_REQUIRE(request(firstPort, "GET", "/").status == 200);
  server.stop();
  KIMIA_REQUIRE(!server.running());
  // stop() is idempotent: the listener is shut down and closed once, and the
  // accept thread is joined once. The released port is reported as 0.
  server.stop();
  KIMIA_REQUIRE(!server.running());
  KIMIA_REQUIRE(server.port() == 0);
  // Starting again on the same object comes up listening AND serving on a
  // fresh descriptor. This is the behaviour the ThreadSanitizer finding was
  // about: the descriptor is closed only after the listener thread has been
  // joined, so the number cannot be reused under it.
  KIMIA_REQUIRE(server.start(0, makeTestPage()));
  KIMIA_REQUIRE(server.running());
  KIMIA_REQUIRE(request(server.port(), "GET", "/").status == 200);
  server.stop();
  KIMIA_REQUIRE(!server.running());
  KIMIA_REQUIRE(server.port() == 0);
}

// --- Branding: the intro film ---

KIMIA_TEST(web_intro_film_is_served_byte_for_byte_or_404) {
  kimia::web::Server server;
  KIMIA_REQUIRE(server.start(0, makeTestPage()));
  // Nothing set: both branding routes are a clean 404, and the engine says so.
  KIMIA_REQUIRE(!server.hasIntro());
  KIMIA_REQUIRE(request(server.port(), "GET", "/intro.mp4").status == 404);
  KIMIA_REQUIRE(request(server.port(), "GET", "/logo.png").status == 404);

  // A tiny stand-in film and poster: the server must hand back exactly the
  // bytes it was given, with the right content types.
  const std::vector<kimia::u8> film{0x00, 0x00, 0x00, 0x18, 'f', 't', 'y', 'p', 0x00, 0xFF, 0x7F, 0x10};
  const std::vector<kimia::u8> logo{0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A, 0x00};
  server.setIntro(film, logo);
  KIMIA_REQUIRE(server.hasIntro());

  const HttpResponse movie = request(server.port(), "GET", "/intro.mp4");
  KIMIA_REQUIRE(movie.status == 200);
  KIMIA_REQUIRE(movie.body.size() == 12U);
  for (kimia::usize i = 0; i < film.size(); ++i) {
    KIMIA_REQUIRE(static_cast<kimia::u8>(movie.body[i]) == film[i]);
  }
  const HttpResponse poster = request(server.port(), "GET", "/logo.png");
  KIMIA_REQUIRE(poster.status == 200);
  KIMIA_REQUIRE(poster.body.size() == 9U);
  KIMIA_REQUIRE(static_cast<kimia::u8>(poster.body[0]) == 0x89);
  server.stop();
}

KIMIA_TEST(web_page_carries_the_skippable_splash) {
  const std::string page = kimia::web::makePageHtml("KIMIA World", {}, "", "");
  KIMIA_REQUIRE(page.find("id=\"splash\"") != std::string::npos);
  KIMIA_REQUIRE(page.find("id=\"introfilm\"") != std::string::npos);
  KIMIA_REQUIRE(page.find("/intro.mp4") != std::string::npos);
  // Deliberately NO poster image: a still poster is impossible to tell
  // apart from a video that failed to decode, which is exactly how the
  // «it is only a picture» bug looked to the user.
  KIMIA_REQUIRE(page.find("poster=") == std::string::npos);
  // And a watchdog gives up when the film never actually advances.
  KIMIA_REQUIRE(page.find("currentTime") != std::string::npos);
  KIMIA_REQUIRE(page.find("stalls") != std::string::npos);
  // The splash starts hidden and is only revealed when /intro.mp4 answers,
  // so a build with no branding never shows a black box.
  KIMIA_REQUIRE(page.find("#splash{position:fixed;inset:0;background:#000;display:none") !=
                std::string::npos);
  KIMIA_REQUIRE(page.find("'HEAD'") != std::string::npos || page.find("method:'HEAD'") != std::string::npos);
  // It must always be escapable and never replay in the same tab.
  KIMIA_REQUIRE(page.find("id=\"skip\"") != std::string::npos);
  KIMIA_REQUIRE(page.find("kimiaIntroSeen") != std::string::npos);
}

KIMIA_TEST(web_load_intro_from_folder_finds_the_shipped_film) {
  kimia::web::Server server;
  KIMIA_REQUIRE(server.start(0, makeTestPage()));
  // A named folder is authoritative: no film there means no intro, even
  // though a Branding folder exists next to the build.
  KIMIA_REQUIRE(!kimia::web::loadIntroFrom(server, "/tmp/kimia-no-such-branding"));
  KIMIA_REQUIRE(!server.hasIntro());
  // "-" is the explicit opt out (what --no-intro passes).
  KIMIA_REQUIRE(!kimia::web::loadIntroFrom(server, "-"));
  KIMIA_REQUIRE(!server.hasIntro());
  server.stop();
}

KIMIA_TEST(web_intro_film_answers_byte_range_requests) {
  // A phone streams video with Range requests. Without 206 support it gets
  // the sound but a frozen picture, which is exactly the bug this guards.
  kimia::web::Server server;
  KIMIA_REQUIRE(server.start(0, makeTestPage()));
  std::vector<kimia::u8> film(1000U);
  for (kimia::usize i = 0; i < film.size(); ++i) {
    film[i] = static_cast<kimia::u8>(i % 251U);  // a pattern we can verify
  }
  server.setIntro(film, std::vector<kimia::u8>{});

  // A whole-file GET still works and advertises that ranges are welcome.
  const HttpResponse whole = request(server.port(), "GET", "/intro.mp4");
  KIMIA_REQUIRE(whole.status == 200);
  KIMIA_REQUIRE(whole.body.size() == 1000U);
  KIMIA_REQUIRE(whole.headers.count("accept-ranges") == 1U);
  KIMIA_REQUIRE(whole.headers.at("accept-ranges") == "bytes");

  // The opening chunk: 206, the exact bytes, and an honest Content-Range.
  const HttpResponse head = rangeRequest(server.port(), "/intro.mp4", "bytes=0-99");
  KIMIA_REQUIRE(head.status == 206);
  KIMIA_REQUIRE(head.body.size() == 100U);
  KIMIA_REQUIRE(head.headers.at("content-range") == "bytes 0-99/1000");
  for (kimia::usize i = 0; i < 100U; ++i) {
    KIMIA_REQUIRE(static_cast<kimia::u8>(head.body[i]) == film[i]);
  }

  // A chunk from the middle lands on the right offset.
  const HttpResponse middle = rangeRequest(server.port(), "/intro.mp4", "bytes=500-509");
  KIMIA_REQUIRE(middle.status == 206);
  KIMIA_REQUIRE(middle.body.size() == 10U);
  KIMIA_REQUIRE(middle.headers.at("content-range") == "bytes 500-509/1000");
  KIMIA_REQUIRE(static_cast<kimia::u8>(middle.body[0]) == film[500]);
  KIMIA_REQUIRE(static_cast<kimia::u8>(middle.body[9]) == film[509]);

  // Open-ended "from here to the end".
  const HttpResponse tail = rangeRequest(server.port(), "/intro.mp4", "bytes=990-");
  KIMIA_REQUIRE(tail.status == 206);
  KIMIA_REQUIRE(tail.body.size() == 10U);
  KIMIA_REQUIRE(tail.headers.at("content-range") == "bytes 990-999/1000");
  KIMIA_REQUIRE(static_cast<kimia::u8>(tail.body[9]) == film[999]);

  // A range running past the end is clamped, not an error.
  const HttpResponse over = rangeRequest(server.port(), "/intro.mp4", "bytes=995-99999");
  KIMIA_REQUIRE(over.status == 206);
  KIMIA_REQUIRE(over.headers.at("content-range") == "bytes 995-999/1000");
  KIMIA_REQUIRE(over.body.size() == 5U);

  // Nonsense falls back to the whole file rather than failing.
  const HttpResponse junk = rangeRequest(server.port(), "/intro.mp4", "kilograms=3");
  KIMIA_REQUIRE(junk.status == 200);
  KIMIA_REQUIRE(junk.body.size() == 1000U);
  server.stop();
}

KIMIA_TEST(web_shipped_intro_film_is_streamable_from_the_first_byte) {
  // An mp4 whose index (moov) sits at the END cannot start playing until the
  // whole file has arrived — the phone shows a frozen frame with sound. The
  // shipped film must be «faststart»: moov before mdat.
  std::ifstream file("Branding/kimia-intro.mp4", std::ios::binary);
  if (!file) {
    std::printf("SKIP: Branding/kimia-intro.mp4 not next to the test runner\n");
    return;
  }
  const std::vector<char> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  KIMIA_REQUIRE(bytes.size() > 64U);
  // Walk the top-level boxes and record where moov and mdat begin.
  kimia::usize moovAt = 0U;
  kimia::usize mdatAt = 0U;
  kimia::usize offset = 0U;
  while (offset + 8U <= bytes.size()) {
    const auto byteAt = [&bytes](kimia::usize i) {
      return static_cast<kimia::u64>(static_cast<kimia::u8>(bytes[i]));
    };
    kimia::u64 size = (byteAt(offset) << 24) | (byteAt(offset + 1U) << 16) | (byteAt(offset + 2U) << 8) |
                      byteAt(offset + 3U);
    const std::string type(bytes.data() + offset + 4U, 4U);
    if (type == "moov" && moovAt == 0U) moovAt = offset + 1U;  // +1: 0 means «not seen»
    if (type == "mdat" && mdatAt == 0U) mdatAt = offset + 1U;
    if (size == 0U) break;
    offset += static_cast<kimia::usize>(size);
  }
  KIMIA_REQUIRE(moovAt != 0U);
  KIMIA_REQUIRE(mdatAt != 0U);
  // The index must come first, and right near the front of the file.
  KIMIA_REQUIRE(moovAt < mdatAt);
  KIMIA_REQUIRE(moovAt < 100000U);
}

KIMIA_TEST(web_shipped_intro_film_is_decodable_on_a_phone) {
  // The film once played sound with a frozen picture on a real phone: the
  // encode was High profile at 6.8 Mb/s in a 1270x726 frame, which mobile
  // hardware decoders refuse. This pins the safe shape of the shipped file.
  std::ifstream file("Branding/kimia-intro.mp4", std::ios::binary);
  if (!file) {
    std::printf("SKIP: Branding/kimia-intro.mp4 not next to the test runner\n");
    return;
  }
  const std::vector<char> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  KIMIA_REQUIRE(bytes.size() > 1024U);
  const auto byteAt = [&bytes](kimia::usize i) { return static_cast<kimia::u8>(bytes[i]); };

  // Find the avcC box: it carries the H.264 profile the decoder must accept.
  kimia::usize avcc = 0U;
  for (kimia::usize i = 0; i + 12U < bytes.size(); ++i) {
    if (bytes[i] == 'a' && bytes[i + 1U] == 'v' && bytes[i + 2U] == 'c' && bytes[i + 3U] == 'C') {
      avcc = i;
      break;
    }
  }
  KIMIA_REQUIRE(avcc != 0U);
  // avcC layout: [configurationVersion][AVCProfileIndication][compat][level]
  const kimia::u8 profile = byteAt(avcc + 5U);
  const kimia::u8 level = byteAt(avcc + 7U);
  // 66 = Baseline. Anything higher (77 Main, 100 High) is what broke.
  KIMIA_REQUIRE(profile == 66U);
  KIMIA_REQUIRE(level <= 41U);  // level 4.1 or below: every phone handles it

  // The frame size lives in the avc1 SAMPLE ENTRY. Note "avc1" also appears
  // as a compatible-brand string inside ftyp at the very top of the file,
  // so skip anything before the moov box we are really interested in.
  kimia::usize avc1 = 0U;
  for (kimia::usize i = 64U; i + 40U < bytes.size(); ++i) {
    if (bytes[i] == 'a' && bytes[i + 1U] == 'v' && bytes[i + 2U] == 'c' && bytes[i + 3U] == '1') {
      avc1 = i;
      break;
    }
  }
  KIMIA_REQUIRE(avc1 != 0U);
  // Sample entry: 8 reserved, 2 data_ref_idx, 16 pre_defined/reserved, then
  // width and height as u16 — 28 bytes past the type tag.
  const kimia::u32 width = static_cast<kimia::u32>((byteAt(avc1 + 28U) << 8) | byteAt(avc1 + 29U));
  const kimia::u32 height = static_cast<kimia::u32>((byteAt(avc1 + 30U) << 8) | byteAt(avc1 + 31U));
  KIMIA_REQUIRE(width == 1280U);
  KIMIA_REQUIRE(height == 720U);
  // Macroblock-aligned: the odd 1270x726 was part of the original problem.
  KIMIA_REQUIRE(width % 16U == 0U);
  KIMIA_REQUIRE(height % 8U == 0U);

  // And it must stay small enough to stream off a phone in a moment.
  KIMIA_REQUIRE(bytes.size() < 5000000U);
}

// --- The editor has to be REACHABLE ---

KIMIA_TEST(web_game_page_links_to_the_editor) {
  // The editor existed for a whole release with no route to it from the
  // game page: the only way in was to already know the address, which is
  // no use to anybody. The player ran the engine, saw the same old page
  // and reported it as unchanged — quite rightly.
  const std::string page = kimia::web::makePageHtml("KIMIA", {}, "", "");
  KIMIA_REQUIRE(page.find("/bench") != std::string::npos);
  KIMIA_REQUIRE(page.find("Editor") != std::string::npos);
}

KIMIA_TEST(web_music_streams_only_registered_files_and_ranges) {
  const std::string path = kimia::test::tmpPath("music-stream-test.mp3");
  { std::ofstream file(path, std::ios::binary); file << "0123456789"; }
  kimia::web::Server server;
  server.setMusicTracks({{"قهرمان \"خیابان\"", path, "first"}});
  kimia::web::ServerOptions options;
  options.authToken = "secret";
  KIMIA_REQUIRE(server.start(0, makeTestPage(), options));
  KIMIA_REQUIRE(request(server.port(), "GET", "/music/list").status == 401);
  KIMIA_REQUIRE(request(server.port(), "GET", "/music/state").status == 401);
  const std::string auth = "Host: 127.0.0.1\r\nAuthorization: Bearer secret\r\n";
  server.setMusicPhase("second");
  auto state = requestWithHeaders(server.port(), "GET", "/music/state", auth);
  KIMIA_REQUIRE(state.status == 200);
  KIMIA_REQUIRE(state.body == "{\"phase\":\"second\",\"groups\":[\"first\"]}");
  KIMIA_REQUIRE(requestWithHeaders(server.port(), "GET", "/music/controller.js", auth).status == 200);
  auto list = requestWithHeaders(server.port(), "GET", "/music/list", auth);
  KIMIA_REQUIRE(list.status == 200);
  KIMIA_REQUIRE(list.body == "[\"قهرمان \\\"خیابان\\\"\"]");
  auto track = requestWithHeaders(server.port(), "GET", "/music/0", auth);
  KIMIA_REQUIRE(track.status == 200);
  KIMIA_REQUIRE(track.headers.at("content-type") == "audio/mpeg");
  KIMIA_REQUIRE(track.body == "0123456789");
  auto range = requestWithHeaders(server.port(), "GET", "/music/0", auth + "Range: bytes=2-5\r\n");
  KIMIA_REQUIRE(range.status == 206);
  KIMIA_REQUIRE(range.headers.at("content-range") == "bytes 2-5/10");
  KIMIA_REQUIRE(range.body == "2345");
  auto suffix = requestWithHeaders(server.port(), "GET", "/music/0", auth + "Range: bytes=-3\r\n");
  KIMIA_REQUIRE(suffix.status == 206 && suffix.body == "789");
  KIMIA_REQUIRE(requestWithHeaders(server.port(), "GET", "/music/0", auth + "Range: bytes=100-\r\n").status == 416);
  KIMIA_REQUIRE(requestWithHeaders(server.port(), "GET", "/music/0", auth + "Range: bytes=1-2,4-5\r\n").status == 416);
  KIMIA_REQUIRE(requestWithHeaders(server.port(), "GET", "/music/../../secret", auth).status == 404);
  KIMIA_REQUIRE(requestWithHeaders(server.port(), "GET", "/music/1", auth).status == 404);
  server.stop();
}

KIMIA_TEST(web_game_ai_changes_require_same_origin_post) {
  kimia::web::Server server;
  KIMIA_REQUIRE(server.start(0, makeTestPage()));
  int calls = 0;
  server.setApiHandler([&calls](const std::string&, const std::map<std::string, std::string>&) {
    ++calls;
    return std::string("{\"ok\":true}");
  });
  const u16 port = server.port();
  KIMIA_REQUIRE(request(port, "GET", "/api/game/ai/set?mode=neural").status == 405);
  KIMIA_REQUIRE(request(port, "GET", "/api/game/ai/model?model=alternate").status == 405);
  KIMIA_REQUIRE(request(port, "POST", "/api/game/ai").status == 405);
  const std::string host = "Host: 127.0.0.1:" + std::to_string(port) + "\r\n";
  KIMIA_REQUIRE(requestWithHeaders(port, "POST", "/api/game/ai/set?mode=neural",
                                  host + "Sec-Fetch-Site: cross-site\r\n").status == 403);
  KIMIA_REQUIRE(requestWithHeaders(port, "POST", "/api/game/ai/model?model=alternate",
                                  host + "Sec-Fetch-Site: cross-site\r\n").status == 403);
  KIMIA_REQUIRE(calls == 0);
  KIMIA_REQUIRE(request(port, "GET", "/api/game/ai").status == 200);
  KIMIA_REQUIRE(request(port, "POST", "/api/game/ai/set?mode=neural").status == 200);
  KIMIA_REQUIRE(calls == 2);
  const std::string page = kimia::web::makePageHtml("KIMIA World", {}, "", "");
  KIMIA_REQUIRE(page.find("id=\"ai-mode\"") != std::string::npos);
  KIMIA_REQUIRE(page.find("/api/game/ai/set?mode=") != std::string::npos);
  server.stop();
}
