const assert = require("node:assert/strict");
const fs = require("node:fs");
const vm = require("node:vm");
const path = require("node:path");

const bridgeSource = fs.readFileSync(path.join(__dirname, "../Web/webrtc-peer.js"), "utf8");

function createPage() {
  const ids = [
    "signal-input",
    "signal-output",
    "network-status",
    "network-panel",
    "network-open",
    "network-offer",
    "network-answer",
    "network-accept",
    "network-copy",
    "network-close",
  ];
  const elements = Object.fromEntries(
    ids.map((id) => [
      id,
      {
        value: "",
        textContent: "",
        listeners: {},
        classList: { toggle() {} },
        addEventListener(name, callback) {
          this.listeners[name] = callback;
        },
        focus() {},
        select() {},
      },
    ]),
  );
  const peers = [];
  class DataChannel {
    constructor() {
      this.readyState = "open";
      this.sent = [];
    }
    send(bytes) {
      this.sent.push(Array.from(bytes));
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
    async createOffer() {
      return { type: "offer", sdp: "host-offer" };
    }
    async createAnswer() {
      return { type: "answer", sdp: "guest-answer" };
    }
    async setLocalDescription(description) {
      this.localDescription = {
        ...description,
        toJSON() {
          return { type: description.type, sdp: description.sdp };
        },
      };
    }
    async setRemoteDescription(description) {
      this.remoteDescription = description;
    }
    addEventListener(name, callback) {
      this.listeners[name] = callback;
    }
    removeEventListener(name) {
      delete this.listeners[name];
    }
    close() {}
  }

  const heap = new Uint8Array(128);
  const calls = { started: [], stopped: 0, packets: [] };
  const module = {
    HEAPU8: heap,
    _kimiaStartPeer: (host) => calls.started.push(host),
    _kimiaStopPeer: () => calls.stopped++,
    _kimiaReceivePacket: (pointer, size) => calls.packets.push(Array.from(heap.slice(pointer, pointer + size))),
    _malloc: () => 16,
    _free: () => {},
  };
  const window = {
    isSecureContext: true,
    RTCPeerConnection: PeerConnection,
    Module: module,
    setTimeout,
    clearTimeout,
  };
  const context = {
    window,
    document: { getElementById: (id) => elements[id] },
    navigator: { clipboard: { writeText: async () => {} } },
    RTCPeerConnection: PeerConnection,
    ArrayBuffer,
    Uint8Array,
    Promise,
    JSON,
    Error,
  };
  vm.runInNewContext(bridgeSource, context, { filename: "webrtc-peer.js" });
  return { elements, peers, calls, window };
}

async function run() {
  const host = createPage();
  await host.elements["network-offer"].listeners.click();
  assert.equal(JSON.parse(host.elements["signal-output"].value).type, "offer");
  host.peers[0].channel.open();
  assert.deepEqual(host.calls.started, [1]);
  assert.equal(host.window.KimiaPeer.send(new Uint8Array([1, 2, 3])), true);
  assert.deepEqual(host.peers[0].channel.sent, [[1, 2, 3]]);
  await host.peers[0].channel.onmessage({ data: new Uint8Array([4, 5]).buffer });
  assert.deepEqual(host.calls.packets, [[4, 5]]);

  const guest = createPage();
  guest.elements["signal-input"].value = JSON.stringify({ type: "offer", sdp: "host-offer" });
  await guest.elements["network-answer"].listeners.click();
  assert.equal(JSON.parse(guest.elements["signal-output"].value).type, "answer");
  const guestChannel = {
    readyState: "open",
    send() {},
    close() {},
    open() {
      if (this.onopen) this.onopen();
    },
  };
  guest.peers[0].ondatachannel({ channel: guestChannel });
  guestChannel.open();
  assert.deepEqual(guest.calls.started, [0]);

  const badSignal = createPage();
  badSignal.elements["signal-input"].value = "not-json";
  await badSignal.elements["network-answer"].listeners.click();
  assert.match(badSignal.elements["network-status"].textContent, /ناموفق/);

  console.log("WebRTC peer bridge mock flow passed (offline offer/answer and binary packet bridge).");
}

run().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
