#pragma once
#include "core.hpp"
#include "d2d.hpp"
#include "js_engine.hpp"
#include "sys.hpp"
#include <atomic>
#include <functional>
#include <memory>
#include "shortcuts.hpp"

namespace sk::ui {

constexpr UINT WM_SK_PLUGIN_DONE = WM_APP + 10;
constexpr UINT WM_SK_PICK_COLOR = WM_APP + 11;
constexpr UINT WM_SK_HIDE_PANEL = WM_APP + 12;

enum class ViewKind { Home, Form, Result, Settings, CreatePlugin };

struct HitItem {
  D2D1_RECT_F rc;
  std::string id;
  std::string tooltip;
  bool disabled = false;
  bool inHeader = false;
};

struct EditFieldCtrl {
  std::string key;
  HWND hwnd = nullptr;
  D2D1_RECT_F dipRc{};
  bool multiline = false;
  bool monospace = false;
  bool stealth = false;
};

inline std::string formatHotkeyDisplay(const std::string &hk) {
  if (hk == "Ctrl") return "单按 Ctrl";
  if (hk == "Alt") return "单按 Alt";
  if (hk == "Shift") return "单按 Shift";
  if (hk == "Ctrl+Ctrl") return "双击 Ctrl";
  if (hk == "Alt+Alt") return "双击 Alt";
  if (hk == "Shift+Shift") return "双击 Shift";
  return hk.empty() ? "未设置" : hk;
}

inline std::string buildAiPluginPrompt(const std::string &mode, const std::string &ideaRaw,
                                       const std::wstring &baseDirW, const std::wstring &pluginsDirW,
                                       const std::wstring &cacheDirW,
                                       const std::vector<Plugin> &plugins) {
  std::string idea = trim(ideaRaw);
  if (idea.empty()) idea = "[在这里描述你想做的插件功能]";
  std::string baseDir = toUtf8(baseDirW);
  std::string pluginsDir = toUtf8(pluginsDirW);
  std::string cacheDir = toUtf8(cacheDirW);
  std::string ids;
  for (size_t i = 0; i < plugins.size(); ++i) {
    if (i) ids += ", ";
    ids += plugins[i].manifest.id;
  }
  if (ids.empty()) ids = "无";

  if (mode == "local") {
    return "请帮我为 Windows 11 快捷工具面板 SnapKit 创建一个新插件。\n\n"
           "【我的需求】\n" + idea + "\n\n"
           "【项目路径与约束】\n"
           "- SnapKit 根目录：" + baseDir + "\n"
           "- 插件目录：" + pluginsDir + "\n"
           "- 插件错误日志：" + cacheDir + "\\plugin-errors.log\n"
           "- 现有插件 ID（请勿重名）：" + ids + "\n\n"
           "【执行步骤】\n"
           "1. 若本地有开发资料，请先完整阅读 " + baseDir + "\\PLUGIN_SPEC.md、" + baseDir +
           "\\schemas\\plugin.schema.json 以及 " + baseDir + "\\_templates\\ 下的模板。若便携版不含这些资料，先参考同目录的现有插件清单与脚本。\n"
           "2. 严格遵守 Host-Owned UI 与单文件铁律：插件只包含 data/plugins/<kebab-case-id>/plugin.json 和 main.js；严禁写 HTML/CSS、严禁引入外部 npm 依赖、严禁在 main.js 中相对路径 import 同级文件；运行时为嵌入式 QuickJS-NG（纯 ES2023，无 window/document/fetch 等浏览器 API，网络请求请使用 api.http.fetch）；图标必须命中官方 Fluent 白名单；删除文件必须用 api.trash()。\n"
           "3. 直接在 " + pluginsDir + "\\<plugin-id>\\ 下创建 plugin.json 和 main.js（UTF-8 无 BOM），并做语法与 JSON 校验。\n"
           "4. 完成后告诉我插件名称和用法，我点一下 SnapKit 的刷新按钮即可生效。";
  }

  return "请帮我为 Windows 11 快捷工具面板 SnapKit 编写一个新插件。\n\n"
         "【我的需求】\n" + idea + "\n\n"
         "【核心铁律（违反会被宿主拒绝加载）】\n"
         "1. Host-Owned UI：只包含 data/plugins/<plugin-id>/plugin.json 和 main.js 两个文件，严禁写 HTML/CSS 或操作 DOM，严禁外部 npm 依赖。\n"
         "2. 单文件 QuickJS-NG 运行时：纯 ES2023 环境，无 window / document / fetch / Node 内置模块，禁止相对路径 import 同级 .js 文件，所有逻辑写在 main.js 中。\n"
         "3. 安全删除：凡涉及删除用户文件/目录，必须调用 api.trash(path) 移入回收站，严禁永久删除。\n"
         "4. 现有插件 ID（请勿重名）：" + ids + "\n\n"
         "【plugin.json 精确规范】\n"
         "- 必填字段：id（小写 kebab-case，与文件夹名完全一致）、name（2~6 个汉字）、description（一句话简介，无 Emoji）、icon（仅限以下 70 枚官方 Fluent 图标：apps, flash, sparkle, search, filter, settings, wrench, pin, star, history, clock, calculator, translate, info, checkmark-circle, dismiss-circle, folder, folder-open, folder-add, folder-arrow-up, folder-arrow-right, folder-zip, archive, document, document-text, document-copy, document-search, arrow-export, arrow-import, delete, rename, open, clipboard, clipboard-paste, clipboard-text, copy, cut, text-case-title, text-align-left, text-bullet-list, code-text, braces, number-symbol, broom, color, eyedropper, image, image-edit, screenshot, crop, resize-image, camera, play, speaker, window, window-apps, window-dev-tools, desktop, terminal, code, bug, globe, link, qr-code, lock-closed, key, arrow-sync, power）、mode（action | form | view）、apps（[\"*\"] 全局，或 [\"explorer.exe\"] 等进程名数组）。\n"
         "- 可选字段：category、require（仅限 clipboard | files | folders | explorer_dir；暂不要使用 selection）、permissions（clipboard | fs | trash | reveal | explorer | color | exec | url | keys | http）。\n"
         "- 若 mode 为 form，必填 inputs（1~5 项）：{ key, label, type, placeholder?, default?, required?, options?(select必填: [{ value, label }]), pathKind?(path可选: \"file\"|\"folder\") }；type 仅限 text | textarea | number | select | toggle | path。\n\n"
         "【main.js 精确契约】\n"
         "- 必须导出：export async function run({ context, inputs, api }) { ... }\n"
         "- context（只读）：{ appName, appPath, windowTitle, explorerDir, files: string[], clipboard }\n"
         "- api（须在 permissions 声明对应权限）：\n"
         "  - clipboard: api.clipboard.readText(), api.clipboard.writeText(text)\n"
         "  - fs: api.fs.listDir(dir) -> [{ name, path, isDir, size }], api.fs.stat(p) -> { exists, isDir, size }, api.fs.move(src, dst), api.fs.mkdir(dir), api.fs.exists(p), api.fs.readText(p), api.fs.writeText(p, text)\n"
         "  - trash: api.trash(path) | reveal: api.reveal(path) | explorer: api.explorer.select(fileNames)\n"
         "  - color: api.pickColor() -> { hex, rgb, hsl } | null | url: api.openUrl(url)\n"
         "  - exec: api.exec(cmd, argsArray, { cwd? }) -> { code, stdout, stderr }\n"
         "  - keys: api.sendKeys(shortcut), api.pasteText(text) | http: api.http.fetch(url, options?) -> { ok, status, text(), json() }\n"
         "- 返回格式：{ ok: false, message } 或 { ok: true, output }；output.type 仅限：\n"
         "  - silent | toast(message) | copy(text) | copy_and_toast(text, message) | paste(text)\n"
         "  - view_text(title, text, monospace?) | view_kv(title, items:[{label,value,copyable?}], swatch?)\n"
         "  - view_list(title, items:[{title,subtitle?,value?}]) | view_table(title, columns, rows)\n\n"
         "【请按以下格式输出】\n"
         "1. 建议的插件 ID（kebab-case）与简短用法说明\n"
         "2. 完整的 plugin.json 代码\n"
         "3. 完整的 main.js 代码\n"
         "4. 一段可直接粘贴到 PowerShell 运行的一键落盘脚本：使用单引号 Here-String (@' ... '@) 与 [System.IO.File]::WriteAllText(..., [System.Text.UTF8Encoding]::new($false))，在 " +
         pluginsDir + "\\<plugin-id>\\ 下无乱码创建 UTF-8 无 BOM 的 plugin.json 和 main.js。";
}

class PanelUI {
public:
  HWND hwnd = nullptr;
  d2d::Renderer renderer;
  Config *config = nullptr;
  std::wstring baseDir, pluginsDir, configPath, cacheDir;

  std::vector<Plugin> plugins;
  std::vector<std::string> lastLoadErrors;
  SnapContext context;
  bool contextCaptured = true;
  HWND prevHwnd = nullptr;

  ViewKind view = ViewKind::Home;
  const Plugin *activeFormPlugin = nullptr;
  std::map<std::string, std::string> formStrVals;
  std::map<std::string, bool> formBoolVals;
  SnapOutput activeResult;
  SnapOutput prevKvResult;
  bool hasPrevKvResult = false;

  std::string createMode = "local";
  std::string createIdea;

  bool pinned = false;
  std::atomic<bool> blurPaused{false};
  std::atomic<bool> recordingHotkey{false};
  std::string recPendingMod;
  ULONGLONG recPendingTick = 0;

  bool pluginRunning = false;
  std::string runningPluginName;
  std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>>(true);

  ~PanelUI() {
    if (alive) alive->store(false);
  }

  std::string toastMsg;
  bool toastError = false;
  ULONGLONG toastUntil = 0;

  float scrollY = 0.f;
  float contentHeight = 0.f;
  float lastBodyBottom = 294.f;
  float sbDragStartY = 0.f;
  float sbDragStartScroll = 0.f;
  std::string hoverId;
  std::string pressedId, rightTarget;
  POINT pressPoint{};
  bool linkDragged=false;
  bool pointerBusy() const { return !pressedId.empty() || !rightTarget.empty(); }
  void cancelPointer() {
    pressedId.clear();
    rightTarget.clear();
    linkDragged=draggingGroup=false;
    groupY=-1;
    if (hwnd && GetCapture()==hwnd) ReleaseCapture();
  }
  std::string hoverTip;
  D2D1_RECT_F hoverTipRc{};
  bool showHoverTip = false;
  std::vector<HitItem> hits;
  std::vector<EditFieldCtrl> edits;
  HFONT editFont = nullptr;
  float editFontDpi = 0.f;
  HFONT editMonoFont = nullptr;
  float editMonoFontDpi = 0.f;
  HBRUSH editBgBrush = nullptr;
  bool lastEditDark = false;

  // Callbacks into App host
  std::function<void()> onHidePanel;
  std::function<void()> onConfigChanged;
  std::function<void(bool)> onHotkeyRecordingChanged;
  std::function<void()> onSavePositionAndSize;

  float getDpi() const {
    if (!hwnd) return 96.f;
    return (float)GetDpiForWindow(hwnd);
  }

  bool isDarkTheme() const {
    if (!config) return false;
    if (config->theme == "dark") return true;
    if (config->theme == "light") return false;
    return sys::isSystemDarkMode();
  }

  static void setEditWindowTheme(HWND eh, bool dark) {
    using SetWindowThemeFn = HRESULT(WINAPI *)(HWND, LPCWSTR, LPCWSTR);
    static SetWindowThemeFn fn = nullptr;
    static bool tried = false;
    if (!tried) {
      tried = true;
      HMODULE mod = LoadLibraryW(L"uxtheme.dll");
      if (mod) fn = (SetWindowThemeFn)GetProcAddress(mod, "SetWindowTheme");
    }
    if (fn && eh) fn(eh, dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
  }

  void updateEditScrollBar(HWND eh) const {
    if (!eh) return;
    LONG style = GetWindowLongW(eh, GWL_STYLE);
    if (!(style & ES_MULTILINE)) return;
    RECT rc{};
    SendMessageW(eh, EM_GETRECT, 0, (LPARAM)&rc);
    int h = rc.bottom - rc.top;
    if (h <= 0) {
      GetClientRect(eh, &rc);
      h = rc.bottom - rc.top;
    }
    int lineH = 16;
    HDC dc = GetDC(eh);
    if (dc) {
      HFONT hf = (HFONT)SendMessageW(eh, WM_GETFONT, 0, 0);
      HGDIOBJ old = hf ? SelectObject(dc, hf) : nullptr;
      TEXTMETRICW tm{};
      if (GetTextMetricsW(dc, &tm) && tm.tmHeight > 0) lineH = tm.tmHeight;
      if (old) SelectObject(dc, old);
      ReleaseDC(eh, dc);
    }
    int visibleLines = std::max(1, h / std::max(1, lineH));
    int lineCount = (int)SendMessageW(eh, EM_GETLINECOUNT, 0, 0);
    ShowScrollBar(eh, SB_VERT, (lineCount > visibleLines) ? TRUE : FALSE);
  }

  static void applyPopupMenuTheme(bool dark) {
    using SetPreferredAppModeFn = int(WINAPI *)(int);
    using FlushMenuThemesFn = void(WINAPI *)();
    static SetPreferredAppModeFn setMode = nullptr;
    static FlushMenuThemesFn flushMenus = nullptr;
    static bool tried = false;
    if (!tried) {
      tried = true;
      HMODULE mod = LoadLibraryW(L"uxtheme.dll");
      if (mod) {
        setMode = (SetPreferredAppModeFn)GetProcAddress(mod, MAKEINTRESOURCEA(135));
        flushMenus = (FlushMenuThemesFn)GetProcAddress(mod, MAKEINTRESOURCEA(136));
      }
    }
    if (setMode) setMode(dark ? 2 /*ForceDark*/ : 3 /*ForceLight*/);
    if (flushMenus) flushMenus();
  }

  void applyDwmTheme() {
    if (!hwnd) return;
    BOOL dark = isDarkTheme() ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof(dark));
    if (editBgBrush) { DeleteObject(editBgBrush); editBgBrush = nullptr; }
    lastEditDark = isDarkTheme();
    applyPopupMenuTheme(lastEditDark);
    editBgBrush = CreateSolidBrush(lastEditDark ? RGB(36, 36, 36) : RGB(252, 252, 252));
    for (auto &e : edits) {
      if (e.hwnd) {
        setEditWindowTheme(e.hwnd, lastEditDark);
        if (e.multiline) updateEditScrollBar(e.hwnd);
        InvalidateRect(e.hwnd, nullptr, TRUE);
      }
    }
  }

  void releaseRenderResources() {
    icons.releaseBitmaps();
    renderer.releaseTarget();
  }

  void showToast(const std::string &msg, bool isErr = false, DWORD ms = 2200) {
    toastMsg = msg;
    toastError = isErr;
    toastUntil = GetTickCount64() + ms;
    if (hwnd) {
      SetTimer(hwnd, 9001, ms + 30, nullptr);
      InvalidateRect(hwnd, nullptr, FALSE);
    }
  }

  void clearEdits() {
    for (auto &e : edits) {
      if (e.hwnd) DestroyWindow(e.hwnd);
    }
    edits.clear();
  }

  static std::string toCrLf(const std::string &s) {
    std::string out;
    out.reserve(s.size() + 16);
    for (size_t i = 0; i < s.size(); ++i) {
      if (s[i] == '\n' && (i == 0 || s[i - 1] != '\r')) out.push_back('\r');
      out.push_back(s[i]);
    }
    return out;
  }

  static std::string fromCrLf(const std::string &s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
      if (s[i] == '\r' && i + 1 < s.size() && s[i + 1] == '\n') continue;
      out.push_back(s[i]);
    }
    return out;
  }

  void syncEditsFromControls() {
    for (auto &e : edits) {
      if (!e.hwnd) continue;
      int len = GetWindowTextLengthW(e.hwnd);
      std::wstring w(len, 0);
      if (len > 0) GetWindowTextW(e.hwnd, w.data(), len + 1);
      std::string v = e.multiline ? fromCrLf(toUtf8(w)) : toUtf8(w);
      if (view == ViewKind::Form) formStrVals[e.key] = v;
      else if (view == ViewKind::CreatePlugin && e.key == "cp_idea") createIdea = v;
      else if (view == ViewKind::Result && e.key == "res_text") activeResult.text = v;
    }
  }

  bool goBack() {
    if (shortcutsOpen() && (renameIndex>=0 || !query.empty())) {
      switchTab(true);
      return true;
    }
    if (view == ViewKind::Result && hasPrevKvResult) {
      activeResult = std::move(prevKvResult);
      hasPrevKvResult = false;
      setView(ViewKind::Result);
      return true;
    }
    if (view != ViewKind::Home) {
      hasPrevKvResult = false;
      setView(ViewKind::Home);
      return true;
    }
    return false;
  }

  void setView(ViewKind v) {
    syncEditsFromControls();
    clearEdits();
    if (recordingHotkey) {
      recordingHotkey = false;
      recPendingMod.clear();
      if (onHotkeyRecordingChanged) onHotkeyRecordingChanged(false);
    }
    cancelPointer();
    titleHits.clear();
    view = v;
    query.clear();
    renameIndex = -1;
    hits.clear();
    if (hwnd) DragAcceptFiles(hwnd,shortcutsOpen());
    scrollY = 0.f;
    hoverId.clear();
    hoverTip.clear();
    showHoverTip = false;
    if (hwnd) InvalidateRect(hwnd, nullptr, FALSE);
  }

  static bool isPluginHit(const std::string &hid) {
    return hid.rfind("plugin_g:", 0) == 0 || hid.rfind("plugin_a:", 0) == 0;
  }

  static bool isGlobalPluginHit(const std::string &hid) {
    return hid.rfind("plugin_g:", 0) == 0;
  }

  static std::string pluginIdFromHit(const std::string &hid) {
    if (hid.rfind("plugin_g:", 0) == 0 || hid.rfind("plugin_a:", 0) == 0) return hid.substr(9);
    return {};
  }

  void applyPluginOrder() {
    if (!config || config->pluginOrder.empty()) return;
    std::unordered_map<std::string, size_t> rank;
    for (size_t i = 0; i < config->pluginOrder.size(); ++i) {
      rank.emplace(config->pluginOrder[i], i);
    }
    std::stable_sort(plugins.begin(), plugins.end(), [&](const Plugin &a, const Plugin &b) {
      auto ia = rank.find(a.manifest.id);
      auto ib = rank.find(b.manifest.id);
      size_t ra = (ia != rank.end()) ? ia->second : SIZE_MAX;
      size_t rb = (ib != rank.end()) ? ib->second : SIZE_MAX;
      if (ra != rb) return ra < rb;
      return a.manifest.id < b.manifest.id;
    });
  }

  void movePlugin(const std::string &fromHid, const std::string &toHid) {
    if (!config || !isPluginHit(fromHid) || !isPluginHit(toHid) || fromHid == toHid) return;
    if (isGlobalPluginHit(fromHid) != isGlobalPluginHit(toHid)) {
      showToast("请在同一分组内排序");
      return;
    }
    std::string fromId = pluginIdFromHit(fromHid);
    std::string toId = pluginIdFromHit(toHid);
    int fromIdx = -1, toIdx = -1;
    for (int i = 0; i < (int)plugins.size(); ++i) {
      if (plugins[i].manifest.id == fromId) fromIdx = i;
      if (plugins[i].manifest.id == toId) toIdx = i;
    }
    if (fromIdx < 0 || toIdx < 0 || fromIdx == toIdx) return;

    auto savedPlugins = plugins;
    auto savedOrder = config->pluginOrder;
    activeFormPlugin = nullptr;
    Plugin moved = std::move(plugins[fromIdx]);
    plugins.erase(plugins.begin() + fromIdx);
    plugins.insert(plugins.begin() + toIdx, std::move(moved));

    std::vector<std::string> nextOrder;
    std::set<std::string> seen;
    for (const auto &p : plugins) {
      if (seen.insert(p.manifest.id).second) nextOrder.push_back(p.manifest.id);
    }
    for (const auto &oldId : savedOrder) {
      if (seen.insert(oldId).second) nextOrder.push_back(oldId);
    }
    config->pluginOrder = std::move(nextOrder);
    if (!config->save(configPath)) {
      plugins = std::move(savedPlugins);
      config->pluginOrder = std::move(savedOrder);
      showToast("无法保存插件排序", true);
      return;
    }
    hits.clear();
    hoverId.clear();
    if (hwnd) InvalidateRect(hwnd, nullptr, FALSE);
  }

  void refreshPlugins() {
    std::string prevFormId = activeFormPlugin ? activeFormPlugin->manifest.id : "";
    activeFormPlugin = nullptr;
    plugins = loadAllPlugins(pluginsDir, cacheDir, &lastLoadErrors);
    applyPluginOrder();
    if (!prevFormId.empty()) {
      for (auto &t : plugins) {
        if (t.manifest.id == prevFormId) {
          activeFormPlugin = &t;
          break;
        }
      }
      if (!activeFormPlugin && view == ViewKind::Form) {
        clearEdits();
        view = ViewKind::Home;
        scrollY = 0.f;
      }
    }
    if (hwnd) InvalidateRect(hwnd, nullptr, FALSE);
  }

  void openFormFor(const Plugin &t) {
    activeFormPlugin = &t;
    formStrVals.clear();
    formBoolVals.clear();
    for (auto &f : t.manifest.inputs) {
      if (f.type == "toggle") formBoolVals[f.key] = f.defaultBool;
      else if (f.type == "select") {
        formStrVals[f.key] = !f.defaultStr.empty() ? f.defaultStr
                                                   : (!f.options.empty() ? f.options[0].value : "");
      } else {
        formStrVals[f.key] = f.defaultStr;
      }
    }
    setView(ViewKind::Form);
  }

  struct PluginJob {
    Plugin plugin;
    SnapContext ctx;
    std::map<std::string, Json> inputs;
    HWND panelHwnd = nullptr;
    HWND prevHwnd = nullptr;
    std::shared_ptr<std::atomic<bool>> alive;
  };

  struct PluginDonePayload {
    SnapResult res;
    HWND prevHwnd = nullptr;
  };

  static DWORD WINAPI pluginWorkerProc(LPVOID param) {
    auto *job = (PluginJob *)param;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    js::RuntimeHostCallbacks cb;
    cb.prevHwnd = job->prevHwnd;
    cb.pickColorOnUi = [job]() -> sys::PickedColor {
      if (!job->alive->load() || !IsWindow(job->panelHwnd)) return {};
      sys::PickedColor out{};
      SendMessageW(job->panelHwnd, WM_SK_PICK_COLOR, 0, (LPARAM)&out);
      return out;
    };
    cb.hidePanel = [job]() {
      if (job->alive->load() && IsWindow(job->panelHwnd)) {
        SendMessageW(job->panelHwnd, WM_SK_HIDE_PANEL, (WPARAM)job->prevHwnd, 0);
      }
    };
    auto *payload = new PluginDonePayload{
        js::executePlugin(job->plugin, job->ctx, job->inputs, cb), job->prevHwnd};
    CoUninitialize();
    if (job->alive->load() && IsWindow(job->panelHwnd)) {
      if (!PostMessageW(job->panelHwnd, WM_SK_PLUGIN_DONE, 0, (LPARAM)payload)) delete payload;
    } else {
      delete payload;
    }
    delete job;
    return 0;
  }

  sys::PickedColor runPickColorOnUi() {
    blurPaused = true;
    if (hwnd && IsWindowVisible(hwnd)) {
      ShowWindow(hwnd, SW_HIDE);
      Sleep(60); // Wait for DWM to composite panel away before desktop snapshot
    }
    sys::PickedColor pc = sys::pickScreenColor();
    if (hwnd && (pc.ok || pinned)) {
      ShowWindow(hwnd, SW_SHOW);
      SetForegroundWindow(hwnd);
    }
    blurPaused = false;
    return pc;
  }

  void handlePluginResult(SnapResult res, HWND targetPrevHwnd = nullptr) {
    if (!targetPrevHwnd) targetPrevHwnd = prevHwnd;
    pluginRunning = false;
    runningPluginName.clear();
    if (!res.ok) {
      showToast(res.message, true, 3000);
      if (hwnd) InvalidateRect(hwnd, nullptr, FALSE);
      return;
    }
    auto &o = res.output;
    if (o.type == "silent") {
      if (!pinned && onHidePanel) onHidePanel();
    } else if (o.type == "toast") {
      showToast(o.message);
    } else if (o.type == "copy") {
      sys::clipboardWrite(o.text);
      if (!pinned && onHidePanel) onHidePanel();
    } else if (o.type == "copy_and_toast") {
      sys::clipboardWrite(o.text);
      showToast(o.message);
    } else if (o.type == "paste") {
      if (targetPrevHwnd && IsWindow(targetPrevHwnd)) SetForegroundWindow(targetPrevHwnd);
      if (onHidePanel) onHidePanel();
      sys::pasteTextToWindow(targetPrevHwnd, o.text);
    } else if (o.type == "view_text" || o.type == "view_kv" || o.type == "view_list" ||
               o.type == "view_table") {
      hasPrevKvResult = false;
      activeResult = o;
      setView(ViewKind::Result);
      if (hwnd) {
        ShowWindow(hwnd, SW_SHOW);
        SetForegroundWindow(hwnd);
      }
    } else {
      showToast("插件返回了不支持的输出类型: " + o.type, true, 3000);
    }
    if (hwnd) InvalidateRect(hwnd, nullptr, FALSE);
  }

  void runPlugin(const Plugin &t, const std::map<std::string, Json> &inputs) {
    if (pluginRunning) {
      showToast("正在执行「" + runningPluginName + "」，请稍候", false, 1500);
      return;
    }
    if (!hwnd) {
      js::RuntimeHostCallbacks cb;
      cb.prevHwnd = prevHwnd;
      cb.pickColorOnUi = [&]() { return runPickColorOnUi(); };
      cb.hidePanel = [&]() { if (onHidePanel) onHidePanel(); };
      handlePluginResult(js::executePlugin(t, context, inputs, cb));
      return;
    }
    pluginRunning = true;
    runningPluginName = t.manifest.name;
    InvalidateRect(hwnd, nullptr, FALSE);
    auto *job = new PluginJob{t, context, inputs, hwnd, prevHwnd, alive};
    HANDLE hThread = CreateThread(nullptr, 0, pluginWorkerProc, job, 0, nullptr);
    if (hThread) {
      CloseHandle(hThread);
    } else {
      delete job;
      pluginRunning = false;
      runningPluginName.clear();
      showToast("无法启动插件执行线程", true, 2500);
    }
  }

  void submitActiveForm() {
    if (!activeFormPlugin) return;
    syncEditsFromControls();
    std::map<std::string, Json> inputs;
    for (auto &f : activeFormPlugin->manifest.inputs) {
      if (f.type == "toggle") {
        inputs[f.key] = Json::makeBool(formBoolVals[f.key]);
      } else if (f.type == "number") {
        std::string v = trim(formStrVals[f.key]);
        if (v.empty()) {
          if (f.required) { showToast("请填写 " + f.label, true); return; }
          inputs[f.key] = Json::makeNull();
          continue;
        }
        char *ep = nullptr;
        double num = std::strtod(v.c_str(), &ep);
        if (ep == v.c_str() || *ep != '\0' || !std::isfinite(num)) {
          showToast(f.label + " 必须为有效数字", true);
          return;
        }
        if (f.hasMin && num < f.minVal) {
          showToast(f.label + " 不能小于 " + Json::makeNum(f.minVal).dump(0), true);
          return;
        }
        if (f.hasMax && num > f.maxVal) {
          showToast(f.label + " 不能大于 " + Json::makeNum(f.maxVal).dump(0), true);
          return;
        }
        inputs[f.key] = Json::makeNum(num);
      } else {
        std::string v = formStrVals[f.key];
        if (f.required && trim(v).empty()) { showToast("请填写 " + f.label, true); return; }
        inputs[f.key] = Json::makeStr(v);
      }
    }
    runPlugin(*activeFormPlugin, inputs);
  }

  void ensureEditControl(const std::string &key, const std::string &initText,
                         D2D1_RECT_F dipRc, bool multiline, float scale,
                         const std::string &placeholder = "", bool monospace = false,
                         bool stealth = false) {
    float curDpi = scale * 96.f;
    if (!editFont || std::fabs(editFontDpi - curDpi) > 1.f) {
      if (editFont) DeleteObject(editFont);
      editFont = CreateFontW(-(int)std::round(13.f * scale), 0, 0, 0, FW_NORMAL, 0, 0, 0,
                             DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
      editFontDpi = curDpi;
      for (auto &e : edits) {
        if (e.hwnd && !e.monospace) SendMessageW(e.hwnd, WM_SETFONT, (WPARAM)editFont, TRUE);
      }
    }
    if (monospace && (!editMonoFont || std::fabs(editMonoFontDpi - curDpi) > 1.f)) {
      if (editMonoFont) DeleteObject(editMonoFont);
      editMonoFont = CreateFontW(-(int)std::round(12.5f * scale), 0, 0, 0, FW_NORMAL, 0, 0, 0,
                                 DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Consolas");
      editMonoFontDpi = curDpi;
      for (auto &e : edits) {
        if (e.hwnd && e.monospace) SendMessageW(e.hwnd, WM_SETFONT, (WPARAM)editMonoFont, TRUE);
      }
    }
    HFONT useFont = (monospace && editMonoFont) ? editMonoFont : editFont;
    int px = (int)std::round(dipRc.left * scale);
    int py = (int)std::round(dipRc.top * scale);
    int pw = std::max(stealth ? 2 : 20, (int)std::round((dipRc.right - dipRc.left) * scale));
    int ph = std::max(stealth ? 2 : 20, (int)std::round((dipRc.bottom - dipRc.top) * scale));

    for (auto &e : edits) {
      if (e.key == key && e.hwnd) {
        bool moved = (std::fabs(e.dipRc.left - dipRc.left) > 0.5f ||
                      std::fabs(e.dipRc.top - dipRc.top) > 0.5f ||
                      std::fabs(e.dipRc.right - dipRc.right) > 0.5f ||
                      std::fabs(e.dipRc.bottom - dipRc.bottom) > 0.5f);
        e.dipRc = dipRc;
        if (e.stealth != stealth) {
          e.stealth = stealth;
          LONG_PTR ex = GetWindowLongPtrW(e.hwnd, GWL_EXSTYLE);
          if (stealth) ex |= WS_EX_TRANSPARENT;
          else ex &= ~WS_EX_TRANSPARENT;
          SetWindowLongPtrW(e.hwnd, GWL_EXSTYLE, ex);
          SetWindowPos(e.hwnd, nullptr, 0, 0, 0, 0,
                       SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
          SetLayeredWindowAttributes(e.hwnd, 0, stealth ? 0 : 255, LWA_ALPHA);
        }
        BOOL shouldShow = (dipRc.top >= 38.f && dipRc.bottom <= lastBodyBottom) ? TRUE : FALSE;
        BOOL isVis = IsWindowVisible(e.hwnd);
        if (shouldShow != isVis) ShowWindow(e.hwnd, shouldShow ? SW_SHOW : SW_HIDE);
        if (moved) {
          MoveWindow(e.hwnd, px, py, pw, ph, TRUE);
          if (e.multiline) updateEditScrollBar(e.hwnd);
        }
        return;
      }
    }
    BOOL initialShow = (dipRc.top >= 38.f && dipRc.bottom <= lastBodyBottom) ? TRUE : FALSE;
    DWORD style = WS_CHILD | (initialShow ? WS_VISIBLE : 0) | WS_TABSTOP | ES_AUTOHSCROLL;
    if (multiline) style = WS_CHILD | (initialShow ? WS_VISIBLE : 0) | WS_TABSTOP | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL;
    DWORD exStyle = WS_EX_LAYERED | (stealth ? WS_EX_TRANSPARENT : 0);
    // WS_EX_LAYERED + LWA_ALPHA prevents GDI EDIT from zeroing alpha over Win11 Acrylic DWM frame
    std::wstring initW = toWide(multiline ? toCrLf(initText) : initText);
    HWND eh = CreateWindowExW(exStyle, L"EDIT", initW.c_str(), style, px, py, pw, ph,
                              hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (eh) {
      SetLayeredWindowAttributes(eh, 0, stealth ? 0 : 255, LWA_ALPHA);
      setEditWindowTheme(eh, isDarkTheme());
      SendMessageW(eh, WM_SETFONT, (WPARAM)useFont, TRUE);
      if (multiline) updateEditScrollBar(eh);
      if (!multiline && !placeholder.empty()) {
        std::wstring phW = toWide(placeholder);
        SendMessageW(eh, EM_SETCUEBANNER, FALSE, (LPARAM)phW.c_str());
      }
      edits.push_back({key, eh, dipRc, multiline, monospace, stealth});
      if (edits.size() == 1) SetFocus(eh);
    }
  }

  // ============================================================================
  // Paint (Direct2D + DirectWrite)
  // ============================================================================
  void paint() {
    if (!hwnd) return;
    RECT rc{};
    GetClientRect(hwnd, &rc);
    UINT pw = (UINT)std::max<LONG>(1, rc.right - rc.left);
    UINT ph = (UINT)std::max<LONG>(1, rc.bottom - rc.top);
    float dpi = getDpi();
    float scale = dpi / 96.f;
    float W = pw / scale;
    float H = ph / scale;

    if (!renderer.ensureTarget(hwnd, pw, ph, dpi)) return;
    if (lastEditDark != isDarkTheme()) applyDwmTheme();
    d2d::Theme th = d2d::makeTheme(isDarkTheme());

    hits.clear();
    renderer.rt->BeginDraw();
    renderer.rt->Clear(D2D1::ColorF(0, 0, 0, 0));

    // Shell background (translucent over Win11 Acrylic)
    renderer.fillRR(D2D1::RectF(0, 0, W, H), 8.f, th.surfaceBase);

    // ---- Header (38px) ----
    const float headerH = 38.f;
    renderer.brush->SetColor(th.strokeSubtle);
    renderer.rt->DrawLine(D2D1::Point2F(0, headerH), D2D1::Point2F(W, headerH), renderer.brush, 1.f);

    float lx = 12.f;
    if (view != ViewKind::Home) {
      D2D1_RECT_F backRc = D2D1::RectF(8, 6, 36, 34);
      hits.push_back({backRc, "hdr_back", "返回", false, true});
      if (hoverId == "hdr_back") renderer.fillRR(backRc, 4.f, th.surfaceCardHover);
      renderer.drawIcon("arrow-left", 22.f, 20.f, 15.f,
                        hoverId == "hdr_back" ? th.textPrimary : th.textSecondary);
      lx = 40.f;
    }

    // Header right buttons (5 icon buttons: reload, +, pin, settings, close)
    struct HdrBtn { const char *id; const char *icon; const char *tip; bool active; float rot; };
    HdrBtn rbtns[5] = {
        {"hdr_reload", "arrow-sync", shortcutsOpen() ? "刷新快捷方式 · 右键打开目录" : "刷新插件 · 右键打开目录", false, 0.f},
        {"hdr_create", "add", shortcutsOpen() ? "添加快捷方式" : "AI 创建插件", view == ViewKind::CreatePlugin, 0.f},
        {"hdr_pin", pinned ? "pin-filled" : "pin", pinned ? "取消固定" : "固定面板", pinned,
         pinned ? -45.f : 0.f},
        {"hdr_settings", "settings", "设置", view == ViewKind::Settings, 0.f},
        {"hdr_close", "dismiss", "隐藏 (Esc)", false, 0.f},
    };
    float rx = W - 8.f;
    for (int i = 4; i >= 0; --i) {
      D2D1_RECT_F brc = D2D1::RectF(rx - 28.f, 6.f, rx, 34.f);
      hits.push_back({brc, rbtns[i].id, rbtns[i].tip, false, true});
      bool hov = (hoverId == rbtns[i].id);
      if (rbtns[i].active || hov) {
        renderer.fillRR(brc, 4.f, th.surfaceCardHover);
        if (rbtns[i].active) renderer.drawRR(brc, 4.f, th.strokeSubtle, 1.f);
      }
      auto col = rbtns[i].active ? th.accent : (hov ? th.textPrimary : th.textSecondary);
      renderer.drawIcon(rbtns[i].icon, (brc.left + brc.right) * 0.5f, 20.f, 15.f, col, rbtns[i].rot);
      rx -= 30.f;
    }

    // Header title (clean single title; current process is shown in fixed bottom status bar)
    std::string titleStr = "SnapKit";
    if (view == ViewKind::CreatePlugin) titleStr = "AI 创建插件";
    else if (view == ViewKind::Settings) titleStr = "设置";
    else if (view == ViewKind::Form && activeFormPlugin) titleStr = activeFormPlugin->manifest.name;
    else if (view == ViewKind::Result && !activeResult.title.empty()) titleStr = activeResult.title;

    float titleRight = rx - 6.f;
    if (view==ViewKind::Home) {
      for (int i=0;i<2;++i) {
        float x=8.f+44.f*i;
        bool active=quick==(i==1);
        auto rc=D2D1::RectF(x,6,x+42,32);
        std::string id=i?"tab_quick":"tab_plugins";
        hits.push_back({rc,id,"",false,true});
        if (hoverId==id) renderer.fillRR(rc,5,th.surfaceCardHover);
        renderer.drawText(i?L"快捷":L"插件",rc,active?th.textPrimary:th.textSecondary,13,active?600:400,1);
        if (active) renderer.fillRR(D2D1::RectF(x+10,33,x+32,36),1.5f,th.accent);
      }
    } else renderer.drawText(toWide(titleStr), D2D1::RectF(lx, 0, titleRight, headerH), th.textPrimary,
                      13.f, 600);

    // ---- Body Clip Region (between Header and Fixed Footer) ----
    const float footerH = 26.f;
    float bodyBottom = std::max(headerH + 40.f, H - footerH);
    lastBodyBottom = bodyBottom;
    D2D1_RECT_F bodyRc = D2D1::RectF(0, headerH, W, bodyBottom);
    renderer.rt->PushAxisAlignedClip(bodyRc, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    float pad = 12.f;
    float y = headerH + pad - scrollY;
    float cw = W - pad * 2.f;

    if (view == ViewKind::Home) {
      if (quick) paintLinks(th,pad,y,cw,scale);
      else paintHome(th, pad, y, cw);
    } else if (view == ViewKind::Form) {
      paintForm(th, pad, y, cw, scale);
    } else if (view == ViewKind::Result) {
      paintResult(th, pad, y, cw, scale, bodyBottom);
    } else if (view == ViewKind::Settings) {
      paintSettings(th, pad, y, cw);
    } else if (view == ViewKind::CreatePlugin) {
      paintCreatePlugin(th, pad, y, cw, scale);
    }

    contentHeight = (y + scrollY) - headerH + pad;
    float bodyH = bodyBottom - headerH;
    float maxScroll = std::max(0.f, contentHeight - bodyH);
    if (scrollY > maxScroll) {
      scrollY = maxScroll;
      InvalidateRect(hwnd,nullptr,FALSE);
    }
    if (scrollY < 0.f) scrollY = 0.f;

    // Subtle Win11 Fluent overlay scrollbar (positioned inside HTCLIENT, left of 6px resize border)
    if (maxScroll > 1.f && bodyH > 40.f) {
      float trackTop = headerH + 4.f;
      float trackBot = bodyBottom - 4.f;
      float trackH = trackBot - trackTop;
      float thumbH = std::max(24.f, trackH * (bodyH / std::max(contentHeight, bodyH)));
      float thumbY = trackTop + (scrollY / maxScroll) * std::max(0.f, trackH - thumbH);
      bool sbActive = (hoverId == "body_scrollbar" || pressedId == "body_scrollbar");
      float sbW = sbActive ? 4.5f : 3.f;
      float sbRight = W - 6.f;
      D2D1_RECT_F sbThumb = D2D1::RectF(sbRight - sbW, thumbY, sbRight, thumbY + thumbH);
      D2D1_RECT_F sbHit = D2D1::RectF(W - 11.5f, trackTop, W - 5.f, trackBot);
      hits.push_back({sbHit, "body_scrollbar", "", false, false});
      D2D1_COLOR_F sbCol = sbActive
                               ? th.textSecondary
                               : (th.dark ? d2d::rgba(255, 255, 255, 0.24f) : d2d::rgba(0, 0, 0, 0.22f));
      renderer.fillRR(sbThumb, sbW * 0.5f, sbCol);
    }

    renderer.rt->PopAxisAlignedClip();

    // ---- Fixed Bottom Status Bar (26px) ----
    renderer.brush->SetColor(th.strokeSubtle);
    renderer.rt->DrawLine(D2D1::Point2F(0, bodyBottom), D2D1::Point2F(W, bodyBottom),
                          renderer.brush, 1.f);
    float fcy = bodyBottom + footerH * 0.5f;
    if (shortcutsOpen()) {
      renderer.drawText(std::to_wstring(links.items.size())+L" 个快捷方式",
                        D2D1::RectF(12,bodyBottom,W-12,H),th.textSecondary,11,400);
      renderer.drawText(renameIndex>=0?L"Esc 取消":query.empty()?L"直接输入搜索":L"Esc 清空",
                        D2D1::RectF(12,bodyBottom,W-12,H),th.textDisabled,11,400,2);
    } else {
    bool hasApp = !context.appName.empty();
    std::string leftStatus = hasApp ? ("当前进程: " + context.appName) : "当前进程: 全局";
    D2D1_RECT_F procRc = D2D1::RectF(8.f, bodyBottom + 1.f, W - 94.f, H - 1.f);
    if (hasApp) {
      hits.push_back({procRc, "footer_proc", "点击复制进程名", false, true});
      if (hoverId == "footer_proc") {
        renderer.fillRR(D2D1::RectF(8.f, bodyBottom + 3.f, W - 94.f, H - 3.f), 4.f, th.surfaceCardHover);
      }
    }
    renderer.brush->SetColor(hasApp ? th.accent : th.textDisabled);
    renderer.rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(15.f, fcy), 3.f, 3.f), renderer.brush);
    std::string rightStatus;
    if (pluginRunning) {
      rightStatus = "执行中...";
    } else if (!context.files.empty()) {
      rightStatus = "已选 " + std::to_string(context.files.size()) + " 项";
    } else if (context.hasExplorerDir && !context.explorerDir.empty()) {
      size_t sl = context.explorerDir.find_last_of("\\/");
      std::string bn = (sl != std::string::npos && sl + 1 < context.explorerDir.size())
                           ? context.explorerDir.substr(sl + 1)
                           : context.explorerDir;
      rightStatus = bn;
    } else {
      rightStatus = std::to_string(plugins.size()) + " 个插件";
    }
    renderer.drawText(toWide(leftStatus),
                      D2D1::RectF(24.f, bodyBottom, W - 94.f, H),
                      (hasApp && hoverId == "footer_proc") ? th.textPrimary : th.textSecondary,
                      11.f, 400, 0);
    renderer.drawText(toWide(rightStatus),
                      D2D1::RectF(W - 92.f, bodyBottom, W - 12.f, H), th.textDisabled, 11.f, 400, 2);

    }
    // ---- Hover Tooltip Overlay ----
    if (showHoverTip && !hoverTip.empty()) {
      std::wstring tipW = toWide(hoverTip);
      float maxBoxW = std::max(120.f, W - 20.f);
      float padX = 8.f, padY = 6.f;
      bool hasNl = (hoverTip.find('\n') != std::string::npos);
      float singleW = hasNl ? maxBoxW : renderer.measureTextWidth(tipW, 11.5f, 400);
      float innerW = std::min(maxBoxW - padX * 2.f, std::max(40.f, singleW + 2.f));
      float innerH = renderer.measureTextHeight(tipW, innerW, 11.5f, 400);
      float boxW = innerW + padX * 2.f;
      float boxH = std::min(H - 20.f, innerH + padY * 2.f);
      float bx = std::max(10.f, std::min(hoverTipRc.left, W - 10.f - boxW));
      float by = hoverTipRc.bottom + 4.f;
      if (by + boxH > H - 8.f) by = hoverTipRc.top - boxH - 4.f;
      if (by < 8.f) by = 8.f;
      D2D1_RECT_F trc = D2D1::RectF(bx, by, bx + boxW, by + boxH);
      renderer.fillRR(trc, 6.f, th.surfaceToast);
      renderer.drawRR(trc, 6.f, th.strokeElevation, 1.f);
      renderer.drawText(tipW, D2D1::RectF(trc.left + padX, trc.top + padY,
                                          trc.right - padX, trc.bottom - padY),
                        th.textPrimary, 11.5f, 400, 0, true);
    }

    // ---- Toast (floats above fixed footer) ----
    if (!toastMsg.empty() && GetTickCount64() < toastUntil) {
      D2D1_RECT_F trc = D2D1::RectF(12.f, bodyBottom - 40.f, W - 12.f, bodyBottom - 8.f);
      renderer.fillRR(trc, 6.f, th.surfaceToast);
      renderer.drawRR(trc, 6.f, toastError ? th.danger : th.strokeStrong, 1.f);
      renderer.drawText(toWide(toastMsg),
                        D2D1::RectF(trc.left + 12.f, trc.top, trc.right - 12.f, trc.bottom),
                        toastError ? th.danger : th.textPrimary, 12.f, 400);
    }

    HRESULT hr = renderer.rt->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) releaseRenderResources();
  }

  int effectiveColumns(float cw) const {
    int desired = 3;
    if (!config) desired = 3;
    else if (config->columns == 0) desired = std::clamp((int)std::floor((cw + 6.f) / 80.f), 3, 6);
    else desired = std::clamp(config->columns, 3, 6);
    // Soft floor: keep each tile >= 54px wide (60px pitch with 6px gap), never below 3 cols
    int maxFit = std::max(3, (int)std::floor((cw + 6.f) / 60.f));
    return std::min(desired, maxFit);
  }

  void paintGridSection(const d2d::Theme &th, const std::string &title,
                        const std::vector<const Plugin *> &list, float x, float &y, float cw,
                        bool isGlobalSec) {
    if (list.empty()) return;
    renderer.drawText(toWide(title), D2D1::RectF(x + 2.f, y, x + cw, y + 16.f), th.textSecondary,
                      11.f, 600);
    y += 22.f;

    int cols = effectiveColumns(cw);
    float gap = 6.f;
    float bw = (cw - gap * (cols - 1)) / cols;
    float bh = 68.f;
    bool draggingAnyPlugin = isPluginHit(pressedId) && linkDragged;

    for (size_t i = 0; i < list.size(); ++i) {
      const Plugin *t = list[i];
      int r = (int)i / cols;
      int c = (int)i % cols;
      float bx = x + c * (bw + gap);
      float by = y + r * (bh + gap);
      D2D1_RECT_F brc = D2D1::RectF(bx, by, bx + bw, by + bh);

      auto [ready, reason] = checkRequirements(*t, context);
      std::string hid = std::string(isGlobalSec ? "plugin_g:" : "plugin_a:") + t->manifest.id;
      hits.push_back({brc, hid, ready ? t->manifest.description : reason, !ready, false});

      bool draggingSelf = draggingAnyPlugin && (pressedId == hid);
      bool dropTarget = draggingAnyPlugin && (hoverId == hid) && (pressedId != hid) &&
                        (isGlobalPluginHit(pressedId) == isGlobalSec);
      bool hov = !draggingAnyPlugin && ready && (hoverId == hid);
      renderer.fillRR(brc, 6.f, draggingSelf ? th.surfaceCardActive : (hov ? th.surfaceCardHover : th.surfaceCard));
      renderer.drawRR(brc, 6.f, (draggingSelf || dropTarget) ? th.accent : (hov ? th.strokeStrong : th.strokeSubtle), 1.f);

      auto icCol = (!ready || draggingSelf) ? th.textDisabled : (hov ? th.accent : th.textPrimary);
      auto txCol = (!ready || draggingSelf) ? th.textDisabled : th.textPrimary;
      renderer.drawIcon(t->manifest.icon, bx + bw * 0.5f, by + 24.f, 20.f, icCol);
      renderer.drawText(toWide(t->manifest.name), D2D1::RectF(bx + 4.f, by + 42.f, bx + bw - 4.f, by + 62.f),
                        txCol, 12.f, 400, 1);
    }
    int rows = (int)((list.size() + cols - 1) / cols);
    y += rows * bh + std::max(0, rows - 1) * gap + 14.f;
  }

#include "shortcut_panel.inc"

  void paintHome(const d2d::Theme &th, float x, float &y, float cw) {
    std::vector<const Plugin *> globalList, appList;
    for (auto &t : plugins) {
      if (isGlobalPlugin(t)) globalList.push_back(&t);
      if (matchesCurrentApp(t, context.appName)) appList.push_back(&t);
    }
    bool showGlobal = appList.empty() || !config || config->showGlobalWhenContextMatches;
    if (showGlobal) paintGridSection(th, "全局", globalList, x, y, cw, true);

    std::string appLabel = !context.appDisplayName.empty()
                               ? context.appDisplayName
                               : (context.appName.empty() ? "当前应用" : context.appName);
    paintGridSection(th, appLabel, appList, x, y, cw, false);

    if (globalList.empty() && appList.empty()) {
      renderer.drawText(L"data/plugins/ 目录下暂无可用插件", D2D1::RectF(x, y + 20.f, x + cw, y + 50.f),
                        th.textSecondary, 12.f, 400, 1);
      y += 60.f;
    }
  }

  void paintToggle(const d2d::Theme &th, D2D1_RECT_F rc, bool checked) {
    float r = (rc.bottom - rc.top) * 0.5f;
    if (checked) {
      renderer.fillRR(rc, r, th.accent);
      D2D1_ELLIPSE knob = D2D1::Ellipse(D2D1::Point2F(rc.right - r, (rc.top + rc.bottom) * 0.5f), 6.f, 6.f);
      renderer.brush->SetColor(th.accentText);
      renderer.rt->FillEllipse(knob, renderer.brush);
    } else {
      renderer.drawRR(rc, r, th.textSecondary, 1.2f);
      D2D1_ELLIPSE knob = D2D1::Ellipse(D2D1::Point2F(rc.left + r, (rc.top + rc.bottom) * 0.5f), 6.f, 6.f);
      renderer.brush->SetColor(th.textSecondary);
      renderer.rt->FillEllipse(knob, renderer.brush);
    }
  }

  void paintButton(const d2d::Theme &th, D2D1_RECT_F rc, const std::string &id,
                   const std::string &label, bool primary = false) {
    hits.push_back({rc, id, "", false, false});
    bool hov = (hoverId == id);
    if (primary) {
      renderer.fillRR(rc, 4.f, hov ? th.accentHover : th.accent);
      renderer.drawText(toWide(label), rc, th.accentText, 12.f, 600, 1);
    } else {
      renderer.fillRR(rc, 4.f, hov ? th.surfaceCardHover : th.surfaceCard);
      renderer.drawRR(rc, 4.f, hov ? th.strokeElevation : th.strokeStrong, 1.f);
      renderer.drawText(toWide(label), rc, th.textPrimary, 12.f, 400, 1);
    }
  }

  void paintForm(const d2d::Theme &th, float x, float &y, float cw, float scale) {
    if (!activeFormPlugin) return;
    for (auto &f : activeFormPlugin->manifest.inputs) {
      if (f.type == "toggle") {
        renderer.drawText(toWide(f.label), D2D1::RectF(x, y, x + cw - 50.f, y + 34.f),
                          th.textSecondary, 12.f, 400);
        D2D1_RECT_F trc = D2D1::RectF(x + cw - 40.f, y + 7.f, x + cw, y + 27.f);
        hits.push_back({trc, "form_toggle:" + f.key, "", false, false});
        paintToggle(th, trc, formBoolVals[f.key]);
        y += 40.f;
      } else if (f.type == "select") {
        renderer.drawText(toWide(f.label), D2D1::RectF(x, y, x + cw, y + 18.f), th.textSecondary,
                          12.f, 400);
        y += 22.f;
        D2D1_RECT_F src = D2D1::RectF(x, y, x + cw, y + 32.f);
        std::string hid = "form_select:" + f.key;
        hits.push_back({src, hid, "", false, false});
        renderer.fillRR(src, 4.f, hoverId == hid ? th.surfaceCardHover : th.surfaceInput);
        renderer.drawRR(src, 4.f, th.strokeStrong, 1.f);
        std::string curVal = formStrVals[f.key];
        std::string lbl = curVal;
        for (auto &o : f.options)
          if (o.value == curVal) { lbl = o.label; break; }
        renderer.drawText(toWide(lbl), D2D1::RectF(src.left + 10.f, src.top, src.right - 26.f, src.bottom),
                          th.textPrimary, 12.5f, 400);
        paintChevronDown(th, src.right - 14.f, (src.top + src.bottom) * 0.5f);
        y += 42.f;
      } else if (f.type == "path") {
        renderer.drawText(toWide(f.label), D2D1::RectF(x, y, x + cw, y + 18.f), th.textSecondary,
                          12.f, 400);
        y += 22.f;
        float btnW = 58.f;
        D2D1_RECT_F boxRc = D2D1::RectF(x, y, x + cw - btnW - 6.f, y + 32.f);
        renderer.fillRR(boxRc, 4.f, th.dark ? d2d::rgba(36, 36, 36, 0.96f) : d2d::rgba(252, 252, 252, 0.98f));
        renderer.drawRR(boxRc, 4.f, th.strokeStrong, 1.f);
        ensureEditControl(f.key, formStrVals[f.key],
                          D2D1::RectF(boxRc.left + 6.f, boxRc.top + 6.f, boxRc.right - 6.f, boxRc.bottom - 4.f),
                          false, scale, f.placeholder);
        paintButton(th, D2D1::RectF(boxRc.right + 6.f, y, x + cw, y + 32.f),
                    "form_pick:" + f.key, "浏览");
        y += 42.f;
      } else {
        renderer.drawText(toWide(f.label), D2D1::RectF(x, y, x + cw, y + 18.f), th.textSecondary,
                          12.f, 400);
        y += 22.f;
        bool multi = (f.type == "textarea");
        float h = multi ? 76.f : 32.f;
        D2D1_RECT_F boxRc = D2D1::RectF(x, y, x + cw, y + h);
        renderer.fillRR(boxRc, 4.f, th.dark ? d2d::rgba(36, 36, 36, 0.96f) : d2d::rgba(252, 252, 252, 0.98f));
        renderer.drawRR(boxRc, 4.f, th.strokeStrong, 1.f);
        ensureEditControl(f.key, formStrVals[f.key],
                          D2D1::RectF(boxRc.left + 6.f, boxRc.top + 6.f, boxRc.right - 6.f, boxRc.bottom - 5.f),
                          multi, scale, f.placeholder);
        y += h + 10.f;
      }
    }
    y += 4.f;
    paintButton(th, D2D1::RectF(x + cw - 140.f, y, x + cw - 74.f, y + 32.f), "form_back", "返回");
    paintButton(th, D2D1::RectF(x + cw - 66.f, y, x + cw, y + 32.f), "form_submit", "执行", true);
    y += 40.f;
  }

  void paintResult(const d2d::Theme &th, float x, float &y, float cw, float scale, float bodyBottom) {
    if (activeResult.type == "view_kv") {
      if (!activeResult.swatch.empty()) {
        D2D1_RECT_F sw = D2D1::RectF(x, y, x + cw, y + 40.f);
        renderer.fillRR(sw, 6.f, d2d::parseHexColor(activeResult.swatch, th.accent));
        renderer.drawRR(sw, 6.f, th.strokeStrong, 1.f);
        y += 48.f;
      }
      float rowH = 40.f;
      float cardH = std::max(rowH, rowH * (float)activeResult.kvItems.size());
      D2D1_RECT_F cardRc = D2D1::RectF(x, y, x + cw, y + cardH);
      renderer.fillRR(cardRc, 6.f, th.surfaceCard);
      renderer.drawRR(cardRc, 6.f, th.strokeSubtle, 1.f);

      float maxLblW = 72.f;
      for (auto &it : activeResult.kvItems) {
        maxLblW = std::max(maxLblW, renderer.measureTextWidth(toWide(it.label), 12.f, 400) + 6.f);
      }
      float labelW = std::min(maxLblW, std::max(72.f, cw * 0.45f));

      for (size_t i = 0; i < activeResult.kvItems.size(); ++i) {
        auto &it = activeResult.kvItems[i];
        float ry = y + i * rowH;
        if (i > 0) {
          renderer.brush->SetColor(th.strokeSubtle);
          renderer.rt->DrawLine(D2D1::Point2F(x, ry), D2D1::Point2F(x + cw, ry), renderer.brush, 1.f);
        }
        D2D1_RECT_F lblRc = D2D1::RectF(x + 12.f, ry, x + 12.f + labelW, ry + rowH);
        renderer.drawText(toWide(it.label), lblRc, th.textSecondary, 12.f, 400);
        if (renderer.measureTextWidth(toWide(it.label), 12.f, 400) > labelW - 2.f) {
          hits.push_back({lblRc, "tip_kv_l:" + std::to_string(i), it.label, false, false});
        }
        float valRight = it.copyable ? (x + cw - 38.f) : (x + cw - 12.f);
        D2D1_RECT_F valRc = D2D1::RectF(x + 20.f + labelW, ry, valRight, ry + rowH);
        std::string ehid = "res_kv_edit:" + std::to_string(i);
        bool truncOrMulti = (it.value.find('\n') != std::string::npos ||
                             renderer.measureTextWidth(toWide(it.value), 12.f, 400, true) > (valRc.right - valRc.left - 2.f));
        hits.push_back({valRc, ehid, truncOrMulti ? it.value : "点击自由编辑", false, false});
        if (hoverId == ehid) {
          renderer.fillRR(D2D1::RectF(valRc.left - 4.f, ry + 4.f, valRc.right + 2.f, ry + rowH - 4.f),
                          4.f, th.surfaceCardHover);
        }
        renderer.drawText(toWide(it.value), valRc, th.textPrimary, 12.f, 400, 2, false, true);
        if (it.copyable) {
          D2D1_RECT_F brc = D2D1::RectF(x + cw - 34.f, ry + 6.f, x + cw - 6.f, ry + 34.f);
          std::string hid = "res_kv_copy:" + std::to_string(i);
          hits.push_back({brc, hid, "复制", false, false});
          if (hoverId == hid) renderer.fillRR(brc, 4.f, th.surfaceCardHover);
          renderer.drawIcon("copy", (brc.left + brc.right) * 0.5f, ry + rowH * 0.5f, 15.f,
                            hoverId == hid ? th.textPrimary : th.textSecondary);
        }
      }
      y += cardH + 12.f;
    } else if (activeResult.type == "view_text") {
      float boxH = std::max(140.f, bodyBottom - y - 52.f);
      D2D1_RECT_F brc = D2D1::RectF(x, y, x + cw, y + boxH);
      renderer.fillRR(brc, 6.f, th.dark ? d2d::rgba(36, 36, 36, 0.96f) : d2d::rgba(252, 252, 252, 0.98f));
      renderer.drawRR(brc, 6.f, th.strokeStrong, 1.f);
      ensureEditControl("res_text", activeResult.text,
                        D2D1::RectF(brc.left + 6.f, brc.top + 6.f, brc.right - 6.f, brc.bottom - 5.f),
                        true, scale, "", activeResult.monospace);
      y += boxH + 10.f;
      paintButton(th, D2D1::RectF(x + cw - 84.f, y, x + cw, y + 32.f), "res_copy_text", "复制全部", true);
      y += 40.f;
    } else if (activeResult.type == "view_list") {
      float rowH = 40.f;
      float cardH = std::max(rowH, rowH * (float)activeResult.listItems.size());
      renderer.fillRR(D2D1::RectF(x, y, x + cw, y + cardH), 6.f, th.surfaceCard);
      renderer.drawRR(D2D1::RectF(x, y, x + cw, y + cardH), 6.f, th.strokeSubtle, 1.f);
      for (size_t i = 0; i < activeResult.listItems.size(); ++i) {
        auto &it = activeResult.listItems[i];
        float ry = y + i * rowH;
        if (i > 0) {
          renderer.brush->SetColor(th.strokeSubtle);
          renderer.rt->DrawLine(D2D1::Point2F(x, ry), D2D1::Point2F(x + cw, ry), renderer.brush, 1.f);
        }
        D2D1_RECT_F titleRc = D2D1::RectF(x + 12.f, ry, x + cw * 0.48f, ry + rowH);
        renderer.drawText(toWide(it.title), titleRc, th.textPrimary, 12.f, 400);
        if (renderer.measureTextWidth(toWide(it.title), 12.f, 400) > (titleRc.right - titleRc.left - 2.f)) {
          hits.push_back({titleRc, "tip_list_t:" + std::to_string(i), it.title, false, false});
        }
        std::string sub = !it.subtitle.empty() ? it.subtitle : it.value;
        float valRight = !it.value.empty() ? (x + cw - 38.f) : (x + cw - 12.f);
        D2D1_RECT_F subRc = D2D1::RectF(x + cw * 0.5f, ry, valRight, ry + rowH);
        renderer.drawText(toWide(sub), subRc, th.textSecondary, 12.f, 400, 2);
        if (!sub.empty() && renderer.measureTextWidth(toWide(sub), 12.f, 400) > (subRc.right - subRc.left - 2.f)) {
          hits.push_back({subRc, "tip_list_s:" + std::to_string(i), sub, false, false});
        }
        if (!it.value.empty()) {
          D2D1_RECT_F brc = D2D1::RectF(x + cw - 34.f, ry + 6.f, x + cw - 6.f, ry + 34.f);
          std::string hid = "res_list_copy:" + std::to_string(i);
          hits.push_back({brc, hid, "复制", false, false});
          if (hoverId == hid) renderer.fillRR(brc, 4.f, th.surfaceCardHover);
          renderer.drawIcon("copy", (brc.left + brc.right) * 0.5f, ry + rowH * 0.5f, 15.f,
                            hoverId == hid ? th.textPrimary : th.textSecondary);
        }
      }
      y += cardH + 12.f;
    } else if (activeResult.type == "view_table") {
      int cols = std::max(1, (int)activeResult.columns.size());
      float rowH = 30.f;
      float totalH = rowH * (float)(1 + activeResult.rows.size());
      renderer.fillRR(D2D1::RectF(x, y, x + cw, y + totalH), 6.f, th.surfaceCard);
      renderer.drawRR(D2D1::RectF(x, y, x + cw, y + totalH), 6.f, th.strokeSubtle, 1.f);
      float colW = cw / cols;
      for (int c = 0; c < (int)activeResult.columns.size(); ++c) {
        renderer.drawText(toWide(activeResult.columns[c]),
                          D2D1::RectF(x + c * colW + 8.f, y, x + (c + 1) * colW - 8.f, y + rowH),
                          th.textSecondary, 12.f, 600);
      }
      for (size_t r = 0; r < activeResult.rows.size(); ++r) {
        float ry = y + (r + 1) * rowH;
        renderer.brush->SetColor(th.strokeSubtle);
        renderer.rt->DrawLine(D2D1::Point2F(x, ry), D2D1::Point2F(x + cw, ry), renderer.brush, 1.f);
        for (int c = 0; c < (int)activeResult.rows[r].size() && c < cols; ++c) {
          D2D1_RECT_F cellRc = D2D1::RectF(x + c * colW + 8.f, ry, x + (c + 1) * colW - 8.f, ry + rowH);
          const std::string &cellVal = activeResult.rows[r][c];
          std::string cid = "res_tbl_copy:" + std::to_string(r) + ":" + std::to_string(c);
          bool trunc = renderer.measureTextWidth(toWide(cellVal), 12.f, 400) > (cellRc.right - cellRc.left - 2.f);
          hits.push_back({cellRc, cid, trunc ? cellVal : "点击复制", false, false});
          if (hoverId == cid) {
            renderer.fillRR(D2D1::RectF(cellRc.left - 4.f, ry + 3.f, cellRc.right + 4.f, ry + rowH - 3.f),
                            4.f, th.surfaceCardHover);
          }
          renderer.drawText(toWide(cellVal), cellRc, th.textPrimary, 12.f, 400);
        }
      }
      y += totalH + 12.f;
    }
  }

  void paintChevronDown(const d2d::Theme &th, float cx, float cy) {
    renderer.brush->SetColor(th.textSecondary);
    renderer.rt->DrawLine(D2D1::Point2F(cx - 4.f, cy - 2.f), D2D1::Point2F(cx, cy + 2.f),
                          renderer.brush, 1.3f);
    renderer.rt->DrawLine(D2D1::Point2F(cx, cy + 2.f), D2D1::Point2F(cx + 4.f, cy - 2.f),
                          renderer.brush, 1.3f);
  }

  void paintSettingRowSelect(const d2d::Theme &th, float x, float y, float cw,
                             const std::string &label, const std::string &valLabel,
                             const std::string &id, bool isFirst, bool accentBorder = false,
                             bool isDropdown = true) {
    if (!isFirst) {
      renderer.brush->SetColor(th.strokeSubtle);
      renderer.rt->DrawLine(D2D1::Point2F(x, y), D2D1::Point2F(x + cw, y), renderer.brush, 1.f);
    }
    renderer.drawText(toWide(label), D2D1::RectF(x + 12.f, y, x + cw - 146.f, y + 44.f),
                      th.textPrimary, 12.5f, 400);
    D2D1_RECT_F crc = D2D1::RectF(x + cw - 140.f, y + 8.f, x + cw - 12.f, y + 36.f);
    hits.push_back({crc, id, "", false, false});
    bool hov = (hoverId == id);
    renderer.fillRR(crc, 4.f, hov ? th.surfaceCardHover : th.surfaceInput);
    renderer.drawRR(crc, 4.f, accentBorder ? th.accent : th.strokeStrong, accentBorder ? 1.5f : 1.f);
    if (isDropdown) {
      renderer.drawText(toWide(valLabel), D2D1::RectF(crc.left + 10.f, crc.top, crc.right - 26.f, crc.bottom),
                        th.textPrimary, 12.f, 400, 0);
      paintChevronDown(th, crc.right - 13.f, (crc.top + crc.bottom) * 0.5f);
    } else {
      renderer.drawText(toWide(valLabel), D2D1::RectF(crc.left + 8.f, crc.top, crc.right - 8.f, crc.bottom),
                        accentBorder ? th.accent : th.textPrimary, 12.f, 400, 1);
    }
  }

  void paintSettingRowToggle(const d2d::Theme &th, float x, float y, float cw,
                             const std::string &label, bool checked, const std::string &id,
                             bool isFirst) {
    if (!isFirst) {
      renderer.brush->SetColor(th.strokeSubtle);
      renderer.rt->DrawLine(D2D1::Point2F(x, y), D2D1::Point2F(x + cw, y), renderer.brush, 1.f);
    }
    renderer.drawText(toWide(label), D2D1::RectF(x + 12.f, y, x + cw - 60.f, y + 44.f),
                      th.textPrimary, 12.5f, 400);
    D2D1_RECT_F trc = D2D1::RectF(x + cw - 52.f, y + 12.f, x + cw - 12.f, y + 32.f);
    hits.push_back({trc, id, "", false, false});
    paintToggle(th, trc, checked);
  }

  void paintSettings(const d2d::Theme &th, float x, float &y, float cw) {
    if (!config) return;
    // Group 1: 呼出与触发
    renderer.drawText(L"呼出与触发", D2D1::RectF(x + 2.f, y, x + cw, y + 16.f), th.textSecondary, 11.f, 600);
    y += 22.f;
    bool showLong = (config->mouseTrigger != "none");
    float g1h = (showLong ? 4 : 3) * 44.f;
    renderer.fillRR(D2D1::RectF(x, y, x + cw, y + g1h), 6.f, th.surfaceCard);
    renderer.drawRR(D2D1::RectF(x, y, x + cw, y + g1h), 6.f, th.strokeSubtle, 1.f);

    std::string hkTxt = recordingHotkey
                            ? (!recPendingMod.empty() ? ("单按 " + recPendingMod + " / 再按双击") : "按下快捷键...")
                            : formatHotkeyDisplay(config->hotkey);
    paintSettingRowSelect(th, x, y, cw, "全局快捷键", hkTxt, "set_hotkey", true, recordingHotkey, false);
    y += 44.f;

    std::string mTxt = config->mouseTrigger == "MButton"    ? "鼠标中键"
                       : config->mouseTrigger == "XButton1" ? "侧键 1 (后退)"
                       : config->mouseTrigger == "XButton2" ? "侧键 2 (前进)"
                                                            : "关闭";
    paintSettingRowSelect(th, x, y, cw, "鼠标触发", mTxt, "set_mouse", false);
    y += 44.f;
    if (showLong) {
      paintSettingRowToggle(th, x, y, cw, "长按鼠标触发 (防误触)", config->mouseLongPress, "set_longpress", false);
      y += 44.f;
    }
    paintSettingRowToggle(th, x, y, cw, "全屏免打扰", config->ignoreFullscreen, "set_fullscreen", false);
    y += 58.f;

    // Group 2: 面板与外观
    renderer.drawText(L"面板与外观", D2D1::RectF(x + 2.f, y, x + cw, y + 16.f), th.textSecondary, 11.f, 600);
    y += 22.f;
    float g2h = 6 * 44.f;
    renderer.fillRR(D2D1::RectF(x, y, x + cw, y + g2h), 6.f, th.surfaceCard);
    renderer.drawRR(D2D1::RectF(x, y, x + cw, y + g2h), 6.f, th.strokeSubtle, 1.f);

    std::string pTxt = config->popupPosition == "center" ? "屏幕居中"
                       : config->popupPosition == "last" ? "记住上次位置"
                                                         : "跟随鼠标";
    paintSettingRowSelect(th, x, y, cw, "默认面板", config->defaultQuick ? "快捷" : "插件", "set_default", true); y += 44.f;
    paintSettingRowSelect(th, x, y, cw, "弹出位置", pTxt, "set_pos", false); y += 44.f;
    std::string colTxt = config->columns == 0 ? "自动" : (std::to_string(config->columns) + " 列");
    paintSettingRowSelect(th, x, y, cw, "网格列数", colTxt, "set_cols", false); y += 44.f;
    std::string tTxt = config->theme == "light" ? "浅色" : (config->theme == "dark" ? "深色" : "跟随系统");
    paintSettingRowSelect(th, x, y, cw, "外观主题", tTxt, "set_theme", false); y += 44.f;
    paintSettingRowToggle(th, x, y, cw, "失焦自动隐藏", config->hideOnBlur, "set_blur", false); y += 44.f;
    paintSettingRowToggle(th, x, y, cw, "匹配应用时保留全局插件", config->showGlobalWhenContextMatches, "set_keepglobal", false);
    y += 58.f;

    // Group 3: 系统与便携
    renderer.drawText(L"系统与便携", D2D1::RectF(x + 2.f, y, x + cw, y + 16.f), th.textSecondary, 11.f, 600);
    y += 22.f;
    renderer.fillRR(D2D1::RectF(x, y, x + cw, y + 44.f), 6.f, th.surfaceCard);
    renderer.drawRR(D2D1::RectF(x, y, x + cw, y + 44.f), 6.f, th.strokeSubtle, 1.f);
    paintSettingRowToggle(th, x, y, cw, "开机自动启动", config->launchAtStartup, "set_startup", true);
    y += 52.f;

    float half = (cw - 8.f) * 0.5f;
    paintButton(th, D2D1::RectF(x, y, x + half, y + 32.f), "set_open_plugins", "打开插件目录");
    paintButton(th, D2D1::RectF(x + half + 8.f, y, x + cw, y + 32.f), "set_open_cfg", "打开配置文件");
    y += 44.f;

    paintButton(th, D2D1::RectF(x, y, x + cw, y + 32.f), "set_data", "打开数据目录");
    y += 44.f;

    // About / Developer Card (GestureDuo style: author + WeChat copy + GitHub link)
    D2D1_RECT_F aboutRc = D2D1::RectF(x, y, x + cw, y + 40.f);
    renderer.fillRR(aboutRc, 6.f, th.surfaceCard);
    renderer.drawRR(aboutRc, 6.f, th.strokeSubtle, 1.f);

    float divX = x + cw - 40.f;
    D2D1_RECT_F authorRc = D2D1::RectF(x, y, divX, y + 40.f);
    D2D1_RECT_F ghRc = D2D1::RectF(divX, y, x + cw, y + 40.f);
    hits.push_back({authorRc, "set_author", "点击复制微信号", false, false});
    hits.push_back({ghRc, "set_github", "访问 GitHub 项目页", false, false});

    if (hoverId == "set_author") renderer.fillRR(D2D1::RectF(x + 1.f, y + 1.f, divX - 1.f, y + 39.f), 5.f, th.surfaceCardHover);
    if (hoverId == "set_github") renderer.fillRR(D2D1::RectF(divX + 1.f, y + 1.f, x + cw - 1.f, y + 39.f), 5.f, th.surfaceCardHover);

    renderer.drawText(L"开发者：圣婴  |  微信：say007go",
                      D2D1::RectF(x + 12.f, y, divX - 6.f, y + 40.f),
                      hoverId == "set_author" ? th.textPrimary : th.textSecondary, 11.5f, 400, 0);
    renderer.brush->SetColor(th.strokeSubtle);
    renderer.rt->DrawLine(D2D1::Point2F(divX, y + 8.f), D2D1::Point2F(divX, y + 32.f),
                          renderer.brush, 1.f);
    renderer.drawGitHub(divX + 20.f, y + 20.f, 16.f,
                        hoverId == "set_github" ? th.accent : th.textPrimary);
    y += 48.f;
  }

  void paintCreatePlugin(const d2d::Theme &th, float x, float &y, float cw, float scale) {
    renderer.drawText(L"想要什么插件？（选填）", D2D1::RectF(x, y, x + cw, y + 18.f), th.textPrimary, 12.5f, 600);
    y += 20.f;
    renderer.drawText(L"例：把选中的 PNG 批量转为 JPG / 格式化剪贴板 JSON",
                      D2D1::RectF(x, y, x + cw, y + 16.f), th.textSecondary, 11.f, 400);
    y += 20.f;
    D2D1_RECT_F boxRc = D2D1::RectF(x, y, x + cw, y + 66.f);
    renderer.fillRR(boxRc, 4.f, th.dark ? d2d::rgba(36, 36, 36, 0.95f) : d2d::rgba(252, 252, 252, 0.98f));
    renderer.drawRR(boxRc, 4.f, th.strokeStrong, 1.f);
    ensureEditControl("cp_idea", createIdea,
                      D2D1::RectF(boxRc.left + 6.f, boxRc.top + 6.f, boxRc.right - 6.f, boxRc.bottom - 5.f),
                      true, scale);
    y += 76.f;

    renderer.drawText(L"你要把提示词发给哪种 AI？", D2D1::RectF(x, y, x + cw, y + 18.f), th.textPrimary, 12.5f, 600);
    y += 22.f;

    D2D1_RECT_F segRc = D2D1::RectF(x, y, x + cw, y + 34.f);
    renderer.fillRR(segRc, 6.f, th.surfaceCard);
    renderer.drawRR(segRc, 6.f, th.strokeSubtle, 1.f);
    float sw = (cw - 10.f) * 0.5f;
    bool isLocal = (createMode == "local");
    D2D1_RECT_F s1 = D2D1::RectF(x + 3.f, y + 3.f, x + 3.f + sw, y + 31.f);
    D2D1_RECT_F s2 = D2D1::RectF(x + 7.f + sw, y + 3.f, x + cw - 3.f, y + 31.f);
    hits.push_back({s1, "cp_mode_local", "", false, false});
    hits.push_back({s2, "cp_mode_web", "", false, false});
    if (isLocal) { renderer.fillRR(s1, 4.f, th.surfaceCardHover); renderer.drawRR(s1, 4.f, th.strokeSubtle, 1.f); }
    else { renderer.fillRR(s2, 4.f, th.surfaceCardHover); renderer.drawRR(s2, 4.f, th.strokeSubtle, 1.f); }
    renderer.drawText(L"本地 AI 助手", s1, isLocal ? th.textPrimary : th.textSecondary, 12.f, isLocal ? 600 : 400, 1);
    renderer.drawText(L"网页聊天 AI", s2, !isLocal ? th.textPrimary : th.textSecondary, 12.f, !isLocal ? 600 : 400, 1);
    y += 44.f;

    std::wstring hint = isLocal
                            ? L"适用于 Claude Code、Cursor、Antigravity 等能直接读写文件的 AI。提示词自动带入当前路径，写完点「刷新插件」即生效。"
                            : L"适用于 Gemini、ChatGPT、DeepSeek 等网页聊天 AI。内置完整规范，AI 输出代码与一键落盘命令。";
    float textH = renderer.measureTextHeight(hint, cw - 20.f, 11.5f, 400);
    float cardH = std::max(46.f, textH + 20.f);
    D2D1_RECT_F hrc = D2D1::RectF(x, y, x + cw, y + cardH);
    renderer.fillRR(hrc, 6.f, th.surfaceCard);
    renderer.drawRR(hrc, 6.f, th.strokeSubtle, 1.f);
    renderer.drawText(hint, D2D1::RectF(hrc.left + 10.f, hrc.top + 10.f, hrc.right - 10.f, hrc.bottom - 8.f),
                      th.textSecondary, 11.5f, 400, 0, true);
    y += cardH + 10.f;

    paintButton(th, D2D1::RectF(x, y, x + cw, y + 34.f), "cp_copy", "复制 AI 提示词", true);
    y += 42.f;

    float half = (cw - 8.f) * 0.5f;
    paintButton(th, D2D1::RectF(x, y, x + half, y + 32.f), "set_open_plugins", "打开插件目录");
    paintButton(th, D2D1::RectF(x + half + 8.f, y, x + cw, y + 32.f), "cp_refresh", "刷新插件");
    y += 40.f;
  }

  // ============================================================================
  // Hit Testing & Click Handling
  // ============================================================================
  const HitItem *hitTest(float dipX, float dipY) const {
    for (auto it = hits.rbegin(); it != hits.rend(); ++it) {
      if (!it->inHeader && (dipY < 38.f || dipY >= lastBodyBottom)) continue;
      if (dipX >= it->rc.left && dipX <= it->rc.right && dipY >= it->rc.top && dipY <= it->rc.bottom) {
        return &(*it);
      }
    }
    return nullptr;
  }

  int popupChoice(const std::vector<std::pair<std::string, std::string>> &opts,
                  const std::string &currentVal) {
    HMENU m = CreatePopupMenu();
    for (size_t i = 0; i < opts.size(); ++i) {
      UINT flags = MF_STRING | (opts[i].first == currentVal ? MF_CHECKED : 0);
      AppendMenuW(m, flags, i + 1, toWide(opts[i].second).c_str());
    }
    POINT pt{};
    GetCursorPos(&pt);
    blurPaused = true;
    int cmd = TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, pt.x, pt.y, hwnd, nullptr);
    blurPaused = false;
    DestroyMenu(m);
    return cmd - 1;
  }

  void saveAndNotify(const std::string &toast = "设置已保存") {
    bool saved=config && config->save(configPath);
    applyDwmTheme();
    if (saved && onConfigChanged) onConfigChanged();
    if (!saved) showToast("设置未保存，请检查配置文件",true);
    else if (!toast.empty()) showToast(toast, false, 1500);
    if (hwnd) InvalidateRect(hwnd, nullptr, FALSE);
  }

  void openDirectory(const std::wstring &path) {
    if ((INT_PTR)ShellExecuteW(hwnd,L"open",path.c_str(),nullptr,nullptr,SW_SHOWNORMAL)<=32)
      showToast("无法打开目录",true);
  }

  void handleClick(float dipX, float dipY) {
    const HitItem *h = hitTest(dipX, dipY);
    if (!h) return;
    if (h->disabled) {
      if (!h->tooltip.empty()) showToast(h->tooltip, false, 1800);
      return;
    }
    std::string id = h->id;
    if (recordingHotkey && id != "set_hotkey") {
      recordingHotkey = false;
      recPendingMod.clear();
      if (onHotkeyRecordingChanged) onHotkeyRecordingChanged(false);
    }

    if (id=="tab_plugins" || id=="tab_quick") { switchTab(id=="tab_quick"); return; }
    if (shortcutsOpen()) {
      if (id=="link_done") {
        if (renameIndex>=0) finishRename(); else switchTab(true);
        return;
      }
      if (id=="hdr_create") { pickLink(); return; }
      if (linkId(id)>=0) { launchLink(linkId(id)); return; }
    }
    if (id == "hdr_back" || id == "form_back") { goBack(); return; }
    if (id == "hdr_close") { if (onHidePanel) onHidePanel(); return; }
    if (id == "footer_proc" && !context.appName.empty()) {
      sys::clipboardWrite(context.appName);
      showToast("已复制进程名: " + context.appName, false, 1600);
      return;
    }
    if (id == "hdr_pin") {
      pinned = !pinned;
      showToast(pinned ? "面板已固定" : "已取消固定", false, 1200);
      InvalidateRect(hwnd, nullptr, FALSE);
      return;
    }
    if (id == "hdr_settings") {
      setView(view == ViewKind::Settings ? ViewKind::Home : ViewKind::Settings);
      return;
    }
    if (id == "hdr_create") {
      setView(view == ViewKind::CreatePlugin ? ViewKind::Home : ViewKind::CreatePlugin);
      return;
    }
    if (id=="hdr_reload" && shortcutsOpen()) {
      if (renameIndex>=0) { showToast("请先保存或取消重命名"); return; }
      icons.clear();
      bool ok=links.load(baseDir);
      switchTab(true);
      showToast(ok ? "快捷方式已刷新" : "无法读取快捷方式目录或 order.json", !ok);
      return;
    }
    if (id == "hdr_reload" || id == "cp_refresh") {
      refreshPlugins();
      if (!lastLoadErrors.empty()) {
        showToast("已刷新，但有 " + std::to_string(lastLoadErrors.size()) +
                      " 个插件加载失败: " + lastLoadErrors[0],
                  true, 3500);
      } else {
        showToast("插件已刷新", false, 1500);
      }
      return;
    }

    if (isPluginHit(id)) {
      std::string tid = pluginIdFromHit(id);
      for (auto &t : plugins) {
        if (t.manifest.id == tid) {
          if (t.manifest.mode == "form") openFormFor(t);
          else runPlugin(t, {});
          return;
        }
      }
      return;
    }

    if (id == "form_submit") { submitActiveForm(); return; }
    if (id.rfind("form_toggle:", 0) == 0) {
      std::string k = id.substr(12);
      formBoolVals[k] = !formBoolVals[k];
      InvalidateRect(hwnd, nullptr, FALSE);
      return;
    }
    if (id.rfind("form_select:", 0) == 0 && activeFormPlugin) {
      std::string k = id.substr(12);
      for (auto &f : activeFormPlugin->manifest.inputs) {
        if (f.key == k) {
          std::vector<std::pair<std::string, std::string>> opts;
          for (auto &o : f.options) opts.emplace_back(o.value, o.label);
          int idx = popupChoice(opts, formStrVals[k]);
          if (idx >= 0 && idx < (int)opts.size()) {
            formStrVals[k] = opts[idx].first;
            InvalidateRect(hwnd, nullptr, FALSE);
          }
          break;
        }
      }
      return;
    }
    if (id.rfind("form_pick:", 0) == 0 && activeFormPlugin) {
      std::string k = id.substr(10);
      bool isFolder = false;
      for (auto &f : activeFormPlugin->manifest.inputs)
        if (f.key == k) isFolder = (f.pathKind == "folder");
      blurPaused = true;
      std::string picked = sys::pickPathDialog(hwnd, isFolder);
      blurPaused = false;
      if (!picked.empty()) {
        formStrVals[k] = picked;
        for (auto &e : edits)
          if (e.key == k && e.hwnd) SetWindowTextW(e.hwnd, toWide(picked).c_str());
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return;
    }

    if (id.rfind("res_kv_copy:", 0) == 0) {
      size_t idx = (size_t)std::atoi(id.substr(12).c_str());
      if (idx < activeResult.kvItems.size()) {
        sys::clipboardWrite(activeResult.kvItems[idx].value);
        showToast("已复制 " + activeResult.kvItems[idx].value);
      }
      return;
    }
    if (id.rfind("res_kv_edit:", 0) == 0) {
      size_t idx = (size_t)std::atoi(id.substr(12).c_str());
      if (idx < activeResult.kvItems.size()) {
        prevKvResult = activeResult;
        hasPrevKvResult = true;
        SnapOutput ed;
        ed.type = "view_text";
        ed.title = prevKvResult.kvItems[idx].label;
        ed.text = prevKvResult.kvItems[idx].value;
        ed.monospace = true;
        activeResult = std::move(ed);
        setView(ViewKind::Result);
      }
      return;
    }
    if (id == "res_copy_text") {
      syncEditsFromControls();
      sys::clipboardWrite(activeResult.text);
      showToast("已复制到剪贴板");
      return;
    }
    if (id.rfind("res_list_copy:", 0) == 0) {
      size_t idx = (size_t)std::atoi(id.substr(14).c_str());
      if (idx < activeResult.listItems.size()) {
        sys::clipboardWrite(activeResult.listItems[idx].value);
        showToast("已复制到剪贴板");
      }
      return;
    }
    if (id.rfind("res_tbl_copy:", 0) == 0) {
      std::string rest = id.substr(13);
      size_t sep = rest.find(':');
      if (sep != std::string::npos) {
        size_t r = (size_t)std::atoi(rest.substr(0, sep).c_str());
        size_t c = (size_t)std::atoi(rest.substr(sep + 1).c_str());
        if (r < activeResult.rows.size() && c < activeResult.rows[r].size()) {
          sys::clipboardWrite(activeResult.rows[r][c]);
          showToast("已复制 " + activeResult.rows[r][c]);
        }
      }
      return;
    }

    if (id == "cp_mode_local") { createMode = "local"; InvalidateRect(hwnd, nullptr, FALSE); return; }
    if (id == "cp_mode_web") { createMode = "web"; InvalidateRect(hwnd, nullptr, FALSE); return; }
    if (id == "cp_copy") {
      syncEditsFromControls();
      std::string prompt = buildAiPluginPrompt(createMode, createIdea, baseDir, pluginsDir, cacheDir, plugins);
      sys::clipboardWrite(prompt);
      showToast("已复制提示词，直接粘贴给 AI 即可");
      return;
    }

    if (id=="set_data") {
      openDirectory(baseDir+L"\\data");
      return;
    }
    if (id == "set_open_plugins") {
      ShellExecuteW(nullptr, L"open", L"explorer.exe", (L"\"" + pluginsDir + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
      return;
    }
    if (id == "set_open_cfg") {
      ShellExecuteW(nullptr, L"open", L"notepad.exe", (L"\"" + configPath + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
      return;
    }
    if (id == "set_author") {
      sys::clipboardWrite("say007go");
      showToast("已复制微信号：say007go", false, 1800);
      return;
    }
    if (id == "set_github") {
      sys::openUrl("https://github.com/say007go/SnapKit");
      return;
    }
    if (!config) return;

    if (id == "set_hotkey") {
      recordingHotkey = !recordingHotkey;
      recPendingMod.clear();
      if (onHotkeyRecordingChanged) onHotkeyRecordingChanged(recordingHotkey);
      InvalidateRect(hwnd, nullptr, FALSE);
      return;
    }
    if (id == "set_mouse") {
      std::vector<std::pair<std::string, std::string>> opts = {
          {"none", "关闭"}, {"MButton", "鼠标中键"}, {"XButton1", "侧键 1 (后退)"}, {"XButton2", "侧键 2 (前进)"}};
      int idx = popupChoice(opts, config->mouseTrigger);
      if (idx >= 0) { config->mouseTrigger = opts[idx].first; saveAndNotify("鼠标触发已更新"); }
      return;
    }
    if (id == "set_longpress") { config->mouseLongPress = !config->mouseLongPress; saveAndNotify(); return; }
    if (id == "set_fullscreen") { config->ignoreFullscreen = !config->ignoreFullscreen; saveAndNotify(); return; }
    if (id == "set_default") {
      int idx = popupChoice({{"plugins", "插件"}, {"shortcuts", "快捷"}},
                            config->defaultQuick ? "shortcuts" : "plugins");
      if (idx >= 0) {
        config->defaultQuick = idx == 1;
        saveAndNotify();
      }
      return;
    }
    if (id == "set_pos") {
      std::vector<std::pair<std::string, std::string>> opts = {
          {"cursor", "跟随鼠标"}, {"center", "屏幕居中"}, {"last", "记住上次位置"}};
      int idx = popupChoice(opts, config->popupPosition);
      if (idx >= 0) { config->popupPosition = opts[idx].first; saveAndNotify(); }
      return;
    }
    if (id == "set_cols") {
      std::vector<std::pair<std::string, std::string>> opts = {
          {"0", "自动"}, {"3", "3 列"}, {"4", "4 列"}, {"5", "5 列"}, {"6", "6 列"}};
      int idx = popupChoice(opts, std::to_string(config->columns));
      if (idx >= 0) {
        config->columns = std::atoi(opts[idx].first.c_str());
        RECT rc{};
        float cw = 304.f;
        if (hwnd && GetClientRect(hwnd, &rc)) {
          cw = (rc.right - rc.left) * 96.f / getDpi() - 24.f;
        }
        int eff = effectiveColumns(cw);
        if (config->columns > eff) {
          saveAndNotify("已设为 " + std::to_string(config->columns) + " 列（拉宽面板后自动展开）");
        } else {
          saveAndNotify();
        }
      }
      return;
    }
    if (id == "set_theme") {
      std::vector<std::pair<std::string, std::string>> opts = {
          {"system", "跟随系统"}, {"light", "浅色"}, {"dark", "深色"}};
      int idx = popupChoice(opts, config->theme);
      if (idx >= 0) { config->theme = opts[idx].first; saveAndNotify(); }
      return;
    }
    if (id == "set_blur") { config->hideOnBlur = !config->hideOnBlur; saveAndNotify(); return; }
    if (id == "set_keepglobal") {
      config->showGlobalWhenContextMatches = !config->showGlobalWhenContextMatches;
      saveAndNotify();
      return;
    }
    if (id == "set_startup") {
      config->launchAtStartup = !config->launchAtStartup;
      saveAndNotify(config->launchAtStartup ? "已开启开机自启动" : "已关闭开机自启动");
      return;
    }
  }
};

} // namespace sk::ui
