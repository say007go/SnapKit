/**
 * SnapKit Host Bridge (AutoHotkey v2 + WebView2, zero-build ES Module)
 */

function getWebView() {
  return window.chrome && window.chrome.webview ? window.chrome.webview : null;
}

let reqSeq = 1;
const pending = new Map();
const listeners = new Map();
let initialized = false;

function safeParse(str) {
  try {
    return JSON.parse(str);
  } catch {
    return null;
  }
}

function ensureListener() {
  if (initialized) return;
  initialized = true;

  const wv = getWebView();
  if (!wv) return;

  wv.addEventListener("message", (ev) => {
    const raw = ev.data;
    const msg = typeof raw === "string" ? safeParse(raw) : raw;
    if (!msg || typeof msg !== "object") return;

    if (typeof msg.id === "string" && pending.has(msg.id)) {
      const entry = pending.get(msg.id);
      pending.delete(msg.id);
      if (msg.ok === false) {
        entry.reject(new Error(String(msg.error ?? "宿主调用失败")));
      } else {
        entry.resolve(msg.data);
      }
      return;
    }

    if (typeof msg.event === "string") {
      const set = listeners.get(msg.event);
      if (set) {
        for (const cb of set) cb(msg.payload);
      }
    }
  });
}

export function isHostAvailable() {
  return getWebView() !== null;
}

export function invokeHost(cmd, args = {}) {
  ensureListener();
  const wv = getWebView();
  if (!wv) {
    return Promise.reject(new Error(`当前为浏览器预览模式，无法执行宿主命令: ${cmd}`));
  }

  const id = `req_${Date.now()}_${reqSeq++}`;
  return new Promise((resolve, reject) => {
    pending.set(id, { resolve, reject });
    wv.postMessage({ id, cmd, args });
  });
}

export function listenHost(event, callback) {
  ensureListener();
  let set = listeners.get(event);
  if (!set) {
    set = new Set();
    listeners.set(event, set);
  }
  set.add(callback);
  return () => set.delete(callback);
}
