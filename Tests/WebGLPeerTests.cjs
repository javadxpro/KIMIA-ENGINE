const assert = require("node:assert/strict");
const fs = require("node:fs");
const vm = require("node:vm");
const path = require("node:path");

const bridgeSource = fs.readFileSync(path.join(__dirname, "../Web/webrtc-peer.js"), "utf8");
const qrSource = fs.readFileSync(path.join(__dirname, "../Web/vendor/qrcode-generator.js"), "utf8");

function createPage() {
  const ids = [
    "signal-input", "signal-output", "network-status", "network-panel", "network-open",
    "network-offer", "network-answer", "network-accept", "network-copy", "network-close", "network-qr",
    "network-scan", "player-name", "player-team", "peer-name", "network-ready", "network-rtt", "signal-qr", "signal-video",
  ];
  const elements = Object.fromEntries(ids.map((id) => [id, {
    value: id === "player-name" ? "بازیکن" : id === "player-team" ? "auto" : "",
    textContent: "",
    disabled: false,
    innerHTML: "",
    srcObject: null,
    listeners: {},
    classList: { toggle() {}, add() {}, remove() {} },
    addEventListener(name, callback) { this.listeners[name] = callback; },
    focus() {},
    select() {},
    async play() {},
  }]));
  const peers = [];
  class DataChannel {
    constructor() {
      this.readyState = "open";
      this.sent = [];
    }
    send(value) {
      this.sent.push(typeof value === "string" ? value : Array.from(value));
    }
    close() {
      this.readyState = "closed";
      if (this.onclose) this.onclose();
    }
    open() {
      if (this.onopen) this.onopen();
    }
  }
  class PeerConnection {
    constructor(options) {
      assert.deepEqual(JSON.parse(JSON.stringify(options)), { iceServers: [] });
      this.iceGatheringState = "complete";
      this.listeners = {};
      peers.push(this);
    }
    createDataChannel(label, options) {
      assert.equal(label, "kimia-match");
      assert.deepEqual(JSON.parse(JSON.stringify(options)), { ordered: true });
      this.channel = new DataChannel();
      return this.channel;
    }
    async createOffer() { return { type: "offer", sdp: "host-offer" }; }
    async createAnswer() { return { type: "answer", sdp: "guest-answer" }; }
    async setLocalDescription(description) {
      this.localDescription = {
        ...description,
        toJSON() { return { type: description.type, sdp: description.sdp }; },
      };
    }
    async setRemoteDescription(description) { this.remoteDescription = description; }
    addEventListener(name, callback) { this.listeners[name] = callback; }
    removeEventListener(name) { delete this.listeners[name]; }
    close() {}
  }

  const heap = new Uint8Array(128);
  const calls = { started: [], stopped: 0, packets: [] };
  const module = {
    HEAPU8: heap,
    _kimiaStartPeer: (host, team) => calls.started.push([host, team]),
    _kimiaStopPeer: () => calls.stopped++,
    _kimiaReceivePacket: (pointer, size) => calls.packets.push(Array.from(heap.slice(pointer, pointer + size))),
    _malloc: () => 16,
    _free: () => {},
  };
  const navigator = { clipboard: { writeText: async () => {} } };
  let clock = 1000;
  const window = {
    isSecureContext: true,
    RTCPeerConnection: PeerConnection,
    Module: module,
    setTimeout,
    clearTimeout,
    setInterval(callback) { this.pingCallback = callback; return 1; },
    clearInterval() { this.pingCallback = null; },
    performance: { now: () => clock },
    cancelAnimationFrame() {},
  };
  const context = {
    window,
    document: { getElementById: (id) => elements[id] },
    navigator,
    RTCPeerConnection: PeerConnection,
    ArrayBuffer,
    Uint8Array,
    Promise,
    JSON,
    Error,
  };
  vm.runInNewContext(qrSource, context, { filename: "qrcode-generator.js" });
  window.qrcode = context.qrcode;
  vm.runInNewContext(bridgeSource, context, { filename: "webrtc-peer.js" });
  return { elements, peers, calls, window, navigator, advanceTime: (ms) => { clock += ms; } };
}

async function run() {
  const host = createPage();
  await host.elements["network-offer"].listeners.click();
  assert.equal(JSON.parse(host.elements["signal-output"].value).type, "offer");
  assert.match(host.elements["signal-qr"].innerHTML, /<svg/);
  host.peers[0].channel.open();
  assert.equal(JSON.parse(host.peers[0].channel.sent[0]).kind, "hello");

  const guest = createPage();
  guest.elements["signal-input"].value = JSON.stringify({ type: "offer", sdp: "host-offer" });
  await guest.elements["network-answer"].listeners.click();
  assert.equal(JSON.parse(guest.elements["signal-output"].value).type, "answer");
  const guestChannel = {
    readyState: "open",
    sent: [],
    send(value) { this.sent.push(typeof value === "string" ? value : Array.from(value)); },
    close() {},
    open() { if (this.onopen) this.onopen(); },
  };
  guest.peers[0].ondatachannel({ channel: guestChannel });
  guestChannel.open();

  await host.peers[0].channel.onmessage({ data: guestChannel.sent[0] });
  await guestChannel.onmessage({ data: host.peers[0].channel.sent[0] });
  await host.peers[0].channel.onmessage({ data: guestChannel.sent[1] });
  await guestChannel.onmessage({ data: host.peers[0].channel.sent[1] });
  assert.equal(host.elements["network-ready"].disabled, false);
  assert.equal(guest.elements["network-ready"].disabled, false);

  host.elements["network-ready"].listeners.click();
  assert.deepEqual(host.calls.started, []);
  guest.elements["network-ready"].listeners.click();
  assert.deepEqual(guest.calls.started, []);
  const hostSent = host.peers[0].channel.sent;
  const guestSent = guestChannel.sent;
  const hostReady = hostSent[hostSent.length - 1];
  const guestReady = guestSent[guestSent.length - 1];
  await host.peers[0].channel.onmessage({ data: guestReady });
  await guestChannel.onmessage({ data: hostReady });
  assert.deepEqual(host.calls.started, [[1, 1]]);
  assert.deepEqual(guest.calls.started, [[0, 2]]);

  host.window.pingCallback();
  const ping = host.peers[0].channel.sent[host.peers[0].channel.sent.length - 1];
  assert.equal(JSON.parse(ping).kind, "ping");
  await guestChannel.onmessage({ data: ping });
  const pong = guestChannel.sent[guestChannel.sent.length - 1];
  assert.equal(JSON.parse(pong).kind, "pong");
  await host.peers[0].channel.onmessage({ data: pong });
  assert.equal(host.elements["network-rtt"].textContent, "RTT: 0 ms");

  host.advanceTime(4000);
  host.window.pingCallback();
  assert.equal(host.elements["network-rtt"].textContent, "RTT: بدون پاسخ");
  const recoveryPing = host.peers[0].channel.sent[host.peers[0].channel.sent.length - 1];
  await guestChannel.onmessage({ data: recoveryPing });
  const recoveryPong = guestChannel.sent[guestChannel.sent.length - 1];
  await host.peers[0].channel.onmessage({ data: recoveryPong });
  assert.equal(host.elements["network-rtt"].textContent, "RTT: 0 ms");

  assert.equal(host.window.KimiaPeer.send(new Uint8Array([1, 2, 3])), true);
  const hostPackets = host.peers[0].channel.sent;
  assert.deepEqual(hostPackets[hostPackets.length - 1], [1, 2, 3]);
  await host.peers[0].channel.onmessage({ data: new Uint8Array([4, 5]).buffer });
  assert.deepEqual(host.calls.packets, [[4, 5]]);

  const conflictHost = createPage();
  await conflictHost.elements["network-offer"].listeners.click();
  conflictHost.peers[0].channel.open();
  const conflictGuest = createPage();
  conflictGuest.elements["player-team"].value = "1";
  conflictGuest.elements["signal-input"].value = JSON.stringify({ type: "offer", sdp: "host-offer" });
  await conflictGuest.elements["network-answer"].listeners.click();
  const conflictChannel = {
    readyState: "open", sent: [],
    send(value) { this.sent.push(typeof value === "string" ? value : Array.from(value)); },
    close() {}, open() { if (this.onopen) this.onopen(); },
  };
  conflictGuest.peers[0].ondatachannel({ channel: conflictChannel });
  conflictChannel.open();
  await conflictHost.peers[0].channel.onmessage({ data: conflictChannel.sent[0] });
  await conflictChannel.onmessage({ data: conflictHost.peers[0].channel.sent[0] });
  await conflictHost.peers[0].channel.onmessage({ data: conflictChannel.sent[1] });
  await conflictChannel.onmessage({ data: conflictHost.peers[0].channel.sent[1] });
  assert.equal(conflictHost.elements["network-ready"].disabled, true);
  assert.equal(conflictGuest.elements["network-ready"].disabled, true);
  assert.match(conflictHost.elements["network-status"].textContent, /تیم مقابل/);

  const badSignal = createPage();
  badSignal.elements["signal-input"].value = "not-json";
  await badSignal.elements["network-answer"].listeners.click();
  assert.match(badSignal.elements["network-status"].textContent, /ناموفق/);
  await badSignal.elements["network-scan"].listeners.click();
  assert.match(badSignal.elements["network-status"].textContent, /اسکن درون‌برنامه‌ای/);

  const scanner = createPage();
  let cameraStopped = false;
  scanner.window.BarcodeDetector = class {
    async detect() { return [{ rawValue: JSON.stringify({ type: "offer", sdp: "scanned-offer" }) }]; }
  };
  scanner.navigator.mediaDevices = {
    async getUserMedia() {
      return { getTracks: () => [{ stop() { cameraStopped = true; } }] };
    },
  };
  scanner.window.requestAnimationFrame = (callback) => {
    scanner.window.nextScanFrame = callback;
    return 7;
  };
  await scanner.elements["network-scan"].listeners.click();
  await scanner.window.nextScanFrame();
  assert.deepEqual(JSON.parse(scanner.elements["signal-input"].value), {
    type: "offer", sdp: "scanned-offer",
  });
  assert.equal(cameraStopped, true);

  console.log("WebRTC peer mock flow passed (SDP, QR, hello/ready lobby, seat startup and binary packets).");
}

run().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
