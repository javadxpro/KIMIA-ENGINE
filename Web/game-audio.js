// Local Web Audio sink for the WASM game. Browsers require a user gesture
// before sound can play; events occurring while locked are deliberately dropped.
(function (root) {
  "use strict";
  function create(AudioContextClass, maxVoices) {
    const files = new Map();
    let context = null;
    let active = 0;
    let started = 0;
    const limit = maxVoices || 16;

    function unlock() {
      if (!AudioContextClass) return;
      try {
        if (!context) context = new AudioContextClass();
        if (context.state === "suspended") context.resume().catch(() => {});
      } catch (error) {
        console.warn("[kimia] Audio unavailable:", error);
      }
    }
    function register(name, bytes) {
      if (!name || !bytes || !bytes.length) return;
      // The source may be WASM memory, which can grow or be reused immediately.
      files.set(name, { bytes: new Uint8Array(bytes).slice(), decoded: null });
    }
    function play(name) {
      const entry = files.get(name);
      if (!entry || !context || context.state !== "running" || active >= limit) return false;
      ++active; // includes pending decodes so a burst cannot bypass the limit
      if (!entry.decoded) {
        entry.decoded = Promise.resolve().then(() => context.decodeAudioData(entry.bytes.slice().buffer)).catch(error => {
          console.warn("[kimia] Audio decode failed:", name, error);
          return null;
        });
      }
      entry.decoded.then(buffer => {
        if (!buffer || context.state !== "running") { --active; return; }
        try {
          const source = context.createBufferSource();
          source.buffer = buffer;
          source.connect(context.destination);
          source.onended = () => { --active; };
          source.start();
          ++started;
        } catch (error) {
          --active;
          console.warn("[kimia] Audio playback failed:", name, error);
        }
      });
      return true;
    }
    return { unlock, register, play,
      status: () => ({ state: context ? context.state : "locked", active, started, registered: files.size }) };
  }
  if (typeof module !== "undefined" && module.exports) module.exports = { create };
  if (root && root.document) {
    root.KimiaAudio = create(root.AudioContext || root.webkitAudioContext);
    // Capture the gesture even when a touch control prevents its default action.
    root.document.addEventListener("pointerdown", root.KimiaAudio.unlock, true);
    root.document.addEventListener("keydown", root.KimiaAudio.unlock, true);
  }
})(typeof window !== "undefined" ? window : null);
