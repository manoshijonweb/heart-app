// Drives a hidden Chrome or Edge with a throwaway profile, so the tests use the
// real page in a real browser. Needs nothing installed except the browser.
const fs = require("fs"), os = require("os"), path = require("path"), { spawn } = require("child_process");

const PLACES = [
  "C:/Program Files/Google/Chrome/Application/chrome.exe", "C:/Program Files (x86)/Google/Chrome/Application/chrome.exe",
  "C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe", "/usr/bin/google-chrome", "/usr/bin/chromium",
  "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome",
];
const sleep = ms => new Promise(r => setTimeout(r, ms));

async function launch() {
  const exe = PLACES.find(p => fs.existsSync(p));
  if (!exe) throw new Error("no Chrome or Edge found");
  const profile = fs.mkdtempSync(path.join(os.tmpdir(), "heart-page-"));
  const proc = spawn(exe, ["--headless=new", "--remote-debugging-port=0", "--user-data-dir=" + profile, "--no-first-run", "--no-default-browser-check", "--mute-audio",
    "--autoplay-policy=no-user-gesture-required", "--disable-background-timer-throttling", "--disable-backgrounding-occluded-windows", "--disable-renderer-backgrounding", "about:blank"], { stdio: ["ignore", "ignore", "pipe"] });
  const address = await new Promise((done, fail) => {
    let text = "";
    proc.stderr.on("data", d => { text += d; const m = text.match(/DevTools listening on (ws:\S+)/); if (m) done(m[1]); });
    proc.on("exit", () => fail(new Error("the browser stopped: " + text)));
    setTimeout(() => fail(new Error("the browser did not start: " + text)), 20000);
  });

  const ws = new WebSocket(address), waiting = new Map(), listeners = new Map();
  await new Promise((done, fail) => { ws.onopen = done; ws.onerror = fail; });
  let id = 0;
  const call = (method, params = {}, sessionId) => new Promise((done, fail) => { waiting.set(++id, { done, fail, method }); ws.send(JSON.stringify({ id, method, params, sessionId })); });
  ws.onmessage = e => {
    const m = JSON.parse(e.data);
    if (m.id) { const w = waiting.get(m.id); waiting.delete(m.id); m.error ? w.fail(new Error(w.method + ": " + m.error.message)) : w.done(m.result); }
    else if (listeners.has(m.sessionId)) listeners.get(m.sessionId)(m);
  };

  async function open(url, { width = 390, height = 844, scale = 2, dark = false, touch = true } = {}) {
    const { browserContextId } = await call("Target.createBrowserContext");
    const { targetId } = await call("Target.createTarget", { url: "about:blank", browserContextId, newWindow: true, width, height });
    const { sessionId } = await call("Target.attachToTarget", { targetId, flatten: true });
    const send = (method, params) => call(method, params, sessionId);
    const errors = [];
    listeners.set(sessionId, m => {
      if (m.method === "Runtime.exceptionThrown") errors.push(m.params.exceptionDetails.exception?.description || m.params.exceptionDetails.text);
      if (m.method === "Runtime.consoleAPICalled" && m.params.type === "error") errors.push(m.params.args.map(a => a.value || a.description).join(" "));
    });
    await send("Runtime.enable");
    await send("Page.enable");
    const p = {
      errors, send,
      size: (w, h, s = scale) => send("Emulation.setDeviceMetricsOverride", { width: w, height: h, deviceScaleFactor: s, mobile: w < 700 }),
      look: (isDark, still = false) => send("Emulation.setEmulatedMedia", { features: [{ name: "prefers-color-scheme", value: isDark ? "dark" : "light" }, { name: "prefers-reduced-motion", value: still ? "reduce" : "no-preference" }] }),
      async eval(code) {
        const r = await send("Runtime.evaluate", { expression: code, awaitPromise: true, returnByValue: true });
        if (r.exceptionDetails) throw new Error((r.exceptionDetails.exception?.description || r.exceptionDetails.text) + "\n  in: " + code);
        return r.result.value;
      },
      frames: () => p.eval(`new Promise(r => requestAnimationFrame(() => requestAnimationFrame(r)))`),      // until the page has redrawn
      text: id => p.eval(`document.getElementById("${id}").textContent`),
      // Waits until the expression is true. Gives back false if it takes too long.
      async until(code, ms = 8000) { for (const end = Date.now() + ms; Date.now() < end; await sleep(40)) if (await p.eval(code)) return true; return false; },
      // Middle of an element, scrolled into view
      where: css => p.eval(`(() => { const e = document.querySelector(${JSON.stringify(css)}), v = e.getBoundingClientRect(); if (v.top < 60 || v.bottom > innerHeight - 80) e.scrollIntoView({ block: "center" }); const r = e.getBoundingClientRect(); return { x: r.left + r.width / 2, y: r.top + r.height / 2, left: r.left, top: r.top, width: r.width, height: r.height }; })()`),
      async touch(points) {                              // a finger down at the first point, dragged through the others, and up
        await send("Input.dispatchTouchEvent", { type: "touchStart", touchPoints: [points[0]] });
        for (const q of points.slice(1)) await send("Input.dispatchTouchEvent", { type: "touchMove", touchPoints: [q] });
        await send("Input.dispatchTouchEvent", { type: "touchEnd", touchPoints: [] });
      },
      async click(css) { const { x, y } = await p.where(css); await p.touch([{ x, y }]); },
      async key(key) { const k = { key, code: key === " " ? "Space" : key, windowsVirtualKeyCode: { ArrowLeft: 37, ArrowRight: 39, " ": 32, Enter: 13, Tab: 9 }[key] }; await send("Input.dispatchKeyEvent", { type: "keyDown", ...k, text: key === " " ? " " : key === "Enter" ? "\r" : undefined }); await send("Input.dispatchKeyEvent", { type: "keyUp", ...k }); },
      async shot(file, whole = false) {
        const r = await send("Page.captureScreenshot", { format: "png", captureBeyondViewport: whole });
        fs.writeFileSync(file, Buffer.from(r.data, "base64"));
      },
      close: () => call("Target.disposeBrowserContext", { browserContextId }).catch(() => {}),
    };
    await p.size(width, height);
    await p.look(dark);
    if (touch) await send("Emulation.setTouchEmulationEnabled", { enabled: true });
    await send("Page.navigate", { url });
    await p.until(`document.readyState === "complete"`);
    return p;
  }

  async function close() {
    const gone = new Promise(r => proc.once("exit", r));
    call("Browser.close").catch(() => {});
    await Promise.race([gone, sleep(3000)]);
    if (proc.exitCode === null) proc.kill();
    ws.close();
    for (let i = 0; i < 10; i++) { try { fs.rmSync(profile, { recursive: true, force: true }); break; } catch { await sleep(200); } }
  }
  return { open, close };
}

module.exports = { launch, sleep };
