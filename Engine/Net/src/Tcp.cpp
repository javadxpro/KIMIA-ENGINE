#include <kimia/Tcp.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cerrno>
#endif

#include <cstring>

namespace kimia::net {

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

SocketHandle toHandle(i64 handle) { return static_cast<SocketHandle>(handle); }

void closeHandle(SocketHandle socket) {
#ifdef _WIN32
  if (socket != kInvalidSocket) ::closesocket(socket);
#else
  if (socket != kInvalidSocket) ::close(socket);
#endif
}

bool setNonBlocking(SocketHandle socket) {
#ifdef _WIN32
  u_long mode = 1;
  return ::ioctlsocket(socket, FIONBIO, &mode) == 0;
#else
  const int flags = ::fcntl(socket, F_GETFL, 0);
  return flags >= 0 && ::fcntl(socket, F_SETFL, flags | O_NONBLOCK) == 0;
#endif
}

// The error of the last socket call, in the platform's own numbering.
int lastError() {
#ifdef _WIN32
  return ::WSAGetLastError();
#else
  return errno;
#endif
}

bool wouldBlock(int error) {
#ifdef _WIN32
  return error == WSAEWOULDBLOCK || error == WSAEINPROGRESS;
#else
  return error == EAGAIN || error == EWOULDBLOCK || error == EINPROGRESS || error == EINTR;
#endif
}

// Latency over throughput: a lobby or an input packet is a few dozen bytes
// and must not wait for Nagle to batch it.
void setNoDelay(SocketHandle socket) {
  const int one = 1;
#ifdef _WIN32
  ::setsockopt(socket, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&one), sizeof(one));
#else
  ::setsockopt(socket, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
#endif
}

// Is the socket writable right now (connect finished)? Zero timeout.
bool writableNow(SocketHandle socket) {
#ifdef _WIN32
  WSAPOLLFD descriptor{};
  descriptor.fd = socket;
  descriptor.events = POLLWRNORM;
  return ::WSAPoll(&descriptor, 1, 0) > 0 && (descriptor.revents & (POLLWRNORM | POLLERR | POLLHUP)) != 0;
#else
  pollfd descriptor{};
  descriptor.fd = socket;
  descriptor.events = POLLOUT;
  return ::poll(&descriptor, 1, 0) > 0 && (descriptor.revents & (POLLOUT | POLLERR | POLLHUP)) != 0;
#endif
}

// After a non-blocking connect became writable: did it succeed?
bool connectSucceeded(SocketHandle socket) {
  int error = 0;
  SocketLength size = sizeof(error);
#ifdef _WIN32
  if (::getsockopt(socket, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &size) != 0) return false;
#else
  if (::getsockopt(socket, SOL_SOCKET, SO_ERROR, &error, &size) != 0) return false;
#endif
  return error == 0;
}

std::string describe(const sockaddr* address, SocketLength length) {
  char host[NI_MAXHOST] = {0};
  char service[NI_MAXSERV] = {0};
  if (::getnameinfo(address, length, host, sizeof(host), service, sizeof(service),
                    NI_NUMERICHOST | NI_NUMERICSERV) != 0) {
    return "?";
  }
  return std::string(host) + ":" + service;
}

#ifndef _WIN32
constexpr int kSendFlags = MSG_NOSIGNAL;  // a dead peer must not SIGPIPE the game
#else
constexpr int kSendFlags = 0;
#endif

}  // namespace

bool startNetworking() {
#ifdef _WIN32
  static bool started = false;
  if (!started) {
    WSADATA data{};
    started = ::WSAStartup(MAKEWORD(2, 2), &data) == 0;
  }
  return started;
#else
  return true;
#endif
}

// --- TcpStream --------------------------------------------------------------

TcpStream::TcpStream(i64 handle, bool established, std::string peer)
    : handle_(handle), established_(established), peer_(std::move(peer)) {}

TcpStream::~TcpStream() { close(); }

std::unique_ptr<TcpStream> TcpStream::connect(const std::string& host, u16 port, std::string& error) {
  error.clear();
  if (!startNetworking()) {
    error = "networking unavailable";
    return nullptr;
  }
  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_protocol = IPPROTO_TCP;
  addrinfo* results = nullptr;
  const std::string service = std::to_string(port);
  if (::getaddrinfo(host.c_str(), service.c_str(), &hints, &results) != 0 || results == nullptr) {
    error = "cannot resolve " + host;
    return nullptr;
  }
  std::unique_ptr<TcpStream> stream;
  for (addrinfo* candidate = results; candidate != nullptr && !stream; candidate = candidate->ai_next) {
    const SocketHandle socket =
        ::socket(candidate->ai_family, candidate->ai_socktype, candidate->ai_protocol);
    if (socket == kInvalidSocket) continue;
    if (!setNonBlocking(socket)) {
      closeHandle(socket);
      continue;
    }
    setNoDelay(socket);
    const int result =
        ::connect(socket, candidate->ai_addr, static_cast<SocketLength>(candidate->ai_addrlen));
    if (result == 0) {
      stream.reset(
          new TcpStream(static_cast<i64>(socket), true,
                        describe(candidate->ai_addr, static_cast<SocketLength>(candidate->ai_addrlen))));
    } else if (wouldBlock(lastError())) {
      stream.reset(
          new TcpStream(static_cast<i64>(socket), false,
                        describe(candidate->ai_addr, static_cast<SocketLength>(candidate->ai_addrlen))));
    } else {
      closeHandle(socket);
    }
  }
  ::freeaddrinfo(results);
  if (!stream) error = "cannot connect to " + host + ":" + service;
  return stream;
}

bool TcpStream::pump() {
  if (closed_) return false;
  const SocketHandle socket = toHandle(handle_);
  if (!established_) {
    if (!writableNow(socket)) return true;  // still connecting
    if (!connectSucceeded(socket)) {
      close();
      return false;
    }
    established_ = true;
  }
  while (!outbox_.empty()) {
    const auto sent = ::send(socket, reinterpret_cast<const char*>(outbox_.data()),
#ifdef _WIN32
                             static_cast<int>(outbox_.size()),
#else
                             outbox_.size(),
#endif
                             kSendFlags);
    if (sent > 0) {
      outbox_.erase(outbox_.begin(), outbox_.begin() + static_cast<std::ptrdiff_t>(sent));
      continue;
    }
    if (sent < 0 && wouldBlock(lastError())) return true;  // kernel buffer full; try next poll
    close();
    return false;
  }
  return true;
}

bool TcpStream::send(const u8* data, usize size) {
  if (closed_) return false;
  outbox_.insert(outbox_.end(), data, data + size);
  return pump();
}

usize TcpStream::receive(u8* out, usize capacity) {
  if (closed_ || capacity == 0U) return 0U;
  if (!pump()) return 0U;
  if (!established_) return 0U;
  const auto got = ::recv(toHandle(handle_), reinterpret_cast<char*>(out),
#ifdef _WIN32
                          static_cast<int>(capacity),
#else
                          capacity,
#endif
                          0);
  if (got > 0) return static_cast<usize>(got);
  if (got == 0) {
    close();  // orderly shutdown by the peer
    return 0U;
  }
  if (!wouldBlock(lastError())) close();
  return 0U;
}

void TcpStream::close() {
  if (closed_) return;
  closed_ = true;
  closeHandle(toHandle(handle_));
  handle_ = -1;
  outbox_.clear();
}

// --- TcpListener ------------------------------------------------------------

TcpListener::TcpListener() = default;
TcpListener::~TcpListener() { close(); }

bool TcpListener::listen(const std::string& bindAddress, u16 port, std::string& error) {
  error.clear();
  close();
  if (!startNetworking()) {
    error = "networking unavailable";
    return false;
  }
  const SocketHandle socket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (socket == kInvalidSocket) {
    error = "cannot create socket";
    return false;
  }
  const int one = 1;
#ifdef _WIN32
  ::setsockopt(socket, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&one), sizeof(one));
#else
  ::setsockopt(socket, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
#endif
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_port = htons(port);
  if (bindAddress.empty() || bindAddress == "0.0.0.0") {
    address.sin_addr.s_addr = htonl(INADDR_ANY);
  } else if (::inet_pton(AF_INET, bindAddress.c_str(), &address.sin_addr) != 1) {
    closeHandle(socket);
    error = "bad bind address " + bindAddress;
    return false;
  }
  if (::bind(socket, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0 ||
      ::listen(socket, 16) != 0 || !setNonBlocking(socket)) {
    closeHandle(socket);
    error = "cannot listen on " + bindAddress + ":" + std::to_string(port);
    return false;
  }
  sockaddr_in bound{};
  SocketLength length = sizeof(bound);
  if (::getsockname(socket, reinterpret_cast<sockaddr*>(&bound), &length) == 0) port_ = ntohs(bound.sin_port);
  handle_ = static_cast<i64>(socket);
  return true;
}

std::unique_ptr<TcpStream> TcpListener::accept() {
  if (handle_ < 0) return nullptr;
  sockaddr_storage peer{};
  SocketLength length = sizeof(peer);
  const SocketHandle socket = ::accept(toHandle(handle_), reinterpret_cast<sockaddr*>(&peer), &length);
  if (socket == kInvalidSocket) return nullptr;
  if (!setNonBlocking(socket)) {
    closeHandle(socket);
    return nullptr;
  }
  setNoDelay(socket);
  return std::unique_ptr<TcpStream>(new TcpStream(
      static_cast<i64>(socket), true, describe(reinterpret_cast<const sockaddr*>(&peer), length)));
}

void TcpListener::close() {
  if (handle_ < 0) return;
  closeHandle(toHandle(handle_));
  handle_ = -1;
  port_ = 0;
}

}  // namespace kimia::net
