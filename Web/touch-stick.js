/* Radial touch joystick shared by the browser shell and Node unit tests. */
(function (root, factory) {
  const api = factory();
  if (typeof module === "object" && module.exports) module.exports = api;
  if (root) root.KimiaTouchStick = api;
})(typeof window !== "undefined" ? window : globalThis, function () {
  "use strict";

  function normalize(dx, dy, radius, deadZone = 0.12) {
    if (!Number.isFinite(dx) || !Number.isFinite(dy) || !Number.isFinite(radius) || radius <= 0) {
      return { x: 0, y: 0 };
    }
    const rawX = dx / radius;
    const rawY = dy / radius;
    const length = Math.hypot(rawX, rawY);
    const requestedDeadZone = Number.isFinite(deadZone) ? deadZone : 0.12;
    const safeDeadZone = Math.max(0, Math.min(requestedDeadZone, 0.95));
    if (length <= safeDeadZone || length === 0) return { x: 0, y: 0 };

    const magnitude = (Math.min(length, 1) - safeDeadZone) / (1 - safeDeadZone);
    const scale = magnitude / length;
    return { x: rawX * scale, y: rawY * scale };
  }

  function attach(surface, knob, onMove) {
    if (!surface || !knob || typeof onMove !== "function") {
      throw new TypeError("touch stick requires a surface, knob, and onMove callback");
    }
    let pointerId = null;

    function reset() {
      if (pointerId === null) return;
      pointerId = null;
      surface.classList.remove("active");
      knob.style.transform = "translate(-50%, -50%)";
      onMove(0, 0);
    }

    function update(event) {
      const rect = surface.getBoundingClientRect();
      const centerX = rect.left + rect.width / 2;
      const centerY = rect.top + rect.height / 2;
      const radius = Math.max(1, Math.min(rect.width, rect.height) / 2);
      const value = normalize(event.clientX - centerX, event.clientY - centerY, radius);
      const travel = radius * 0.58;
      knob.style.transform = `translate(-50%, -50%) translate(${value.x * travel}px, ${value.y * travel}px)`;
      onMove(value.x, value.y);
    }

    surface.addEventListener("pointerdown", function (event) {
      if (pointerId !== null) return;
      event.preventDefault();
      pointerId = event.pointerId;
      surface.setPointerCapture(pointerId);
      surface.classList.add("active");
      update(event);
    });
    surface.addEventListener("pointermove", function (event) {
      if (event.pointerId !== pointerId) return;
      event.preventDefault();
      update(event);
    });
    ["pointerup", "pointercancel", "lostpointercapture"].forEach(function (name) {
      surface.addEventListener(name, function (event) {
        if (event.pointerId !== pointerId) return;
        event.preventDefault();
        reset();
      });
    });
    if (typeof window !== "undefined") window.addEventListener("blur", reset);
    return reset;
  }

  return { normalize, attach };
});
