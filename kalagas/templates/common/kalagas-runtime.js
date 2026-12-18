// Kalagas page runtime: sound unlock, error display on devices without a console,
// service worker start-up, and keyboard control for touch-only games.
// Load it first, before any game script. Configure with window.KALAGAS = { isolate, chunks, keys }.
(() => {
  const config = window.KALAGAS || {};
  const params = new URLSearchParams(location.search);

  // --- Errors on screen. An iPad has no console, so a silent black page tells you nothing.
  let box;
  function show(text, kind) {
    if (!box) {
      box = document.createElement("div");
      box.id = "kalagas-log";
      box.setAttribute("role", "log");
      box.style.cssText = "position:fixed;left:0;right:0;bottom:0;max-height:40vh;overflow:auto;z-index:99999;" +
        "background:#111c;color:#eee;font:12px/1.5 ui-monospace,monospace;padding:8px 12px;white-space:pre-wrap;" +
        "touch-action:pan-y;user-select:text;-webkit-user-select:text";
      (document.body || document.documentElement).append(box);
    }
    const line = document.createElement("div");
    line.textContent = text;
    if (kind === "error") line.style.color = "#ff9a8f";
    box.append(line);
    while (box.childElementCount > 200) box.firstChild.remove();
    box.scrollTop = box.scrollHeight;
  }
  window.addEventListener("error", (e) => {
    const missing = e.target && e.target !== window && (e.target.src || e.target.href);
    show(missing ? `Could not load ${missing}` : `${e.message} (${(e.filename || "").split("/").pop()}:${e.lineno})`, "error");
  }, true);
  window.addEventListener("unhandledrejection", (e) => show(`Unhandled: ${e.reason?.stack || e.reason}`, "error"));
  if (params.has("debug")) {
    for (const level of ["log", "warn", "error"]) {
      const original = console[level].bind(console);
      console[level] = (...args) => {
        original(...args);
        show(args.map(String).join(" "), level);
      };
    }
  }

  // --- Sound. Browsers keep audio suspended until the player touches something.
  const contexts = new Set();
  for (const name of ["AudioContext", "webkitAudioContext"]) {
    const Native = window[name];
    if (!Native) continue;
    window[name] = class extends Native {
      constructor(...args) {
        super(...args);
        contexts.add(this);
      }
    };
  }
  const unlock = () => contexts.forEach((c) => {
    if (c.state === "closed") contexts.delete(c);
    else if (c.state !== "running") c.resume().catch(() => {});
  });
  for (const type of ["pointerup", "touchend", "keydown"]) window.addEventListener(type, unlock, { capture: true, passive: true });
  document.addEventListener("visibilitychange", () => document.hidden || unlock());

  // --- Service worker: thread isolation and joined files. Resolves when it is safe to start the game.
  async function prepare() {
    const isolate = !!config.isolate && !window.crossOriginIsolated;
    if (!isolate && !config.chunks) return;
    if (!("serviceWorker" in navigator)) {
      throw new Error("This page needs a service worker. Open it over https or localhost, outside private browsing.");
    }
    await navigator.serviceWorker.register("kalagas-sw.js" + (config.isolate ? "?isolate=1" : ""));
    await navigator.serviceWorker.ready;
    if (!isolate && navigator.serviceWorker.controller) return;
    let tries = 0;
    try {
      tries = Number(sessionStorage.getItem("kalagas-reload") || 0);
      sessionStorage.setItem("kalagas-reload", tries + 1);
    } catch {
      tries = params.has("kreload") ? 2 : 0;
    }
    if (tries >= 2) {
      if (isolate) throw new Error("This browser did not allow thread isolation. Build without threads, or use a host that sends COOP and COEP headers.");
      return;
    }
    location.reload();
    await new Promise(() => {}); // the page is going away
  }
  const ready = prepare().then(() => {
    try { sessionStorage.removeItem("kalagas-reload"); } catch { /* storage is blocked */ }
  });

  // --- Keyboard for touch games: KALAGAS.keys = { Space: [0.9, 0.8] } taps that spot, as fractions of the canvas.
  const held = new Map();
  function touch(type, code, [fx, fy]) {
    const target = document.querySelector(config.target || "canvas");
    if (!target) return;
    const r = target.getBoundingClientRect();
    const id = 1000 + Object.keys(config.keys).indexOf(code);
    const at = { clientX: r.left + r.width * fx, clientY: r.top + r.height * fy, bubbles: true, cancelable: true };
    target.dispatchEvent(new PointerEvent(type === "start" ? "pointerdown" : "pointerup",
      { ...at, pointerId: id, pointerType: "touch", isPrimary: held.size === 0 }));
    if (typeof Touch !== "function" || typeof TouchEvent !== "function") return;
    const t = new Touch({ identifier: id, target, clientX: at.clientX, clientY: at.clientY, pageX: at.clientX + scrollX, pageY: at.clientY + scrollY });
    if (type === "start") held.set(code, t);
    else held.delete(code);
    const touches = [...held.values()];
    target.dispatchEvent(new TouchEvent("touch" + type, { bubbles: true, cancelable: true, touches, targetTouches: touches, changedTouches: [t] }));
  }
  if (config.keys) {
    const down = new Set();
    const lift = (code) => down.delete(code) && touch("end", code, config.keys[code]);
    window.addEventListener("keydown", (e) => {
      const spot = config.keys[e.code];
      if (!spot || /^(INPUT|TEXTAREA|SELECT)$/.test(e.target?.tagName || "")) return;
      e.preventDefault();
      if (!down.has(e.code)) {
        down.add(e.code);
        touch("start", e.code, spot);
      }
    });
    window.addEventListener("keyup", (e) => lift(e.code));
    window.addEventListener("blur", () => [...down].forEach(lift));
  }

  window.Kalagas = { ready, show };
  ready.catch((e) => show(e.message, "error"));
})();
