(function () {
  "use strict";

  var input = document.getElementById("signal-input");
  var output = document.getElementById("signal-output");
  var status = document.getElementById("network-status");
  var panel = document.getElementById("network-panel");
  var peer = null;
  var channel = null;
  var role = null;
  var generation = 0;

  function report(message) {
    status.textContent = message;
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

  function closePeer() {
    generation += 1;
    stopEnginePeer();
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

  function bindChannel(dataChannel, expectedGeneration) {
    channel = dataChannel;
    channel.binaryType = "arraybuffer";
    channel.onopen = function () {
      if (expectedGeneration !== generation) return;
      report("اتصال مستقیم برقرار شد؛ بازی همگام می‌شود.");
      if (window.Module && typeof window.Module._kimiaStartPeer === "function") {
        window.Module._kimiaStartPeer(role === "host" ? 1 : 0);
      }
    };
    channel.onclose = function () {
      if (expectedGeneration !== generation) return;
      stopEnginePeer();
      report("کانال داده بسته شد.");
    };
    channel.onerror = function () { report("خطا در کانال دادهٔ WebRTC."); };
    channel.onmessage = async function (event) {
      if (expectedGeneration !== generation) return;
      try {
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
        report("بستهٔ دریافتی نامعتبر بود: " + error.message);
      }
    };
  }

  function newPeerConnection(nextRole) {
    closePeer();
    if (!window.isSecureContext || !window.RTCPeerConnection) {
      throw new Error("WebRTC در این صفحه در دسترس نیست؛ برای اتصال دو دستگاه، صفحه را با HTTPS باز کنید.");
    }
    role = nextRole;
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
      report("پیشنهاد آماده است؛ آن را برای مهمان بفرستید. هنوز به مهمان وصل نشده‌اید.");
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
      report("پاسخ آماده است؛ آن را به میزبان برگردانید.");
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
    if (!channel || channel.readyState !== "open") return false;
    channel.send(bytes);
    return true;
  }

  document.getElementById("network-open").addEventListener("click", function () {
    panel.classList.toggle("open");
  });
  document.getElementById("network-offer").addEventListener("click", createOffer);
  document.getElementById("network-answer").addEventListener("click", createAnswer);
  document.getElementById("network-accept").addEventListener("click", acceptAnswer);
  document.getElementById("network-close").addEventListener("click", function () {
    closePeer();
    input.value = "";
    output.value = "";
    report("اتصال بسته شد.");
  });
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

  window.KimiaPeer = { send: send, close: closePeer };
  if (!window.isSecureContext || !window.RTCPeerConnection) {
    report("اتصال دو دستگاه به HTTPS نیاز دارد؛ signaling و relay ابری استفاده نمی‌شود.");
  }
})();
