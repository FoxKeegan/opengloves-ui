// Browser stand-in for the parts of @tauri-apps/api the UI uses.
//
// With UI_TARGET=browser, rollup.config.js resolves every "@tauri-apps/api*" import to this file, so the
// unchanged Svelte UI runs in a normal web browser. It is served by the sidecar itself
// (`sidecar --serve public`), so all requests are same-origin.

const sameOrigin = (url) => {
  try {
    const u = new URL(url, window.location.href);
    return u.pathname + u.search;
  } catch (e) {
    return url;
  }
};

// @tauri-apps/api/http
export const http = {
  ResponseType: { JSON: 1, Text: 2, Binary: 3 },
  fetch: async (url, options = {}) => {
    const init = { method: options.method || "GET", headers: {} };
    if (options.body) {
      if (options.body.type === "Json") {
        init.body = JSON.stringify(options.body.payload);
        init.headers["Content-Type"] = "application/json";
      } else {
        init.body = options.body.payload;
      }
    }

    const response = await window.fetch(sameOrigin(url), init);
    const text = await response.text();
    let data = text;
    if (options.responseType === 1) {
      try {
        data = JSON.parse(text);
      } catch (e) {
        data = text;
      }
    }
    return { url, status: response.status, ok: response.ok, headers: {}, data };
  },
};

// @tauri-apps/api/process
const showClosedNotice = () => {
  document.body.innerHTML =
    '<div style="font-family:sans-serif;padding:3em;color:#ddd;background:#222;height:100vh">' +
    "<h2>OpenGloves UI</h2><p>You can close this tab.</p></div>";
};
export const process = {
  exit: async () => {
    window.close(); // only works for windows opened by script
    showClosedNotice();
  },
  relaunch: async () => window.location.reload(),
};

// @tauri-apps/api/window
export const appWindow = {
  close: async () => process.exit(),
  // the browser has no close-requested event we can veto; the sidecar outlives tabs in this mode anyway
  listen: async () => () => {},
};

// @tauri-apps/api/clipboard
export const writeText = async (text) => {
  if (navigator.clipboard && window.isSecureContext) return navigator.clipboard.writeText(text);
  // fallback for non-secure contexts
  const area = document.createElement("textarea");
  area.value = text;
  document.body.appendChild(area);
  area.select();
  document.execCommand("copy");
  area.remove();
};

// @tauri-apps/api/shell
export const open = async (url) => {
  window.open(url, "_blank", "noopener");
};

// Command.sidecar(): in the browser the sidecar is already running (it is serving this page),
// so "spawning" it just checks it answers and reports the same "initialised" line it prints on stdout.
class Emitter {
  constructor() {
    this.handlers = [];
  }
  on(event, handler) {
    if (event === "data") this.handlers.push(handler);
    return this;
  }
  emit(value) {
    this.handlers.forEach((h) => h(value));
  }
}

export class Command {
  constructor(program) {
    this.program = program;
    this.stdout = new Emitter();
    this.stderr = new Emitter();
  }

  static sidecar(program) {
    return new Command(program);
  }

  async spawn() {
    const child = { pid: 0, kill: async () => {}, write: async () => {} };
    window
      .fetch("/ping")
      .then((r) => (r.ok ? this.stdout.emit("initialised") : this.stderr.emit("The OpenGloves UI service did not answer.")))
      .catch(() => this.stderr.emit("The OpenGloves UI service is not running. Start it with opengloves-ui."));
    return child;
  }
}

export default { http, process };
