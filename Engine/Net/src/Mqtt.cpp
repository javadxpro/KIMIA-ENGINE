#include <kimia/Mqtt.h>

#include <algorithm>
#include <cstring>
#include <deque>

namespace kimia::net {

// --- In-memory pipe -------------------------------------------------------

namespace {

struct PipeCore {
  std::deque<u8> toA;
  std::deque<u8> toB;
  bool closed = false;
};

class PipeEnd final : public ByteStream {
 public:
  PipeEnd(std::shared_ptr<PipeCore> core, bool isA) : core_(std::move(core)), isA_(isA) {}
  // Dropping an end is a hang-up, as a socket's destructor would be: the
  // peer sees `closed()` and a broker fires the will.
  ~PipeEnd() override { core_->closed = true; }

  bool send(const u8* data, usize size) override {
    if (core_->closed) return false;
    std::deque<u8>& queue = isA_ ? core_->toB : core_->toA;
    queue.insert(queue.end(), data, data + size);
    return true;
  }
  usize receive(u8* out, usize capacity) override {
    std::deque<u8>& queue = isA_ ? core_->toA : core_->toB;
    const usize count = std::min(capacity, queue.size());
    for (usize i = 0; i < count; ++i) {
      out[i] = queue.front();
      queue.pop_front();
    }
    return count;
  }
  bool closed() const override { return core_->closed; }
  void close() override { core_->closed = true; }

 private:
  std::shared_ptr<PipeCore> core_;
  bool isA_;
};

constexpr usize kMaxRemainingLength = 268435455U;  // 4 bytes of 7 bits
constexpr u8 kProtocolLevel311 = 4U;
constexpr f64 kConnectTimeoutSeconds =
    10.0;  // CONNECT sent, no CONNACK (client); attached, no CONNECT (broker)

// Fixed-header flags.
constexpr u8 kFlagRetain = 0x01U;
constexpr u8 kFlagDup = 0x08U;
constexpr u8 kFlagsSubscribe = 0x02U;  // SUBSCRIBE/UNSUBSCRIBE/PUBREL carry 0b0010

u8 qosOf(u8 flags) { return static_cast<u8>((flags >> 1U) & 0x03U); }
u8 publishFlags(u8 qos, bool retain, bool dup) {
  u8 flags = static_cast<u8>((qos & 0x03U) << 1U);
  if (retain) flags = static_cast<u8>(flags | kFlagRetain);
  if (dup) flags = static_cast<u8>(flags | kFlagDup);
  return flags;
}

std::vector<u8> packetIdBody(u16 packetId) {
  std::vector<u8> body;
  putU16(body, packetId);
  return body;
}

// A PUBLISH frame for `message` at `qos` (the message's own qos is what the
// publisher asked; the broker may deliver lower).
std::vector<u8> publishFrame(const Message& message, u8 qos, u16 packetId, bool retain, bool dup) {
  std::vector<u8> body;
  putString(body, message.topic);
  if (qos > 0U) putU16(body, packetId);
  body.insert(body.end(), message.payload.begin(), message.payload.end());
  return framePacket(PacketType::Publish, publishFlags(qos, retain, dup), body);
}

// Decodes a PUBLISH body under `flags`. False on a truncated header.
bool parsePublish(const RawPacket& packet, Message& out, u16& packetId) {
  usize offset = 0;
  if (!getString(packet.body, offset, out.topic)) return false;
  out.qos = qosOf(packet.flags);
  out.retain = (packet.flags & kFlagRetain) != 0U;
  out.duplicate = (packet.flags & kFlagDup) != 0U;
  packetId = 0;
  if (out.qos > 0U && !getU16(packet.body, offset, packetId)) return false;
  out.payload.assign(packet.body.begin() + static_cast<std::ptrdiff_t>(offset), packet.body.end());
  return out.qos <= 2U;
}

// Flips the DUP bit on an already framed PUBLISH (first byte, bit 3).
void markDuplicate(std::vector<u8>& frame) {
  if (!frame.empty()) frame[0] = static_cast<u8>(frame[0] | kFlagDup);
}

std::vector<std::string> splitLevels(const std::string& text) {
  std::vector<std::string> levels;
  std::string current;
  for (const char c : text) {
    if (c == '/') {
      levels.push_back(current);
      current.clear();
    } else {
      current += c;
    }
  }
  levels.push_back(current);
  return levels;
}

}  // namespace

PipePair makePipe() {
  auto core = std::make_shared<PipeCore>();
  PipePair pair;
  pair.a = std::make_unique<PipeEnd>(core, true);
  pair.b = std::make_unique<PipeEnd>(core, false);
  return pair;
}

// --- Codec ------------------------------------------------------------------

void putU16(std::vector<u8>& out, u16 value) {
  out.push_back(static_cast<u8>(value >> 8U));
  out.push_back(static_cast<u8>(value & 0xFFU));
}

void putString(std::vector<u8>& out, const std::string& text) {
  const usize size = std::min<usize>(text.size(), 65535U);
  putU16(out, static_cast<u16>(size));
  out.insert(out.end(), text.begin(), text.begin() + static_cast<std::ptrdiff_t>(size));
}

bool getU16(const std::vector<u8>& body, usize& offset, u16& out) {
  if (offset + 2U > body.size()) return false;
  out = static_cast<u16>((static_cast<u16>(body[offset]) << 8U) | body[offset + 1U]);
  offset += 2U;
  return true;
}

bool getString(const std::vector<u8>& body, usize& offset, std::string& out) {
  u16 size = 0;
  if (!getU16(body, offset, size)) return false;
  if (offset + size > body.size()) return false;
  out.assign(reinterpret_cast<const char*>(body.data()) + offset, size);
  offset += size;
  return true;
}

std::vector<u8> framePacket(PacketType type, u8 flags, const std::vector<u8>& body) {
  std::vector<u8> frame;
  frame.reserve(body.size() + 5U);
  frame.push_back(static_cast<u8>((static_cast<unsigned>(type) << 4U) | (flags & 0x0FU)));
  usize remaining = std::min(body.size(), kMaxRemainingLength);
  do {
    u8 digit = static_cast<u8>(remaining % 128U);
    remaining /= 128U;
    if (remaining > 0U) digit = static_cast<u8>(digit | 0x80U);
    frame.push_back(digit);
  } while (remaining > 0U);
  frame.insert(frame.end(), body.begin(),
               body.begin() + static_cast<std::ptrdiff_t>(std::min(body.size(), kMaxRemainingLength)));
  return frame;
}

bool readPacket(std::vector<u8>& buffer, RawPacket& out, bool& malformed) {
  malformed = false;
  if (buffer.size() < 2U) return false;
  const u8 typeNibble = static_cast<u8>(buffer[0] >> 4U);
  if (typeNibble < 1U || typeNibble > 14U) {
    malformed = true;
    buffer.clear();
    return false;
  }
  usize remaining = 0;
  usize multiplier = 1;
  usize lengthBytes = 0;
  while (true) {
    if (1U + lengthBytes >= buffer.size()) return false;  // length field not complete yet
    const u8 digit = buffer[1U + lengthBytes];
    ++lengthBytes;
    remaining += static_cast<usize>(digit & 0x7FU) * multiplier;
    if ((digit & 0x80U) == 0U) break;
    if (lengthBytes == 4U) {
      malformed = true;
      buffer.clear();
      return false;
    }
    multiplier *= 128U;
  }
  const usize total = 1U + lengthBytes + remaining;
  if (buffer.size() < total) return false;
  out.type = static_cast<PacketType>(typeNibble);
  out.flags = static_cast<u8>(buffer[0] & 0x0FU);
  out.body.assign(buffer.begin() + static_cast<std::ptrdiff_t>(1U + lengthBytes),
                  buffer.begin() + static_cast<std::ptrdiff_t>(total));
  buffer.erase(buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(total));
  return true;
}

bool topicMatches(const std::string& filter, const std::string& topic) {
  if (filter.empty() || topic.empty()) return false;
  // A wildcard at the start never reaches a $-topic (broker-internal names).
  if (topic[0] == '$' && (filter[0] == '+' || filter[0] == '#')) return false;
  const std::vector<std::string> f = splitLevels(filter);
  const std::vector<std::string> t = splitLevels(topic);
  usize i = 0;
  for (; i < f.size(); ++i) {
    if (f[i] == "#") return true;  // matches the parent level too ("a/#" matches "a")
    if (i >= t.size()) return false;
    if (f[i] != "+" && f[i] != t[i]) return false;
  }
  return i == t.size();
}

bool validPublishTopic(const std::string& topic) {
  if (topic.empty() || topic.size() > 65535U) return false;
  for (const char c : topic) {
    if (c == '+' || c == '#' || c == '\0') return false;
  }
  return true;
}

bool validTopicFilter(const std::string& filter) {
  if (filter.empty() || filter.size() > 65535U) return false;
  if (filter.find('\0') != std::string::npos) return false;
  const std::vector<std::string> levels = splitLevels(filter);
  for (usize i = 0; i < levels.size(); ++i) {
    const std::string& level = levels[i];
    if (level == "+") continue;
    if (level == "#") {
      if (i + 1U != levels.size()) return false;  // only as the last level
      continue;
    }
    if (level.find('+') != std::string::npos || level.find('#') != std::string::npos) return false;
  }
  return true;
}

// --- Client ---------------------------------------------------------------

MqttClient::MqttClient() = default;
MqttClient::~MqttClient() = default;

void MqttClient::connect(std::unique_ptr<ByteStream> stream, const ConnectOptions& options, f64 now) {
  stream_ = std::move(stream);
  state_ = ClientState::Connecting;
  closeReason_ = CloseReason::None;
  connectReturnCode_ = 0;
  sessionPresent_ = false;
  inbox_.clear();
  unacked_.clear();
  keepAlive_ = static_cast<f64>(options.keepAliveSeconds);
  pingSentAt_ = -1.0;
  now_ = now;
  lastReceived_ = now;

  std::vector<u8> body;
  putString(body, "MQTT");
  body.push_back(kProtocolLevel311);
  u8 flags = 0;
  if (options.cleanSession) flags = static_cast<u8>(flags | 0x02U);
  if (options.hasWill) {
    flags = static_cast<u8>(flags | 0x04U | ((options.will.qos & 0x03U) << 3U));
    if (options.will.retain) flags = static_cast<u8>(flags | 0x20U);
  }
  if (!options.username.empty()) {
    flags = static_cast<u8>(flags | 0x80U);
    if (!options.password.empty()) flags = static_cast<u8>(flags | 0x40U);
  }
  body.push_back(flags);
  putU16(body, options.keepAliveSeconds);
  putString(body, options.clientId);
  if (options.hasWill) {
    putString(body, options.will.topic);
    putU16(body, static_cast<u16>(std::min<usize>(options.will.payload.size(), 65535U)));
    body.insert(body.end(), options.will.payload.begin(),
                options.will.payload.begin() +
                    static_cast<std::ptrdiff_t>(std::min<usize>(options.will.payload.size(), 65535U)));
  }
  if (!options.username.empty()) {
    putString(body, options.username);
    if (!options.password.empty()) putString(body, options.password);
  }
  sendFrame(framePacket(PacketType::Connect, 0, body), now);
}

void MqttClient::disconnect() {
  if (stream_ && state_ != ClientState::Closed) {
    const std::vector<u8> frame = framePacket(PacketType::Disconnect, 0, {});
    stream_->send(frame.data(), frame.size());
    stream_->close();
  }
  if (state_ != ClientState::Closed) closeReason_ = CloseReason::LocalDisconnect;
  state_ = ClientState::Closed;
  unacked_.clear();
}

void MqttClient::sendFrame(const std::vector<u8>& frame, f64 now) {
  if (!stream_) return;
  if (!stream_->send(frame.data(), frame.size())) {
    fail(CloseReason::TransportClosed);
    return;
  }
  lastSent_ = now;
}

void MqttClient::fail(CloseReason reason) {
  if (state_ == ClientState::Closed) return;
  state_ = ClientState::Closed;
  closeReason_ = reason;
  if (stream_) stream_->close();
  unacked_.clear();
}

u16 MqttClient::nextPacketId() {
  ++packetId_;
  if (packetId_ == 0U) packetId_ = 1U;
  return packetId_;
}

bool MqttClient::publish(const std::string& topic, const std::vector<u8>& payload, u8 qos, bool retain) {
  if (state_ != ClientState::Connected || !validPublishTopic(topic) || qos > 1U) return false;
  Message message;
  message.topic = topic;
  message.payload = payload;
  const u16 packetId = qos > 0U ? nextPacketId() : 0U;
  std::vector<u8> frame = publishFrame(message, qos, packetId, retain, false);
  sendFrame(frame, now_);
  if (qos > 0U && state_ == ClientState::Connected) {
    Pending pending;
    pending.packetId = packetId;
    pending.frame = std::move(frame);
    pending.sentAt = now_;
    unacked_.push_back(std::move(pending));
  }
  return state_ == ClientState::Connected;
}

bool MqttClient::publish(const std::string& topic, const std::string& payload, u8 qos, bool retain) {
  return publish(topic, std::vector<u8>(payload.begin(), payload.end()), qos, retain);
}

bool MqttClient::subscribe(const std::string& filter, u8 qos) {
  if (state_ != ClientState::Connected || !validTopicFilter(filter)) return false;
  std::vector<u8> body = packetIdBody(nextPacketId());
  putString(body, filter);
  body.push_back(static_cast<u8>(std::min<u8>(qos, 1U)));
  sendFrame(framePacket(PacketType::Subscribe, kFlagsSubscribe, body), now_);
  return state_ == ClientState::Connected;
}

bool MqttClient::unsubscribe(const std::string& filter) {
  if (state_ != ClientState::Connected || !validTopicFilter(filter)) return false;
  std::vector<u8> body = packetIdBody(nextPacketId());
  putString(body, filter);
  sendFrame(framePacket(PacketType::Unsubscribe, kFlagsSubscribe, body), now_);
  return state_ == ClientState::Connected;
}

void MqttClient::poll(f64 now) {
  now_ = now;
  if (!stream_ || state_ == ClientState::Idle || state_ == ClientState::Closed) return;
  // Drain the transport into the inbox and act on every complete packet.
  u8 chunk[4096];
  for (;;) {
    const usize got = stream_->receive(chunk, sizeof(chunk));
    if (got == 0U) break;
    inbox_.insert(inbox_.end(), chunk, chunk + got);
  }
  RawPacket packet;
  bool malformed = false;
  while (state_ != ClientState::Closed && readPacket(inbox_, packet, malformed)) {
    lastReceived_ = now;
    handlePacket(packet, now);
  }
  if (malformed) {
    fail(CloseReason::ProtocolError);
    return;
  }
  if (stream_->closed() && inbox_.empty()) {
    fail(CloseReason::TransportClosed);
    return;
  }
  if (state_ == ClientState::Connecting) {
    if (now - lastReceived_ > kConnectTimeoutSeconds) fail(CloseReason::KeepAliveTimeout);
    return;
  }
  // Keep-alive: ping when idle, give up when the broker stops answering.
  if (keepAlive_ > 0.0) {
    if (pingSentAt_ >= 0.0 && now - pingSentAt_ > keepAlive_) {
      fail(CloseReason::KeepAliveTimeout);
      return;
    }
    if (pingSentAt_ < 0.0 && now - lastSent_ >= keepAlive_ * 0.75) {
      sendFrame(framePacket(PacketType::PingReq, 0, {}), now);
      pingSentAt_ = now;
    }
  }
  // QoS 1 publishes the broker has not acknowledged go again, marked DUP.
  for (Pending& pending : unacked_) {
    if (now - pending.sentAt >= resendSeconds_) {
      markDuplicate(pending.frame);
      pending.sentAt = now;
      sendFrame(pending.frame, now);
      if (state_ == ClientState::Closed) return;
    }
  }
}

void MqttClient::handlePacket(const RawPacket& packet, f64 now) {
  switch (packet.type) {
    case PacketType::ConnAck: {
      if (packet.body.size() < 2U) {
        fail(CloseReason::ProtocolError);
        return;
      }
      sessionPresent_ = (packet.body[0] & 0x01U) != 0U;
      connectReturnCode_ = packet.body[1];
      if (connectReturnCode_ != 0U) {
        fail(CloseReason::Refused);
        return;
      }
      state_ = ClientState::Connected;
      return;
    }
    case PacketType::Publish: {
      Message message;
      u16 packetId = 0;
      if (!parsePublish(packet, message, packetId)) {
        fail(CloseReason::ProtocolError);
        return;
      }
      messages_.push_back(message);
      if (message.qos == 1U) sendFrame(framePacket(PacketType::PubAck, 0, packetIdBody(packetId)), now);
      if (message.qos == 2U) sendFrame(framePacket(PacketType::PubRec, 0, packetIdBody(packetId)), now);
      return;
    }
    case PacketType::PubRel: {
      usize offset = 0;
      u16 packetId = 0;
      if (getU16(packet.body, offset, packetId))
        sendFrame(framePacket(PacketType::PubComp, 0, packetIdBody(packetId)), now);
      return;
    }
    case PacketType::PubAck: {
      usize offset = 0;
      u16 packetId = 0;
      if (!getU16(packet.body, offset, packetId)) return;
      unacked_.erase(std::remove_if(unacked_.begin(), unacked_.end(),
                                    [packetId](const Pending& p) { return p.packetId == packetId; }),
                     unacked_.end());
      return;
    }
    case PacketType::SubAck: {
      // Packet id, then one return code per filter we asked for (we ask one
      // at a time, so one code).
      for (usize i = 2U; i < packet.body.size(); ++i) subscribeResults_.push_back(packet.body[i]);
      return;
    }
    case PacketType::UnsubAck:
    case PacketType::PubRec:
    case PacketType::PubComp: return;
    case PacketType::PingResp: pingSentAt_ = -1.0; return;
    case PacketType::Disconnect:
    case PacketType::Connect:
    case PacketType::Subscribe:
    case PacketType::Unsubscribe:
    case PacketType::PingReq: fail(CloseReason::ProtocolError); return;
  }
}

std::vector<Message> MqttClient::drainMessages() {
  std::vector<Message> out;
  out.swap(messages_);
  return out;
}

std::vector<u8> MqttClient::drainSubscribeResults() {
  std::vector<u8> out;
  out.swap(subscribeResults_);
  return out;
}

// --- Broker -----------------------------------------------------------------

MqttBroker::MqttBroker() = default;
MqttBroker::~MqttBroker() = default;

void MqttBroker::attach(std::unique_ptr<ByteStream> stream, f64 now) {
  auto session = std::make_unique<Session>();
  session->stream = std::move(stream);
  session->attachedAt = now;
  session->lastReceived = now;
  sessions_.push_back(std::move(session));
}

void MqttBroker::sendFrame(Session& session, const std::vector<u8>& frame) {
  if (session.dropped || !session.stream) return;
  if (!session.stream->send(frame.data(), frame.size())) session.dropped = true;
}

void MqttBroker::dropSession(Session& session, bool publishWill) {
  if (session.dropped) return;
  session.dropped = true;
  session.willDue = publishWill && session.connected && session.hasWill;
  if (session.stream) session.stream->close();
}

void MqttBroker::poll(f64 now) {
  // Read everyone first; routing a publish may write to any session.
  for (usize i = 0; i < sessions_.size(); ++i) {
    Session& session = *sessions_[i];
    if (session.dropped) continue;
    u8 chunk[4096];
    for (;;) {
      const usize got = session.stream->receive(chunk, sizeof(chunk));
      if (got == 0U) break;
      session.inbox.insert(session.inbox.end(), chunk, chunk + got);
    }
    RawPacket packet;
    bool malformed = false;
    while (!session.dropped && readPacket(session.inbox, packet, malformed)) {
      session.lastReceived = now;
      handlePacket(session, packet, now);
    }
    if (malformed) {
      dropSession(session, true);
      continue;
    }
    if (session.stream->closed() && session.inbox.empty()) {
      dropSession(session, true);  // vanished without DISCONNECT: the will fires
      continue;
    }
    if (!session.connected && now - session.attachedAt > kConnectTimeoutSeconds) {
      dropSession(session, false);
      continue;
    }
    if (session.connected && session.keepAlive > 0.0 &&
        now - session.lastReceived > session.keepAlive * 1.5) {
      dropSession(session, true);
      continue;
    }
    for (Outgoing& outgoing : session.unacked) {
      if (now - outgoing.sentAt >= resendSeconds_) {
        markDuplicate(outgoing.frame);
        outgoing.sentAt = now;
        sendFrame(session, outgoing.frame);
      }
    }
  }
  // Remove the dead, then fire their wills into the survivors.
  std::vector<Message> wills;
  for (auto it = sessions_.begin(); it != sessions_.end();) {
    Session& session = **it;
    if (!session.dropped) {
      ++it;
      continue;
    }
    if (session.willDue) {
      Message will;
      will.topic = session.will.topic;
      will.payload = session.will.payload;
      will.qos = session.will.qos;
      will.retain = session.will.retain;
      wills.push_back(std::move(will));
    }
    it = sessions_.erase(it);
  }
  for (const Message& will : wills) publish(will, now);
}

void MqttBroker::publish(const Message& message, f64 now) {
  if (!validPublishTopic(message.topic)) return;
  if (message.retain) {
    if (message.payload.empty()) {
      retained_.erase(message.topic);
    } else {
      retained_[message.topic] = message;
    }
  }
  route(message, now);
}

void MqttBroker::handlePacket(Session& session, const RawPacket& packet, f64 now) {
  if (!session.connected) {
    if (packet.type == PacketType::Connect) {
      handleConnect(session, packet, now);
    } else {
      dropSession(session, false);  // the first packet must be CONNECT
    }
    return;
  }
  switch (packet.type) {
    case PacketType::Publish: handlePublish(session, packet, now); return;
    case PacketType::PubAck: {
      usize offset = 0;
      u16 packetId = 0;
      if (!getU16(packet.body, offset, packetId)) return;
      session.unacked.erase(std::remove_if(session.unacked.begin(), session.unacked.end(),
                                           [packetId](const Outgoing& o) { return o.packetId == packetId; }),
                            session.unacked.end());
      return;
    }
    case PacketType::PubRel: {
      usize offset = 0;
      u16 packetId = 0;
      if (getU16(packet.body, offset, packetId))
        sendFrame(session, framePacket(PacketType::PubComp, 0, packetIdBody(packetId)));
      return;
    }
    case PacketType::Subscribe: handleSubscribe(session, packet, now); return;
    case PacketType::Unsubscribe: handleUnsubscribe(session, packet); return;
    case PacketType::PingReq: sendFrame(session, framePacket(PacketType::PingResp, 0, {})); return;
    case PacketType::Disconnect: dropSession(session, false); return;  // clean leave: no will
    case PacketType::PubRec:
    case PacketType::PubComp: return;
    case PacketType::Connect:  // a second CONNECT is a protocol error
    case PacketType::ConnAck:
    case PacketType::SubAck:
    case PacketType::UnsubAck:
    case PacketType::PingResp: dropSession(session, true); return;
  }
}

void MqttBroker::handleConnect(Session& session, const RawPacket& packet, f64 now) {
  usize offset = 0;
  std::string protocol;
  u16 keepAlive = 0;
  if (!getString(packet.body, offset, protocol) || offset + 4U > packet.body.size()) {
    dropSession(session, false);
    return;
  }
  const u8 level = packet.body[offset++];
  const u8 flags = packet.body[offset++];
  if (!getU16(packet.body, offset, keepAlive) || !getString(packet.body, offset, session.clientId)) {
    dropSession(session, false);
    return;
  }
  u8 returnCode = 0;
  if (protocol != "MQTT" || level != kProtocolLevel311) returnCode = 1U;  // unacceptable protocol
  const bool cleanSession = (flags & 0x02U) != 0U;
  if (session.clientId.empty()) {
    if (!cleanSession) returnCode = 2U;  // identifier rejected
    session.clientId =
        "anon-" + std::to_string(sessions_.size()) + "-" + std::to_string(static_cast<i64>(now * 1000.0));
  }
  session.hasWill = (flags & 0x04U) != 0U;
  if (session.hasWill) {
    u16 willSize = 0;
    if (!getString(packet.body, offset, session.will.topic) || !getU16(packet.body, offset, willSize) ||
        offset + willSize > packet.body.size()) {
      dropSession(session, false);
      return;
    }
    session.will.payload.assign(packet.body.begin() + static_cast<std::ptrdiff_t>(offset),
                                packet.body.begin() + static_cast<std::ptrdiff_t>(offset + willSize));
    offset += willSize;
    session.will.qos = static_cast<u8>((flags >> 3U) & 0x03U);
    session.will.retain = (flags & 0x20U) != 0U;
    if (!validPublishTopic(session.will.topic)) returnCode = 1U;
  }
  // Username/password are parsed for well-formedness and otherwise ignored:
  // a room is private by its code, not by a password this broker checks.
  if ((flags & 0x80U) != 0U) {
    std::string ignored;
    if (!getString(packet.body, offset, ignored)) returnCode = 4U;
    if ((flags & 0x40U) != 0U && !getString(packet.body, offset, ignored)) returnCode = 4U;
  }
  std::vector<u8> ack = {0U, returnCode};
  sendFrame(session, framePacket(PacketType::ConnAck, 0, ack));
  if (returnCode != 0U) {
    dropSession(session, false);
    return;
  }
  // A second connection with the same id replaces the first (spec 3.1.4).
  for (const auto& other : sessions_) {
    if (other.get() != &session && other->connected && !other->dropped &&
        other->clientId == session.clientId) {
      dropSession(*other, true);
    }
  }
  session.connected = true;
  session.keepAlive = static_cast<f64>(keepAlive);
  session.lastReceived = now;
}

void MqttBroker::handlePublish(Session& session, const RawPacket& packet, f64 now) {
  Message message;
  u16 packetId = 0;
  if (!parsePublish(packet, message, packetId) || !validPublishTopic(message.topic)) {
    dropSession(session, true);
    return;
  }
  if (message.qos == 1U) sendFrame(session, framePacket(PacketType::PubAck, 0, packetIdBody(packetId)));
  if (message.qos == 2U) sendFrame(session, framePacket(PacketType::PubRec, 0, packetIdBody(packetId)));
  if (trace_) trace_(session.clientId, message);
  publish(message, now);
}

void MqttBroker::handleSubscribe(Session& session, const RawPacket& packet, f64 now) {
  usize offset = 0;
  u16 packetId = 0;
  if (!getU16(packet.body, offset, packetId)) {
    dropSession(session, true);
    return;
  }
  std::vector<u8> codes;
  std::vector<std::string> accepted;
  while (offset < packet.body.size()) {
    std::string filter;
    if (!getString(packet.body, offset, filter) || offset >= packet.body.size()) {
      dropSession(session, true);
      return;
    }
    const u8 requested = static_cast<u8>(packet.body[offset++] & 0x03U);
    if (!validTopicFilter(filter) || requested > 2U) {
      codes.push_back(0x80U);
      continue;
    }
    const u8 granted = static_cast<u8>(std::min<u8>(requested, 1U));
    bool replaced = false;
    for (Subscription& existing : session.subscriptions) {
      if (existing.filter == filter) {
        existing.qos = granted;
        replaced = true;
      }
    }
    if (!replaced) session.subscriptions.push_back(Subscription{filter, granted});
    codes.push_back(granted);
    accepted.push_back(filter);
  }
  if (codes.empty()) {
    dropSession(session, true);  // a SUBSCRIBE with no filters is a protocol error
    return;
  }
  std::vector<u8> ack = packetIdBody(packetId);
  ack.insert(ack.end(), codes.begin(), codes.end());
  sendFrame(session, framePacket(PacketType::SubAck, 0, ack));
  // Retained state the new subscription covers goes out right away, flagged
  // as retained so the client can tell "old state" from "live".
  for (const std::string& filter : accepted) {
    for (const auto& entry : retained_) {
      if (!topicMatches(filter, entry.first)) continue;
      u8 qos = 0;
      for (const Subscription& subscription : session.subscriptions) {
        if (topicMatches(subscription.filter, entry.first)) qos = std::max(qos, subscription.qos);
      }
      Message copy = entry.second;
      copy.retain = true;
      deliver(session, copy, qos, now);
    }
  }
}

void MqttBroker::handleUnsubscribe(Session& session, const RawPacket& packet) {
  usize offset = 0;
  u16 packetId = 0;
  if (!getU16(packet.body, offset, packetId)) {
    dropSession(session, true);
    return;
  }
  while (offset < packet.body.size()) {
    std::string filter;
    if (!getString(packet.body, offset, filter)) break;
    session.subscriptions.erase(
        std::remove_if(session.subscriptions.begin(), session.subscriptions.end(),
                       [&filter](const Subscription& s) { return s.filter == filter; }),
        session.subscriptions.end());
  }
  sendFrame(session, framePacket(PacketType::UnsubAck, 0, packetIdBody(packetId)));
}

void MqttBroker::route(const Message& message, f64 now) {
  for (const auto& sessionPtr : sessions_) {
    Session& session = *sessionPtr;
    if (!session.connected || session.dropped) continue;
    bool matched = false;
    u8 qos = 0;
    for (const Subscription& subscription : session.subscriptions) {
      if (topicMatches(subscription.filter, message.topic)) {
        matched = true;
        qos = std::max(qos, subscription.qos);
      }
    }
    if (!matched) continue;
    Message live = message;
    live.retain = false;  // live delivery; only a new subscription sees retain=1
    deliver(session, live, qos, now);
  }
}

void MqttBroker::deliver(Session& session, const Message& message, u8 subscribedQos, f64 now) {
  const u8 qos = std::min(message.qos, subscribedQos);
  u16 packetId = 0;
  if (qos > 0U) {
    ++session.packetId;
    if (session.packetId == 0U) session.packetId = 1U;
    packetId = session.packetId;
  }
  std::vector<u8> frame = publishFrame(message, qos, packetId, message.retain, false);
  sendFrame(session, frame);
  if (qos > 0U && !session.dropped) {
    Outgoing outgoing;
    outgoing.packetId = packetId;
    outgoing.frame = std::move(frame);
    outgoing.sentAt = now;
    session.unacked.push_back(std::move(outgoing));
  }
}

std::vector<std::string> MqttBroker::clientIds() const {
  std::vector<std::string> ids;
  for (const auto& session : sessions_) {
    if (session->connected && !session->dropped) ids.push_back(session->clientId);
  }
  return ids;
}

void MqttBroker::clearRetained(const std::string& filter) {
  for (auto it = retained_.begin(); it != retained_.end();) {
    if (topicMatches(filter, it->first)) {
      it = retained_.erase(it);
    } else {
      ++it;
    }
  }
}

}  // namespace kimia::net
