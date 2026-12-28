import { invokeHost, isHostAvailable, listenHost } from "./core/hostBridge.js";
import { executePlugin, clearPluginCache } from "./core/pluginRunner.js";

const appEl = document.getElementById("app");

const state = {
  config: {
    hotkey: "Alt+Space",
    mouseTrigger: "none",
    mouseLongPress: true,
    ignoreFullscreen: true,
    popupPosition: "cursor",
    theme: "system",
    columns: 3,
    hideOnBlur: true,
    launchAtStartup: false,
    showGlobalWhenContextMatches: true
  },
  context: {
    appName: "",
    appPath: null,
    windowTitle: "",
    explorerDir: null,
    files: [],
    selection: "",
    clipboard: ""
  },
  tools: [],
  paths: { baseDir: "", toolsDir: "", cacheDir: "" },
  activeFormTool: null,
  activeView: null,
  showSettings: false,
  showCreatePlugin: false,
  createPluginMode: "local",
  createPluginIdea: "",
  pinned: false,
  recordingHotkey: false,
  toast: null,
  busy: false
};

let toastTimer = null;
let lastTapMod = { key: "", time: 0 };

function setHotkeyRecording(active) {
  state.recordingHotkey = Boolean(active);
  lastTapMod = { key: "", time: 0 };
  if (isHostAvailable()) {
    void invokeHost("cmd_set_hotkey_pause", { paused: state.recordingHotkey }).catch(() => {});
  }
}

function formatHotkeyDisplay(hk) {
  if (hk === "Ctrl+Ctrl") return "双击 Ctrl";
  if (hk === "Alt+Alt") return "双击 Alt";
  if (hk === "Shift+Shift") return "双击 Shift";
  return hk || "未设置";
}

async function injectIconSprite() {
  try {
    const res = await fetch("./icons/fluent-sprite.svg");
    if (!res.ok) return;
    const svgText = await res.text();
    const host = document.createElement("div");
    host.innerHTML = svgText;
    document.body.prepend(host);
  } catch {
    // ignore
  }
}

function applyTheme(theme) {
  if (theme === "light" || theme === "dark") {
    document.documentElement.dataset.theme = theme;
  } else {
    delete document.documentElement.dataset.theme;
  }
}

function showToast(message, isError = false, autoHideMs = 2200) {
  state.toast = { message, isError };
  render();
  if (toastTimer) window.clearTimeout(toastTimer);
  toastTimer = window.setTimeout(() => {
    state.toast = null;
    render();
  }, autoHideMs);
}

function iconSvg(name, className = "sk-tool-icon") {
  const safeName = document.getElementById(`icon-${name}`) ? name : "apps";
  return `<svg class="${className}" aria-hidden="true"><use href="#icon-${safeName}"></use></svg>`;
}

function escapeHtml(str) {
  return String(str)
    .replace(/&/g, "&amp;")
    .replace(/</g, "&lt;")
    .replace(/>/g, "&gt;")
    .replace(/"/g, "&quot;");
}

function checkRequirements(tool) {
  const reqs = tool.manifest.require ?? [];
  for (const r of reqs) {
    if (r === "selection" && !state.context.selection) return { ready: false, reason: "需要先选中文本" };
    if (r === "clipboard" && !state.context.clipboard) return { ready: false, reason: "剪贴板为空" };
    if (r === "files" && (state.context.files?.length ?? 0) === 0) return { ready: false, reason: "需在资源管理器中选中文件" };
    if (r === "folders" && (state.context.files?.length ?? 0) === 0) return { ready: false, reason: "需在资源管理器中选中文件夹" };
    if (r === "explorer_dir" && !state.context.explorerDir) return { ready: false, reason: "仅在资源管理器窗口可用" };
  }
  return { ready: true };
}

function isGlobalTool(tool) {
  return (tool.manifest.apps ?? []).includes("*");
}

function matchesCurrentApp(tool) {
  const current = (state.context.appName ?? "").toLowerCase();
  if (!current) return false;
  return (tool.manifest.apps ?? []).some(
    (app) => app !== "*" && app.toLowerCase() === current
  );
}

async function handleToolOutput(output) {
  switch (output.type) {
    case "silent":
      if (!state.pinned) await invokeHost("cmd_hide_panel");
      break;
    case "toast":
      showToast(output.message);
      break;
    case "copy":
      await invokeHost("cmd_clipboard_write", { text: output.text });
      if (!state.pinned) await invokeHost("cmd_hide_panel");
      break;
    case "copy_and_toast":
      await invokeHost("cmd_clipboard_write", { text: output.text });
      showToast(output.message);
      break;
    case "paste":
      await invokeHost("cmd_paste_text", { text: output.text });
      break;
    case "view_text":
    case "view_kv":
    case "view_list":
    case "view_table":
      state.activeFormTool = null;
      state.showSettings = false;
      state.activeView = output;
      render();
      await invokeHost("cmd_ensure_visible");
      break;
  }
}

async function runTool(tool, inputs = {}) {
  if (state.busy) return;
  state.busy = true;
  render();

  const res = await executePlugin(tool, state.context, inputs);
  state.busy = false;

  if (!res.ok) {
    showToast(res.message, true, 3000);
    return;
  }
  await handleToolOutput(res.output);
}

function onToolClick(tool) {
  if (tool.manifest.mode === "form") {
    state.activeFormTool = tool;
    state.activeView = null;
    state.showSettings = false;
    render();
    const firstInput = appEl.querySelector("input, select, textarea");
    if (firstInput) firstInput.focus();
    return;
  }
  void runTool(tool);
}

async function saveConfigPatch(patch, toastMsg = "设置已保存") {
  const prevConfig = state.config;
  state.config = { ...state.config, ...patch };
  applyTheme(state.config.theme);
  render();
  if (!isHostAvailable()) return;
  try {
    await invokeHost("cmd_save_config", { config: state.config });
    if (toastMsg) showToast(toastMsg, false, 1500);
  } catch (err) {
    state.config = prevConfig;
    applyTheme(state.config.theme);
    render();
    showToast(err instanceof Error ? err.message : "保存设置失败", true, 3200);
  }
}

function formatKeyEventToHotkey(e) {
  if (e.repeat) return null;

  const doubleTapMap = { Control: "Ctrl", Alt: "Alt", Shift: "Shift" };
  if (doubleTapMap[e.key]) {
    const modName = doubleTapMap[e.key];
    const onlySelf =
      (modName === "Ctrl" && !e.altKey && !e.shiftKey && !e.metaKey) ||
      (modName === "Alt" && !e.ctrlKey && !e.shiftKey && !e.metaKey) ||
      (modName === "Shift" && !e.ctrlKey && !e.altKey && !e.metaKey);

    if (onlySelf) {
      const now = Date.now();
      if (lastTapMod.key === modName && now - lastTapMod.time <= 450) {
        lastTapMod = { key: "", time: 0 };
        return `${modName}+${modName}`;
      }
      lastTapMod = { key: modName, time: now };
      return "WAIT_DOUBLE";
    }
    lastTapMod = { key: "", time: 0 };
    return null;
  }

  lastTapMod = { key: "", time: 0 };

  const mods = [];
  if (e.ctrlKey) mods.push("Ctrl");
  if (e.altKey) mods.push("Alt");
  if (e.shiftKey) mods.push("Shift");
  if (e.metaKey) mods.push("Win");

  if (e.key === "Meta") return null;

  let keyName = e.key;
  if (e.code === "Space" || keyName === " ") keyName = "Space";
  else if (keyName.length === 1) keyName = keyName.toUpperCase();
  else if (keyName === "Escape") return "CANCEL";

  if (mods.length === 0 && !/^F\d{1,2}$/.test(keyName)) {
    return null; // Require modifier unless function key F1-F12
  }
  return [...mods, keyName].join("+");
}

function renderGridSection(title, tools) {
  if (tools.length === 0) return "";
  const buttons = tools
    .map((tool) => {
      const check = checkRequirements(tool);
      const tooltip = check.ready
        ? tool.manifest.description ?? tool.manifest.name
        : check.reason ?? "";
      return `
        <button
          class="sk-tool-btn"
          data-tool-id="${escapeHtml(tool.manifest.id)}"
          title="${escapeHtml(tooltip)}"
          ${check.ready ? "" : "disabled"}
        >
          ${iconSvg(tool.manifest.icon)}
          <span class="sk-tool-name">${escapeHtml(tool.manifest.name)}</span>
        </button>
      `;
    })
    .join("");

  return `
    <section>
      <div class="sk-section-label">${escapeHtml(title)}</div>
      <div class="sk-grid" style="--sk-cols:${state.config.columns}">${buttons}</div>
    </section>
  `;
}

function renderFormView(tool) {
  const fields = (tool.manifest.inputs ?? [])
    .map((f) => {
      const id = `field-${escapeHtml(f.key)}`;
      if (f.type === "toggle") {
        return `
          <div class="sk-field sk-field-inline">
            <label class="sk-label" for="${id}">${escapeHtml(f.label)}</label>
            <input id="${id}" name="${escapeHtml(f.key)}" type="checkbox" class="sk-toggle" ${f.default ? "checked" : ""} />
          </div>
        `;
      }
      if (f.type === "select") {
        const opts = (f.options ?? [])
          .map(
            (o) =>
              `<option value="${escapeHtml(o.value)}" ${String(f.default ?? "") === o.value ? "selected" : ""}>${escapeHtml(o.label)}</option>`
          )
          .join("");
        return `
          <div class="sk-field">
            <label class="sk-label" for="${id}">${escapeHtml(f.label)}</label>
            <select id="${id}" name="${escapeHtml(f.key)}" class="sk-select">${opts}</select>
          </div>
        `;
      }
      if (f.type === "textarea") {
        return `
          <div class="sk-field">
            <label class="sk-label" for="${id}">${escapeHtml(f.label)}</label>
            <textarea id="${id}" name="${escapeHtml(f.key)}" class="sk-textarea" placeholder="${escapeHtml(f.placeholder ?? "")}" ${f.required ? "required" : ""}>${escapeHtml(String(f.default ?? ""))}</textarea>
          </div>
        `;
      }
      if (f.type === "path") {
        const pathKind = f.pathKind === "folder" ? "folder" : "file";
        return `
          <div class="sk-field">
            <label class="sk-label" for="${id}">${escapeHtml(f.label)}</label>
            <div class="sk-path-row">
              <input
                id="${id}"
                name="${escapeHtml(f.key)}"
                type="text"
                class="sk-input"
                value="${escapeHtml(String(f.default ?? ""))}"
                placeholder="${escapeHtml(f.placeholder ?? (pathKind === "folder" ? "选择或输入文件夹路径" : "选择或输入文件路径"))}"
                ${f.required ? "required" : ""}
              />
              <button
                type="button"
                class="sk-btn"
                data-pick-path-id="${id}"
                data-pick-path-kind="${pathKind}"
              >浏览</button>
            </div>
          </div>
        `;
      }
      const inputType = f.type === "number" ? "number" : "text";
      return `
        <div class="sk-field">
          <label class="sk-label" for="${id}">${escapeHtml(f.label)}</label>
          <input
            id="${id}"
            name="${escapeHtml(f.key)}"
            type="${inputType}"
            class="sk-input"
            value="${escapeHtml(String(f.default ?? ""))}"
            placeholder="${escapeHtml(f.placeholder ?? "")}"
            ${f.required ? "required" : ""}
            ${f.min !== undefined ? `min="${f.min}"` : ""}
            ${f.max !== undefined ? `max="${f.max}"` : ""}
            ${f.step !== undefined ? `step="${f.step}"` : ""}
          />
        </div>
      `;
    })
    .join("");

  return `
    <form class="sk-form" id="sk-plugin-form">
      ${fields}
      <div class="sk-actions-row">
        <button type="button" class="sk-btn" id="sk-back-btn">返回</button>
        <button type="submit" class="sk-btn sk-btn-primary" ${state.busy ? "disabled" : ""}>
          ${state.busy ? "执行中..." : "执行"}
        </button>
      </div>
    </form>
  `;
}

function renderResultView(view) {
  if (view.type === "view_kv") {
    const swatch = view.swatch
      ? `<div class="sk-swatch-bar" style="background:${escapeHtml(view.swatch)}"></div>`
      : "";
    const rows = (view.items ?? [])
      .map(
        (item, idx) => `
          <div class="sk-kv-row">
            <span class="sk-kv-label">${escapeHtml(item.label)}</span>
            <span class="sk-kv-value" title="${escapeHtml(item.value)}">${escapeHtml(item.value)}</span>
            ${
              item.copyable !== false
                ? `<button class="sk-icon-btn" data-copy-idx="${idx}" title="复制">${iconSvg("copy", "sk-tool-icon")}</button>`
                : ""
            }
          </div>
        `
      )
      .join("");
    return `<div class="sk-view-card">${swatch}<div class="sk-kv-list">${rows}</div></div>`;
  }

  if (view.type === "view_text") {
    const preClass = view.monospace === false ? "sk-pre sk-pre-sans" : "sk-pre";
    return `
      <div class="sk-view-card">
        <pre class="${preClass}">${escapeHtml(view.text)}</pre>
        <div class="sk-actions-row">
          <button class="sk-btn sk-btn-primary" id="sk-copy-text-btn">复制全部</button>
        </div>
      </div>
    `;
  }

  if (view.type === "view_list") {
    const items = (view.items ?? [])
      .map(
        (it, idx) => `
          <div class="sk-kv-row">
            <span class="sk-kv-label">${escapeHtml(it.title)}</span>
            <span class="sk-kv-value">${escapeHtml(it.subtitle ?? it.value ?? "")}</span>
            ${
              it.value
                ? `<button class="sk-icon-btn" data-copy-list-idx="${idx}" title="复制">${iconSvg("copy", "sk-tool-icon")}</button>`
                : ""
            }
          </div>
        `
      )
      .join("");
    return `<div class="sk-view-card"><div class="sk-list">${items}</div></div>`;
  }

  if (view.type === "view_table") {
    const head = (view.columns ?? []).map((c) => `<th>${escapeHtml(c)}</th>`).join("");
    const body = (view.rows ?? [])
      .map((r) => `<tr>${r.map((cell) => `<td>${escapeHtml(cell)}</td>`).join("")}</tr>`)
      .join("");
    return `
      <div class="sk-view-card">
        <div class="sk-table-wrap">
          <table class="sk-table"><thead><tr>${head}</tr></thead><tbody>${body}</tbody></table>
        </div>
      </div>
    `;
  }
  return "";
}

function renderSettingsView() {
  const c = state.config;
  const hotkeyLabel = state.recordingHotkey
    ? lastTapMod.key
      ? `再按 ${lastTapMod.key} 双击`
      : "按下快捷键..."
    : formatHotkeyDisplay(c.hotkey);

  return `
    <div class="sk-settings">
      <div class="sk-settings-group">
        <div class="sk-section-label">呼出与触发</div>
        <div class="sk-settings-card">
          <div class="sk-setting-row">
            <span class="sk-setting-label">全局快捷键</span>
            <button type="button" id="set-hotkey" class="sk-input sk-hotkey-box ${state.recordingHotkey ? "is-recording" : ""}">
              ${escapeHtml(hotkeyLabel)}
            </button>
          </div>
          <div class="sk-setting-row">
            <span class="sk-setting-label">鼠标触发</span>
            <select id="set-mouse-trigger" class="sk-select sk-setting-control">
              <option value="none" ${c.mouseTrigger === "none" ? "selected" : ""}>关闭</option>
              <option value="MButton" ${c.mouseTrigger === "MButton" ? "selected" : ""}>鼠标中键</option>
              <option value="XButton1" ${c.mouseTrigger === "XButton1" ? "selected" : ""}>侧键 1 (后退)</option>
              <option value="XButton2" ${c.mouseTrigger === "XButton2" ? "selected" : ""}>侧键 2 (前进)</option>
            </select>
          </div>
          ${
            c.mouseTrigger !== "none"
              ? `
            <div class="sk-setting-row">
              <span class="sk-setting-label">长按鼠标触发 (防误触)</span>
              <input id="set-mouse-longpress" type="checkbox" class="sk-toggle" ${c.mouseLongPress ? "checked" : ""} />
            </div>`
              : ""
          }
          <div class="sk-setting-row">
            <span class="sk-setting-label">全屏免打扰</span>
            <input id="set-ignore-fullscreen" type="checkbox" class="sk-toggle" ${c.ignoreFullscreen ? "checked" : ""} />
          </div>
        </div>
      </div>

      <div class="sk-settings-group">
        <div class="sk-section-label">面板与外观</div>
        <div class="sk-settings-card">
          <div class="sk-setting-row">
            <span class="sk-setting-label">弹出位置</span>
            <select id="set-popup-pos" class="sk-select sk-setting-control">
              <option value="cursor" ${c.popupPosition === "cursor" ? "selected" : ""}>跟随鼠标</option>
              <option value="center" ${c.popupPosition === "center" ? "selected" : ""}>屏幕居中</option>
              <option value="last" ${c.popupPosition === "last" ? "selected" : ""}>记住上次位置</option>
            </select>
          </div>
          <div class="sk-setting-row">
            <span class="sk-setting-label">网格列数</span>
            <select id="set-columns" class="sk-select sk-setting-control">
              <option value="3" ${Number(c.columns) === 3 ? "selected" : ""}>3 列</option>
              <option value="4" ${Number(c.columns) === 4 ? "selected" : ""}>4 列</option>
            </select>
          </div>
          <div class="sk-setting-row">
            <span class="sk-setting-label">外观主题</span>
            <select id="set-theme" class="sk-select sk-setting-control">
              <option value="system" ${c.theme === "system" ? "selected" : ""}>跟随系统</option>
              <option value="light" ${c.theme === "light" ? "selected" : ""}>浅色</option>
              <option value="dark" ${c.theme === "dark" ? "selected" : ""}>深色</option>
            </select>
          </div>
          <div class="sk-setting-row">
            <span class="sk-setting-label">失焦自动隐藏</span>
            <input id="set-hide-blur" type="checkbox" class="sk-toggle" ${c.hideOnBlur ? "checked" : ""} />
          </div>
          <div class="sk-setting-row">
            <span class="sk-setting-label">匹配应用时保留全局工具</span>
            <input id="set-show-global" type="checkbox" class="sk-toggle" ${c.showGlobalWhenContextMatches !== false ? "checked" : ""} />
          </div>
        </div>
      </div>

      <div class="sk-settings-group">
        <div class="sk-section-label">系统与便携</div>
        <div class="sk-settings-card">
          <div class="sk-setting-row">
            <span class="sk-setting-label">开机自动启动</span>
            <input id="set-startup" type="checkbox" class="sk-toggle" ${c.launchAtStartup ? "checked" : ""} />
          </div>
        </div>
        <div class="sk-settings-footer">
          <button type="button" class="sk-btn" id="set-open-tools">打开插件目录</button>
          <button type="button" class="sk-btn" id="set-open-config">打开配置文件</button>
        </div>
      </div>
    </div>
  `;
}

function buildPluginPrompt(mode, ideaRaw) {
  const idea = (ideaRaw || "").trim() || "[在这里描述你想做的小工具功能]";
  const baseDir = state.paths.baseDir || "<SnapKit目录>";
  const toolsDir = state.paths.toolsDir || `${baseDir}\\tools`;
  const cacheDir = state.paths.cacheDir || "%LOCALAPPDATA%\\SnapKit";
  const existingIds = state.tools.map((t) => t.manifest.id).join(", ") || "无";

  if (mode === "local") {
    return [
      "请帮我为 Windows 11 快捷工具面板 SnapKit 创建一个新插件。",
      "",
      "【我的需求】",
      idea,
      "",
      "【项目路径与约束】",
      `- SnapKit 根目录：${baseDir}`,
      `- 插件目录：${toolsDir}`,
      `- 插件错误日志：${cacheDir}\\plugin-errors.log`,
      `- 现有插件 ID（请勿重名）：${existingIds}`,
      "",
      "【执行步骤】",
      `1. 先完整阅读 ${baseDir}\\PLUGIN_SPEC.md、${baseDir}\\schemas\\tool.schema.json 以及 ${baseDir}\\_templates\\ 下的模板（若文件存在）。`,
      "2. 严格遵守 Host-Owned UI 与单文件铁律：插件只包含 tools/<kebab-case-id>/tool.json 和 main.js；严禁写 HTML/CSS、严禁引入外部 npm 依赖、严禁在 main.js 中相对路径 import 同级文件；图标必须命中官方 Fluent 白名单；删除文件必须用 api.trash()。",
      `3. 直接在 ${toolsDir}\\<plugin-id>\\ 下创建 tool.json 和 main.js（UTF-8 无 BOM），并执行 node --check 校验 main.js 语法、校验 tool.json 合法性。`,
      "4. 完成后告诉我插件名称和用法，我点一下 SnapKit 的刷新按钮即可生效。"
    ].join("\n");
  }

  return [
    "请帮我为 Windows 11 快捷工具面板 SnapKit 编写一个新插件。",
    "",
    "【我的需求】",
    idea,
    "",
    "【核心铁律（违反会被宿主拒绝加载）】",
    "1. Host-Owned UI：只包含 tools/<plugin-id>/tool.json 和 main.js 两个文件，严禁写 HTML/CSS 或操作 DOM，严禁外部 npm 依赖。",
    "2. 单文件运行时：main.js 通过 Blob ES Module 加载，禁止相对路径 import 同级 .js 文件，所有逻辑写在 main.js 中。",
    "3. 安全删除：凡涉及删除用户文件/目录，必须调用 api.trash(path) 移入回收站，严禁永久删除。",
    `4. 现有插件 ID（请勿重名）：${existingIds}`,
    "",
    "【tool.json 精确规范】",
    "- 必填字段：id（小写 kebab-case，与文件夹名完全一致）、name（2~6 个汉字，如“格式化 JSON”）、description（一句话简介，无 Emoji）、icon（仅限以下 70 枚官方 Fluent 图标：apps, flash, sparkle, search, filter, settings, wrench, pin, star, history, clock, calculator, translate, info, checkmark-circle, dismiss-circle, folder, folder-open, folder-add, folder-arrow-up, folder-arrow-right, folder-zip, archive, document, document-text, document-copy, document-search, arrow-export, arrow-import, delete, rename, open, clipboard, clipboard-paste, clipboard-text, copy, cut, text-case-title, text-align-left, text-bullet-list, code-text, braces, number-symbol, broom, color, eyedropper, image, image-edit, screenshot, crop, resize-image, camera, play, speaker, window, window-apps, window-dev-tools, desktop, terminal, code, bug, globe, link, qr-code, lock-closed, key, arrow-sync, power）、mode（action | form | view）、apps（[\"*\"] 全局，或 [\"explorer.exe\"] 等进程名数组）。",
    "- 可选字段：category（如“全局”/“文件”/“文本”）、require（可选值仅限 clipboard | files | folders | explorer_dir；暂不要使用 selection）、permissions（按需声明：clipboard | fs | trash | reveal | explorer | color | exec | url | keys | http）。",
    "- 若 mode 为 form，必填 inputs（1~5 项），每项结构：{ key, label, type, placeholder?, default?, required?, options?(select必填: [{ value, label }]), min?, max?, step?, pathKind?(path可选: \"file\"|\"folder\") }；type 仅限 text | textarea | number | select | toggle | path。",
    "",
    "【main.js 精确契约】",
    "- 必须导出：export async function run({ context, inputs, api }) { ... }",
    "- context（只读）：{ appName, appPath, windowTitle, explorerDir, files: string[], clipboard }",
    "- api（须在 permissions 声明对应权限）：",
    "  - clipboard: api.clipboard.readText() -> Promise<string>, api.clipboard.writeText(text)",
    "  - fs: api.fs.listDir(dir) -> Promise<Array<{ name, path, isDir, size }>>, api.fs.move(src, dst), api.fs.mkdir(dir), api.fs.exists(p) -> Promise<boolean>, api.fs.readText(p) -> Promise<string>, api.fs.writeText(p, text)",
    "  - trash: api.trash(path) | reveal: api.reveal(path) | explorer: api.explorer.select(fileNames: string[])",
    "  - color: api.pickColor() -> Promise<{ hex, rgb, hsl } | null> | url: api.openUrl(url)",
    "  - exec: api.exec(cmd, argsArray, { cwd? }) -> Promise<{ code, stdout, stderr }>",
    "  - keys: api.sendKeys(shortcut), api.pasteText(text) | http: api.http.fetch(url, options?)",
    "- 返回格式（异常分支务必 catch 并返回 ok: false）：",
    "  - 失败：{ ok: false, message: \"具体中文原因\" }",
    "  - 成功：{ ok: true, output }，output.type 及其必填字段仅限：",
    "    - silent: { type: \"silent\" }",
    "    - toast: { type: \"toast\", message }",
    "    - copy: { type: \"copy\", text }",
    "    - copy_and_toast: { type: \"copy_and_toast\", text, message }",
    "    - paste: { type: \"paste\", text }",
    "    - view_text: { type: \"view_text\", title, text, monospace?: boolean }",
    "    - view_kv: { type: \"view_kv\", title, items: [{ label, value, copyable?: boolean }], swatch?: \"#RRGGBB\" }",
    "    - view_list: { type: \"view_list\", title, items: [{ title, subtitle?, value? }] }",
    "    - view_table: { type: \"view_table\", title, columns: string[], rows: string[][] }",
    "",
    "【请按以下格式输出】",
    "1. 建议的插件 ID（kebab-case）与简短用法说明",
    "2. 完整的 tool.json 代码",
    "3. 完整的 main.js 代码",
    `4. 一段可直接粘贴到 PowerShell 运行的一键落盘脚本：使用单引号 Here-String (@' ... '@) 与 [System.IO.File]::WriteAllText(..., [System.Text.UTF8Encoding]::new($false))，在 ${toolsDir}\\<plugin-id>\\ 下无乱码创建 UTF-8 无 BOM 的 tool.json 和 main.js。`
  ].join("\n");
}

function renderCreatePluginView() {
  const isLocal = state.createPluginMode === "local";
  const hint = isLocal
    ? "适用于 Claude Code、Cursor、Gemini CLI 等能直接读写电脑文件的 AI。提示词会自动带上当前目录路径，AI 写完后点下方「刷新插件」即可生效。"
    : "适用于 Gemini、ChatGPT、DeepSeek 等网页聊天 AI。提示词内置完整插件规范，AI 会输出代码和一键落盘命令，无需手工读文档。";

  return `
    <div class="sk-create-view">
      <div class="sk-field">
        <label class="sk-label" for="cp-idea">想要什么工具？（选填）</label>
        <textarea
          id="cp-idea"
          class="sk-textarea"
          placeholder="例如：把选中的 PNG 图片批量转为 JPG，或统计剪贴板字数"
        >${escapeHtml(state.createPluginIdea)}</textarea>
      </div>

      <div class="sk-field">
        <span class="sk-label">你要把提示词发给哪种 AI？</span>
        <div class="sk-segmented">
          <button type="button" class="sk-seg-btn ${isLocal ? "is-active" : ""}" data-cp-mode="local">本地 AI 助手</button>
          <button type="button" class="sk-seg-btn ${!isLocal ? "is-active" : ""}" data-cp-mode="web">网页聊天 AI</button>
        </div>
      </div>

      <div class="sk-hint-card">${escapeHtml(hint)}</div>

      <button type="button" class="sk-btn sk-btn-primary sk-btn-full" id="cp-copy-btn">复制 AI 提示词</button>

      <div class="sk-settings-footer">
        <button type="button" class="sk-btn" id="cp-open-tools">打开插件目录</button>
        <button type="button" class="sk-btn" id="cp-refresh-tools">刷新插件</button>
      </div>
    </div>
  `;
}

function render() {
  const isSubView = Boolean(state.activeFormTool || state.activeView || state.showSettings || state.showCreatePlugin);
  const headerTitle = state.showCreatePlugin
    ? "AI 创建插件"
    : state.showSettings
      ? "设置"
      : state.activeFormTool
        ? state.activeFormTool.manifest.name
        : state.activeView && state.activeView.title
          ? state.activeView.title
          : "SnapKit";

  const appBadge =
    !isSubView && state.context.appName
      ? `<span class="sk-app-badge" title="${escapeHtml(state.context.appName)}">${escapeHtml(state.context.appName)}</span>`
      : "";

  let bodyHtml = "";
  if (state.showCreatePlugin) {
    bodyHtml = renderCreatePluginView();
  } else if (state.showSettings) {
    bodyHtml = renderSettingsView();
  } else if (state.activeFormTool) {
    bodyHtml = renderFormView(state.activeFormTool);
  } else if (state.activeView) {
    bodyHtml = renderResultView(state.activeView);
  } else {
    const appTools = state.tools.filter(matchesCurrentApp);
    const showGlobal = appTools.length === 0 || state.config.showGlobalWhenContextMatches !== false;
    const globalTools = showGlobal ? state.tools.filter(isGlobalTool) : [];

    const appSectionLabel =
      (state.context.appName ?? "").toLowerCase() === "explorer.exe"
        ? "资源管理器"
        : state.context.appName || "当前应用";

    bodyHtml =
      renderGridSection("全局工具", globalTools) +
      renderGridSection(appSectionLabel, appTools);

    if (!bodyHtml.trim()) {
      bodyHtml = `<div class="sk-empty">tools/ 目录下暂无可用插件</div>`;
    }
  }

  const toastHtml = state.toast
    ? `<div class="sk-toast ${state.toast.isError ? "sk-toast-error" : ""}">${escapeHtml(state.toast.message)}</div>`
    : "";

  appEl.innerHTML = `
    <div class="sk-resize sk-resize-n" data-edge="12"></div>
    <div class="sk-resize sk-resize-s" data-edge="15"></div>
    <div class="sk-resize sk-resize-w" data-edge="10"></div>
    <div class="sk-resize sk-resize-e" data-edge="11"></div>
    <div class="sk-resize sk-resize-nw" data-edge="13"></div>
    <div class="sk-resize sk-resize-ne" data-edge="14"></div>
    <div class="sk-resize sk-resize-sw" data-edge="16"></div>
    <div class="sk-resize sk-resize-se" data-edge="17"></div>
    <header class="sk-header">
      <div class="sk-header-left">
        ${
          isSubView
            ? `<button class="sk-icon-btn" id="sk-header-back" title="返回">${iconSvg("arrow-left", "sk-tool-icon")}</button>`
            : ""
        }
        <span class="sk-title">${escapeHtml(headerTitle)}</span>
        ${appBadge}
      </div>
      <div class="sk-header-actions">
        <button class="sk-icon-btn ${state.showCreatePlugin ? "is-active" : ""}" id="sk-create-btn" title="AI 创建插件">${iconSvg("add", "sk-tool-icon")}</button>
        <button class="sk-icon-btn ${state.pinned ? "is-active" : ""}" id="sk-pin-btn" title="${state.pinned ? "取消固定" : "固定面板"}">${iconSvg(state.pinned ? "pin-filled" : "pin", "sk-tool-icon")}</button>
        <button class="sk-icon-btn ${state.showSettings ? "is-active" : ""}" id="sk-settings-btn" title="设置">${iconSvg("settings", "sk-tool-icon")}</button>
        <button class="sk-icon-btn" id="sk-reload-btn" title="重新加载插件">${iconSvg("arrow-sync", "sk-tool-icon")}</button>
        <button class="sk-icon-btn" id="sk-close-btn" title="隐藏 (Esc)">${iconSvg("dismiss", "sk-tool-icon")}</button>
      </div>
    </header>
    <main class="sk-body">${bodyHtml}</main>
    ${toastHtml}
  `;

  bindEvents();
}

function bindEvents() {
  appEl.querySelectorAll(".sk-resize").forEach((el) => {
    el.addEventListener("mousedown", (e) => {
      if (e.button !== 0) return;
      e.preventDefault();
      e.stopPropagation();
      void invokeHost("cmd_start_resize", { edge: Number(el.dataset.edge) });
    });
  });

  const headerEl = appEl.querySelector(".sk-header");
  headerEl?.addEventListener("mousedown", (e) => {
    if (e.button !== 0) return;
    if (e.target.closest("button")) return;
    void invokeHost("cmd_start_drag");
  });

  document.getElementById("sk-close-btn")?.addEventListener("click", () => {
    setHotkeyRecording(false);
    void invokeHost("cmd_hide_panel");
  });

  document.getElementById("sk-pin-btn")?.addEventListener("click", async () => {
    state.pinned = !state.pinned;
    render();
    if (isHostAvailable()) {
      await invokeHost("cmd_set_pinned", { pinned: state.pinned });
    }
    showToast(state.pinned ? "面板已固定" : "已取消固定", false, 1200);
  });

  document.getElementById("sk-create-btn")?.addEventListener("click", () => {
    setHotkeyRecording(false);
    state.showCreatePlugin = !state.showCreatePlugin;
    if (state.showCreatePlugin) {
      state.showSettings = false;
      state.activeFormTool = null;
      state.activeView = null;
    }
    render();
  });

  document.getElementById("sk-settings-btn")?.addEventListener("click", () => {
    setHotkeyRecording(false);
    state.showSettings = !state.showSettings;
    if (state.showSettings) {
      state.showCreatePlugin = false;
      state.activeFormTool = null;
      state.activeView = null;
    }
    render();
  });

  document.getElementById("sk-reload-btn")?.addEventListener("click", async () => {
    await refreshTools();
    showToast("插件已刷新");
  });

  const goBack = () => {
    state.activeFormTool = null;
    state.activeView = null;
    state.showSettings = false;
    state.showCreatePlugin = false;
    setHotkeyRecording(false);
    render();
  };
  document.getElementById("sk-header-back")?.addEventListener("click", goBack);
  document.getElementById("sk-back-btn")?.addEventListener("click", goBack);

  appEl.querySelectorAll(".sk-tool-btn").forEach((btn) => {
    btn.addEventListener("click", () => {
      const id = btn.dataset.toolId;
      const tool = state.tools.find((t) => t.manifest.id === id);
      if (tool) onToolClick(tool);
    });
  });

  // Create plugin guide bindings
  if (state.showCreatePlugin) {
    document.getElementById("cp-idea")?.addEventListener("input", (e) => {
      state.createPluginIdea = e.target.value;
    });
    appEl.querySelectorAll("[data-cp-mode]").forEach((btn) => {
      btn.addEventListener("click", () => {
        state.createPluginMode = btn.dataset.cpMode;
        render();
      });
    });
    document.getElementById("cp-copy-btn")?.addEventListener("click", async () => {
      const prompt = buildPluginPrompt(state.createPluginMode, state.createPluginIdea);
      if (isHostAvailable()) {
        await invokeHost("cmd_clipboard_write", { text: prompt });
      } else if (navigator.clipboard?.writeText) {
        await navigator.clipboard.writeText(prompt);
      }
      showToast("已复制提示词，直接粘贴给 AI 即可", false, 2200);
    });
    document.getElementById("cp-open-tools")?.addEventListener("click", () => {
      void invokeHost("cmd_open_tools_dir");
    });
    document.getElementById("cp-refresh-tools")?.addEventListener("click", async () => {
      await refreshTools();
      showToast("插件列表已刷新", false, 1600);
    });
  }

  // Settings bindings
  if (state.showSettings) {
    document.getElementById("set-hotkey")?.addEventListener("click", () => {
      setHotkeyRecording(!state.recordingHotkey);
      render();
    });
    document.getElementById("set-mouse-trigger")?.addEventListener("change", (e) => {
      void saveConfigPatch({ mouseTrigger: e.target.value }, "鼠标触发已更新");
    });
    document.getElementById("set-mouse-longpress")?.addEventListener("change", (e) => {
      void saveConfigPatch({ mouseLongPress: e.target.checked });
    });
    document.getElementById("set-ignore-fullscreen")?.addEventListener("change", (e) => {
      void saveConfigPatch({ ignoreFullscreen: e.target.checked });
    });
    document.getElementById("set-popup-pos")?.addEventListener("change", (e) => {
      void saveConfigPatch({ popupPosition: e.target.value });
    });
    document.getElementById("set-columns")?.addEventListener("change", (e) => {
      void saveConfigPatch({ columns: Number(e.target.value) });
    });
    document.getElementById("set-theme")?.addEventListener("change", (e) => {
      void saveConfigPatch({ theme: e.target.value });
    });
    document.getElementById("set-hide-blur")?.addEventListener("change", (e) => {
      void saveConfigPatch({ hideOnBlur: e.target.checked });
    });
    document.getElementById("set-show-global")?.addEventListener("change", (e) => {
      void saveConfigPatch({ showGlobalWhenContextMatches: e.target.checked });
    });
    document.getElementById("set-startup")?.addEventListener("change", (e) => {
      void saveConfigPatch(
        { launchAtStartup: e.target.checked },
        e.target.checked ? "已开启开机自启动" : "已关闭开机自启动"
      );
    });
    document.getElementById("set-open-tools")?.addEventListener("click", () => {
      void invokeHost("cmd_open_tools_dir");
    });
    document.getElementById("set-open-config")?.addEventListener("click", () => {
      void invokeHost("cmd_open_config_file");
    });
  }

  const formEl = document.getElementById("sk-plugin-form");
  if (formEl && state.activeFormTool) {
    const tool = state.activeFormTool;
    formEl.querySelectorAll("[data-pick-path-id]").forEach((btn) => {
      btn.addEventListener("click", async () => {
        const inputId = btn.dataset.pickPathId;
        const pathKind = btn.dataset.pickPathKind || "file";
        try {
          const picked = await invokeHost("cmd_pick_path", { pathKind });
          const inputEl = document.getElementById(inputId);
          if (picked && inputEl) {
            inputEl.value = picked;
          }
        } catch (err) {
          showToast(err instanceof Error ? err.message : "选择路径失败", true, 2400);
        }
      });
    });
    formEl.addEventListener("submit", (e) => {
      e.preventDefault();
      const values = {};
      for (const field of tool.manifest.inputs ?? []) {
        const el = formEl.elements.namedItem(field.key);
        if (!el) continue;
        if (field.type === "toggle") values[field.key] = el.checked;
        else if (field.type === "number") values[field.key] = Number(el.value);
        else values[field.key] = el.value;
      }
      void runTool(tool, values);
    });
  }

  if (state.activeView?.type === "view_kv") {
    const items = state.activeView.items ?? [];
    appEl.querySelectorAll("[data-copy-idx]").forEach((btn) => {
      btn.addEventListener("click", async () => {
        const idx = Number(btn.dataset.copyIdx);
        const val = items[idx]?.value;
        if (val !== undefined) {
          await invokeHost("cmd_clipboard_write", { text: val });
          showToast(`已复制 ${val}`);
        }
      });
    });
  }

  if (state.activeView?.type === "view_text") {
    const text = state.activeView.text;
    document.getElementById("sk-copy-text-btn")?.addEventListener("click", async () => {
      await invokeHost("cmd_clipboard_write", { text });
      showToast("已复制到剪贴板");
    });
  }

  if (state.activeView?.type === "view_list") {
    const items = state.activeView.items ?? [];
    appEl.querySelectorAll("[data-copy-list-idx]").forEach((btn) => {
      btn.addEventListener("click", async () => {
        const idx = Number(btn.dataset.copyListIdx);
        const val = items[idx]?.value;
        if (val !== undefined) {
          await invokeHost("cmd_clipboard_write", { text: val });
          showToast("已复制到剪贴板");
        }
      });
    });
  }
}

async function refreshTools() {
  if (!isHostAvailable()) return;
  clearPluginCache();
  state.tools = await invokeHost("cmd_list_tools");
  render();
}

async function bootstrap() {
  await injectIconSprite();

  if (isHostAvailable()) {
    const [loadedCfg, loadedPaths, loadedCtx] = await Promise.all([
      invokeHost("cmd_get_config"),
      invokeHost("cmd_get_paths").catch(() => ({ baseDir: "", toolsDir: "", cacheDir: "" })),
      invokeHost("cmd_get_context").catch(() => null)
    ]);
    state.config = { ...state.config, ...loadedCfg };
    if (loadedPaths && typeof loadedPaths === "object") {
      state.paths = { ...state.paths, ...loadedPaths };
    }
    if (loadedCtx && typeof loadedCtx === "object") {
      state.context = { ...state.context, ...loadedCtx };
    }
    applyTheme(state.config.theme);
    await refreshTools();

    listenHost("snapkit://panel-opened", (ctx) => {
      state.context = ctx;
      state.activeFormTool = null;
      state.activeView = null;
      state.showSettings = false;
      state.showCreatePlugin = false;
      state.recordingHotkey = false;
      state.toast = null;
      render();
    });

    listenHost("snapkit://tools-updated", () => {
      void refreshTools();
    });
  } else {
    state.context.appName = "explorer.exe";
    state.context.explorerDir = "D:\\Demo";
    state.context.files = ["D:\\Demo\\sample.zip"];
    render();
  }

  window.addEventListener("keydown", (e) => {
    if (state.recordingHotkey) {
      e.preventDefault();
      e.stopPropagation();
      const combo = formatKeyEventToHotkey(e);
      if (combo === "CANCEL") {
        setHotkeyRecording(false);
        render();
        return;
      }
      if (combo === "WAIT_DOUBLE") {
        render();
        return;
      }
      if (combo) {
        setHotkeyRecording(false);
        void saveConfigPatch({ hotkey: combo }, `快捷键已设为 ${formatHotkeyDisplay(combo)}`);
      }
      return;
    }

    if (e.key === "Escape") {
      if (state.activeFormTool || state.activeView || state.showSettings || state.showCreatePlugin) {
        state.activeFormTool = null;
        state.activeView = null;
        state.showSettings = false;
        state.showCreatePlugin = false;
        render();
      } else {
        void invokeHost("cmd_hide_panel");
      }
    }
  });
}

void bootstrap();
