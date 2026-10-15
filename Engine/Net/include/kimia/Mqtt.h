#pragma once

#include <kimia/Types.h>

#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

// MQTT 3.1.1 for KIMIA: a wire codec, a non-blocking client and a small
// broker, all headless and all driven by an explicit clock, so a whole
// session can be tested in-process and stepped frame by frame.
//
// Why MQTT for a game. Every phone in a street match is behind a mobile
// carrier's NAT and cannot accept a connection; a broker turns the problem
// around — everybody dials OUT to one address and the broker fans messages
// back. That is exactly the "dumb relay" the online design needs, except it
// already exists everywhere: any Mosquitto on any cheap VPS, the public test
// brokers for a quick game, or — on a hotspot with no internet at all — the
// MqttBroker below running inside the host's own phone. One client code
// path for all three.
//
// What is implemented, deliberately: CONNECT/CONNACK with keep-alive, clean
// session and Last Will; PUBLISH at QoS 0 and QoS 1 (PUBACK, re-send with
// DUP); SUBSCRIBE/UNSUBSCRIBE with `+`/`#` filters; retained messages;
// PING. Not implemented: QoS 2 (nothing in a match needs exactly-once that
// badly), persistent sessions (every client reconnects clean and re-reads
// the retained room state), TLS (a domestic broker on a hotspot or a VPS is
// the deployment; a TLS stream can be slotted in behind ByteStream later).
namespace kimia::net {

// --- Byte transport -------------------------------------------------------

// A full-duplex byte pipe with non-blocking ends: a TCP socket in production
// (Tcp.h), an in-memory pair in tests and for the host's own connection to
// the broker it embeds.
class ByteStream {
 public:
  virtual ~ByteStream() = default;
  // Queues bytes for the peer. False when the stream is closed.
  virtual bool send(const u8* data, usize size) = 0;
  // Moves up to `capacity` received bytes into `out`; 0 when nothing is
  // pending (never blocks).
  virtual usize receive(u8* out, usize capacity) = 0;
  // Nothing more will ever arrive: the peer closed or the socket failed.
  // Bytes already received are still readable.
  virtual bool closed() const = 0;
  virtual void close() = 0;
};

// Two in-memory streams wired to each other: what one sends, the other
// receives. Owned by whoever holds the two ends; closing either end closes
// the pair for new bytes (pending bytes still drain).
struct PipePair {
  std::unique_ptr<ByteStream> a;
  std::unique_ptr<ByteStream> b;
};
PipePair makePipe();

// --- Wire codec -----------------------------------------------------------

enum class PacketType : u8 {
  Connect = 1,
  ConnAck = 2,
  Publish = 3,
  PubAck = 4,
  PubRec = 5,
  PubRel = 6,
  PubComp = 7,
  Subscribe = 8,
  SubAck = 9,
  Unsubscribe = 10,
  UnsubAck = 11,
  PingReq = 12,
  PingResp = 13,
  Disconnect = 14,
};

// One control packet as it crosses the wire: fixed-header type and flags,
// and the remaining bytes (variable header + payload) undecoded.
struct RawPacket {
  PacketType type = PacketType::Disconnect;
  u8 flags = 0;
  std::vector<u8> body;
};

// Pulls one complete packet off the front of `buffer`. Returns false when
// the buffer holds less than a whole packet (nothing consumed) — the caller
// keeps appending and asks again. `malformed` is set (and the buffer
// cleared) on a fixed header that cannot be valid, which a peer treats as a
// protocol error and closes.
bool readPacket(std::vector<u8>& buffer, RawPacket& out, bool& malformed);

// Frames `body` under the fixed header for `type`/`flags`, including the
// variable-length remaining-length field.
std::vector<u8> framePacket(PacketType type, u8 flags, const std::vector<u8>& body);

// Big-endian helpers the codec is built from; public because the broker,
// the client and the tests all speak the same bytes.
void putU16(std::vector<u8>& out, u16 value);
void putString(std::vector<u8>& out, const std::string& text);
bool getU16(const std::vector<u8>& body, usize& offset, u16& out);
bool getString(const std::vector<u8>& body, usize& offset, std::string& out);

// A message as applications see it on both sides.
struct Message {
  std::string topic;
  std::vector<u8> payload;
  u8 qos = 0;
  bool retain = false;
  bool duplicate = false;
};

// MQTT topic-filter matching: `+` is one level, `#` is the rest, and a
// filter that starts with a wildcard never matches a `$`-topic (spec 4.7).
bool topicMatches(const std::string& filter, const std::string& topic);
// A topic a message may be PUBLISHED to: non-empty, no wildcards, no NUL.
bool validPublishTopic(const std::string& topic);
// A topic filter a client may SUBSCRIBE with: `+` only as a whole level,
// `#` only as the last level.
bool validTopicFilter(const std::string& filter);

// --- Client ---------------------------------------------------------------

struct WillMessage {
  std::string topic;
  std::vector<u8> payload;
  u8 qos = 0;
  bool retain = false;
};

struct ConnectOptions {
  std::string clientId;  // unique per broker; the lobby derives it from a random token
  u16 keepAliveSeconds = 20;
  bool cleanSession = true;
  std::string username;  // empty = none
  std::string password;
  bool hasWill = false;
  WillMessage will;
};

enum class ClientState { Idle, Connecting, Connected, Closed };

// Why the connection ended (or never began).
enum class CloseReason {
  None,
  LocalDisconnect,   // we sent DISCONNECT
  Refused,           // CONNACK return code != 0; see `connectReturnCode()`
  TransportClosed,   // the stream closed under us
  ProtocolError,     // the broker sent something malformed
  KeepAliveTimeout,  // no PINGRESP in time
};

// A non-blocking MQTT client over any ByteStream. Call `poll(now)` once per
// frame: it flushes writes, parses whatever arrived, acknowledges QoS 1,
// keeps the connection alive and re-sends unacknowledged publishes. All
// time is the caller's clock in seconds (monotonic, any origin).
class MqttClient {
 public:
  MqttClient();
  ~MqttClient();
  MqttClient(const MqttClient&) = delete;
  MqttClient& operator=(const MqttClient&) = delete;

  // Takes the stream (already connecting or connected at the byte level)
  // and sends CONNECT. The session is Connecting until CONNACK arrives.
  void connect(std::unique_ptr<ByteStream> stream, const ConnectOptions& options, f64 now);
  // Sends DISCONNECT and closes the stream; the will is NOT published.
  void disconnect();

  ClientState state() const { return state_; }
  bool connected() const { return state_ == ClientState::Connected; }
  CloseReason closeReason() const { return closeReason_; }
  u8 connectReturnCode() const { return connectReturnCode_; }
  bool sessionPresent() const { return sessionPresent_; }

  // QoS 0 is fire-and-forget; QoS 1 is kept until the broker acknowledges
  // it and re-sent (DUP) every `resendSeconds` meanwhile. Returns false when
  // not connected or the topic is invalid. An empty payload with `retain`
  // clears the retained message on the broker.
  bool publish(const std::string& topic, const std::vector<u8>& payload, u8 qos = 0, bool retain = false);
  bool publish(const std::string& topic, const std::string& payload, u8 qos = 0, bool retain = false);
  bool subscribe(const std::string& filter, u8 qos = 0);
  bool unsubscribe(const std::string& filter);

  void poll(f64 now);

  // Messages delivered since the last drain, in arrival order.
  std::vector<Message> drainMessages();
  // Granted QoS per completed subscribe (0x80 = refused), in SUBACK order.
  std::vector<u8> drainSubscribeResults();

  // QoS 1 publishes still waiting for PUBACK.
  usize pendingAcks() const { return unacked_.size(); }
  void setResendSeconds(f64 seconds) { resendSeconds_ = seconds; }

 private:
  struct Pending {
    u16 packetId = 0;
    std::vector<u8> frame;  // the PUBLISH as first sent (DUP set on re-send)
    f64 sentAt = 0.0;
  };

  void sendFrame(const std::vector<u8>& frame, f64 now);
  void handlePacket(const RawPacket& packet, f64 now);
  void fail(CloseReason reason);
  u16 nextPacketId();

  std::unique_ptr<ByteStream> stream_;
  ClientState state_ = ClientState::Idle;
  CloseReason closeReason_ = CloseReason::None;
  u8 connectReturnCode_ = 0;
  bool sessionPresent_ = false;
  std::vector<u8> inbox_;
  std::vector<Message> messages_;
  std::vector<u8> subscribeResults_;
  std::deque<Pending> unacked_;
  u16 packetId_ = 0;
  f64 keepAlive_ = 20.0;
  f64 now_ = 0.0;  // the caller's clock as of the last connect()/poll()
  f64 lastSent_ = 0.0;
  f64 lastReceived_ = 0.0;
  f64 pingSentAt_ = -1.0;  // < 0 = no PINGREQ outstanding
  f64 resendSeconds_ = 5.0;
};

// --- Broker ---------------------------------------------------------------

// A small broker: enough of MQTT 3.1.1 for a match room, in one object the
// host polls from its game loop. It never blocks; every connection is a
// ByteStream it was handed (a TcpListener's accepted sockets on a hotspot,
// one end of a PipePair for the host's own client in the same process).
//
// Sessions are always clean: the broker keeps no queue for a client that is
// gone. It does keep retained messages and a Last Will per connection.
class MqttBroker {
 public:
  MqttBroker();
  ~MqttBroker();
  MqttBroker(const MqttBroker&) = delete;
  MqttBroker& operator=(const MqttBroker&) = delete;

  // Adopts a freshly accepted connection; the peer must send CONNECT first.
  void attach(std::unique_ptr<ByteStream> stream, f64 now);
  void poll(f64 now);

  // Also lets the host inject a message as if a client published it
  // (nothing subscribes to it locally without a client, so the normal path
  // is a client; this exists for tests and tooling).
  void publish(const Message& message, f64 now);

  usize connectionCount() const { return sessions_.size(); }
  usize retainedCount() const { return retained_.size(); }
  // Client ids currently connected, in connection order.
  std::vector<std::string> clientIds() const;
  // Hook for tooling: every PUBLISH the broker accepted.
  void setTrace(std::function<void(const std::string& clientId, const Message&)> trace) {
    trace_ = std::move(trace);
  }
  // Clears retained messages under a topic filter (e.g. a room that ended).
  void clearRetained(const std::string& filter);

 private:
  struct Subscription {
    std::string filter;
    u8 qos = 0;
  };
  struct Outgoing {
    u16 packetId = 0;
    std::vector<u8> frame;
    f64 sentAt = 0.0;
  };
  struct Session {
    std::unique_ptr<ByteStream> stream;
    std::string clientId;
    bool connected = false;  // CONNECT accepted
    bool hasWill = false;
    WillMessage will;
    f64 keepAlive = 0.0;  // seconds; 0 = never times out
    f64 lastReceived = 0.0;
    f64 attachedAt = 0.0;
    std::vector<u8> inbox;
    std::vector<Subscription> subscriptions;
    std::deque<Outgoing> unacked;
    u16 packetId = 0;
    bool dropped = false;  // marked for removal at the end of poll
    bool willDue = false;  // closed without DISCONNECT: publish the will
  };

  void handlePacket(Session& session, const RawPacket& packet, f64 now);
  void handleConnect(Session& session, const RawPacket& packet, f64 now);
  void handlePublish(Session& session, const RawPacket& packet, f64 now);
  void handleSubscribe(Session& session, const RawPacket& packet, f64 now);
  void handleUnsubscribe(Session& session, const RawPacket& packet);
  void route(const Message& message, f64 now);
  void deliver(Session& session, const Message& message, u8 qos, f64 now);
  void dropSession(Session& session, bool publishWill);
  static void sendFrame(Session& session, const std::vector<u8>& frame);

  std::vector<std::unique_ptr<Session>> sessions_;
  std::map<std::string, Message> retained_;
  std::function<void(const std::string&, const Message&)> trace_;
  f64 resendSeconds_ = 5.0;
};

}  // namespace kimia::net
