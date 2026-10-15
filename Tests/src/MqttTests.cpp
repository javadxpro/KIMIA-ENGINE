// Net suite: the MQTT codec against the 3.1.1 wire format, the client and
// the broker talking through in-memory pipes with a hand-driven clock, and
// one real TCP loopback.
#include <kimia/Mqtt.h>
#include <kimia/Tcp.h>
#include <kimia_test.h>

#include <cstdio>
#include <ctime>
#include <memory>
#include <string>
#include <vector>

using kimia::u8;
using kimia::u16;
using kimia::usize;
using kimia::f64;
using kimia::net::ByteStream;
using kimia::net::CloseReason;
using kimia::net::ConnectOptions;
using kimia::net::Message;
using kimia::net::MqttBroker;
using kimia::net::MqttClient;
using kimia::net::PacketType;
using kimia::net::PipePair;
using kimia::net::RawPacket;
using kimia::net::framePacket;
using kimia::net::makePipe;
using kimia::net::readPacket;
using kimia::net::topicMatches;
using kimia::net::validPublishTopic;
using kimia::net::validTopicFilter;

namespace {

std::string text(const Message& message) {
  return std::string(message.payload.begin(), message.payload.end());
}

// A broker with one client wired through a pipe; `step` polls both in the
// order the host's loop does.
struct Room {
  MqttBroker broker;
  f64 now = 0.0;

  void attach(MqttClient& client, const std::string& id, u16 keepAlive = 20, bool withWill = false) {
    PipePair pipe = makePipe();
    broker.attach(std::move(pipe.a), now);
    ConnectOptions options;
    options.clientId = id;
    options.keepAliveSeconds = keepAlive;
    if (withWill) {
      options.hasWill = true;
      options.will.topic = "room/presence/" + id;
      options.will.payload = {'0'};
      options.will.retain = true;
      options.will.qos = 1;
    }
    client.connect(std::move(pipe.b), options, now);
  }
  void step(std::vector<MqttClient*> clients, f64 dt = 1.0 / 60.0) {
    now += dt;
    broker.poll(now);
    for (MqttClient* client : clients) client->poll(now);
    broker.poll(now);  // acknowledge what the clients just sent, same frame
    for (MqttClient* client : clients) client->poll(now);
  }
};

}  // namespace

// --- Codec ------------------------------------------------------------------

KIMIA_TEST(mqtt_fixed_header_encodes_remaining_length_like_the_spec) {
  // Spec 2.2.3: 0..127 in one byte, 128..16383 in two, continuation bit 0x80.
  const std::vector<u8> small = framePacket(PacketType::PingReq, 0, {});
  KIMIA_REQUIRE(small.size() == 2U && small[0] == 0xC0U && small[1] == 0x00U);
  std::vector<u8> body(321U, 0xAAU);
  const std::vector<u8> framed = framePacket(PacketType::Publish, 0x03U, body);
  KIMIA_REQUIRE(framed[0] == 0x33U);                        // PUBLISH with QoS 1 + RETAIN
  KIMIA_REQUIRE(framed[1] == 0xC1U && framed[2] == 0x02U);  // 321 = 0x41 + 2*128
  KIMIA_REQUIRE(framed.size() == 3U + 321U);
  std::vector<u8> buffer = framed;
  RawPacket packet;
  bool malformed = true;
  KIMIA_REQUIRE(readPacket(buffer, packet, malformed));
  KIMIA_REQUIRE(!malformed && packet.type == PacketType::Publish && packet.flags == 0x03U);
  KIMIA_REQUIRE(packet.body.size() == 321U && buffer.empty());
}

KIMIA_TEST(mqtt_read_packet_waits_for_whole_packets_and_rejects_garbage) {
  const std::vector<u8> frame = framePacket(PacketType::PubAck, 0, {0x00U, 0x07U});
  std::vector<u8> buffer(frame.begin(), frame.begin() + 3);  // one byte short
  RawPacket packet;
  bool malformed = true;
  KIMIA_REQUIRE(!readPacket(buffer, packet, malformed));
  KIMIA_REQUIRE(!malformed && buffer.size() == 3U);  // nothing consumed
  buffer.push_back(frame[3]);
  buffer.insert(buffer.end(), frame.begin(), frame.end());  // and a second packet behind it
  KIMIA_REQUIRE(readPacket(buffer, packet, malformed) && packet.type == PacketType::PubAck);
  KIMIA_REQUIRE(buffer.size() == frame.size());
  KIMIA_REQUIRE(readPacket(buffer, packet, malformed) && buffer.empty());
  std::vector<u8> garbage = {0x00U, 0x00U};  // type 0 is reserved
  KIMIA_REQUIRE(!readPacket(garbage, packet, malformed) && malformed && garbage.empty());
  std::vector<u8> endless = {0xC0U, 0x80U, 0x80U, 0x80U, 0x80U};  // five length bytes
  KIMIA_REQUIRE(!readPacket(endless, packet, malformed) && malformed);
}

KIMIA_TEST(mqtt_topic_filters_match_like_the_spec) {
  KIMIA_REQUIRE(topicMatches("a/b/c", "a/b/c"));
  KIMIA_REQUIRE(!topicMatches("a/b", "a/b/c"));
  KIMIA_REQUIRE(topicMatches("a/+/c", "a/b/c"));
  KIMIA_REQUIRE(!topicMatches("a/+/c", "a/b/d/c"));
  KIMIA_REQUIRE(topicMatches("a/#", "a/b/c"));
  KIMIA_REQUIRE(topicMatches("a/#", "a"));  // spec 4.7.1.2: the parent level too
  KIMIA_REQUIRE(topicMatches("#", "anything/at/all"));
  KIMIA_REQUIRE(!topicMatches("#", "$SYS/broker"));  // wildcards skip $-topics
  KIMIA_REQUIRE(topicMatches("$SYS/#", "$SYS/broker"));
  KIMIA_REQUIRE(topicMatches("kimia/street/K7H3PX/join/+", "kimia/street/K7H3PX/join/kimia-abc"));
  KIMIA_REQUIRE(!topicMatches("kimia/street/K7H3PX/join/+", "kimia/street/K7H3PX/cmd/kimia-abc"));
  KIMIA_REQUIRE(validPublishTopic("a/b") && !validPublishTopic("a/+") && !validPublishTopic(""));
  KIMIA_REQUIRE(validTopicFilter("a/+/#") && !validTopicFilter("a/#/b") && !validTopicFilter("a+/b"));
}

// --- Client <-> broker ------------------------------------------------------

KIMIA_TEST(mqtt_client_connects_subscribes_and_receives_a_publish) {
  Room room;
  MqttClient alice;
  MqttClient bob;
  room.attach(alice, "alice");
  room.attach(bob, "bob");
  room.step({&alice, &bob});
  KIMIA_REQUIRE(alice.connected() && bob.connected());
  KIMIA_REQUIRE(room.broker.connectionCount() == 2U);
  KIMIA_REQUIRE(bob.subscribe("room/chat", 1));
  room.step({&alice, &bob});
  const std::vector<u8> granted = bob.drainSubscribeResults();
  KIMIA_REQUIRE(granted.size() == 1U && granted[0] == 1U);
  KIMIA_REQUIRE(alice.publish("room/chat", std::string("salam"), 0));
  room.step({&alice, &bob});
  const std::vector<Message> got = bob.drainMessages();
  KIMIA_REQUIRE(got.size() == 1U && got[0].topic == "room/chat" && text(got[0]) == "salam");
  KIMIA_REQUIRE(got[0].qos == 0U && !got[0].retain);
  KIMIA_REQUIRE(alice.drainMessages().empty());  // the publisher is not subscribed
}

KIMIA_TEST(mqtt_qos1_is_acknowledged_both_ways_and_resent_when_not) {
  Room room;
  MqttClient alice;
  MqttClient bob;
  room.attach(alice, "alice");
  room.attach(bob, "bob");
  room.step({&alice, &bob});
  bob.subscribe("room/state", 1);
  room.step({&alice, &bob});
  alice.publish("room/state", std::string("v1"), 1);
  KIMIA_REQUIRE(alice.pendingAcks() == 1U);
  room.step({&alice, &bob});
  KIMIA_REQUIRE(alice.pendingAcks() == 0U);  // PUBACK came back
  std::vector<Message> got = bob.drainMessages();
  KIMIA_REQUIRE(got.size() == 1U && got[0].qos == 1U && !got[0].duplicate);
  // Now a publish whose ack never arrives: the broker is not polled, so the
  // client re-sends with DUP after its resend interval. DUP is a per-hop
  // flag: the broker sees it on the second copy, the subscriber never does.
  std::vector<Message> seenByBroker;
  room.broker.setTrace([&seenByBroker](const std::string&, const Message& m) { seenByBroker.push_back(m); });
  alice.setResendSeconds(2.0);
  alice.publish("room/state", std::string("v2"), 1);
  room.now += 2.5;
  alice.poll(room.now);  // resend happens here, before the broker has seen anything
  room.broker.poll(room.now);
  bob.poll(room.now);
  got = bob.drainMessages();
  KIMIA_REQUIRE(got.size() == 2U);  // the original and the re-send both reached the broker
  KIMIA_REQUIRE(!got[0].duplicate && !got[1].duplicate);
  KIMIA_REQUIRE(seenByBroker.size() == 2U && !seenByBroker[0].duplicate && seenByBroker[1].duplicate);
  room.step({&alice, &bob});
  KIMIA_REQUIRE(alice.pendingAcks() == 0U);
}

KIMIA_TEST(mqtt_retained_message_reaches_a_late_subscriber_flagged_retained) {
  Room room;
  MqttClient host;
  room.attach(host, "host");
  room.step({&host});
  host.publish("room/roster", std::string("rev 1"), 1, true);
  room.step({&host});
  KIMIA_REQUIRE(room.broker.retainedCount() == 1U);
  MqttClient late;
  room.attach(late, "late");
  room.step({&host, &late});
  late.subscribe("room/#", 1);
  room.step({&host, &late});
  std::vector<Message> got = late.drainMessages();
  KIMIA_REQUIRE(got.size() == 1U && text(got[0]) == "rev 1" && got[0].retain);
  // A live update is delivered with retain = 0, and an empty retained
  // publish clears the stored one.
  host.publish("room/roster", std::string("rev 2"), 1, true);
  room.step({&host, &late});
  got = late.drainMessages();
  KIMIA_REQUIRE(got.size() == 1U && text(got[0]) == "rev 2" && !got[0].retain);
  host.publish("room/roster", std::string(), 0, true);
  room.step({&host, &late});
  KIMIA_REQUIRE(room.broker.retainedCount() == 0U);
}

KIMIA_TEST(mqtt_will_fires_when_a_client_vanishes_but_not_on_disconnect) {
  Room room;
  MqttClient host;
  MqttClient phoneA;
  MqttClient phoneB;
  room.attach(host, "host");
  room.attach(phoneA, "a", 20, true);
  room.attach(phoneB, "b", 20, true);
  room.step({&host, &phoneA, &phoneB});
  host.subscribe("room/presence/+", 1);
  room.step({&host, &phoneA, &phoneB});
  // A says goodbye properly: no will.
  phoneA.disconnect();
  room.step({&host, &phoneB});
  KIMIA_REQUIRE(host.drainMessages().empty());
  KIMIA_REQUIRE(room.broker.connectionCount() == 2U);
  // B loses signal: the transport closes without DISCONNECT and the broker
  // publishes B's will, retained, for the host (and any late reader).
  {
    MqttClient doomed;
    PipePair pipe = makePipe();
    room.broker.attach(std::move(pipe.a), room.now);
    ConnectOptions options;
    options.clientId = "c";
    options.hasWill = true;
    options.will.topic = "room/presence/c";
    options.will.payload = {'0'};
    options.will.retain = true;
    doomed.connect(std::move(pipe.b), options, room.now);
    room.step({&host, &phoneB, &doomed});
    KIMIA_REQUIRE(doomed.connected());
  }  // `doomed` dies here; its pipe end closes
  room.step({&host, &phoneB});
  const std::vector<Message> got = host.drainMessages();
  KIMIA_REQUIRE(got.size() == 1U && got[0].topic == "room/presence/c" && text(got[0]) == "0");
  KIMIA_REQUIRE(room.broker.retainedCount() == 1U);
  KIMIA_REQUIRE(room.broker.connectionCount() == 2U);
}

KIMIA_TEST(mqtt_keep_alive_pings_and_a_silent_broker_is_given_up_on) {
  Room room;
  MqttClient client;
  room.attach(client, "quiet", 4);
  room.step({&client});
  KIMIA_REQUIRE(client.connected());
  // Idle for a while: the client pings and the broker answers, so the
  // session lives well past the keep-alive interval.
  for (int i = 0; i < 20 * 60; ++i) room.step({&client});
  KIMIA_REQUIRE(client.connected());
  KIMIA_REQUIRE(room.broker.connectionCount() == 1U);
  // Broker stops being polled (a hung host): the ping goes unanswered and
  // the client closes with KeepAliveTimeout within 2x keep-alive.
  for (int i = 0; i < 9 * 60; ++i) {
    room.now += 1.0 / 60.0;
    client.poll(room.now);
  }
  KIMIA_REQUIRE(!client.connected() && client.closeReason() == CloseReason::KeepAliveTimeout);
}

KIMIA_TEST(mqtt_broker_drops_a_client_that_stops_talking_and_fires_its_will) {
  Room room;
  MqttClient watcher;
  MqttClient mute;
  room.attach(watcher, "watcher");
  room.attach(mute, "mute", 2, true);
  room.step({&watcher, &mute});
  watcher.subscribe("room/presence/+", 1);
  room.step({&watcher, &mute});
  // `mute` is never polled again: no PINGREQ, no anything. After 1.5x its
  // keep-alive the broker declares it gone.
  for (int i = 0; i < 4 * 60; ++i) room.step({&watcher});
  KIMIA_REQUIRE(room.broker.connectionCount() == 1U);
  const std::vector<Message> got = watcher.drainMessages();
  KIMIA_REQUIRE(got.size() == 1U && got[0].topic == "room/presence/mute");
}

KIMIA_TEST(mqtt_broker_refuses_an_unknown_protocol_and_the_client_reports_it) {
  Room room;
  MqttClient client;
  PipePair pipe = makePipe();
  room.broker.attach(std::move(pipe.a), room.now);
  // Hand-rolled CONNECT for protocol "MQIsdp" level 3: refused with code 1.
  std::vector<u8> body;
  kimia::net::putString(body, "MQIsdp");
  body.push_back(3U);
  body.push_back(0x02U);
  kimia::net::putU16(body, 10U);
  kimia::net::putString(body, "old");
  ByteStream& raw = *pipe.b;
  const std::vector<u8> frame = framePacket(PacketType::Connect, 0, body);
  raw.send(frame.data(), frame.size());
  room.broker.poll(room.now);
  u8 reply[8] = {0};
  const usize got = raw.receive(reply, sizeof(reply));
  KIMIA_REQUIRE(got == 4U && reply[0] == 0x20U && reply[1] == 0x02U && reply[3] == 0x01U);
  KIMIA_REQUIRE(room.broker.connectionCount() == 0U);
  KIMIA_REQUIRE(raw.closed());
}

KIMIA_TEST(mqtt_second_connection_with_the_same_id_replaces_the_first) {
  Room room;
  MqttClient first;
  MqttClient second;
  room.attach(first, "same");
  room.step({&first});
  room.attach(second, "same");
  room.step({&first, &second});
  KIMIA_REQUIRE(second.connected());
  KIMIA_REQUIRE(!first.connected() && first.closeReason() == CloseReason::TransportClosed);
  KIMIA_REQUIRE(room.broker.clientIds().size() == 1U);
}

KIMIA_TEST(mqtt_tcp_loopback_carries_a_session_end_to_end) {
  kimia::net::TcpListener listener;
  std::string error;
  if (!listener.listen("127.0.0.1", 0, error)) {
    std::printf("SKIP: cannot listen on loopback (%s)\n", error.c_str());
    return;
  }
  MqttBroker broker;
  MqttClient client;
  std::unique_ptr<kimia::net::TcpStream> socket =
      kimia::net::TcpStream::connect("127.0.0.1", listener.port(), error);
  KIMIA_REQUIRE(socket != nullptr);
  ConnectOptions options;
  options.clientId = "tcp";
  f64 now = 0.0;
  client.connect(std::move(socket), options, now);
  bool subscribed = false;
  std::vector<Message> got;
  for (int i = 0; i < 600 && got.empty(); ++i) {  // up to ~10 s of wall time in tiny sleeps
    now += 0.016;
    if (std::unique_ptr<kimia::net::TcpStream> accepted = listener.accept())
      broker.attach(std::move(accepted), now);
    broker.poll(now);
    client.poll(now);
    if (client.connected() && !subscribed) {
      client.subscribe("loop/#", 1);
      client.publish("loop/hello", std::string("over tcp"), 1, false);
      subscribed = true;
    }
    for (Message& m : client.drainMessages()) got.push_back(std::move(m));
    if (got.empty()) {
      timespec pause{0, 16'000'000L};
      ::nanosleep(&pause, nullptr);
    }
  }
  KIMIA_REQUIRE(got.size() == 1U && text(got[0]) == "over tcp");
  KIMIA_REQUIRE(broker.connectionCount() == 1U);
  client.disconnect();
}
