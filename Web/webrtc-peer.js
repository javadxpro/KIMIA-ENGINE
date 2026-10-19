(function () {
  "use strict";

  var input = document.getElementById("signal-input");
  var output = document.getElementById("signal-output");
  var status = document.getElementById("network-status");
  var panel = document.getElementById("network-panel");
  var nameInput = document.getElementById("player-name");
  var teamInput = document.getElementById("player-team");
  var peerName = document.getElementById("peer-name");
  var readyButton = document.getElementById("network-ready");
  var rttStatus = document.getElementById("network-rtt");
  var qrContainer = document.getElementById("signal-qr");
  var scanVideo = document.getElementById("signal-video");
  var scanStream = null;
  var scanFrameHandle = 0;
  var scanGeneration = 0;
  var pingTimer = 0;
  var pingSequence = 0;
  var lastPongAt = 0;
  var pendingPings = Object.create(null);
  var peer = null;
  var channel = null;
  var role = null;
  var generation = 0;
  var connected = false;
  var peerHello = false;
  var localReady = false;
  var remoteReady = false;
  var remoteTeam = null;
  var matchStarted = false;

  function report(message) {
    status.textContent = message;
  }

  function localName() {
    return (nameInput.value.trim() || (role === "host" ? "میزبان" : "مهمان")).slice(0, 24);
  }

  function localTeam() {
    if (teamInput.value === "1" || teamInput.value === "2") return Number(teamInput.value);
    return role === "host" ? 1 : 2;
  }

  function renderSignalQr() {
    if (!output.value) return report("ابتدا offer یا answer بسازید.");
    try {
      if (typeof window.qrcode !== "function") throw new Error("کتابخانهٔ QR بارگذاری نشد.");
      var code = window.qrcode(0, "L");
      code.addData(output.value);
      code.make();
      qrContainer.innerHTML = code.createSvgTag(4, 8, "WebRTC signaling code", "WebRTC signaling code");
      qrContainer.classList.add("open");
      report("QR آماده است؛ peer مقابل آن را اسکن کند.");
    } catch (error) {
      qrContainer.innerHTML = "";
      qrContainer.classList.remove("open");
      report("ساخت QR ناموفق بود؛ کد متنی را کپی کنید: " + error.message);
    }
  }

  function stopQrScan() {
    scanGeneration += 1;
    if (scanFrameHandle) window.cancelAnimationFrame(scanFrameHandle);
    scanFrameHandle = 0;
    if (scanStream) {
      scanStream.getTracks().forEach(function (track) { track.stop(); });
      scanStream = null;
    }
    scanVideo.srcObject = null;
    scanVideo.classList.remove("open");
  }

  async function startQrScan() {
    if (!window.isSecureContext || !window.BarcodeDetector || !navigator.mediaDevices ||
        !navigator.mediaDevices.getUserMedia) {
      report("اسکن درون‌برنامه‌ای روی این مرورگر نیست؛ از دوربین/اسکنر QR دستگاه و paste دستی استفاده کنید.");
      return;
    }
    stopQrScan();
    try {
      var detector = new window.BarcodeDetector({ formats: ["qr_code"] });
      scanStream = await navigator.mediaDevices.getUserMedia({
        video: { facingMode: { ideal: "environment" } }, audio: false,
      });
      scanVideo.srcObject = scanStream;
      scanVideo.classList.add("open");
      await scanVideo.play();
      var thisScan = scanGeneration;
      async function inspectFrame() {
        if (!scanStream || thisScan !== scanGeneration) return;
        try {
          var codes = await detector.detect(scanVideo);
          if (codes.length > 0 && codes[0].rawValue) {
            input.value = codes[0].rawValue;
            stopQrScan();
            report("QR خوانده شد؛ اکنون «ساخت پاسخ» یا «اعمال پاسخ» را بزنید.");
            return;
          }
        } catch (error) {
          stopQrScan();
          report("خواندن QR ناموفق بود: " + error.message);
          return;
        }
        if (scanStream && thisScan === scanGeneration) {
          scanFrameHandle = window.requestAnimationFrame(inspectFrame);
        }
      }
      scanFrameHandle = window.requestAnimationFrame(inspectFrame);
      report("دوربین را روبه‌روی QR بگیرید.");
    } catch (error) {
      stopQrScan();
      report("دسترسی دوربین داده نشد: " + error.message);
    }
  }

  function resetLobby() {
    stopPingProbe();
    connected = false;
    peerHello = false;
    localReady = false;
    remoteReady = false;
    remoteTeam = null;
    matchStarted = false;
    peerName.textContent = "هنوز حریفی وصل نیست.";
    teamInput.disabled = false;
    readyButton.disabled = true;
    readyButton.textContent = "آماده‌ام";
  }

  function updateReadyButton() {
    var teamConflict = peerHello && localTeam() === remoteTeam;
    readyButton.disabled = !connected || !peerHello || matchStarted || teamConflict;
    readyButton.textContent = localReady ? "لغو آمادگی" : "آماده‌ام";
    teamInput.disabled = localReady || matchStarted;
    if (teamConflict) {
      report("هر دو بازیکن تیم " + localTeam() + " را انتخاب کرده‌اند؛ یک نفر تیم مقابل را انتخاب کند.");
    } else if (localReady && remoteReady) {
      startMatch();
    } else if (peerHello) {
      report("حریف: " + peerName.textContent + (remoteReady ? " — آماده" : " — در انتظار آمادگی"));
    }
  }

  function parseSignal(text) {
    var value = JSON.parse(text.trim());
    if (!value || typeof value.sdp !== "string" || !value.type) {
      throw new Error("کد باید یک توصیف WebRTC از نوع offer یا answer باشد.");
    }
    return value;
  }

  function waitForIceGathering(connection) {
    if (connection.iceGatheringState === "complete") return Promise.resolve();
    return new Promise(function (resolve, reject) {
      var timeout = window.setTimeout(function () {
        connection.removeEventListener("icegatheringstatechange", check);
        reject(new Error("گردآوری ICE کامل نشد؛ شبکهٔ محلی را بررسی کنید."));
      }, 30000);
      function check() {
        if (connection.iceGatheringState !== "complete") return;
        window.clearTimeout(timeout);
        connection.removeEventListener("icegatheringstatechange", check);
        resolve();
      }
      connection.addEventListener("icegatheringstatechange", check);
      check();
    });
  }

  function stopEnginePeer() {
    if (window.Module && typeof window.Module._kimiaStopPeer === "function") {
      window.Module._kimiaStopPeer();
    }
  }

  function stopPingProbe() {
    if (pingTimer) window.clearInterval(pingTimer);
    pingTimer = 0;
    lastPongAt = 0;
    pendingPings = Object.create(null);
    rttStatus.textContent = "RTT: —";
  }

  function startPingProbe() {
    stopPingProbe();
    lastPongAt = window.performance.now();
    pingTimer = window.setInterval(function () {
      if (!connected || !channel || channel.readyState !== "open") return;
      var now = window.performance.now();
      if (now - lastPongAt >= 3000) rttStatus.textContent = "RTT: بدون پاسخ";
      var id = ++pingSequence;
      pendingPings[id] = now;
      sendControl({ kind: "ping", id: id });
      Object.keys(pendingPings).forEach(function (key) {
        if (id - Number(key) > 8) delete pendingPings[key];
      });
    }, 1000);
  }

  function closePeer() {
    generation += 1;
    stopQrScan();
    stopEnginePeer();
    resetLobby();
    if (channel) {
      channel.onopen = null;
      channel.onclose = null;
      channel.onmessage = null;
      channel.close();
      channel = null;
    }
    if (peer) {
      peer.ondatachannel = null;
      peer.onconnectionstatechange = null;
      peer.close();
      peer = null;
    }
    role = null;
  }

  function sendControl(message) {
    if (!channel || channel.readyState !== "open") return false;
    channel.send(JSON.stringify(message));
    return true;
  }

  function sendHello(ack) {
    return sendControl({
      kind: "hello", protocol: 2, name: localName(), team: localTeam(), ack: ack,
    });
  }

  function startMatch() {
    if (matchStarted || !peerHello || !localReady || !remoteReady) return;
    matchStarted = true;
    readyButton.disabled = true;
    report("هر دو بازیکن آماده‌اند؛ مسابقهٔ همگام شروع شد.");
    if (window.Module && typeof window.Module._kimiaStartPeer === "function") {
      window.Module._kimiaStartPeer(role === "host" ? 1 : 0, localTeam());
    }
  }

  function receiveControl(text) {
    var message = JSON.parse(text);
    if (!message || typeof message.kind !== "string") throw new Error("پیام کنترلی ناشناخته.");
    if (message.kind === "hello") {
      if (message.protocol !== 2 || typeof message.name !== "string" ||
          (message.team !== 1 && message.team !== 2)) {
        throw new Error("نسخه یا انتخاب تیم این peer پشتیبانی نمی‌شود.");
      }
      peerHello = true;
      remoteTeam = message.team;
      peerName.textContent = message.name.slice(0, 24) + " — تیم " + remoteTeam;
      if (message.ack !== true) sendHello(true);
      updateReadyButton();
      return;
    }
    if (message.kind === "ready" && typeof message.ready === "boolean") {
      remoteReady = message.ready;
      updateReadyButton();
      return;
    }
    if (message.kind === "ping" && Number.isSafeInteger(message.id)) {
      sendControl({ kind: "pong", id: message.id });
      return;
    }
    if (message.kind === "pong" && Number.isSafeInteger(message.id) &&
        Object.prototype.hasOwnProperty.call(pendingPings, message.id)) {
      var sentAt = pendingPings[message.id];
      delete pendingPings[message.id];
      var receivedAt = window.performance.now();
      lastPongAt = receivedAt;
      var roundTrip = Math.max(0, receivedAt - sentAt);
      rttStatus.textContent = "RTT: " + Math.round(roundTrip) + " ms";
      return;
    }
    throw new Error("نوع پیام کنترلی پشتیبانی نمی‌شود.");
  }

  function bindChannel(dataChannel, expectedGeneration) {
    channel = dataChannel;
    channel.binaryType = "arraybuffer";
    channel.onopen = function () {
      if (expectedGeneration !== generation) return;
      connected = true;
      startPingProbe();
      report("کانال مستقیم باز شد؛ در انتظار شناسایی peer و آمادگی هر دو بازیکن.");
      sendHello(false);
    };
    channel.onclose = function () {
      if (expectedGeneration !== generation) return;
      stopEnginePeer();
      resetLobby();
      report("کانال داده بسته شد.");
    };
    channel.onerror = function () { report("خطا در کانال دادهٔ WebRTC."); };
    channel.onmessage = async function (event) {
      if (expectedGeneration !== generation) return;
      try {
        if (typeof event.data === "string") {
          receiveControl(event.data);
          return;
        }
        var bytes = event.data instanceof ArrayBuffer ? new Uint8Array(event.data) :
          new Uint8Array(await event.data.arrayBuffer());
        if (!bytes.length || !window.Module || !window.Module._kimiaReceivePacket ||
            !window.Module._malloc || !window.Module._free) return;
        var pointer = window.Module._malloc(bytes.length);
        if (!pointer) throw new Error("حافظهٔ کافی برای بستهٔ شبکه نیست.");
        try {
          window.Module.HEAPU8.set(bytes, pointer);
          window.Module._kimiaReceivePacket(pointer, bytes.length);
        } finally {
          window.Module._free(pointer);
        }
      } catch (error) {
        report("پیام peer نامعتبر بود: " + error.message);
      }
    };
  }

  function newPeerConnection(nextRole) {
    closePeer();
    if (!window.isSecureContext || !window.RTCPeerConnection) {
      throw new Error("WebRTC در این صفحه در دسترس نیست؛ برای اتصال دو دستگاه، صفحه را با HTTPS باز کنید.");
    }
    role = nextRole;
    if (nameInput.value.trim() === "بازیکن") nameInput.value = nextRole === "host" ? "میزبان" : "مهمان";
    peer = new RTCPeerConnection({ iceServers: [] });
    peer.onconnectionstatechange = function () {
      if (peer && peer.connectionState === "failed") {
        report("اتصال مستقیم شکست خورد؛ دو دستگاه باید روی یک Wi‑Fi/هات‌اسپات باشند.");
      }
    };
    var currentGeneration = generation;
    if (nextRole === "host") {
      bindChannel(peer.createDataChannel("kimia-match", { ordered: true }), currentGeneration);
    } else {
      peer.ondatachannel = function (event) { bindChannel(event.channel, currentGeneration); };
    }
    return peer;
  }

  async function createOffer() {
    try {
      var connection = newPeerConnection("host");
      report("در حال ساخت پیشنهاد میزبان و جمع‌آوری نامزدهای LAN…");
      await connection.setLocalDescription(await connection.createOffer());
      await waitForIceGathering(connection);
      output.value = JSON.stringify(connection.localDescription.toJSON());
      renderSignalQr();
      report("پیشنهاد و QR آماده‌اند؛ آن را برای مهمان بفرستید. هنوز به مهمان وصل نشده‌اید.");
    } catch (error) {
      report("ساخت پیشنهاد ناموفق بود: " + error.message);
    }
  }

  async function createAnswer() {
    try {
      var connection = newPeerConnection("guest");
      var offer = parseSignal(input.value);
      if (offer.type !== "offer") throw new Error("کد دریافتی پیشنهاد میزبان نیست.");
      report("در حال پذیرفتن پیشنهاد و ساخت پاسخ مهمان…");
      await connection.setRemoteDescription(offer);
      await connection.setLocalDescription(await connection.createAnswer());
      await waitForIceGathering(connection);
      output.value = JSON.stringify(connection.localDescription.toJSON());
      renderSignalQr();
      report("پاسخ و QR آماده‌اند؛ آن را به میزبان برگردانید.");
    } catch (error) {
      report("ساخت پاسخ ناموفق بود: " + error.message);
    }
  }

  async function acceptAnswer() {
    try {
      if (!peer || role !== "host") throw new Error("ابتدا پیشنهاد میزبان را بسازید.");
      var answer = parseSignal(input.value);
      if (answer.type !== "answer") throw new Error("کد دریافتی پاسخ مهمان نیست.");
      report("پاسخ پذیرفته شد؛ در انتظار بازشدن کانال مستقیم…");
      await peer.setRemoteDescription(answer);
    } catch (error) {
      report("پذیرفتن پاسخ ناموفق بود: " + error.message);
    }
  }

  function send(bytes) {
    if (!channel || channel.readyState !== "open" || !matchStarted) return false;
    channel.send(bytes);
    return true;
  }

  document.getElementById("network-open").addEventListener("click", function () {
    panel.classList.toggle("open");
  });
  document.getElementById("network-offer").addEventListener("click", createOffer);
  document.getElementById("network-answer").addEventListener("click", createAnswer);
  document.getElementById("network-accept").addEventListener("click", acceptAnswer);
  readyButton.addEventListener("click", function () {
    if (!connected || !peerHello || matchStarted) return;
    localReady = !localReady;
    sendControl({ kind: "ready", ready: localReady });
    updateReadyButton();
  });
  function localIdentityChanged() {
    if (!connected || matchStarted) return;
    if (localReady) {
      localReady = false;
      sendControl({ kind: "ready", ready: false });
    }
    sendHello(false);
    updateReadyButton();
  }
  nameInput.addEventListener("change", localIdentityChanged);
  teamInput.addEventListener("change", localIdentityChanged);
  document.getElementById("network-close").addEventListener("click", function () {
    closePeer();
    input.value = "";
    output.value = "";
    qrContainer.innerHTML = "";
    qrContainer.classList.remove("open");
    report("اتصال بسته شد.");
  });
  document.getElementById("network-qr").addEventListener("click", renderSignalQr);
  document.getElementById("network-scan").addEventListener("click", startQrScan);
  document.getElementById("network-copy").addEventListener("click", async function () {
    if (!output.value) return report("هنوز کدی برای کپی وجود ندارد.");
    try {
      await navigator.clipboard.writeText(output.value);
      report("کد در کلیپ‌بورد کپی شد.");
    } catch (_) {
      output.focus();
      output.select();
      report("کد را دستی انتخاب و کپی کنید.");
    }
  });

  resetLobby();
  window.KimiaPeer = { send: send, close: closePeer };
  if (!window.isSecureContext || !window.RTCPeerConnection) {
    report("اتصال دو دستگاه به HTTPS نیاز دارد؛ signaling و relay ابری استفاده نمی‌شود.");
  }
})();
