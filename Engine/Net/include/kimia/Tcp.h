#pragma once

#include <kimia/Mqtt.h>

#include <memory>
#include <string>

// Non-blocking TCP for the MQTT client and the embedded broker. POSIX
// sockets (Linux, Android, Termux, macOS) and Winsock behind one face; the
// game loop polls, nothing here ever blocks it — except name resolution in
// TcpStream::connect, which runs once when a player taps "join".
namespace kimia::net {

class TcpStream final : public ByteStream {
 public:
  ~TcpStream() override;
  TcpStream(const TcpStream&) = delete;
  TcpStream& operator=(const TcpStream&) = delete;

  // Resolves `host` (name or literal IPv4/IPv6) and starts a non-blocking
  // connect. Null with `error` set when nothing could even be attempted;
  // otherwise bytes sent before the handshake completes are queued and
  // flushed as soon as the socket is writable. A refused or unreachable
  // connect surfaces later as `closed()`.
  static std::unique_ptr<TcpStream> connect(const std::string& host, u16 port, std::string& error);

  bool send(const u8* data, usize size) override;
  usize receive(u8* out, usize capacity) override;
  bool closed() const override { return closed_; }
  void close() override;

  // True once the connect handshake finished (or was never needed, for an
  // accepted socket).
  bool established() const { return established_; }
  // The peer as "address:port", for the lobby's "who is here" list.
  const std::string& peerName() const { return peer_; }

 private:
  friend class TcpListener;
  TcpStream(i64 handle, bool established, std::string peer);
  // Advances a pending connect and drains the outbox; false when the
  // socket died.
  bool pump();

  i64 handle_;  // platform socket cast to a wide integer so the header stays platform-free
  bool established_;
  bool closed_ = false;
  std::string peer_;
  std::vector<u8> outbox_;
};

// A listening socket the host's embedded broker accepts rooms on (the
// hotspot case). Port 0 picks a free port; `port()` tells which.
class TcpListener {
 public:
  TcpListener();
  ~TcpListener();
  TcpListener(const TcpListener&) = delete;
  TcpListener& operator=(const TcpListener&) = delete;

  bool listen(const std::string& bindAddress, u16 port, std::string& error);
  // One pending connection, or null when none is waiting (never blocks).
  std::unique_ptr<TcpStream> accept();
  bool listening() const { return handle_ >= 0; }
  u16 port() const { return port_; }
  void close();

 private:
  i64 handle_ = -1;
  u16 port_ = 0;
};

// Winsock needs a one-time start on Windows; a no-op elsewhere. Safe to call
// more than once.
bool startNetworking();

}  // namespace kimia::net
