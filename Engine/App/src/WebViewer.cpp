#include <kimia/WebViewer.h>

#include <kimia/TextFormat.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <filesystem>
#include <limits>
#include <mutex>
#include <sstream>
#include <system_error>
#include <thread>

namespace kimia {
namespace embedded {
extern const unsigned char kMusicControllerData[];
extern const std::size_t kMusicControllerSize;
}
namespace web {

namespace {

#ifdef _WIN32
using SocketHandle = SOCKET;
using SocketLength = int;
constexpr SocketHandle kInvalidSocket = INVALID_SOCKET;
#else
using SocketHandle = int;
using SocketLength = socklen_t;
constexpr SocketHandle kInvalidSocket = -1;
#endif

void closeSocket(SocketHandle socket) {
#ifdef _WIN32
  if (socket != kInvalidSocket) ::closesocket(socket);
#else
  if (socket != kInvalidSocket) ::close(socket);
#endif
}

void shutdownSocket(SocketHandle socket) {
#ifdef _WIN32
  if (socket != kInvalidSocket) ::shutdown(socket, SD_BOTH);
#else
  if (socket != kInvalidSocket) ::shutdown(socket, SHUT_RDWR);
#endif
}

bool socketFailed(SocketHandle socket) { return socket == kInvalidSocket; }

#ifdef _WIN32
bool ensureWinsock() {
  WSADATA data{};
  return ::WSAStartup(MAKEWORD(2, 2), &data) == 0;
}
#endif

std::string htmlEscape(const std::string& text) {
  std::string out;
  out.reserve(text.size());
  for (const char c : text) {
    switch (c) {
      case '&': out += "&amp;"; break;
      case '<': out += "&lt;"; break;
      case '>': out += "&gt;"; break;
      case '"': out += "&quot;"; break;
      default: out += c; break;
    }
  }
  return out;
}

int hexValue(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

std::string urlDecode(const std::string& text) {
  std::string out;
  out.reserve(text.size());
  for (usize i = 0; i < text.size(); ++i) {
    const char c = text[i];
    if (c == '+') {
      out += ' ';
    } else if (c == '%' && i + 2U < text.size()) {
      const int hi = hexValue(text[i + 1U]);
      const int lo = hexValue(text[i + 2U]);
      if (hi >= 0 && lo >= 0) {
        out += static_cast<char>((hi << 4) | lo);
        i += 2U;
      } else {
        out += c;
      }
    } else {
      out += c;
    }
  }
  return out;
}

// Number parsing is kimia::parseF64Token from TextFormat.h — one rule, one
// copy: the whole token, a finite value. (This file used to carry an identical
// private copy, so "NaN is not a number" lived twice and could drift. The web
// input path matters here: "lookX=nan" would otherwise ride the += into the
// camera for good.)

// Parses "key=value&key=value..." into a map.
std::map<std::string, std::string> parseQuery(const std::string& query) {
  std::map<std::string, std::string> params;
  usize begin = 0;
  while (begin <= query.size()) {
    const usize amp = query.find('&', begin);
    const std::string pair = query.substr(begin, amp == std::string::npos ? std::string::npos : amp - begin);
    const usize eq = pair.find('=');
    if (eq != std::string::npos) {
      params[urlDecode(pair.substr(0, eq))] = urlDecode(pair.substr(eq + 1U));
    } else if (!pair.empty()) {
      params[urlDecode(pair)] = "";
    }
    if (amp == std::string::npos) break;
    begin = amp + 1U;
  }
  return params;
}

bool sendAll(SocketHandle socket, const std::string& data) {
  usize sent = 0;
  while (sent < data.size()) {
    // Winsock takes an int length; the response is sent in bounded chunks so
    // large branding/video payloads never overflow that parameter.
    const usize chunk = std::min<usize>(data.size() - sent, 1024U * 1024U);
#ifdef _WIN32
    const int n = ::send(socket, data.data() + sent, static_cast<int>(chunk), 0);
#else
#ifdef MSG_NOSIGNAL
    const ssize_t n = ::send(socket, data.data() + sent, chunk, MSG_NOSIGNAL);
#else
    const ssize_t n = ::send(socket, data.data() + sent, chunk, 0);
#endif
#endif
    if (n <= 0) return false;
    sent += static_cast<usize>(n);
  }
  return true;
}

std::string httpResponse(const std::string& status, const std::string& contentType, const std::string& body) {
  std::ostringstream out;
  out << "HTTP/1.1 " << status << "\r\n";
  out << "Content-Type: " << contentType << "\r\n";
  out << "Content-Length: " << body.size() << "\r\n";
  out << "Accept-Ranges: bytes\r\n";
  out << "Cache-Control: no-store\r\n";
  out << "Connection: close\r\n\r\n";
  out << body;
  return out.str();
}

// A partial response to a "Range: bytes=a-b" request. Browsers stream video
// this way: without it a phone gets audio but a frozen picture, because it
// never manages to pull the frames it wants.
std::string httpRangeResponse(const std::string& contentType, const std::string& body, usize first,
                              usize last) {
  std::ostringstream out;
  out << "HTTP/1.1 206 Partial Content\r\n";
  out << "Content-Type: " << contentType << "\r\n";
  out << "Content-Range: bytes " << first << '-' << last << '/' << body.size() << "\r\n";
  out << "Content-Length: " << (last - first + 1U) << "\r\n";
  out << "Accept-Ranges: bytes\r\n";
  out << "Cache-Control: no-store\r\n";
  out << "Connection: close\r\n\r\n";
  out.write(body.data() + static_cast<std::ptrdiff_t>(first),
            static_cast<std::streamsize>(last - first + 1U));
  return out.str();
}

// Uploads cap at 32 MB: big enough for any FBX, small enough that a
// lying Content-Length cannot eat the phone's memory.
constexpr usize kMaxUploadBytes = 32U * 1024U * 1024U;

// Parses the Content-Length out of the raw request headers. False when no
// usable header is there (no body announced) or the number is absurd.
bool parseContentLength(const std::string& request, usize& length) {
  for (const char* name : {"\r\nContent-Length:", "\r\ncontent-length:"}) {
    const usize found = request.find(name);
    if (found == std::string::npos) continue;
    usize at = found + std::strlen(name);
    while (at < request.size() && (request[at] == ' ' || request[at] == '\t')) ++at;
    usize value = 0U;
    bool any = false;
    while (at < request.size() && request[at] >= '0' && request[at] <= '9') {
      if (value > 4194303U) return false;  // absurd before it can overflow
      value = value * 10U + static_cast<usize>(request[at] - '0');
      ++at;
      any = true;
    }
    if (!any) continue;  // malformed: try the next spelling
    length = value;
    return true;
  }
  return false;
}

// Parses "Range: bytes=<first>-<last>" out of the raw request. `last` is
// inclusive and may be absent ("bytes=500-"), which means "to the end".
// Returns false when there is no usable range header.
std::string headerValue(const std::string& request, const std::string& name);

bool parseRangeHeader(const std::string& request, usize size, usize& first, usize& last) {
  if (size == 0U) return false;
  std::string value = headerValue(request, "Range");
  if (value.rfind("bytes=", 0U) != 0U) return false;
  value = value.substr(6U);
  const usize dash = value.find('-');
  if (dash == std::string::npos) return false;
  const std::string firstText = value.substr(0, dash);
  const std::string lastText = value.substr(dash + 1U);
  const auto number = [](const std::string& text, usize& out) {
    if (text.empty()) return false;
    out = 0U;
    for (const char c : text) {
      if (c < '0' || c > '9') return false;
      const usize digit = static_cast<usize>(c - '0');
      if (out > (std::numeric_limits<usize>::max() - digit) / 10U) return false;
      out = out * 10U + digit;
    }
    return true;
  };
  if (firstText.empty()) {
    usize suffix = 0U;
    if (!number(lastText, suffix) || suffix == 0U) return false;
    first = size - std::min(size, suffix);
    last = size - 1U;
    return true;
  }
  if (!number(firstText, first) || first >= size) return false;
  if (lastText.empty()) last = size - 1U;
  else if (!number(lastText, last)) return false;
  last = std::min(last, size - 1U);
  return first <= last;
}

std::string statusLine(int code) {
  switch (code) {
    case 200: return "200 OK";
    case 400: return "400 Bad Request";
    case 401: return "401 Unauthorized";
    case 403: return "403 Forbidden";
    case 404: return "404 Not Found";
    case 405: return "405 Method Not Allowed";
    case 413: return "413 Content Too Large";
    case 503: return "503 Service Unavailable";
    default: return "500 Internal Server Error";
  }
}

// A JSON error body in the same shape the studio API uses ({"ok":false,
// "error":"..."}), so a page can read `ok` whichever layer refused it.
std::string errorResponse(int code, const std::string& why) {
  return httpResponse(statusLine(code), "application/json; charset=utf-8",
                      "{\"ok\":false,\"error\":\"" + escapeJsonString(why) + "\"}");
}

// Compares a presented secret with the real one in time that depends only on
// the lengths, never on where the first wrong byte is. A plain == stops at
// the first mismatch, and that difference is what a timing attack measures.
bool secretsMatch(const std::string& presented, const std::string& secret) {
  const usize longest = std::max(presented.size(), secret.size());
  unsigned char difference = presented.size() == secret.size() ? 0U : 1U;
  for (usize i = 0; i < longest; ++i) {
    const unsigned char a = i < presented.size() ? static_cast<unsigned char>(presented[i]) : 0U;
    const unsigned char b = i < secret.size() ? static_cast<unsigned char>(secret[i]) : 0U;
    difference = static_cast<unsigned char>(difference | (a ^ b));
  }
  return difference == 0U;
}

// The value of one request header (field names are case-insensitive), with
// the surrounding blanks removed; empty when the header is not there.
std::string headerValue(const std::string& request, const std::string& name) {
  const std::string wanted = asciiLowered(name);
  const usize headerEnd = request.find("\r\n\r\n");
  usize lineStart = request.find("\r\n");
  if (lineStart == std::string::npos) return std::string();
  lineStart += 2U;
  while (lineStart < request.size() && (headerEnd == std::string::npos || lineStart < headerEnd)) {
    usize lineEnd = request.find("\r\n", lineStart);
    if (lineEnd == std::string::npos) lineEnd = request.size();
    const usize colon = request.find(':', lineStart);
    if (colon != std::string::npos && colon < lineEnd &&
        asciiLowered(request.substr(lineStart, colon - lineStart)) == wanted) {
      usize begin = colon + 1U;
      usize end = lineEnd;
      while (begin < end && (request[begin] == ' ' || request[begin] == '\t')) ++begin;
      while (end > begin && (request[end - 1U] == ' ' || request[end - 1U] == '\t')) --end;
      return request.substr(begin, end - begin);
    }
    lineStart = lineEnd + 2U;
  }
  return std::string();
}

// The host[:port] part of an Origin ("http://127.0.0.1:8080" -> "127.0.0.1:8080").
std::string originAuthority(const std::string& origin) {
  const usize scheme = origin.find("://");
  return asciiLowered(scheme == std::string::npos ? origin : origin.substr(scheme + 3U));
}

// A request that some other page made the browser send. The pad page and
// the Workbench talk to this server from the same origin, so a browser marks
// their calls "same-origin" in Sec-Fetch-Site (or "none" for a URL typed by
// hand) and sends no Origin on their GETs; a page served from anywhere else
// — another site, or another port on this machine ("same-site") — is marked
// as such, or carries an Origin that is not this server. All of those are
// refused on every route that changes state: otherwise any page a user had
// open could drive the editor (and the file routes behind it) with a GET to
// 127.0.0.1, auth cookie included.
bool crossSiteRequest(const std::string& request) {
  const std::string fetchSite = asciiLowered(headerValue(request, "Sec-Fetch-Site"));
  if (fetchSite == "cross-site" || fetchSite == "same-site") return true;
  const std::string origin = headerValue(request, "Origin");
  if (origin.empty()) return false;                 // not a browser, or a same-origin GET
  if (asciiLowered(origin) == "null") return true;  // a sandboxed or file:// page
  const std::string host = headerValue(request, "Host");
  if (host.empty()) return false;
  return originAuthority(origin) != asciiLowered(host);
}

// Whether a Host header names this machine. A loopback server without a
// token trusts its callers BECAUSE they are local; a DNS-rebinding attack
// breaks that by pointing a public name at 127.0.0.1, and the only trace it
// leaves is that Host. So the Host has to be a loopback name (with or
// without a port), or absent (an HTTP/1.0 client).
// A rejected visitor gets a dark page that says what to do — not a bare word
// on the browser's white default. The token itself is never printed here.
const char* const kAuthHintPage =
    "<!doctype html><html dir=\"rtl\"><head><meta charset=\"utf-8\">"
    "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
    "<title>KIMIA</title><style>body{background:#101014;color:#e8e8ec;"
    "font-family:system-ui,sans-serif;display:flex;min-height:100vh;"
    "align-items:center;justify-content:center;margin:0}div{max-width:26rem;"
    "padding:0 1.5rem;line-height:2.1;text-align:center}code{background:#23232c;"
    "padding:2px 8px;border-radius:6px}</style></head><body><div>"
    "بازی در حالِ اجراست، ولی این آدرس <b>توکن</b> ندارد."
    "<br>همان لینک را باز کنید و در انتهای آدرس این را اضافه کنید:"
    "<br><code dir=\"ltr\">?token=YOUR_TOKEN</code>"
    "<br><small>توکن را مدیرِ سرور (در گفتگو) می‌دهد.</small>"
    "</div></body></html>";

bool loopbackHost(const std::string& hostHeader) {
  if (hostHeader.empty()) return true;
  std::string host = asciiLowered(hostHeader);
  if (!host.empty() && host.front() == '[') {
    const usize close = host.find(']');
    if (close == std::string::npos) return false;
    host = host.substr(1U, close - 1U);
  } else {
    const usize colon = host.find(':');
    if (colon != std::string::npos && host.find(':', colon + 1U) == std::string::npos)
      host = host.substr(0, colon);
  }
  if (host == "localhost" || host == "::1") return true;
  // 127.x.y.z and nothing else: "127.0.0.1.evil.example" is a public name.
  if (host.rfind("127.", 0) != 0) return false;
  usize dots = 0U;
  for (const char c : host) {
    if (c == '.') {
      ++dots;
    } else if (c < '0' || c > '9') {
      return false;
    }
  }
  return dots == 3U && host.back() != '.';
}

bool authorized(const std::string& request, const std::string& token) {
  if (token.empty()) return true;
  const std::string prefix = "\r\nAuthorization: Bearer ";
  usize at = request.find(prefix);
  if (at == std::string::npos) at = request.find("\r\nauthorization: Bearer ");
  if (at != std::string::npos) {
    at += prefix.size();
    const usize end = request.find("\r\n", at);
    if (secretsMatch(request.substr(at, end == std::string::npos ? std::string::npos : end - at), token)) {
      return true;
    }
  }

  // The browser Workbench cannot set Authorization headers for its initial
  // navigation. A short-lived-looking, HttpOnly cookie is established by
  // opening /?token=... once; subsequent fetches use the normal cookie path.
  const usize cookieAt = request.find("\r\nCookie:");
  if (cookieAt != std::string::npos) {
    const usize lineEnd = request.find("\r\n", cookieAt + 2U);
    const usize cookieBegin = cookieAt + 9U;
    const std::string cookies =
        request.substr(cookieBegin, lineEnd == std::string::npos ? std::string::npos : lineEnd - cookieBegin);
    const std::string expected = "kimia_token=" + token;
    usize begin = 0U;
    while (begin <= cookies.size()) {
      const usize separator = cookies.find(';', begin);
      std::string part =
          cookies.substr(begin, separator == std::string::npos ? std::string::npos : separator - begin);
      while (!part.empty() && (part.front() == ' ' || part.front() == '\t')) part.erase(part.begin());
      while (!part.empty() && (part.back() == ' ' || part.back() == '\t')) part.pop_back();
      if (secretsMatch(part, expected)) return true;
      if (separator == std::string::npos) break;
      begin = separator + 1U;
    }
  }

  std::istringstream firstLine(request);
  std::string method;
  std::string target;
  firstLine >> method >> target;
  const usize question = target.find('?');
  if (question != std::string::npos) {
    const std::map<std::string, std::string> params = parseQuery(target.substr(question + 1U));
    const auto queryToken = params.find("token");
    if (queryToken != params.end() && secretsMatch(queryToken->second, token)) return true;
  }
  return false;
}

std::string menuJson(const Menu& menu) {
  std::ostringstream out;
  out << "{\"title\":\"" << escapeJsonString(menu.title) << "\",\"holds\":[";
  for (usize i = 0; i < menu.holds.size(); ++i) {
    if (i > 0U) out << ',';
    out << "[\"" << escapeJsonString(menu.holds[i].label) << "\",\"" << escapeJsonString(menu.holds[i].key)
        << "\"]";
  }
  out << "],\"taps\":[";
  for (usize i = 0; i < menu.taps.size(); ++i) {
    if (i > 0U) out << ',';
    out << "[\"" << escapeJsonString(menu.taps[i].label) << "\",\"" << escapeJsonString(menu.taps[i].key)
        << "\"]";
  }
  // Dress hints for the published game's street menu. Always present, even
  // when empty, so a page can tell "plain menu" from "no field at all".
  out << "],\"kind\":\"" << escapeJsonString(menu.kind) << "\",\"game\":\"" << escapeJsonString(menu.game)
      << "\"}";
  return out.str();
}

}  // namespace

struct Server::Impl {
  mutable std::mutex mutex;
  std::vector<u8> frame;
  bool hasFrame = false;
  std::string stats;
  std::map<std::string, bool> held;
  std::vector<std::string> taps;
  f64 lookX = 0.0;
  f64 lookY = 0.0;
  f64 zoom = 0.0;
  std::string page;
  std::map<std::string, std::string> extraPages;  // path -> html (stage 32)
  Server::ApiHandler api;                         // /api/* handler, may be null
  Server::UploadHandler upload;                   // POST body handler, may be null
  Menu menu;
  std::map<std::string, std::vector<u8>> sounds;
  std::vector<u8> uiFont;      // optional TTF for the page's own type
  std::vector<u8> uiFontBold;  // optional bold weight of the same family
  std::string kimiaEmblem;     // SVG text served at /emblem/kimia.svg
  std::string studioEmblem;    // SVG text served at /emblem/studio.svg
  std::vector<MusicTrack> music;
  std::string musicPhase = "menu";
  std::vector<u8> intro;  // the mp4 film, empty = no intro
  std::vector<u8> logo;   // the png poster, empty = no logo
  std::string lastSound;
  u64 soundSequence = 0U;
  // Written by start()/stop() on the owner's thread and read by the accept
  // thread (and by running()), so it must be atomic: ThreadSanitizer flagged
  // exactly this word as a data race between stop() and acceptLoop().
  std::atomic<SocketHandle> listenFd{kInvalidSocket};
  u16 boundPort = 0;
  std::string bindAddress = "127.0.0.1";
  std::string authToken;
  // KIMIA_WEB_NO_AUTH=1 at start(): serve a non-loopback bind with no token
  // (a preview/proxy in front owns authentication). Off by default; see the
  // start guard below and the Host guard in the accept path.
  bool allowNoAuth = false;
#ifdef _WIN32
  bool winsockStarted = false;
#endif
  std::thread acceptThread;
  std::atomic<bool> stopFlag{false};
  // Connections being served right now. Each one is a thread; without a
  // ceiling, anything that can reach the port can make the process spawn
  // threads until it dies. Over the ceiling a new connection is told 503 and
  // closed on the accept thread, which costs no thread at all.
  std::atomic<u32> activeConnections{0U};
};

namespace {

constexpr u32 kMaxConnections = 64U;

void applyInputParams(Server::Impl* impl, const std::map<std::string, std::string>& params) {
  std::lock_guard<std::mutex> lock(impl->mutex);
  const auto key = params.find("key");
  if (key != params.end() && !key->second.empty()) {
    const auto down = params.find("down");
    const bool isDown = down != params.end() && down->second == "1";
    impl->held[key->second] = isDown;
  }
  const auto tap = params.find("tap");
  if (tap != params.end() && !tap->second.empty()) impl->taps.push_back(tap->second);
  const auto lookX = params.find("lookX");
  if (lookX != params.end()) {
    f64 value = 0.0;
    if (parseF64Token(lookX->second, value)) impl->lookX += value;
  }
  const auto lookY = params.find("lookY");
  if (lookY != params.end()) {
    f64 value = 0.0;
    if (parseF64Token(lookY->second, value)) impl->lookY += value;
  }
  const auto zoom = params.find("zoom");
  if (zoom != params.end()) {
    f64 value = 0.0;
    if (parseF64Token(zoom->second, value)) impl->zoom += value;
  }
}

// Counts this connection out again however the handler leaves, which is
// what keeps the connection ceiling honest.
struct ConnectionTicket {
  std::shared_ptr<Server::Impl> impl;
  ~ConnectionTicket() { impl->activeConnections.fetch_sub(1U); }
};

// `impl` is held by value on purpose: this runs on a detached thread that may
// outlive the Server object, and a strong reference keeps the state it reads
// alive for as long as the request takes.
void handleConnection(SocketHandle socket, std::shared_ptr<Server::Impl> impl) {
  const ConnectionTicket ticket{impl};
#ifdef _WIN32
  const DWORD timeout = 3000U;
  ::setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
  ::setsockopt(socket, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
#else
  timeval timeout{};
  timeout.tv_sec = 3;
  timeout.tv_usec = 0;
  ::setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
  ::setsockopt(socket, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
#endif

  std::string request;
  char buffer[2048];
  for (;;) {
#ifdef _WIN32
    const int n = ::recv(socket, buffer, static_cast<int>(sizeof(buffer)), 0);
#else
    const ssize_t n = ::recv(socket, buffer, sizeof(buffer), 0);
#endif
    if (n <= 0) break;
    request.append(buffer, static_cast<usize>(n));
    if (request.find("\r\n\r\n") != std::string::npos) break;
    if (request.size() > 16384U) break;
  }

  // A loopback server without a token is trusting its callers because they
  // are local. A Host that is not a local name means a browser was sent here
  // by a public name that resolves to 127.0.0.1 (DNS rebinding), and that
  // page is not local at all. (With a token the token decides; a LAN bind
  // has no fixed name to check against.)
  if (!impl->allowNoAuth && impl->authToken.empty() && !loopbackHost(headerValue(request, "Host"))) {
    sendAll(socket, httpResponse(statusLine(403), "text/html; charset=utf-8", kAuthHintPage));
    closeSocket(socket);
    return;
  }

  if (!authorized(request, impl->authToken)) {
    sendAll(socket, httpResponse(statusLine(401), "text/html; charset=utf-8", kAuthHintPage));
    closeSocket(socket);
    return;
  }

  std::string method;
  std::string target;
  {
    std::istringstream stream(request);
    stream >> method >> target;
  }
  if (method.empty() || target.empty()) {
    closeSocket(socket);
    return;
  }

  // Every route that changes state refuses another site's page: the API
  // (which mutates on GET), the upload, and the input socket.
  const bool mutating = target.rfind("/api/", 0) == 0 || (target.rfind("/input", 0) == 0 && method == "POST");
  if (mutating && crossSiteRequest(request)) {
    sendAll(socket, errorResponse(403, "cross-site request refused"));
    closeSocket(socket);
    return;
  }

  std::string path = target;
  std::string query;
  const usize question = target.find('?');
  if (question != std::string::npos) {
    path = target.substr(0, question);
    query = target.substr(question + 1U);
  }

  std::string response;
  // --- File uploads: the one route with a POST body ---
  if (path == "/api/asset/upload" || path == "/api/architecture/import-world") {
    if (method != "POST") {
      response = errorResponse(405, "upload with POST");
    } else {
      usize announced = 0U;
      parseContentLength(request, announced);  // a missing header means an empty body
      if (announced > kMaxUploadBytes) {
        response = errorResponse(413, "file too large (32 MB max)");
      } else {
        // The first read may already hold body bytes past the blank line.
        std::string body;
        const usize headerEnd = request.find("\r\n\r\n");
        if (headerEnd != std::string::npos) body.assign(request, headerEnd + 4U, std::string::npos);
        while (body.size() < announced) {
          char chunk[8192];
          const usize want = std::min(sizeof(chunk), announced - body.size());
#ifdef _WIN32
          const int n = ::recv(socket, chunk, static_cast<int>(want), 0);
#else
          const ssize_t n = ::recv(socket, chunk, want, 0);
#endif
          if (n <= 0) break;
          body.append(chunk, static_cast<usize>(n));
        }
        if (body.size() != announced) {
          response = errorResponse(400, "upload cut short");
        } else {
          // Same lock discipline as the API handler: copy it out, call it
          // without the server lock, or the editor lock deadlocks it.
          Server::UploadHandler handler;
          {
            std::lock_guard<std::mutex> lock(impl->mutex);
            handler = impl->upload;
          }
          if (handler) {
            const std::string answer = handler(path, parseQuery(query), body);
            response = httpResponse(statusLine(200), "application/json; charset=utf-8", answer);
          } else {
            response = errorResponse(404, "no upload handler");
          }
        }
      }
    }
  }
  // Published-game AI changes are POST-only; the state endpoint is GET-only.
  if (response.empty() && (((path == "/api/game/ai/set" || path == "/api/game/ai/model") && method != "POST") ||
                           (path == "/api/game/ai" && method != "GET"))) {
    response = errorResponse(405, "wrong method");
  }
  // --- Studio API and extra pages (stage 32) ---
  if (response.empty() && path.rfind("/api/", 0) == 0) {
    // Copy the handler out and release the lock BEFORE calling it. The
    // handler takes the app's own lock, and the app takes the server's
    // lock when it publishes a frame — holding both here would be a
    // lock-order inversion, and it deadlocked the first time it ran.
    Server::ApiHandler handler;
    {
      std::lock_guard<std::mutex> lock(impl->mutex);
      handler = impl->api;
    }
    if (handler) {
      const std::string body = handler(path, parseQuery(query));
      response = httpResponse(statusLine(200), "application/json; charset=utf-8", body);
    } else {
      response = errorResponse(404, "no api");
    }
  }
  if (response.empty()) {
    std::lock_guard<std::mutex> lock(impl->mutex);
    const auto extra = impl->extraPages.find(path);
    if (extra != impl->extraPages.end()) {
      response = httpResponse(statusLine(200), "text/html; charset=utf-8", extra->second);
    }
  }
  if (!response.empty()) {
    // Already answered by the API or an extra page.
  } else if (path == "/") {
    response = httpResponse(statusLine(200), "text/html; charset=utf-8", impl->page);
  } else if (path == "/frame.jpg") {
    std::lock_guard<std::mutex> lock(impl->mutex);
    if (impl->hasFrame) {
      const std::string body(reinterpret_cast<const char*>(impl->frame.data()), impl->frame.size());
      response = httpResponse(statusLine(200), "image/jpeg", body);
    } else {
      response = httpResponse(statusLine(503), "text/plain; charset=utf-8", "no frame yet");
    }
  } else if (path == "/stats") {
    std::lock_guard<std::mutex> lock(impl->mutex);
    response = httpResponse(statusLine(200), "text/plain; charset=utf-8", impl->stats);
  } else if (path == "/menu") {
    std::lock_guard<std::mutex> lock(impl->mutex);
    response = httpResponse(statusLine(200), "application/json; charset=utf-8", menuJson(impl->menu));
  } else if (path == "/input" && method == "POST") {
    applyInputParams(impl.get(), parseQuery(query));
    response = httpResponse(statusLine(200), "text/plain; charset=utf-8", "ok");
  } else if (path == "/sound") {
    std::lock_guard<std::mutex> lock(impl->mutex);
    response = httpResponse(statusLine(200), "text/plain; charset=utf-8",
                            std::to_string(impl->soundSequence) + " " + impl->lastSound);
  } else if (path == "/music/list" && method == "GET") {
    std::lock_guard<std::mutex> lock(impl->mutex);
    std::string body = "[";
    for (usize i = 0; i < impl->music.size(); ++i) {
      if (i != 0U) body += ",";
      body += "\"" + escapeJsonString(impl->music[i].label) + "\"";
    }
    response = httpResponse(statusLine(200), "application/json; charset=utf-8", body + "]");
  } else if (path == "/music/controller.js" && method == "GET") {
    const std::string body(reinterpret_cast<const char*>(embedded::kMusicControllerData), embedded::kMusicControllerSize);
    response = httpResponse(statusLine(200), "application/javascript; charset=utf-8", body);
  } else if (path == "/music/state" && method == "GET") {
    std::lock_guard<std::mutex> lock(impl->mutex);
    std::string body = "{\"phase\":\"" + escapeJsonString(impl->musicPhase) + "\",\"groups\":[";
    for (usize i = 0; i < impl->music.size(); ++i) {
      if (i != 0U) body += ",";
      body += "\"" + escapeJsonString(impl->music[i].group) + "\"";
    }
    response = httpResponse(statusLine(200), "application/json; charset=utf-8", body + "]}");
  } else if (path.rfind("/music/", 0) == 0 && method == "GET") {
    // The URL carries only a numeric index into a trusted server-side list,
    // never a file path. Do not hold the server mutex while streaming.
    const std::string id = path.substr(7U);
    usize index = 0U;
    bool valid = !id.empty() && id.size() <= 6U;
    for (const char c : id) {
      if (c < '0' || c > '9') { valid = false; break; }
      index = index * 10U + static_cast<usize>(c - '0');
    }
    std::string musicPath;
    if (valid) {
      std::lock_guard<std::mutex> lock(impl->mutex);
      if (index < impl->music.size()) musicPath = impl->music[index].path;
    }
    std::ifstream file(std::filesystem::u8path(musicPath), std::ios::binary | std::ios::ate);
    if (!file || file.tellg() <= 0 || file.tellg() > static_cast<std::streamoff>(512ULL * 1024ULL * 1024ULL)) {
      response = httpResponse(statusLine(404), "text/plain; charset=utf-8", "no such track");
    } else {
      const auto length = file.tellg();
      const usize size = static_cast<usize>(length);
      usize first = 0U, last = size - 1U;
      const bool hasRange = !headerValue(request, "Range").empty();
      if (hasRange && !parseRangeHeader(request, size, first, last)) {
        response = "HTTP/1.1 416 Range Not Satisfiable\r\nContent-Range: bytes */" +
                   std::to_string(size) + "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
      } else {
        std::ostringstream headers;
        headers << "HTTP/1.1 " << (hasRange ? "206 Partial Content" : "200 OK") << "\r\n";
        headers << "Content-Type: audio/mpeg\r\nAccept-Ranges: bytes\r\nCache-Control: no-store\r\n";
        if (hasRange) headers << "Content-Range: bytes " << first << '-' << last << '/' << size << "\r\n";
        headers << "Content-Length: " << (last - first + 1U) << "\r\nConnection: close\r\n\r\n";
        file.seekg(static_cast<std::streamoff>(first));
        bool sent = sendAll(socket, headers.str());
        usize remaining = last - first + 1U;
        char chunk[65536];
        while (sent && remaining > 0U && file) {
          const usize want = std::min(remaining, sizeof(chunk));
          file.read(chunk, static_cast<std::streamsize>(want));
          const usize got = static_cast<usize>(file.gcount());
          if (got == 0U) break;
          sent = sendAll(socket, std::string(chunk, got));
          remaining -= got;
        }
        closeSocket(socket);
        return;
      }
    }
  } else if (path == "/intro.mp4" || path == "/logo.png") {
    std::lock_guard<std::mutex> lock(impl->mutex);
    const bool wantsFilm = path == "/intro.mp4";
    const std::vector<u8>& bytes = wantsFilm ? impl->intro : impl->logo;
    if (!bytes.empty()) {
      const std::string body(reinterpret_cast<const char*>(bytes.data()), bytes.size());
      const char* type = wantsFilm ? "video/mp4" : "image/png";
      usize first = 0U;
      usize last = 0U;
      if (parseRangeHeader(request, body.size(), first, last)) {
        response = httpRangeResponse(type, body, first, last);
      } else {
        response = httpResponse(statusLine(200), type, body);
      }
    } else {
      response = httpResponse(statusLine(404), "text/plain; charset=utf-8", "no branding");
    }
  } else if (path == "/ui-font.ttf" && method == "GET") {
    std::lock_guard<std::mutex> lock(impl->mutex);
    if (impl->uiFont.empty()) {
      response = httpResponse(statusLine(404), "text/plain; charset=utf-8", "no ui font");
    } else {
      const std::string body(reinterpret_cast<const char*>(impl->uiFont.data()), impl->uiFont.size());
      response = httpResponse(statusLine(200), "font/ttf", body);
    }
  } else if (path == "/ui-font-bold.ttf" && method == "GET") {
    std::lock_guard<std::mutex> lock(impl->mutex);
    if (impl->uiFontBold.empty()) {
      response = httpResponse(statusLine(404), "text/plain; charset=utf-8", "no bold ui font");
    } else {
      const std::string body(reinterpret_cast<const char*>(impl->uiFontBold.data()), impl->uiFontBold.size());
      response = httpResponse(statusLine(200), "font/ttf", body);
    }
  } else if (path == "/emblem/kimia.svg" && method == "GET") {
    std::lock_guard<std::mutex> lock(impl->mutex);
    if (impl->kimiaEmblem.empty()) {
      response = httpResponse(statusLine(404), "text/plain; charset=utf-8", "no kimia emblem");
    } else {
      response = httpResponse(statusLine(200), "image/svg+xml", impl->kimiaEmblem);
    }
  } else if (path == "/emblem/studio.svg" && method == "GET") {
    std::lock_guard<std::mutex> lock(impl->mutex);
    if (impl->studioEmblem.empty()) {
      response = httpResponse(statusLine(404), "text/plain; charset=utf-8", "no studio emblem");
    } else {
      response = httpResponse(statusLine(200), "image/svg+xml", impl->studioEmblem);
    }
  } else if (path.rfind("/sfx/", 0) == 0) {
    std::lock_guard<std::mutex> lock(impl->mutex);
    const auto found = impl->sounds.find(path.substr(5U));
    if (found != impl->sounds.end()) {
      const std::string body(reinterpret_cast<const char*>(found->second.data()), found->second.size());
      response = httpResponse(statusLine(200), "audio/wav", body);
    } else {
      response = httpResponse(statusLine(404), "text/plain; charset=utf-8", "no such sound");
    }
  } else {
    response = httpResponse(statusLine(404), "text/plain; charset=utf-8", "not found");
  }
  // A browser can bootstrap the protected Workbench with /?token=... once;
  // move the secret into an HttpOnly cookie and keep it out of later URLs.
  if (!impl->authToken.empty()) {
    std::istringstream firstLine(request);
    std::string methodForCookie;
    std::string targetForCookie;
    firstLine >> methodForCookie >> targetForCookie;
    const usize questionForCookie = targetForCookie.find('?');
    if (questionForCookie != std::string::npos) {
      const std::map<std::string, std::string> params =
          parseQuery(targetForCookie.substr(questionForCookie + 1U));
      const auto queryToken = params.find("token");
      const bool safe = impl->authToken.find_first_of("\r\n;") == std::string::npos;
      if (safe && queryToken != params.end() && secretsMatch(queryToken->second, impl->authToken)) {
        const usize headerEnd = response.find("\r\n\r\n");
        if (headerEnd != std::string::npos) {
          // The inserted line must end at the terminator the response already
          // has: appending one more CRLF makes THREE in a row, and a client
          // splits headers at the FIRST blank line — every byte after that,
          // including the two stray, lands in the body and the body's last two
          // bytes fall past Content-Length. (Caught by watching /api/ai lose
          // its closing bracket on the ?token= bootstrap.)
          response.insert(headerEnd, "\r\nSet-Cookie: kimia_token=" + impl->authToken +
                                         "; Path=/; HttpOnly; SameSite=Strict");
        }
      }
    }
  }
  sendAll(socket, response);
  closeSocket(socket);
}

void acceptLoop(std::shared_ptr<Server::Impl> impl) {
  while (!impl->stopFlag.load()) {
    sockaddr_in address{};
    SocketLength addressLength = static_cast<SocketLength>(sizeof(address));
    const SocketHandle client =
        ::accept(impl->listenFd.load(), reinterpret_cast<sockaddr*>(&address), &addressLength);
    if (socketFailed(client)) {
      if (impl->stopFlag.load()) break;
      continue;
    }
    // Count the connection in BEFORE the thread exists, so a burst cannot
    // slip past the ceiling between accept() and the first instruction of
    // the handler; the handler's ticket counts it out.
    if (impl->activeConnections.fetch_add(1U) >= kMaxConnections) {
      impl->activeConnections.fetch_sub(1U);
      sendAll(client, httpResponse(statusLine(503), "text/plain; charset=utf-8", "too many connections"));
      closeSocket(client);
      continue;
    }
    try {
      std::thread(handleConnection, client, impl).detach();  // impl is a shared_ptr copy
    } catch (const std::system_error&) {
      // The OS refused another thread: answer on this one and carry on
      // serving, rather than taking the whole game down with an uncaught
      // exception.
      impl->activeConnections.fetch_sub(1U);
      sendAll(client, httpResponse(statusLine(503), "text/plain; charset=utf-8", "too many connections"));
      closeSocket(client);
    }
  }
}

}  // namespace

Server::Server() : impl_(new Impl()) {}

Server::~Server() { stop(); }

bool Server::start(u16 port, const std::string& pageHtml) { return start(port, pageHtml, ServerOptions{}); }

bool Server::start(u16 port, const std::string& pageHtml, const ServerOptions& options) {
  stop();
#ifdef _WIN32
  if (!ensureWinsock()) return false;
  impl_->winsockStarted = true;
#endif
  impl_->page = pageHtml;
  impl_->bindAddress = options.bindAddress.empty() ? "127.0.0.1" : options.bindAddress;
  impl_->authToken = options.authToken;
  const char* noAuthEnv = std::getenv("KIMIA_WEB_NO_AUTH");
  impl_->allowNoAuth =
      noAuthEnv != nullptr && (std::string(noAuthEnv) == "1" || std::string(noAuthEnv) == "true");
  if (impl_->bindAddress != "127.0.0.1" && impl_->authToken.empty() && !impl_->allowNoAuth) {
    // A non-loopback editor API without authentication is an accidental LAN
    // file/project control surface, not a valid release configuration.
#ifdef _WIN32
    if (impl_->winsockStarted) {
      ::WSACleanup();
      impl_->winsockStarted = false;
    }
#endif
    return false;
  }
  const SocketHandle socket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (socketFailed(socket)) {
#ifdef _WIN32
    ::WSACleanup();
    impl_->winsockStarted = false;
#endif
    return false;
  }
  int reuse = 1;
#ifdef _WIN32
  ::setsockopt(socket, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
#else
  ::setsockopt(socket, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
#endif
  sockaddr_in address{};
  address.sin_family = AF_INET;
  if (::inet_pton(AF_INET, impl_->bindAddress.c_str(), &address.sin_addr) != 1) {
    closeSocket(socket);
#ifdef _WIN32
    ::WSACleanup();
    impl_->winsockStarted = false;
#endif
    return false;
  }
  address.sin_port = htons(port);
  if (::bind(socket, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) {
    closeSocket(socket);
#ifdef _WIN32
    ::WSACleanup();
    impl_->winsockStarted = false;
#endif
    return false;
  }
  if (::listen(socket, 16) != 0) {
    closeSocket(socket);
#ifdef _WIN32
    ::WSACleanup();
    impl_->winsockStarted = false;
#endif
    return false;
  }
  sockaddr_in bound{};
  SocketLength boundLength = static_cast<SocketLength>(sizeof(bound));
  u16 actualPort = port;
  if (::getsockname(socket, reinterpret_cast<sockaddr*>(&bound), &boundLength) == 0) {
    actualPort = ntohs(bound.sin_port);
  }
  impl_->listenFd.store(socket);
  impl_->boundPort = actualPort;
  impl_->stopFlag.store(false);
  impl_->acceptThread = std::thread(acceptLoop, impl_);
  return true;
}

u16 Server::port() const { return impl_->boundPort; }

bool Server::running() const { return !socketFailed(impl_->listenFd.load()); }

void Server::stop() {
  impl_->stopFlag.store(true);
  // shutdown() first: it makes the accept() the listener thread is sitting in
  // return immediately, on every platform this engine targets.
  if (!socketFailed(impl_->listenFd.load())) shutdownSocket(impl_->listenFd.load());
  // ...and join BEFORE close(). Closing the descriptor while another thread is
  // inside accept() on it is the classic descriptor-reuse bug: the number can
  // be handed to an unrelated socket in this process and the listener would
  // then be accepting connections on that one.
  if (impl_->acceptThread.joinable()) impl_->acceptThread.join();
  const SocketHandle listener = impl_->listenFd.exchange(kInvalidSocket);
  if (!socketFailed(listener)) closeSocket(listener);
  impl_->boundPort = 0;
#ifdef _WIN32
  if (impl_->winsockStarted) {
    ::WSACleanup();
    impl_->winsockStarted = false;
  }
#endif
  // Let in-flight handlers finish (per the engine convention).
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
}

void Server::publishFrame(std::vector<u8> jpgBytes, const std::string& statsLine) {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->frame = std::move(jpgBytes);
  impl_->hasFrame = true;
  impl_->stats = statsLine;
}

void Server::setMenu(const Menu& menu) {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->menu = menu;
}

void Server::setIntro(std::vector<u8> mp4Bytes, std::vector<u8> logoPngBytes) {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->intro = std::move(mp4Bytes);
  impl_->logo = std::move(logoPngBytes);
}

bool Server::hasIntro() const {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  return !impl_->intro.empty();
}

void Server::setApiHandler(ApiHandler handler) {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->api = std::move(handler);
}

void Server::setUploadHandler(UploadHandler handler) {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->upload = std::move(handler);
}

void Server::setPage(const std::string& path, const std::string& html) {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->extraPages[path] = html;
}

void Server::setMusicTracks(std::vector<MusicTrack> tracks) {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->music = std::move(tracks);
}

void Server::setMusicPhase(const std::string& phase) {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->musicPhase = phase;
}

void Server::registerSound(const std::string& name, std::vector<u8> wavBytes) {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->sounds[name] = std::move(wavBytes);
}

void Server::playSound(const std::string& name) {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  if (impl_->sounds.find(name) == impl_->sounds.end()) return;  // unknown cue: silently ignored
  impl_->lastSound = name;
  ++impl_->soundSequence;
}

u64 Server::soundSequence() const {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  return impl_->soundSequence;
}

void Server::setUiFont(std::vector<u8> fontBytes) {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->uiFont = std::move(fontBytes);
}

void Server::setUiFontBold(std::vector<u8> fontBytes) {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->uiFontBold = std::move(fontBytes);
}

void Server::setEmblems(std::string kimiaSvg, std::string studioSvg) {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->kimiaEmblem = std::move(kimiaSvg);
  impl_->studioEmblem = std::move(studioSvg);
}

DrainedInput Server::drain() {
  DrainedInput out;
  std::lock_guard<std::mutex> lock(impl_->mutex);
  out.held = impl_->held;
  out.taps = std::move(impl_->taps);
  impl_->taps.clear();
  out.lookX = impl_->lookX;
  out.lookY = impl_->lookY;
  out.zoom = impl_->zoom;
  impl_->lookX = 0.0;
  impl_->lookY = 0.0;
  impl_->zoom = 0.0;
  return out;
}

std::string makePageHtml(const std::string& title, const std::vector<PadButton>& padButtons,
                         const std::string& keymapJs, const std::string& hint, bool showEditorLink,
                         bool uiFont, bool streetMenu) {
  std::ostringstream out;
  out << "<!DOCTYPE html>\n<html lang=\"" << (streetMenu ? "fa\" dir=\"rtl" : "en") << "\">\n<head>\n<meta charset=\"utf-8\">\n";
  out << "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1, user-scalable=no\">\n";
  out << "<title>" << htmlEscape(title) << "</title>\n";
  if (streetMenu) {
    // The KIMIA mark as the tab icon, in SVG — the game wears no png/jpg
    // logos anywhere, the tab included.
    out << "<link rel=\"icon\" href=\"data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 64 64'%3E%3Crect width='64' height='64' rx='14' fill='%23121018'/%3E%3Ccircle cx='32' cy='32' r='23' fill='none' stroke='%23a855f7' stroke-width='4'/%3E%3Cpath d='M20 14h8v14l12-14h10L36 30l14 20H40L28 34v16h-8z' fill='%23e9d5ff'/%3E%3C/svg%3E\">\n";
  }
  out << "<style>\n";
  if (uiFont) {
    // The IFS font: the menu and its buttons come up dressed in it.
    out << "@font-face{font-family:'KIMIA UI';src:url('/ui-font.ttf') format('truetype');"
           "font-display:swap}\n";
    out << "@font-face{font-family:'KIMIA UI';font-weight:700;src:url('/ui-font-bold.ttf') "
           "format('truetype');font-display:swap}\n";
  }
  out << "body{background:#101014;color:#e8e8ec;font-family:"
      << (uiFont ? "'KIMIA UI',system-ui,sans-serif" : "system-ui,sans-serif")
      << ";margin:0;padding:12px;touch-action:manipulation;user-select:none;-webkit-user-select:none}\n";
  out << "h1{font-size:20px;margin:4px 0}\n.hint{color:#9a9aa5;font-size:13px;margin:4px 0 10px}\n";
  out << "#frame{width:100%;max-width:720px;display:block;background:#000;border-radius:8px}\n";
  out << "#stats{font-family:monospace;font-size:12px;color:#7fd47f;margin:8px 0;white-space:pre-wrap}\n";
  out << "#menutitle{font-size:" << (uiFont ? "24px;font-weight:700" : "16px;font-weight:600")
      << ";margin:10px 0 4px}\n";
  out << "#pad,#staticpad{display:flex;flex-wrap:wrap;gap:8px;margin:10px 0;max-width:720px}\n";
  out << ".btn{min-width:52px;min-height:44px;padding:8px 12px;font-size:16px;border:1px solid #3a3a44;"
         "border-radius:10px;background:#23232c;color:#e8e8ec;text-align:center;cursor:pointer}\n";
  out << ".btn:active{background:#3d4a7a}\n";
  out << "#look{width:100%;max-width:720px;height:120px;border:1px dashed #3a3a44;border-radius:10px;"
         "margin:10px 0;display:flex;align-items:center;justify-content:center;color:#7a7a88;font-size:14px;"
         "touch-action:none}\n";
  // The intro splash: covers everything until the film ends or is skipped.
  out << "#splash{position:fixed;inset:0;background:#000;display:none;align-items:center;"
         "justify-content:center;z-index:99;flex-direction:column}\n";
  out << "#splash video{width:100%;height:100%;object-fit:contain;background:#000}\n";
  out << "#skip{position:fixed;right:16px;bottom:16px;z-index:100;padding:10px 18px;font-size:15px;"
         "border:1px solid #55555f;border-radius:10px;background:rgba(20,20,26,.85);color:#e8e8ec;"
         "cursor:pointer}\n";
  out << "#benchlink{display:inline-block;margin:0 0 10px;padding:7px 16px;"
         "background:#22272e;color:#d9a441;border:1px solid #333b45;border-radius:6px;"
         "text-decoration:none;font-size:14px}\n";
  out << "#benchlink:hover{border-color:#d9a441}\n";
  if (streetMenu) {
    // --- The street menu -------------------------------------------------
    // The published game's own screen, in the language of a street-football
    // menu: the live scene edge to edge, a dark broadcast shade over it, an
    // orange heading with a sprayed white bar, the options stacked big and
    // white with the chosen one on an orange slab, the game's emblem where
    // the game logo goes and the studio's line where the copyright goes.
    // All type is the UI font (Vazirmatn); all marks are SVG.
    out << ":root{--so:#f2a03d;--so2:#f7c06a}\n";
    out << "html,body{height:100%}\n";
    out << "body.street{background:#05070c;color:#fff;margin:0;padding:0;overflow:hidden;"
           "touch-action:manipulation;user-select:none;-webkit-user-select:none}\n";
    out << "body.street h1,body.street .hint,body.street #menutitle{display:none!important}\n";
    out << "body.street #frame{position:fixed;inset:0;width:100vw;height:100vh;object-fit:cover;"
           "max-width:none;border-radius:0;background:#000;z-index:0}\n";
    out << "body.street #stats{display:none}\n";
    out << "#shade{position:fixed;inset:0;z-index:1;pointer-events:none;background:"
           "linear-gradient(180deg,rgba(8,11,18,.62) 0%,rgba(8,11,18,.28) 34%,rgba(8,11,18,.40) 62%,"
           "rgba(4,6,11,.88) 100%),"
           "radial-gradient(120% 95% at 50% 42%,rgba(10,14,24,0) 38%,rgba(5,7,12,.72) 100%)}\n";
    out << "body.street.sm-play #shade,body.street:not(.has-menu) #shade{display:none}\n";
    out << "#streetui{position:fixed;inset:0;z-index:2;pointer-events:none;display:none}\n";
    out << "body.street.has-menu:not(.sm-play) #streetui{display:block}\n";
    out << "#st-logo{position:absolute;top:5vh;inset-inline-start:5vw;text-align:center}\n";
    out << "#st-logo img{height:clamp(46px,9.5vh,92px);display:block;margin:0 auto;"
           "filter:drop-shadow(0 6px 22px rgba(0,0,0,.65))}\n";
    out << "#st-logo .word{font-size:clamp(27px,4.6vw,56px);font-weight:700;line-height:1.05;"
           "letter-spacing:.06em;background:linear-gradient(180deg,#fff 8%,#d9b8ff 45%,#a855f7 100%);"
           "-webkit-background-clip:text;background-clip:text;color:transparent;"
           "filter:drop-shadow(0 4px 14px rgba(0,0,0,.7))}\n";
    out << "#st-logo .game{font-size:clamp(17px,2.6vw,28px);font-weight:700;color:var(--so);"
           "text-shadow:0 2px 0 rgba(0,0,0,.55),0 6px 18px rgba(0,0,0,.7);margin-top:.12em}\n";
    out << "#st-logo .mode{font-size:clamp(12px,1.6vw,16px);font-weight:400;color:#cdd6e4;"
           "text-shadow:0 1px 4px rgba(0,0,0,.8);margin-top:.28em}\n";
    out << "body.street:not(.sm-title) #st-logo{top:auto;bottom:10.5vh;inset-inline-start:auto;"
           "inset-inline-end:3.5vw;transform:scale(.5);transform-origin:bottom left}\n";
    out << "#st-head{position:absolute;top:6.5vh;inset-inline-start:5vw;font-size:clamp(28px,4.8vw,54px);"
           "font-weight:700;color:var(--so);text-shadow:0 2px 0 rgba(0,0,0,.5),0 10px 28px rgba(0,0,0,.65);"
           "display:none;max-width:88vw;line-height:1.25}\n";
    out << "#st-head::after{content:'';display:block;height:.30em;width:104%;margin-top:.22em;"
           "transform:skewX(-10deg);border-radius:3px;background:linear-gradient(90deg,rgba(255,255,255,0),"
           "rgba(255,255,255,.9) 10%,rgba(255,255,255,.72) 62%,rgba(255,255,255,0));"
           "box-shadow:0 2px 10px rgba(0,0,0,.45)}\n";
    out << "body.street.sm-menu #st-head,body.street.sm-controls #st-head,body.street.sm-pause #st-head"
           "{display:block}\n";
    out << "body.street.sm-controls #st-head{font-size:clamp(16px,2.4vw,27px)}\n";
    out << "body.street #pad{position:absolute;z-index:3;top:30vh;inset-inline-start:6vw;display:flex;"
           "flex-direction:column;align-items:flex-start;gap:.5rem;margin:0;max-width:none;width:auto}\n";
    out << "body.street.sm-title #pad{top:38vh}\n";
    out << "@media (max-height:460px){#st-logo img{height:38px}#st-logo .word{font-size:26px}"
           "#st-logo .game{font-size:16px}#st-logo .mode{display:none}"
           "body.street.sm-title #pad{top:42vh}"
           "body.street #pad .btn{font-size:18px;min-width:min(52vw,280px)}"
           "#st-press{font-size:13px;bottom:13vh}}\n";
    out << "body.street.sm-menu #pad{top:23vh}\n";
    out << "body.street.sm-pause #pad{top:26vh}\n";
    out << "body.street.sm-controls #pad{top:34vh}\n";
    out << "body.street #pad .btn{min-width:min(46vw,330px);min-height:0;padding:.3em .9em;"
           "padding-inline-start:1.7em;border:0;border-radius:2px;background:transparent;color:#fff;"
           "font-size:clamp(19px,3.2vw,30px);font-weight:700;text-align:start;cursor:pointer;"
           "text-shadow:0 2px 10px rgba(0,0,0,.85);position:relative;transition:transform .12s ease}\n";
    out << "body.street #pad .btn::before{content:'\\2715';position:absolute;inset-inline-start:.55em;"
           "top:50%;transform:translateY(-55%);font-size:.72em;color:var(--so);opacity:0}\n";
    out << "body.street #pad .btn:first-child{background:linear-gradient(90deg,var(--so) 0%,var(--so2) 55%,"
           "var(--so) 100%);color:#17130a;text-shadow:none;box-shadow:0 8px 26px rgba(242,160,61,.35)}\n";
    out << "body.street #pad .btn:first-child::before{opacity:1;color:#17130a}\n";
    out << "body.street #pad .btn:active{transform:scale(.97);background:linear-gradient(90deg,var(--so),"
           "var(--so2),var(--so));color:#17130a;text-shadow:none}\n";
    out << "#st-press{position:absolute;bottom:16.5vh;inset-inline:0;text-align:center;color:var(--so);"
           "font-weight:700;font-size:clamp(15px,2.5vw,23px);"
           "text-shadow:0 2px 0 rgba(0,0,0,.6),0 8px 22px rgba(0,0,0,.8);display:none}\n";
    out << "body.street.sm-title #st-press{display:block;animation:stpulse 1.8s ease-in-out infinite}\n";
    out << "@keyframes stpulse{0%,100%{opacity:1}50%{opacity:.55}}\n";
    out << "#st-studio{position:absolute;bottom:0;inset-inline:0;display:flex;align-items:center;"
           "justify-content:center;gap:.7em;padding:.55em 4vw .6em;font-size:clamp(11px,1.7vw,14px);"
           "color:#ffd9a1;font-weight:700;text-shadow:0 1px 3px rgba(0,0,0,.8);"
           "background:linear-gradient(90deg,rgba(242,160,61,0),rgba(242,160,61,.30) 14%,"
           "rgba(242,160,61,.30) 86%,rgba(242,160,61,0))}\n";
    out << "#st-studio img{height:1.9em;filter:drop-shadow(0 2px 6px rgba(0,0,0,.7))}\n";
    out << "#st-score{position:fixed;top:2.2vh;left:50%;transform:translateX(-50%);z-index:3;display:none;"
           "max-width:92vw;background:rgba(8,11,18,.62);border:1px solid rgba(255,255,255,.16);"
           "border-radius:12px;padding:.45em 1.2em;text-align:center;pointer-events:none;"
           "backdrop-filter:blur(6px);-webkit-backdrop-filter:blur(6px)}\n";
    out << "#st-score .l1{color:var(--so);font-weight:700;font-size:clamp(15px,2.4vw,22px);"
           "text-shadow:0 1px 4px #000;white-space:nowrap}\n";
    out << "#st-score .l2{color:#dfe6f2;font-weight:400;font-size:clamp(11px,1.6vw,14px);margin-top:.15em}\n";
    out << "body.street.sm-play #st-score{display:block}\n";
    out << "body.street.sm-play #pad,body.street:not(.has-menu) #pad,body.street:not(.has-menu) "
           "#staticpad{position:fixed;z-index:3;top:auto;bottom:2.5vh;inset-inline:3vw;display:flex;"
           "flex-wrap:wrap;justify-content:center;gap:8px;max-width:none;margin:0}\n";
    out << "body.street.sm-play #pad .btn,body.street:not(.has-menu) #pad .btn,"
           "body.street:not(.has-menu) #staticpad .btn{min-width:54px;min-height:48px;padding:8px 14px;"
           "border-radius:14px;border:1px solid rgba(255,255,255,.22);background:rgba(10,14,22,.55);"
           "color:#fff;font-size:15px;font-weight:700;text-shadow:0 1px 3px #000;"
           "backdrop-filter:blur(4px);-webkit-backdrop-filter:blur(4px)}\n";
    out << "body.street.sm-play #pad .btn:first-child,body.street:not(.has-menu) #pad .btn:first-child"
           "{background:rgba(10,14,22,.55);color:#fff;box-shadow:none}\n";
    out << "body.street.sm-play #pad .btn::before,body.street:not(.has-menu) #pad .btn::before"
           "{display:none}\n";
    out << "body.street.has-menu #staticpad{display:none}\n";
    out << "body.street #look{position:fixed;inset:0;z-index:2;width:auto;max-width:none;height:auto;"
           "border:0;border-radius:0;margin:0;background:transparent;color:transparent;font-size:0;"
           "touch-action:none}\n";
    out << "#st-gear{position:fixed;bottom:8px;inset-inline-end:8px;z-index:5;width:40px;height:40px;"
           "border-radius:50%;border:1px solid rgba(255,255,255,.25);background:rgba(10,14,22,.55);"
           "color:#fff;font-size:18px;display:none;align-items:center;justify-content:center;"
           "cursor:pointer}\n";
    out << "body.street #st-gear{display:flex}\n";
    out << "body.street #music-control,body.street #ai-control{display:none;position:fixed;z-index:6;"
           "bottom:56px;inset-inline-end:10px;background:rgba(8,11,18,.92);border:1px solid rgba(255,255,255,.2);"
           "border-radius:10px;padding:8px 12px;max-width:86vw;font-size:13px;color:#dfe6f2}\n";
    out << "body.street.debug #music-control{display:block}\n";
    out << "body.street.debug #ai-control{display:block;bottom:126px}\n";
    out << "body.street.debug #stats{display:block;position:fixed;z-index:6;top:8px;inset-inline-start:8px;"
           "background:rgba(0,0,0,.7);padding:6px;border-radius:8px;max-width:90vw}\n";
    out << "body.street #benchlink{display:none}\n";
  }
  out << "</style>\n</head>\n<body" << (streetMenu ? " class=\"street\"" : "") << ">\n";
  // No poster attribute on purpose: a still poster frame is impossible to
  // tell apart from a video that failed to decode ("it is only a picture").
  // With no poster, a broken decode shows black and the watchdog below
  // gives up quickly instead of leaving a frozen image on screen.
  out << "<div id=\"splash\"><video id=\"introfilm\" playsinline autoplay muted preload=\"auto\">"
         "<source src=\"/intro.mp4\" type=\"video/mp4\"></video>"
         "<div id=\"skip\">رد کردن / SKIP</div></div>\n";
  out << "<h1>" << htmlEscape(title) << "</h1>\n";
  // A way IN to the editor. Without this the Workbench existed but there
  // was no route to it from the game page, so the only way to find it was
  // to already know the address — which is no use to anybody.
  if (showEditorLink) {
    out << "<a id=\"benchlink\" href=\"/bench\">&#9881; Editor &mdash; ویرایشگر</a>\n";
  }
  if (!hint.empty()) out << "<div class=\"hint\">" << htmlEscape(hint) << "</div>\n";
  out << "<img id=\"frame\" alt=\"engine frame\">\n<div id=\"stats\">waiting for first frame...</div>\n";
  out << "<div id=\"music-control\" hidden><label for=\"music-track\">موسیقی / Music: </label>"
         "<select id=\"music-mode\" aria-label=\"حالت موسیقی\"><option value=\"auto\">خودکار</option>"
         "<option value=\"manual\">دستی</option></select> <select id=\"music-track\"></select> "
         "<button id=\"music-toggle\">پخش / Play</button>"
         " <span id=\"music-status\"></span></div>\n";
  out << "<div id=\"ai-control\" hidden><label for=\"ai-mode\">هوش مصنوعی: </label>"
         "<select id=\"ai-mode\"><option value=\"code\">کد</option>"
         "<option value=\"neural\">شبکه عصبی (آزمایشی)</option></select> "
         "<span id=\"ai-model-control\" hidden><label for=\"ai-model\">مدل: </label>"
         "<select id=\"ai-model\"><option value=\"primary\">پایه</option>"
         "<option value=\"alternate\">دوم (آزمایشی)</option></select> </span>"
         "<span id=\"ai-status\" role=\"status\"></span></div>\n";
  out << "<div id=\"menutitle\"></div>\n";
  out << "<div id=\"pad\"></div>\n";  // dynamic menu buttons (from GET /menu)
  if (streetMenu) {
    // The street overlay: pure scenery (pointer-events none), the pads and
    // the look area sit above it. The emblems are the user's own SVG marks
    // at /emblem/*.svg — a missing file hides its <img>, and the wordmark
    // still stands, so a build without the SVGs degrades to clean type.
    out << "<div id=\"shade\"></div>\n";
    out << "<div id=\"streetui\">\n";
    out << "<div id=\"st-logo\"><img src=\"/emblem/kimia.svg\" alt=\"\" "
           "onerror=\"this.style.display='none'\"><div class=\"word\">KIMIA</div>"
           "<div class=\"game\" id=\"st-game\"></div><div class=\"mode\" id=\"st-mode\"></div></div>\n";
    out << "<div id=\"st-head\"></div>\n";
    out << "<div id=\"st-press\">برای شروع، «شروع بازی» را بزن</div>\n";
    out << "<div id=\"st-studio\"><img src=\"/emblem/studio.svg\" alt=\"\" "
           "onerror=\"this.style.display='none'\"><span>همهٔ حقوق محفوظ است —</span>"
           "<span dir=\"ltr\">© ۲۰۲۶ V2ZAS STUDIO</span>"
           "<span style=\"opacity:.75\">·</span><span dir=\"ltr\" style=\"opacity:.75\">KIMIA ENGINE</span></div>\n";
    out << "</div>\n";
    out << "<div id=\"st-score\"><div class=\"l1\" id=\"st-score1\"></div>"
           "<div class=\"l2\" id=\"st-score2\"></div></div>\n";
    out << "<div id=\"st-gear\">&#9881;</div>\n";
  }
  out << "<div id=\"staticpad\">\n";
  for (const PadButton& button : padButtons) {
    out << "<div class=\"btn\" data-key=\"" << htmlEscape(button.key) << "\" data-hold=\""
        << (button.hold ? "1" : "0") << "\">" << htmlEscape(button.label) << "</div>\n";
  }
  out << "</div>\n";
  out << "<div id=\"look\">drag here to look around</div>\n";
  out << "<script>\n";
  out << "function post(q){fetch('/input?'+q,{method:'POST'}).catch(function(){});}\n";
  out << "(function(){var box=document.getElementById('ai-control'),sel=document.getElementById('ai-mode'),"
         "modelBox=document.getElementById('ai-model-control'),model=document.getElementById('ai-model'),"
         "status=document.getElementById('ai-status'),busy=false,lastMode='code',lastModel='primary',network=false,version=0;"
         "function show(d){if(!d.ok)return;box.hidden=false;lastMode=d.mode;sel.value=d.mode;"
         "network=!!d.network;sel.options[1].disabled=!d.modelLoaded||network;"
         "modelBox.hidden=!d.alternateLoaded;lastModel=d.selectedModel||'primary';model.value=lastModel;"
         "model.disabled=busy||network;"
         "status.textContent=!d.modelLoaded?'مدل آموزش‌دیده بارگذاری نشده':"
         "(network?'در بازی شبکه‌ای فقط حالت کد فعال است':"
         "(d.mode==='neural'&&d.positionModelLoaded?'جاگیری عرضی پشتیبان: آزمایشی':''));}"
         "function refresh(){if(busy)return;var v=version;fetch('/api/game/ai',{cache:'no-store'})"
         ".then(function(r){return r.json();}).then(function(d){if(!busy&&v===version)show(d);}).catch(function(){});}"
         "function change(url){++version;busy=true;sel.disabled=true;model.disabled=true;"
         "fetch(url,{method:'POST'}).then(function(r){return r.json();}).then(function(d){if(d.ok)show(d);"
         "else {sel.value=lastMode;model.value=lastModel;status.textContent=d.error||'تغییر ناموفق بود';}})"
         ".catch(function(){sel.value=lastMode;model.value=lastModel;status.textContent='ارتباط با بازی قطع شد';})"
         ".finally(function(){busy=false;sel.disabled=false;model.disabled=network;});}"
         "sel.addEventListener('change',function(){change('/api/game/ai/set?mode='+encodeURIComponent(sel.value));});"
         "model.addEventListener('change',function(){change('/api/game/ai/model?model='+encodeURIComponent(model.value));});"
         "refresh();setInterval(refresh,5000);})();\n";
  // A hold belongs to the pointer that pressed it, not the element under a
  // later pointerup. Track ownership across both pads; multiple fingers on
  // the same key must not release it until the last owner releases.
  out << "var padPointers=new Map(),padHolds=new Map();\n";
  out << "function finishPadPointer(id,tap,e){\n";
  out << "  var p=padPointers.get(id);if(!p)return;padPointers.delete(id);\n";
  out << "  if(p.hold){var n=padHolds.get(p.key)-1;\n";
  out << "    if(n===0){padHolds.delete(p.key);post('key='+encodeURIComponent(p.key)+'&down=0');}\n";
  out << "    else padHolds.set(p.key,n);\n";
  out << "  }else if(tap&&e){var hit=document.elementFromPoint(e.clientX,e.clientY);\n";
  out << "    if(hit&&(hit===p.button||p.button.contains(hit))){post('tap='+encodeURIComponent(p.key));"
         "playSfx('click');}}\n";
  out << "}\n";
  out << "function releasePad(el){padPointers.forEach(function(p,id){if(!el||p.pad===el)finishPadPointer(id,false);});}\n";
  out << "function bindPad(el){\n";
  out << "  el.addEventListener('pointerdown',function(e){\n";
  out << "    var b=e.target.closest&&e.target.closest('.btn');if(!b||!el.contains(b)||padPointers.has(e.pointerId))return;\n";
  out << "    e.preventDefault();var k=b.getAttribute('data-key'),hold=b.getAttribute('data-hold')==='1';\n";
  out << "    if(!k)return;padPointers.set(e.pointerId,{pad:el,button:b,key:k,hold:hold});\n";
  out << "    if(hold){var n=padHolds.get(k)||0;padHolds.set(k,n+1);\n";
  out << "      if(n===0)post('key='+encodeURIComponent(k)+'&down=1');}\n";
  out << "    try{el.setPointerCapture(e.pointerId);}catch(ignore){}\n";
  out << "  });\n";
  out << "  el.addEventListener('lostpointercapture',function(e){finishPadPointer(e.pointerId,false);});\n";
  out << "}\n";
  out << "window.addEventListener('pointerup',function(e){finishPadPointer(e.pointerId,true,e);},true);\n";
  out << "window.addEventListener('pointercancel',function(e){finishPadPointer(e.pointerId,false);},true);\n";
  out << "window.addEventListener('blur',function(){releasePad(null);});\n";
  out << "document.addEventListener('visibilitychange',function(){if(document.hidden)releasePad(null);});\n";
  out << "bindPad(document.getElementById('staticpad'));\n";
  out << "bindPad(document.getElementById('pad'));\n";
  out << "function escAttr(s){return String(s).replace(/&/g,'&amp;').replace(/\"/g,'&quot;');}\n";
  out << "var lastMenu='';\n";
  out << "function showMenu(){\n";
  out << "  fetch('/menu').then(function(r){return r.json();}).then(function(m){\n";
  out << "    var title=document.getElementById('menutitle');\n";
  out << "    var pad=document.getElementById('pad');\n";
  out << "    var staticPad=document.getElementById('staticpad');\n";
  out << "    if(m&&m.title){\n";
  out << "      title.textContent=m.title;\n";
  out << "      title.style.display='block';\n";
  out << "      var html='';\n";
  out << "      var i;\n";
  out << "      for(i=0;i<m.holds.length;i++){\n";
  out << "        html+='<div class=\"btn\" data-key=\"'+escAttr(m.holds[i][1])+'\" data-hold=\"1\">'+escAttr(m.holds[i][0])+'</div>';\n";
  out << "      }\n";
  out << "      for(i=0;i<m.taps.length;i++){\n";
  out << "        html+='<div class=\"btn\" data-key=\"'+escAttr(m.taps[i][1])+'\" data-hold=\"0\">'+escAttr(m.taps[i][0])+'</div>';\n";
  out << "      }\n";
  out << "      if(html!==lastMenu){releasePad(pad);pad.innerHTML=html;lastMenu=html;}\n";
  out << "      releasePad(staticPad);pad.style.display='flex';\n";
  out << "      staticPad.style.display='none';\n";
  out << "    }else{\n";
  out << "      releasePad(pad);title.style.display='none';\n";
  out << "      pad.style.display='none';\n";
  out << "      staticPad.style.display='flex';\n";
  out << "    }\n";
  out << "  }).catch(function(){});\n";
  out << "}\n";
  out << "setInterval(showMenu,300);\n";
  out << "showMenu();\n";
  out << "var look=document.getElementById('look');\n";
  // One pointer owns the look gesture. Other fingers, including fingers on
  // the pad, must neither move the camera nor terminate this gesture.
  out << "var lookPointer=null,lastX=0,lastY=0;\n";
  out << "function finishLook(e){if(e.pointerId===lookPointer)lookPointer=null;}\n";
  out << "look.addEventListener('pointerdown',function(e){if(lookPointer!==null)return;\n";
  out << "  lookPointer=e.pointerId;lastX=e.clientX;lastY=e.clientY;\n";
  out << "  try{look.setPointerCapture(e.pointerId);}catch(ignore){}\n";
  out << "});\n";
  out << "look.addEventListener('pointermove',function(e){if(e.pointerId!==lookPointer)return;\n";
  out << "  var dx=e.clientX-lastX,dy=e.clientY-lastY;lastX=e.clientX;lastY=e.clientY;\n";
  out << "  post('lookX='+dx+'&lookY='+dy);\n";
  out << "});\n";
  out << "window.addEventListener('pointerup',finishLook,true);\n";
  out << "window.addEventListener('pointercancel',finishLook,true);\n";
  out << "look.addEventListener('lostpointercapture',finishLook);\n";
  out << "window.addEventListener('blur',function(){lookPointer=null;});\n";
  out << "document.addEventListener('visibilitychange',function(){if(document.hidden)lookPointer=null;});\n";
  out << "var img=document.getElementById('frame');\n";
  out << "setInterval(function(){img.src='/frame.jpg?t='+Date.now();},100);\n";
  // Intro film: shown once per tab, and only when /intro.mp4 really exists.
  // Any failure (404, codec, autoplay policy) just hides it and starts the
  // game, so the engine never gets stuck behind its own logo.
  out << "(function(){\n";
  out << "  var splash=document.getElementById('splash');\n";
  out << "  var film=document.getElementById('introfilm');\n";
  out << "  var skip=document.getElementById('skip');\n";
  out << "  function done(){splash.style.display='none';try{film.pause();}catch(e){}\n";
  out << "    try{sessionStorage.setItem('kimiaIntroSeen','1');}catch(e){}}\n";
  out << "  if(sessionStorage.getItem('kimiaIntroSeen')==='1'){return;}\n";
  out << "  fetch('/intro.mp4',{method:'HEAD'}).then(function(r){\n";
  out << "    if(!r.ok){return;}\n";
  out << "    splash.style.display='flex';\n";
  out << "    film.addEventListener('ended',done);\n";
  out << "    film.addEventListener('error',done);\n";
  out << "    skip.addEventListener('click',done);\n";
  out << "    splash.addEventListener('click',function(e){if(e.target!==skip){film.muted=false;"
         "film.play().catch(function(){});}});\n";
  out << "    film.play().catch(function(){});\n";
  // Watchdog: some phones accept the file but never actually decode it —
  // the picture freezes while the sound plays. If the clock has not moved
  // after 3 seconds, give up and start the game rather than showing the
  // user a still frame.
  out << "    var last=-1;\n";
  out << "    var stalls=0;\n";
  out << "    var watch=setInterval(function(){\n";
  out << "      if(splash.style.display==='none'){clearInterval(watch);return;}\n";
  out << "      var now=film.currentTime;\n";
  out << "      if(now>last+0.02){last=now;stalls=0;return;}\n";
  out << "      if(++stalls>=6){clearInterval(watch);done();}\n";
  out << "    },500);\n";
  out << "  }).catch(function(){});\n";
  out << "})();\n";
  out << "setInterval(function(){fetch('/stats').then(function(r){return r.text();}).then(function(t){"
         "document.getElementById('stats').textContent=t;}).catch(function(){});},500);\n";
  // Sound cues: /sound = "<seq> <name>"; a new seq plays /sfx/<name>. Browsers
  // only play after a user gesture, so cues before the first touch are skipped.
  out << "var sfxSeq=-1,sfxCache={},sfxArmed=false;\n";
  out << "function armSfx(){sfxArmed=true;}\n";
  out << "window.addEventListener('pointerdown',armSfx,{once:true});\n";
  out << "window.addEventListener('keydown',armSfx,{once:true});\n";
  out << "function playSfx(name){if(!sfxArmed)return;var a=sfxCache[name];"
         "if(!a){a=new Audio('/sfx/'+name);sfxCache[name]=a;}"
         "try{a.currentTime=0;a.play().catch(function(){});}catch(e){}}\n";
  out << "setInterval(function(){fetch('/sound').then(function(r){return r.text();}).then(function(t){\n";
  out << "  var sp=t.indexOf(' ');if(sp<0)return;var seq=parseInt(t.slice(0,sp),10);var name=t.slice(sp+1);\n";
  out << "  if(sfxSeq<0){sfxSeq=seq;return;}\n";  // first poll: sync, do not replay old cues
  out << "  if(seq!==sfxSeq){sfxSeq=seq;if(name)playSfx(name);}\n";
  out << "}).catch(function(){});},150);\n";
  if (streetMenu) {
    // The street menu's dresser: its own /menu poller, so the pad machinery
    // above stays exactly what every other page already tests. It only
    // toggles body classes and fills text — the layout itself is CSS.
    out << "(function(){var b=document.body,head=document.getElementById('st-head'),"
           "game=document.getElementById('st-game'),mode=document.getElementById('st-mode'),"
           "s1=document.getElementById('st-score1'),"
           "s2=document.getElementById('st-score2'),gear=document.getElementById('st-gear');\n";
    out << "if(gear)gear.addEventListener('click',function(){b.classList.toggle('debug');});\n";
    out << "function apply(){fetch('/menu').then(function(r){return r.json();}).then(function(m){\n";
    out << "  var kind=(m&&m.kind)||'',title=(m&&m.title)||'',name=(m&&m.game)||'';\n";
    out << "  b.classList.toggle('has-menu',!!title);\n";
    out << "  var play=(kind==='play');\n";
    out << "  b.classList.toggle('sm-play',play);\n";
    out << "  b.classList.toggle('sm-title',kind==='title');\n";
    out << "  b.classList.toggle('sm-menu',!play&&kind!=='title'&&!!title);\n";
    out << "  b.classList.toggle('sm-controls',kind==='controls');\n";
    out << "  b.classList.toggle('sm-pause',kind==='pause');\n";
    out << "  if(kind!=='title'&&head)head.textContent=title;\n";
    out << "  if(name&&game)game.textContent=name;\n";
    out << "  if(mode){var cut=title.indexOf(' \u2014 ');\n";
    out << "    mode.textContent=(kind==='title'&&cut>=0)?title.slice(cut+3):'';}\n";
    out << "  if(play){var parts=title.split(' \\u2014 ');\n";
    out << "    s1.textContent=parts.slice(0,2).join(' \\u2014 ')||title;\n";
    out << "    s2.textContent=parts.slice(2).join(' \\u2014 ');}\n";
    out << "}).catch(function(){});}\n";
    out << "setInterval(apply,300);apply();})();\n";
  }
  if (!keymapJs.empty()) out << keymapJs << '\n';
  out << "</script>\n<script src=\"/music/controller.js\"></script>\n</body>\n</html>\n";
  return out.str();
}

namespace {

bool readWholeFile(const std::string& path, std::vector<u8>& out) {
  std::ifstream file(path, std::ios::binary);
  if (!file) return false;
  out.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
  return !out.empty();
}

}  // namespace

bool loadIntroFrom(Server& server, const std::string& folder) {
  // The same film may sit next to the binary (a release package) or two
  // folders up (a build tree), so try the obvious places in order.
  // "-" is the explicit «no intro»: search nothing, find nothing.
  if (folder == "-") return false;
  // A folder the caller named is authoritative: if the film is not there,
  // that is the answer. Only the default (empty) search walks the usual
  // places, so a build tree and a release package both just work.
  std::vector<std::string> roots;
  if (!folder.empty()) {
    roots.push_back(folder);
  } else {
    roots.push_back("Branding");
    roots.push_back("../Branding");
    roots.push_back("../../Branding");
  }
  for (const std::string& root : roots) {
    std::vector<u8> film;
    if (!readWholeFile(root + "/kimia-intro.mp4", film)) continue;
    std::vector<u8> logo;
    readWholeFile(root + "/kimia-logo.png", logo);  // optional poster
    server.setIntro(std::move(film), std::move(logo));
    return true;
  }
  return false;
}

bool loadEmblemsFrom(Server& server, const std::string& folder) {
  // The street menu's two marks. Any *.svg in the folder counts: one whose
  // name mentions kimia is the game's emblem, one that mentions v2zas,
  // z2zas or studio is the studio's. Names are matched case-insensitively
  // and only in the folder itself — the icons arrive by hand, not by a
  // recursive hunt through somebody's disk.
  std::vector<std::string> roots;
  if (!folder.empty() && folder != "-") roots.push_back(folder);
  roots.push_back(".");
  roots.push_back("Branding");
  roots.push_back("assets");
  roots.push_back("..");
  roots.push_back("../..");
  std::string kimia;
  std::string studio;
  for (const std::string& root : roots) {
    std::error_code ec;
    std::filesystem::directory_iterator it(std::filesystem::u8path(root), ec), end;
    for (; !ec && it != end; it.increment(ec)) {
      std::error_code entryError;
      if (!it->is_regular_file(entryError) || entryError) continue;
      std::string name = it->path().filename().u8string();
      std::string lower = name;
      std::transform(lower.begin(), lower.end(), lower.begin(),
                     [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      if (lower.size() < 5U || lower.compare(lower.size() - 4U, 4U, ".svg") != 0) continue;
      const bool isKimia = lower.find("kimia") != std::string::npos;
      const bool isStudio = lower.find("v2zas") != std::string::npos ||
                            lower.find("z2zas") != std::string::npos ||
                            lower.find("studio") != std::string::npos;
      std::vector<u8> bytes;
      if (isKimia && kimia.empty() && readWholeFile(it->path().u8string(), bytes)) {
        kimia.assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
      } else if (isStudio && studio.empty() && readWholeFile(it->path().u8string(), bytes)) {
        studio.assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
      }
    }
    if (!kimia.empty() && !studio.empty()) break;  // both found in the first folder that has them
  }
  if (kimia.empty() && studio.empty()) return false;
  server.setEmblems(std::move(kimia), std::move(studio));
  return true;
}

}  // namespace web
}  // namespace kimia
