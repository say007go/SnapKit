import { invokeHost } from "./hostBridge.js";

function hexToRgbHsl(hexRaw) {
  const hex = hexRaw.startsWith("#") ? hexRaw.toUpperCase() : `#${hexRaw.toUpperCase()}`;
  const clean = hex.slice(1);
  const r = parseInt(clean.slice(0, 2), 16);
  const g = parseInt(clean.slice(2, 4), 16);
  const b = parseInt(clean.slice(4, 6), 16);

  const rn = r / 255;
  const gn = g / 255;
  const bn = b / 255;
  const max = Math.max(rn, gn, bn);
  const min = Math.min(rn, gn, bn);
  const d = max - min;

  let h = 0;
  let s = 0;
  const l = (max + min) / 2;

  if (d !== 0) {
    s = d / (1 - Math.abs(2 * l - 1));
    switch (max) {
      case rn:
        h = 60 * (((gn - bn) / d) % 6);
        break;
      case gn:
        h = 60 * ((bn - rn) / d + 2);
        break;
      case bn:
        h = 60 * ((rn - gn) / d + 4);
        break;
    }
  }
  if (h < 0) h += 360;

  return {
    hex,
    rgb: `rgb(${r}, ${g}, ${b})`,
    hsl: `hsl(${Math.round(h)}, ${Math.round(s * 100)}%, ${Math.round(l * 100)}%)`
  };
}

function createScopedApi(permissions) {
  const assertPerm = (perm) => {
    if (!permissions.has(perm)) {
      throw new Error(`插件未在 tool.json 中声明权限: ${perm}`);
    }
  };

  return {
    clipboard: {
      async readText() {
        assertPerm("clipboard");
        return invokeHost("cmd_clipboard_read");
      },
      async writeText(text) {
        assertPerm("clipboard");
        await invokeHost("cmd_clipboard_write", { text });
      }
    },
    fs: {
      async listDir(dirPath) {
        assertPerm("fs");
        return invokeHost("cmd_fs_list_dir", { dirPath });
      },
      async move(srcPath, destPath) {
        assertPerm("fs");
        await invokeHost("cmd_fs_move", { srcPath, destPath });
      },
      async mkdir(dirPath) {
        assertPerm("fs");
        await invokeHost("cmd_fs_mkdir", { dirPath });
      },
      async exists(path) {
        assertPerm("fs");
        return invokeHost("cmd_fs_exists", { path });
      },
      async readText(path) {
        assertPerm("fs");
        return invokeHost("cmd_fs_read_text", { path });
      },
      async writeText(path, content) {
        assertPerm("fs");
        await invokeHost("cmd_fs_write_text", { path, content });
      }
    },
    async trash(path) {
      assertPerm("trash");
      await invokeHost("cmd_trash_path", { path });
    },
    async reveal(path) {
      assertPerm("reveal");
      await invokeHost("cmd_reveal_in_explorer", { path });
    },
    explorer: {
      async select(fileNames) {
        assertPerm("explorer");
        await invokeHost("cmd_explorer_select", { fileNames });
      }
    },
    async pickColor() {
      assertPerm("color");
      await invokeHost("cmd_set_blur_pause", { paused: true });
      try {
        if (typeof window.EyeDropper === "function") {
          try {
            const dropper = new window.EyeDropper();
            const res = await dropper.open();
            return hexToRgbHsl(res.sRGBHex);
          } catch (err) {
            if (err && err.name === "AbortError") return null;
          }
        }
        const fallbackHex = await invokeHost("cmd_pick_color_fallback");
        return fallbackHex ? hexToRgbHsl(fallbackHex) : null;
      } finally {
        await invokeHost("cmd_set_blur_pause", { paused: false });
      }
    },
    async exec(command, args = [], options = {}) {
      assertPerm("exec");
      return invokeHost("cmd_exec", {
        command,
        args,
        cwd: options.cwd ?? ""
      });
    },
    async openUrl(url) {
      assertPerm("url");
      await invokeHost("cmd_open_url", { url });
    },
    async sendKeys(shortcut) {
      assertPerm("keys");
      await invokeHost("cmd_send_keys", { shortcut });
    },
    async pasteText(text) {
      assertPerm("keys");
      await invokeHost("cmd_paste_text", { text });
    },
    http: {
      async fetch(url, options) {
        assertPerm("http");
        return window.fetch(url, options);
      }
    }
  };
}

const moduleCache = new Map();

export function clearPluginCache() {
  moduleCache.clear();
}

export async function executePlugin(tool, context, inputs = {}) {
  const id = tool.manifest.id;
  let cached = moduleCache.get(id);

  try {
    if (!cached || cached.code !== tool.code) {
      const blob = new Blob([tool.code], { type: "text/javascript" });
      const moduleUrl = URL.createObjectURL(blob);
      try {
        const mod = await import(moduleUrl);
        if (typeof mod.run !== "function") {
          return { ok: false, message: `插件 ${id} 缺少导出的 run() 函数` };
        }
        cached = { code: tool.code, run: mod.run };
        moduleCache.set(id, cached);
      } finally {
        URL.revokeObjectURL(moduleUrl);
      }
    }

    const perms = new Set(tool.manifest.permissions ?? []);
    const api = createScopedApi(perms);
    const frozenContext = Object.freeze({ ...context, files: [...(context.files ?? [])] });

    const result = await cached.run({ context: frozenContext, inputs, api });
    if (!result || typeof result.ok !== "boolean") {
      return { ok: false, message: "插件返回格式不符合 PLUGIN_SPEC 规范" };
    }
    return result;
  } catch (err) {
    return { ok: false, message: err instanceof Error ? err.message : String(err) };
  }
}
