#include "core.hpp"
#include "d2d.hpp"
#include "js_engine.hpp"
#include "sys.hpp"
#include "ui.hpp"
#include "migration.hpp"

#include <commctrl.h>
#include <windowsx.h>
#include <shellapi.h>

namespace {

using namespace sk;

constexpr UINT WM_APP_TRAY = WM_APP + 1;
constexpr UINT WM_APP_TRIGGER = WM_APP + 2;
constexpr UINT WM_APP_HOOK_SYNC = WM_APP + 3;

constexpr UINT_PTR TIMER_TOAST = 9001;
constexpr UINT_PTR TIMER_BLUR_HIDE = 9002;
constexpr UINT_PTR TIMER_HOTKEY_SINGLE_COMMIT = 9004;
constexpr UINT_PTR TIMER_TOOLTIP = 9005;
constexpr UINT_PTR TIMER_GROUP_SCROLL = 9006;

constexpr UINT ID_TRAY_OPEN = 1001;
constexpr UINT ID_TRAY_TOOLS = 1002;
constexpr UINT ID_TRAY_RELOAD = 1003;
constexpr UINT ID_TRAY_EXIT = 1004;
constexpr UINT ID_TRAY_DATA = 1005;

// ============================================================================
// Parsed Hotkey Specification (Combo, Single-Tap OR Double-Tap Modifier)
// ============================================================================
struct ParsedHotkey {
  bool valid = false;
  bool isSingleTap = false;
  bool isDoubleTap = false;
  int tapMod = 0; // 1=Ctrl, 2=Alt, 3=Shift
  bool reqCtrl = false;
  bool reqAlt = false;
  bool reqShift = false;
  bool reqWin = false;
  UINT mainVk = 0;
};

int modKindFromVk(UINT vk) {
  if (vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL) return 1;
  if (vk == VK_MENU || vk == VK_LMENU || vk == VK_RMENU) return 2;
  if (vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT) return 3;
  if (vk == VK_LWIN || vk == VK_RWIN) return 4;
  return 0;
}

std::string modNameFromKind(int k) {
  if (k == 1) return "Ctrl";
  if (k == 2) return "Alt";
  if (k == 3) return "Shift";
  if (k == 4) return "Win";
  return "";
}

UINT parseKeyTokenToVk(const std::string &tok) {
  std::string t = toLower(trim(tok));
  if (t.empty()) return 0;
  if (t == "space") return VK_SPACE;
  if (t == "tab") return VK_TAB;
  if (t == "enter" || t == "return") return VK_RETURN;
  if (t == "esc" || t == "escape") return VK_ESCAPE;
  if (t == "backspace" || t == "bs") return VK_BACK;
  if (t == "delete" || t == "del") return VK_DELETE;
  if (t == "insert" || t == "ins") return VK_INSERT;
  if (t == "home") return VK_HOME;
  if (t == "end") return VK_END;
  if (t == "pageup" || t == "pgup") return VK_PRIOR;
  if (t == "pagedown" || t == "pgdn") return VK_NEXT;
  if (t == "up") return VK_UP;
  if (t == "down") return VK_DOWN;
  if (t == "left") return VK_LEFT;
  if (t == "right") return VK_RIGHT;
  if (t == "`" || t == "~" || t == "grave") return VK_OEM_3;
  if (t == "-" || t == "minus") return VK_OEM_MINUS;
  if (t == "=" || t == "equal") return VK_OEM_PLUS;
  if (t == "[") return VK_OEM_4;
  if (t == "]") return VK_OEM_6;
  if (t == "\\") return VK_OEM_5;
  if (t == ";") return VK_OEM_1;
  if (t == "'") return VK_OEM_7;
  if (t == ",") return VK_OEM_COMMA;
  if (t == ".") return VK_OEM_PERIOD;
  if (t == "/") return VK_OEM_2;
  if (t.size() == 1) {
    char c = t[0];
    if (c >= 'a' && c <= 'z') return (UINT)('A' + (c - 'a'));
    if (c >= '0' && c <= '9') return (UINT)c;
  }
  if (t.size() >= 2 && t[0] == 'f') {
    int fn = std::atoi(t.c_str() + 1);
    if (fn >= 1 && fn <= 12) return (UINT)(VK_F1 + fn - 1);
  }
  return 0;
}

std::string vkToKeyName(UINT vk) {
  if (vk == VK_SPACE) return "Space";
  if (vk == VK_TAB) return "Tab";
  if (vk == VK_RETURN) return "Enter";
  if (vk == VK_BACK) return "Backspace";
  if (vk == VK_DELETE) return "Delete";
  if (vk == VK_INSERT) return "Insert";
  if (vk == VK_HOME) return "Home";
  if (vk == VK_END) return "End";
  if (vk == VK_PRIOR) return "PageUp";
  if (vk == VK_NEXT) return "PageDown";
  if (vk == VK_UP) return "Up";
  if (vk == VK_DOWN) return "Down";
  if (vk == VK_LEFT) return "Left";
  if (vk == VK_RIGHT) return "Right";
  if (vk == VK_OEM_3) return "`";
  if (vk == VK_OEM_MINUS) return "-";
  if (vk == VK_OEM_PLUS) return "=";
  if (vk == VK_OEM_4) return "[";
  if (vk == VK_OEM_6) return "]";
  if (vk == VK_OEM_5) return "\\";
  if (vk == VK_OEM_1) return ";";
  if (vk == VK_OEM_7) return "'";
  if (vk == VK_OEM_COMMA) return ",";
  if (vk == VK_OEM_PERIOD) return ".";
  if (vk == VK_OEM_2) return "/";
  if (vk >= 'A' && vk <= 'Z') return std::string(1, (char)vk);
  if (vk >= '0' && vk <= '9') return std::string(1, (char)vk);
  if (vk >= VK_F1 && vk <= VK_F12) return "F" + std::to_string(vk - VK_F1 + 1);
  return "";
}

ParsedHotkey parseHotkeyString(const std::string &spec) {
  ParsedHotkey ph;
  std::string s = toLower(trim(spec));
  if (s.empty()) return ph;
  if (s == "ctrl" || s == "control") { ph.valid = true; ph.isSingleTap = true; ph.tapMod = 1; return ph; }
  if (s == "alt") { ph.valid = true; ph.isSingleTap = true; ph.tapMod = 2; return ph; }
  if (s == "shift") { ph.valid = true; ph.isSingleTap = true; ph.tapMod = 3; return ph; }
  if (s == "ctrl+ctrl") { ph.valid = true; ph.isDoubleTap = true; ph.tapMod = 1; return ph; }
  if (s == "alt+alt") { ph.valid = true; ph.isDoubleTap = true; ph.tapMod = 2; return ph; }
  if (s == "shift+shift") { ph.valid = true; ph.isDoubleTap = true; ph.tapMod = 3; return ph; }

  size_t pos = 0;
  while (pos < spec.size()) {
    size_t plus = spec.find('+', pos);
    std::string part = (plus == std::string::npos) ? spec.substr(pos) : spec.substr(pos, plus - pos);
    std::string pl = toLower(trim(part));
    if (pl == "ctrl" || pl == "control") ph.reqCtrl = true;
    else if (pl == "alt") ph.reqAlt = true;
    else if (pl == "shift") ph.reqShift = true;
    else if (pl == "win" || pl == "super") ph.reqWin = true;
    else {
      UINT vk = parseKeyTokenToVk(pl);
      if (vk) ph.mainVk = vk;
    }
    if (plus == std::string::npos) break;
    pos = plus + 1;
  }
  ph.valid = (ph.mainVk != 0);
  return ph;
}

uint64_t packParsedHotkey(const ParsedHotkey &ph) {
  uint64_t v = (uint64_t)(ph.mainVk & 0xFFFFu);
  if (ph.valid) v |= (1ULL << 16);
  if (ph.isSingleTap) v |= (1ULL << 17);
  if (ph.isDoubleTap) v |= (1ULL << 18);
  v |= (uint64_t)(ph.tapMod & 7) << 19;
  if (ph.reqCtrl) v |= (1ULL << 22);
  if (ph.reqAlt) v |= (1ULL << 23);
  if (ph.reqShift) v |= (1ULL << 24);
  if (ph.reqWin) v |= (1ULL << 25);
  return v;
}

ParsedHotkey unpackParsedHotkey(uint64_t v) {
  ParsedHotkey ph;
  ph.mainVk = (UINT)(v & 0xFFFFu);
  ph.valid = (v & (1ULL << 16)) != 0;
  ph.isSingleTap = (v & (1ULL << 17)) != 0;
  ph.isDoubleTap = (v & (1ULL << 18)) != 0;
  ph.tapMod = (int)((v >> 19) & 7);
  ph.reqCtrl = (v & (1ULL << 22)) != 0;
  ph.reqAlt = (v & (1ULL << 23)) != 0;
  ph.reqShift = (v & (1ULL << 24)) != 0;
  ph.reqWin = (v & (1ULL << 25)) != 0;
  return ph;
}

int mouseTriggerKindFromStr(const std::string &s) {
  if (s == "MButton") return 1;
  if (s == "XButton1") return 2;
  if (s == "XButton2") return 3;
  return 0;
}

// ============================================================================
// Global App State
// ============================================================================
struct AppState {
  HINSTANCE hInst = nullptr;
  HWND hwnd = nullptr;
  NOTIFYICONDATAW nid{};
  UINT wmTaskbarCreated = 0;
  bool trayAdded = false;

  Config config;
  ParsedHotkey parsedHotkey;
  ui::PanelUI ui;

  // Dedicated hook thread & lock-free config snapshot
  HANDLE hookThread = nullptr;
  DWORD hookTid = 0;
  HANDLE hookReadyEvent = nullptr;
  std::atomic<uint64_t> packedHotkey{0};
  std::atomic<bool> hookIgnoreFullscreen{true};
  std::atomic<int> hookMouseTrigger{0};
  std::atomic<bool> hookMouseLongPress{true};

  // Hook-thread-only state (only accessed on hookThread)
  HHOOK kbHook = nullptr;
  HHOOK mouseHook = nullptr;
  UINT_PTR mouseLongTimerId = 0;

  // Single/double-tap modifier tracking in WH_KEYBOARD_LL
  int dtDownMod = 0;
  bool dtOtherKeyPressed = false;
  ULONGLONG dtDownTick = 0;
  int dtLastTapMod = 0;
  ULONGLONG dtLastTapTick = 0;

  // Combo hotkey repeat suppression
  UINT comboHeldVk = 0;

  // Hotkey recording modifier tracking (UI thread only)
  int recModDown = 0;
  bool recModDirty = false;

  // Mouse trigger tracking (strict DOWN/UP pairing in WH_MOUSE_LL, hook thread only)
  bool mouseBtnDown = false;
  bool mouseLongConsumed = false;
  bool mouseForwardedDown = false;
  bool mouseSwallowUp = false;
  int mouseActiveTrigger = 0;
  POINT mouseDownPt{};
  bool trackingMouseLeave = false;
  // One page change per wheel burst, including precision touchpad inertia.
  struct TabWheel {
    ULONGLONG last = 0;
    int delta = 0;
    bool consumed = false;
    bool feed(int amount, ULONGLONG now) {
      if (now - last > 220) { delta = 0; consumed = false; }
      last = now;
      if (consumed) return false;
      delta += amount;
      if (std::abs(delta) < WHEEL_DELTA) return false;
      consumed = true;
      return true;
    }
  } tabWheel;
};

AppState *gApp = nullptr;

void updateParsedHotkey() {
  if (!gApp) return;
  gApp->parsedHotkey = parseHotkeyString(gApp->config.hotkey);
  gApp->packedHotkey.store(packParsedHotkey(gApp->parsedHotkey));
  gApp->hookIgnoreFullscreen.store(gApp->config.ignoreFullscreen);
  gApp->hookMouseTrigger.store(mouseTriggerKindFromStr(gApp->config.mouseTrigger));
  gApp->hookMouseLongPress.store(gApp->config.mouseLongPress);
  if (gApp->hookTid != 0) {
    PostThreadMessageW(gApp->hookTid, WM_APP_HOOK_SYNC, 0, 0);
  }
}

void savePanelGeometry() {
  if (!gApp || !gApp->hwnd) return;
  RECT rc{};
  if (!GetWindowRect(gApp->hwnd, &rc)) return;
  float scale = gApp->ui.getDpi() / 96.f;
  int wDip = std::max(280, (int)std::round((rc.right - rc.left) / scale));
  int hDip = std::max(260, (int)std::round((rc.bottom - rc.top) / scale));
  bool changed = (!gApp->config.hasPos || gApp->config.panelWidth != wDip ||
                  gApp->config.panelHeight != hDip ||
                  gApp->config.panelX != rc.left || gApp->config.panelY != rc.top);
  gApp->config.hasPos = true;
  gApp->config.panelWidth = wDip;
  gApp->config.panelHeight = hDip;
  gApp->config.panelX = rc.left;
  gApp->config.panelY = rc.top;
  if (changed) gApp->config.save(gApp->ui.configPath);
}

void hidePanel() {
  if (!gApp || !gApp->hwnd) return;
  gApp->ui.cancelPointer();
  KillTimer(gApp->hwnd, TIMER_BLUR_HIDE);
  KillTimer(gApp->hwnd, TIMER_TOOLTIP);
  gApp->ui.hoverTip.clear();
  gApp->ui.showHoverTip = false;
  if (IsWindowVisible(gApp->hwnd)) {
    savePanelGeometry();
    gApp->ui.clearEdits();
    ShowWindow(gApp->hwnd, SW_HIDE);
  }
  if (gApp->ui.recordingHotkey) {
    KillTimer(gApp->hwnd, TIMER_HOTKEY_SINGLE_COMMIT);
    gApp->ui.recordingHotkey = false;
    gApp->ui.recPendingMod.clear();
  }
  // Release D2D render target + cached D2D bitmaps + trim working set (~2-3 MB)
  gApp->ui.releaseRenderResources();
  sys::trimWorkingSet();
}

void forceForeground(HWND hwnd) {
  HWND fg = GetForegroundWindow();
  DWORD curTid = GetCurrentThreadId();
  DWORD fgTid = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
  bool attached = (fgTid != 0 && fgTid != curTid && AttachThreadInput(fgTid, curTid, TRUE));
  BringWindowToTop(hwnd);
  SetForegroundWindow(hwnd);
  SetActiveWindow(hwnd);
  if (attached) AttachThreadInput(fgTid, curTid, FALSE);
}

float getMonitorDpi(HMONITOR hm, HWND fallbackHwnd) {
  using GetDpiForMonitorFn = HRESULT(WINAPI *)(HMONITOR, int, UINT *, UINT *);
  static GetDpiForMonitorFn fn = nullptr;
  static bool tried = false;
  if (!tried) {
    tried = true;
    HMODULE mod = LoadLibraryW(L"shcore.dll");
    if (mod) fn = (GetDpiForMonitorFn)GetProcAddress(mod, "GetDpiForMonitor");
  }
  if (fn && hm) {
    UINT dx = 96, dy = 96;
    if (SUCCEEDED(fn(hm, 0 /*MDT_EFFECTIVE_DPI*/, &dx, &dy)) && dx > 0) return (float)dx;
  }
  return fallbackHwnd ? (float)GetDpiForWindow(fallbackHwnd) : 96.f;
}

void showPanel(bool fromTrigger) {
  if (!gApp || !gApp->hwnd || gApp->ui.blurPaused) return;
  KillTimer(gApp->hwnd, TIMER_BLUR_HIDE);

  if (IsWindowVisible(gApp->hwnd)) {
    hidePanel();
    return;
  }

  HWND fg = GetForegroundWindow();
  if (fromTrigger && gApp->config.ignoreFullscreen && sys::isFullscreenWindow(fg)) {
    return;
  }

  // Record previous foreground window (skip our own window and taskbar/tray)
  HWND prev = fg;
  if (prev == gApp->hwnd) prev = nullptr;
  if (prev) {
    wchar_t cls[128]{};
    GetClassNameW(prev, cls, 128);
    if (wcscmp(cls, L"Shell_TrayWnd") == 0 || wcscmp(cls, L"Shell_SecondaryTrayWnd") == 0 ||
        wcscmp(cls, L"NotifyIconOverflowWindow") == 0 ||
        wcscmp(cls, L"TopLevelWindowForOverflowXamlIsland") == 0) {
      prev = nullptr;
    }
  }
  gApp->ui.prevHwnd = prev;
  gApp->tabWheel = {};
  gApp->ui.quick = gApp->config.defaultQuick;
  if (gApp->config.defaultQuick) {
    gApp->ui.context = {};
    gApp->ui.contextCaptured = false;
  } else {
    gApp->ui.context = sys::captureForegroundContext(prev);
    gApp->ui.contextCaptured = true;
  }
  gApp->ui.setView(ui::ViewKind::Home);

  // Determine target position & DPI-scaled size (use destination monitor DPI for "last")
  POINT cursorPt{};
  GetCursorPos(&cursorPt);
  bool useLast = (gApp->config.popupPosition == "last" && gApp->config.hasPos &&
                  gApp->config.panelX >= -30000 && gApp->config.panelY >= -30000);
  POINT refPt = useLast ? POINT{gApp->config.panelX, gApp->config.panelY} : cursorPt;
  HMONITOR hm = MonitorFromPoint(refPt, MONITOR_DEFAULTTONEAREST);
  MONITORINFO mi{sizeof(mi)};
  GetMonitorInfoW(hm, &mi);

  float scale = getMonitorDpi(hm, gApp->hwnd) / 96.f;
  int wPx = std::max(280, (int)std::round(gApp->config.panelWidth * scale));
  int hPx = std::max(260, (int)std::round(gApp->config.panelHeight * scale));

  int x = 0, y = 0;
  if (gApp->config.popupPosition == "center") {
    x = mi.rcWork.left + (mi.rcWork.right - mi.rcWork.left - wPx) / 2;
    y = mi.rcWork.top + (mi.rcWork.bottom - mi.rcWork.top - hPx) / 2;
  } else if (useLast) {
    POINT p = sys::clampToMonitorWorkArea(gApp->config.panelX, gApp->config.panelY, wPx, hPx);
    x = p.x;
    y = p.y;
  } else {
    POINT p = sys::clampToMonitorWorkArea(cursorPt.x + 12, cursorPt.y + 12, wPx, hPx);
    x = p.x;
    y = p.y;
  }

  gApp->ui.applyDwmTheme();
  SetWindowPos(gApp->hwnd, HWND_TOPMOST, x, y, wPx, hPx, SWP_SHOWWINDOW);
  forceForeground(gApp->hwnd);
  InvalidateRect(gApp->hwnd, nullptr, FALSE);
  UpdateWindow(gApp->hwnd);
}

// ============================================================================
// Low-Level Keyboard & Mouse Hooks (Dedicated Hook Thread)
// ============================================================================
bool shouldIgnoreFullscreenHook() {
  if (!gApp || !gApp->hookIgnoreFullscreen.load()) return false;
  HWND fg = GetForegroundWindow();
  if (!fg || fg == gApp->hwnd) return false;
  return sys::isFullscreenWindow(fg);
}

bool otherModifierHeld(int targetMod) {
  if (targetMod != 1 && (GetAsyncKeyState(VK_CONTROL) & 0x8000)) return true;
  if (targetMod != 2 && (GetAsyncKeyState(VK_MENU) & 0x8000)) return true;
  if (targetMod != 3 && (GetAsyncKeyState(VK_SHIFT) & 0x8000)) return true;
  if ((GetAsyncKeyState(VK_LWIN) & 0x8000) || (GetAsyncKeyState(VK_RWIN) & 0x8000)) return true;
  return false;
}

LRESULT CALLBACK lowLevelKeyboardProc(int nCode, WPARAM wp, LPARAM lp) {
  if (nCode == HC_ACTION && gApp && !gApp->ui.recordingHotkey.load() && !gApp->ui.blurPaused.load()) {
    ParsedHotkey ph = unpackParsedHotkey(gApp->packedHotkey.load());
    if (ph.valid) {
      auto *kb = (KBDLLHOOKSTRUCT *)lp;
      if (!(kb->flags & LLKHF_INJECTED)) {
        bool isDown = (wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN);
        bool isUp = (wp == WM_KEYUP || wp == WM_SYSKEYUP);
        UINT vk = kb->vkCode;
        int mk = modKindFromVk(vk);

        if (ph.isSingleTap) {
          int targetMod = ph.tapMod;
          if (isDown) {
            if (mk == targetMod) {
              if (gApp->dtDownMod != targetMod) {
                gApp->dtDownMod = targetMod;
                gApp->dtOtherKeyPressed = otherModifierHeld(targetMod);
                gApp->dtDownTick = GetTickCount64();
              }
            } else {
              gApp->dtOtherKeyPressed = true;
            }
          } else if (isUp && mk == targetMod) {
            if (gApp->dtDownMod == targetMod && !gApp->dtOtherKeyPressed &&
                (GetTickCount64() - gApp->dtDownTick) <= 600 && !shouldIgnoreFullscreenHook()) {
              PostMessageW(gApp->hwnd, WM_APP_TRIGGER, 1, 0);
            }
            gApp->dtDownMod = 0;
            gApp->dtOtherKeyPressed = false;
          }
        } else if (ph.isDoubleTap) {
          int targetMod = ph.tapMod;
          if (isDown) {
            if (mk == targetMod) {
              if (gApp->dtDownMod != targetMod) {
                gApp->dtDownMod = targetMod;
                gApp->dtOtherKeyPressed = otherModifierHeld(targetMod);
                if (gApp->dtOtherKeyPressed) gApp->dtLastTapMod = 0;
              }
            } else {
              gApp->dtOtherKeyPressed = true;
              gApp->dtLastTapMod = 0;
            }
          } else if (isUp && mk == targetMod) {
            if (gApp->dtDownMod == targetMod && !gApp->dtOtherKeyPressed) {
              ULONGLONG now = GetTickCount64();
              if (gApp->dtLastTapMod == targetMod && (now - gApp->dtLastTapTick) <= 400) {
                gApp->dtLastTapMod = 0;
                gApp->dtLastTapTick = 0;
                if (!shouldIgnoreFullscreenHook()) {
                  PostMessageW(gApp->hwnd, WM_APP_TRIGGER, 1, 0);
                }
              } else {
                gApp->dtLastTapMod = targetMod;
                gApp->dtLastTapTick = now;
              }
            }
            gApp->dtDownMod = 0;
            gApp->dtOtherKeyPressed = false;
          }
        } else if (isUp && gApp->comboHeldVk != 0 && vk == gApp->comboHeldVk) {
          gApp->comboHeldVk = 0;
        } else if (isDown && vk == ph.mainVk) {
          if (gApp->comboHeldVk == vk) {
            return 1; // Suppress auto-repeat while combo key is held
          }
          bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
          bool alt = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
          bool shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
          bool win = ((GetAsyncKeyState(VK_LWIN) & 0x8000) != 0) ||
                     ((GetAsyncKeyState(VK_RWIN) & 0x8000) != 0);
          if (ctrl == ph.reqCtrl && alt == ph.reqAlt && shift == ph.reqShift && win == ph.reqWin) {
            if (shouldIgnoreFullscreenHook()) {
              return CallNextHookEx(nullptr, nCode, wp, lp);
            }
            gApp->comboHeldVk = vk;
            PostMessageW(gApp->hwnd, WM_APP_TRIGGER, 1, 0);
            return 1; // Swallow matched combo
          }
        }
      }
    }
  }
  return CallNextHookEx(nullptr, nCode, wp, lp);
}

void injectMouseTrigger(int triggerKind, bool sendDown, bool sendUp) {
  INPUT in[2]{};
  UINT n = 0;
  DWORD downFlag = 0, upFlag = 0, xData = 0;
  if (triggerKind == 1) {
    downFlag = MOUSEEVENTF_MIDDLEDOWN;
    upFlag = MOUSEEVENTF_MIDDLEUP;
  } else if (triggerKind == 2) {
    downFlag = MOUSEEVENTF_XDOWN;
    upFlag = MOUSEEVENTF_XUP;
    xData = XBUTTON1;
  } else if (triggerKind == 3) {
    downFlag = MOUSEEVENTF_XDOWN;
    upFlag = MOUSEEVENTF_XUP;
    xData = XBUTTON2;
  } else {
    return;
  }
  if (sendDown) {
    in[n].type = INPUT_MOUSE;
    in[n].mi.dwFlags = downFlag;
    in[n].mi.mouseData = xData;
    ++n;
  }
  if (sendUp) {
    in[n].type = INPUT_MOUSE;
    in[n].mi.dwFlags = upFlag;
    in[n].mi.mouseData = xData;
    ++n;
  }
  if (n > 0) SendInput(n, in, sizeof(INPUT));
}

bool matchMouseEvent(int mt, WPARAM wp, const MSLLHOOKSTRUCT *ms,
                     bool &isDown, bool &isUp) {
  isDown = false;
  isUp = false;
  if (mt == 1) {
    isDown = (wp == WM_MBUTTONDOWN);
    isUp = (wp == WM_MBUTTONUP);
  } else if (mt == 2) {
    WORD xb = HIWORD(ms->mouseData);
    isDown = (wp == WM_XBUTTONDOWN && xb == XBUTTON1);
    isUp = (wp == WM_XBUTTONUP && xb == XBUTTON1);
  } else if (mt == 3) {
    WORD xb = HIWORD(ms->mouseData);
    isDown = (wp == WM_XBUTTONDOWN && xb == XBUTTON2);
    isUp = (wp == WM_XBUTTONUP && xb == XBUTTON2);
  }
  return isDown || isUp;
}

void cancelMouseLongTimer() {
  if (gApp && gApp->mouseLongTimerId != 0) {
    KillTimer(nullptr, gApp->mouseLongTimerId);
    gApp->mouseLongTimerId = 0;
  }
}

LRESULT CALLBACK lowLevelMouseProc(int nCode, WPARAM wp, LPARAM lp);

void syncMouseHookOnHookThread() {
  if (!gApp) return;
  ParsedHotkey ph = unpackParsedHotkey(gApp->packedHotkey.load());
  int mt = gApp->hookMouseTrigger.load();
  bool need = (mt != 0) || (ph.valid && (ph.isSingleTap || ph.isDoubleTap));
  if (need && !gApp->mouseHook) {
    gApp->mouseHook = SetWindowsHookExW(WH_MOUSE_LL, lowLevelMouseProc, gApp->hInst, 0);
  } else if (!need && gApp->mouseHook && !gApp->mouseBtnDown && !gApp->mouseSwallowUp) {
    cancelMouseLongTimer();
    UnhookWindowsHookEx(gApp->mouseHook);
    gApp->mouseHook = nullptr;
  }
}

LRESULT CALLBACK lowLevelMouseProc(int nCode, WPARAM wp, LPARAM lp) {
  if (nCode == HC_ACTION && gApp) {
    auto *ms = (MSLLHOOKSTRUCT *)lp;
    if (!(ms->flags & LLMHF_INJECTED)) {
      if (!gApp->ui.recordingHotkey.load() && !gApp->ui.blurPaused.load() && gApp->dtDownMod != 0 &&
          (wp == WM_LBUTTONDOWN || wp == WM_RBUTTONDOWN || wp == WM_MBUTTONDOWN ||
           wp == WM_XBUTTONDOWN || wp == WM_MOUSEWHEEL || wp == WM_MOUSEHWHEEL)) {
        gApp->dtOtherKeyPressed = true;
        gApp->dtLastTapMod = 0;
      }

      // 1. Always finish any in-flight tracked button press so DOWN/UP stay strictly paired
      if (gApp->mouseBtnDown || gApp->mouseSwallowUp) {
        int activeMt = gApp->mouseActiveTrigger ? gApp->mouseActiveTrigger : gApp->hookMouseTrigger.load();

        // If user starts dragging before long-press fires, forward DOWN immediately for native drag
        if (gApp->mouseBtnDown && !gApp->mouseLongConsumed && !gApp->mouseForwardedDown &&
            wp == WM_MOUSEMOVE) {
          int dx = ms->pt.x - gApp->mouseDownPt.x;
          int dy = ms->pt.y - gApp->mouseDownPt.y;
          if (dx * dx + dy * dy > 144) { // > 12px drag threshold
            cancelMouseLongTimer();
            gApp->mouseForwardedDown = true;
            injectMouseTrigger(activeMt, true, false);
          }
        }

        bool isDown = false, isUp = false;
        if (matchMouseEvent(activeMt, wp, ms, isDown, isUp) && isUp) {
          if (gApp->mouseSwallowUp) {
            gApp->mouseSwallowUp = false;
            gApp->mouseActiveTrigger = 0;
            syncMouseHookOnHookThread();
            return 1; // Paired swallow with short-press DOWN
          }
          if (gApp->mouseBtnDown) {
            bool consumed = gApp->mouseLongConsumed;
            bool forwarded = gApp->mouseForwardedDown;
            int trig = activeMt;
            gApp->mouseBtnDown = false;
            gApp->mouseLongConsumed = false;
            gApp->mouseForwardedDown = false;
            gApp->mouseActiveTrigger = 0;
            cancelMouseLongTimer();
            syncMouseHookOnHookThread();

            if (forwarded) {
              // DOWN was already forwarded for dragging -> let physical UP pass through
              return CallNextHookEx(nullptr, nCode, wp, lp);
            }
            if (consumed) {
              // Long-press triggered SnapKit & DOWN was swallowed -> swallow UP cleanly
              return 1;
            }
            // Short click (<250ms) in long-press mode -> replay paired DOWN + UP
            injectMouseTrigger(trig, true, true);
            return 1;
          }
        }
      }

      // 2. Start new mouse trigger only when not recording hotkey / not in modal blurPaused / not fullscreen
      int mt = gApp->hookMouseTrigger.load();
      if (!gApp->ui.recordingHotkey.load() && !gApp->ui.blurPaused.load() && mt != 0) {
        bool matchDown = false, matchUp = false;
        matchMouseEvent(mt, wp, ms, matchDown, matchUp);
        if (matchDown && !shouldIgnoreFullscreenHook()) {
          if (gApp->hookMouseLongPress.load()) {
            gApp->mouseBtnDown = true;
            gApp->mouseLongConsumed = false;
            gApp->mouseForwardedDown = false;
            gApp->mouseSwallowUp = false;
            gApp->mouseActiveTrigger = mt;
            gApp->mouseDownPt = ms->pt;
            cancelMouseLongTimer();
            gApp->mouseLongTimerId = SetTimer(nullptr, 0, 250, nullptr);
            return 1; // Swallow DOWN; either long-press consumes both or short-click replays pair
          } else {
            gApp->mouseSwallowUp = true;
            gApp->mouseActiveTrigger = mt;
            PostMessageW(gApp->hwnd, WM_APP_TRIGGER, 1, 0);
            return 1; // Swallow DOWN; matching UP will also be swallowed
          }
        }
      }
    }
  }
  return CallNextHookEx(nullptr, nCode, wp, lp);
}

DWORD WINAPI hookThreadProc(LPVOID) {
  MSG msg{};
  PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
  if (gApp) {
    gApp->kbHook = SetWindowsHookExW(WH_KEYBOARD_LL, lowLevelKeyboardProc, gApp->hInst, 0);
    syncMouseHookOnHookThread();
    if (gApp->hookReadyEvent) SetEvent(gApp->hookReadyEvent);
  }
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
    if (!gApp) break;
    if (msg.message == WM_APP_HOOK_SYNC) {
      gApp->dtDownMod = 0;
      gApp->dtOtherKeyPressed = false;
      gApp->dtDownTick = 0;
      gApp->dtLastTapMod = 0;
      gApp->dtLastTapTick = 0;
      gApp->comboHeldVk = 0;
      syncMouseHookOnHookThread();
      continue;
    }
    if (msg.message == WM_TIMER && gApp->mouseLongTimerId != 0 && msg.wParam == gApp->mouseLongTimerId) {
      cancelMouseLongTimer();
      if (gApp->mouseBtnDown && !gApp->mouseForwardedDown) {
        gApp->mouseLongConsumed = true;
        PostMessageW(gApp->hwnd, WM_APP_TRIGGER, 1, 0);
      }
      continue;
    }
    DispatchMessageW(&msg);
  }
  cancelMouseLongTimer();
  if (gApp) {
    if (gApp->kbHook) { UnhookWindowsHookEx(gApp->kbHook); gApp->kbHook = nullptr; }
    if (gApp->mouseHook) { UnhookWindowsHookEx(gApp->mouseHook); gApp->mouseHook = nullptr; }
  }
  return 0;
}

// ============================================================================
// Tray Icon Management
// ============================================================================
void addTrayIcon() {
  if (!gApp || !gApp->hwnd) return;
  if (gApp->nid.hIcon) {
    DestroyIcon(gApp->nid.hIcon);
    gApp->nid.hIcon = nullptr;
  }
  ZeroMemory(&gApp->nid, sizeof(gApp->nid));
  gApp->nid.cbSize = sizeof(NOTIFYICONDATAW);
  gApp->nid.hWnd = gApp->hwnd;
  gApp->nid.uID = 1;
  gApp->nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
  gApp->nid.uCallbackMessage = WM_APP_TRAY;
  gApp->nid.hIcon = (HICON)LoadImageW(gApp->hInst, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                      GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON),
                                      LR_DEFAULTCOLOR);
  if (!gApp->nid.hIcon) gApp->nid.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
  wcscpy_s(gApp->nid.szTip, L"SnapKit");
  Shell_NotifyIconW(NIM_ADD, &gApp->nid);
  gApp->trayAdded = true;
}

void removeTrayIcon() {
  if (!gApp || !gApp->trayAdded) return;
  Shell_NotifyIconW(NIM_DELETE, &gApp->nid);
  if (gApp->nid.hIcon) {
    DestroyIcon(gApp->nid.hIcon);
    gApp->nid.hIcon = nullptr;
  }
  gApp->trayAdded = false;
}

void showTrayMenu() {
  if (!gApp || !gApp->hwnd) return;
  HMENU m = CreatePopupMenu();
  AppendMenuW(m, MF_STRING, ID_TRAY_OPEN, L"打开 SnapKit");
  AppendMenuW(m, MF_STRING, ID_TRAY_DATA, L"打开数据目录");
  AppendMenuW(m, MF_STRING, ID_TRAY_TOOLS, L"打开插件目录");
  AppendMenuW(m, MF_STRING, ID_TRAY_RELOAD, L"刷新插件与快捷方式");
  AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(m, MF_STRING, ID_TRAY_EXIT, L"退出");

  POINT pt{};
  GetCursorPos(&pt);
  gApp->ui.blurPaused = true;
  SetForegroundWindow(gApp->hwnd);
  UINT cmd = TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_LEFTALIGN | TPM_BOTTOMALIGN,
                              pt.x, pt.y, gApp->hwnd, nullptr);
  PostMessageW(gApp->hwnd, WM_NULL, 0, 0);
  gApp->ui.blurPaused = false;
  DestroyMenu(m);

  if (cmd == ID_TRAY_OPEN) {
    showPanel(false);
  } else if (cmd == ID_TRAY_DATA) {
    gApp->ui.openDirectory(gApp->ui.baseDir + L"\\data");
  } else if (cmd == ID_TRAY_TOOLS) {
    gApp->ui.openDirectory(gApp->ui.pluginsDir);
  } else if (cmd == ID_TRAY_RELOAD) {
    gApp->ui.refreshPlugins();
    gApp->ui.icons.clear();
    gApp->ui.links.load(gApp->ui.baseDir);
  } else if (cmd == ID_TRAY_EXIT) {
    PostQuitMessage(0);
  }
}

// ============================================================================
// Main Window Procedure
// ============================================================================
LRESULT CALLBACK mainWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  if (gApp && msg == gApp->wmTaskbarCreated && gApp->wmTaskbarCreated != 0) {
    addTrayIcon();
    return 0;
  }

  switch (msg) {
    case WM_APP_TRIGGER:
      showPanel(wp != 0);
      return 0;

    case ui::WM_SK_PLUGIN_DONE: {
      auto *payload = (ui::PanelUI::PluginDonePayload *)lp;
      if (gApp && payload) gApp->ui.handlePluginResult(std::move(payload->res), payload->prevHwnd);
      delete payload;
      return 0;
    }

    case ui::WM_SK_PICK_COLOR: {
      if (gApp && lp) {
        *(sys::PickedColor *)lp = gApp->ui.runPickColorOnUi();
      }
      return 0;
    }

    case ui::WM_SK_HIDE_PANEL:
      if (wp && IsWindow((HWND)wp)) SetForegroundWindow((HWND)wp);
      hidePanel();
      return 0;

    case WM_APP_TRAY: {
      UINT ev = LOWORD(lp);
      if (ev == WM_LBUTTONUP || ev == WM_LBUTTONDBLCLK) {
        showPanel(false);
      } else if (ev == WM_RBUTTONUP || ev == WM_CONTEXTMENU) {
        showTrayMenu();
      }
      return 0;
    }

    case WM_TIMER: {
      if (!gApp) return 0;
      if (wp == TIMER_GROUP_SCROLL && gApp) {
        auto &panel=gApp->ui;
        if (!panel.shortcutsOpen() || panel.groupId(panel.pressedId)<0 || GetCapture()!=hwnd) {
          KillTimer(hwnd,TIMER_GROUP_SCROLL);
          return 0;
        }
        float limit=std::max(0.f,panel.contentHeight-panel.lastBodyBottom+38.f);
        float dy=panel.groupY<60 ? -10.f : panel.groupY>panel.lastBodyBottom-22 ? 10.f : 0.f;
        float next=std::clamp(panel.scrollY+dy,0.f,limit);
        if (panel.scrollY!=next) { panel.scrollY=next; InvalidateRect(hwnd,nullptr,FALSE); }
        return 0;
      }
      if (wp == TIMER_TOAST) {
        KillTimer(hwnd, TIMER_TOAST);
        if (GetTickCount64() >= gApp->ui.toastUntil) {
          gApp->ui.toastMsg.clear();
          InvalidateRect(hwnd, nullptr, FALSE);
        }
      } else if (wp == TIMER_BLUR_HIDE) {
        KillTimer(hwnd, TIMER_BLUR_HIDE);
        HWND fg = GetForegroundWindow();
        if (fg != hwnd && !IsChild(hwnd, fg) && !gApp->ui.pinned && !gApp->ui.blurPaused &&
            gApp->config.hideOnBlur) {
          hidePanel();
        }
      } else if (wp == TIMER_HOTKEY_SINGLE_COMMIT) {
        KillTimer(hwnd, TIMER_HOTKEY_SINGLE_COMMIT);
        if (gApp->ui.recordingHotkey && !gApp->ui.recPendingMod.empty() && gApp->recModDown == 0) {
          std::string combo = gApp->ui.recPendingMod;
          gApp->config.hotkey = combo;
          gApp->ui.recordingHotkey = false;
          gApp->ui.recPendingMod.clear();
          updateParsedHotkey();
          gApp->ui.saveAndNotify("快捷键已更新为 单按 " + combo);
        }
      } else if (wp == TIMER_TOOLTIP) {
        KillTimer(hwnd, TIMER_TOOLTIP);
        if (!gApp->ui.hoverTip.empty()) {
          gApp->ui.showHoverTip = true;
          InvalidateRect(hwnd, nullptr, FALSE);
        }
      }
      return 0;
    }

    case WM_ACTIVATE: {
      if (!gApp) break;
      if (LOWORD(wp) == WA_INACTIVE) {
        if (gApp->ui.pointerBusy()) gApp->ui.cancelPointer();
        if (!gApp->ui.pinned && !gApp->ui.blurPaused && gApp->config.hideOnBlur &&
            IsWindowVisible(hwnd)) {
          SetTimer(hwnd, TIMER_BLUR_HIDE, 80, nullptr);
        }
      } else {
        KillTimer(hwnd, TIMER_BLUR_HIDE);
      }
      return 0;
    }

    case WM_GETMINMAXINFO: {
      if (!gApp) break;
      auto *mmi = (MINMAXINFO *)lp;
      float scale = gApp->ui.getDpi() / 96.f;
      mmi->ptMinTrackSize.x = (LONG)std::round(280.f * scale);
      mmi->ptMinTrackSize.y = (LONG)std::round(260.f * scale);
      return 0;
    }

    case WM_NCHITTEST: {
      if (!gApp) break;
      POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
      RECT wr{};
      GetWindowRect(hwnd, &wr);
      float scale = gApp->ui.getDpi() / 96.f;
      int border = std::max(5, (int)std::round(6.f * scale));

      bool left = pt.x < wr.left + border;
      bool right = pt.x >= wr.right - border;
      bool top = pt.y < wr.top + border;
      bool bottom = pt.y >= wr.bottom - border;

      if (top && left) return HTTOPLEFT;
      if (top && right) return HTTOPRIGHT;
      if (bottom && left) return HTBOTTOMLEFT;
      if (bottom && right) return HTBOTTOMRIGHT;
      if (left) return HTLEFT;
      if (right) return HTRIGHT;
      if (top) return HTTOP;
      if (bottom) return HTBOTTOM;

      POINT cpt = pt;
      ScreenToClient(hwnd, &cpt);
      float dipX = cpt.x / scale;
      float dipY = cpt.y / scale;
      if (dipY < 38.f) {
        const auto *h = gApp->ui.hitTest(dipX, dipY);
        if (!h) return HTCAPTION;
      }
      return HTCLIENT;
    }

    case WM_SIZE: {
      if (gApp && IsWindowVisible(hwnd)) {
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    }

    case WM_EXITSIZEMOVE: {
      savePanelGeometry();
      return 0;
    }

    case WM_MOUSEMOVE: {
      if (!gApp) return 0;
      auto &ui=gApp->ui;
      if (!ui.rightTarget.empty()) {
        float limit=5*ui.getDpi()/96.f;
        if (std::abs(GET_X_LPARAM(lp)-ui.pressPoint.x)>limit ||
            std::abs(GET_Y_LPARAM(lp)-ui.pressPoint.y)>limit) ui.cancelPointer();
        return 0;
      }
      if (ui.pressedId == "body_scrollbar") {
        float scale = ui.getDpi() / 96.f;
        float dipY = GET_Y_LPARAM(lp) / scale;
        float bodyH = ui.lastBodyBottom - 38.f;
        float maxScroll = std::max(0.f, ui.contentHeight - bodyH);
        float trackH = std::max(1.f, bodyH - 8.f);
        float thumbH = std::max(24.f, trackH * (bodyH / std::max(ui.contentHeight, bodyH)));
        float movable = std::max(1.f, trackH - thumbH);
        float next = ui.sbDragStartScroll + ((dipY - ui.sbDragStartY) / movable) * maxScroll;
        next = std::clamp(next, 0.f, maxScroll);
        if (std::fabs(next - ui.scrollY) > 0.1f) {
          ui.scrollY = next;
          InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
      }
      if (ui.linkId(ui.pressedId)>=0 || ui.isPluginHit(ui.pressedId)) {
        float limit=5*ui.getDpi()/96.f;
        if (!ui.linkDragged && (std::abs(GET_X_LPARAM(lp)-ui.pressPoint.x)>limit ||
            std::abs(GET_Y_LPARAM(lp)-ui.pressPoint.y)>limit)) {
          ui.linkDragged=true;
          InvalidateRect(hwnd,nullptr,FALSE);
        }
      }
      if (gApp->ui.groupId(gApp->ui.pressedId)>=0) {
        auto &panel=gApp->ui;
        panel.groupY=GET_Y_LPARAM(lp)*96.f/panel.getDpi();
        if (!panel.draggingGroup && std::fabs(panel.groupY-panel.groupStart)>=4.f) {
          panel.draggingGroup=true;
          SetTimer(hwnd,TIMER_GROUP_SCROLL,32,nullptr);
        }
        InvalidateRect(hwnd,nullptr,FALSE);
        return 0;
      }
      if (!gApp->trackingMouseLeave) {
        TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
        TrackMouseEvent(&tme);
        gApp->trackingMouseLeave = true;
      }
      float scale = gApp->ui.getDpi() / 96.f;
      float dipX = GET_X_LPARAM(lp) / scale;
      float dipY = GET_Y_LPARAM(lp) / scale;
      const auto *h = gApp->ui.hitTest(dipX, dipY);
      bool draggingPlugin = gApp->ui.isPluginHit(gApp->ui.pressedId) && gApp->ui.linkDragged;
      std::string nid = (h && (!h->disabled || (draggingPlugin && gApp->ui.isPluginHit(h->id)))) ? h->id : "";
      bool needPaint = false;
      if (nid != gApp->ui.hoverId) {
        gApp->ui.hoverId = nid;
        needPaint = true;
      }
      if (gApp->ui.pointerBusy()) {
        KillTimer(hwnd, TIMER_TOOLTIP);
        gApp->ui.hoverTip.clear();
        if (gApp->ui.showHoverTip) {
          gApp->ui.showHoverTip = false;
          needPaint = true;
        }
      } else {
        std::string ntip = h ? h->tooltip : "";
        if (h && (!gApp->ui.hoverTip.empty() || !ntip.empty())) {
          int idx = gApp->ui.linkId(nid);
          if (idx >= 0 && idx < (int)gApp->ui.links.items.size()) {
            if (!needPaint && gApp->ui.hoverTip.rfind(ntip + "\n", 0) == 0) {
              ntip = gApp->ui.hoverTip;
            } else {
              ntip += "\n" + toUtf8(gApp->ui.links.resolve(gApp->ui.links.items[idx]));
            }
          }
        }
        if (ntip != gApp->ui.hoverTip) {
          gApp->ui.hoverTip = ntip;
          gApp->ui.hoverTipRc = h ? h->rc : D2D1::RectF();
          if (gApp->ui.showHoverTip) {
            gApp->ui.showHoverTip = false;
            needPaint = true;
          }
          if (!ntip.empty()) SetTimer(hwnd, TIMER_TOOLTIP, 350, nullptr);
          else KillTimer(hwnd, TIMER_TOOLTIP);
        }
      }
      if (needPaint) InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    }

    case WM_MOUSELEAVE: {
      if (!gApp) return 0;
      gApp->trackingMouseLeave = false;
      KillTimer(hwnd, TIMER_TOOLTIP);
      bool needPaint = !gApp->ui.hoverId.empty() || gApp->ui.showHoverTip;
      gApp->ui.hoverId.clear();
      gApp->ui.hoverTip.clear();
      gApp->ui.showHoverTip = false;
      if (needPaint) InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    }

    case WM_SETCURSOR: {
      if (gApp && LOWORD(lp) == HTCLIENT) {
        bool clickable = !gApp->ui.hoverId.empty() && gApp->ui.hoverId.rfind("tip_", 0) != 0;
        SetCursor(LoadCursorW(nullptr, clickable ? IDC_HAND : IDC_ARROW));
        return TRUE;
      }
      break;
    }

    case WM_DROPFILES: {
      HDROP drop=(HDROP)wp;
      std::vector<std::wstring> paths;
      UINT n=DragQueryFileW(drop,0xffffffff,nullptr,0);
      for (UINT i=0;i<n;++i) {
        std::wstring path(DragQueryFileW(drop,i,nullptr,0)+1,0);
        path.resize(DragQueryFileW(drop,i,path.data(),(UINT)path.size()));
        if (!path.empty()) paths.push_back(path);
      }
      DragFinish(drop);
      if (gApp && gApp->ui.shortcutsOpen() && !paths.empty()) gApp->ui.addLinks(paths);
      return 0;
    }
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP: {
      if (!gApp || gApp->ui.view!=ui::ViewKind::Home) break;
      auto &panel=gApp->ui;
      if (panel.blurPaused || !panel.pressedId.empty() || (wp&MK_LBUTTON)) {
        panel.cancelPointer();
        return 0;
      }
      POINT pt{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
      float scale=panel.getDpi()/96.f;
      auto target=panel.secondaryAt(pt.x/scale,pt.y/scale);
      if (msg==WM_RBUTTONDOWN) {
        KillTimer(hwnd,TIMER_TOOLTIP);
        panel.hoverTip.clear();
        panel.showHoverTip=false;
        panel.rightTarget=target;
        panel.pressPoint=pt;
        if (!target.empty()) SetCapture(hwnd);
        return 0;
      }
      bool click=!target.empty() && panel.rightTarget==target && GetCapture()==hwnd &&
                 std::abs(pt.x-panel.pressPoint.x)<=5*scale && std::abs(pt.y-panel.pressPoint.y)<=5*scale;
      panel.cancelPointer();
      if (!click) return 0;
      if (target=="blank") panel.switchTab(!panel.quick);
      else if (target=="hdr_reload") panel.openDirectory(panel.quick?panel.links.dir:panel.pluginsDir);
      else if (target.rfind("title:",0)==0) panel.groupMenu(toWide(target.substr(6)));
      else panel.linkMenu(panel.linkId(target));
      return 0;
    }
    case WM_LBUTTONDOWN: {
      if (!gApp) return 0;
      if (gApp->ui.blurPaused || !gApp->ui.rightTarget.empty() || (wp&MK_RBUTTON)) {
        gApp->ui.cancelPointer();
        return 0;
      }
      gApp->ui.pressPoint={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
      gApp->ui.linkDragged=false;
      KillTimer(hwnd, TIMER_TOOLTIP);
      gApp->ui.hoverTip.clear();
      gApp->ui.showHoverTip = false;
      if (gApp->ui.shortcutsOpen() && !gApp->ui.edits.empty()) SetFocus(gApp->ui.edits[0].hwnd);
      else SetFocus(hwnd);
      float scale = gApp->ui.getDpi() / 96.f;
      float dipX = GET_X_LPARAM(lp) / scale;
      float dipY = GET_Y_LPARAM(lp) / scale;
      const auto *h = gApp->ui.hitTest(dipX, dipY);
      gApp->ui.pressedId = h ? h->id : "";
      if (h && h->disabled) {
        // Still allow click on disabled plugin to show reason toast on release
        SetCapture(hwnd);
        return 0;
      }
      if (!gApp->ui.pressedId.empty()) SetCapture(hwnd);
      if (gApp->ui.pressedId == "body_scrollbar") {
        float bodyH = gApp->ui.lastBodyBottom - 38.f;
        float maxScroll = std::max(0.f, gApp->ui.contentHeight - bodyH);
        float trackTop = 42.f;
        float trackH = std::max(1.f, bodyH - 8.f);
        float thumbH = std::max(24.f, trackH * (bodyH / std::max(gApp->ui.contentHeight, bodyH)));
        float movable = std::max(1.f, trackH - thumbH);
        float curThumbTop = trackTop + (maxScroll > 0.f ? (gApp->ui.scrollY / maxScroll) * movable : 0.f);
        if (dipY < curThumbTop || dipY > curThumbTop + thumbH) {
          float ratio = std::clamp((dipY - trackTop - thumbH * 0.5f) / movable, 0.f, 1.f);
          gApp->ui.scrollY = ratio * maxScroll;
          InvalidateRect(hwnd, nullptr, FALSE);
        }
        gApp->ui.sbDragStartY = dipY;
        gApp->ui.sbDragStartScroll = gApp->ui.scrollY;
        return 0;
      }
      if (gApp->ui.groupId(gApp->ui.pressedId)>=0) {
        gApp->ui.groupStart=gApp->ui.groupY=dipY;
        gApp->ui.draggingGroup=false;
      }
      return 0;
    }

    case WM_LBUTTONUP: {
      if (!gApp) return 0;
      bool dragged=gApp->ui.draggingGroup;
      bool linkDragged=gApp->ui.linkDragged;
      std::string pid = std::move(gApp->ui.pressedId);
      gApp->ui.pressedId.clear();
      gApp->ui.linkDragged=false;
      if (GetCapture() == hwnd) ReleaseCapture();
      if (!pid.empty()) {
        float scale = gApp->ui.getDpi() / 96.f;
        float dipX = GET_X_LPARAM(lp) / scale;
        float dipY = GET_Y_LPARAM(lp) / scale;
        const auto *h = gApp->ui.hitTest(dipX, dipY);
        if (gApp->ui.groupId(pid)>=0) {
          RECT rc{};
          GetClientRect(hwnd,&rc);
          if (dragged && dipX>=0 && dipX<rc.right/scale)
            gApp->ui.dropGroup(gApp->ui.groupId(pid),dipY);
          return 0;
        }
        if (pid == "body_scrollbar") {
          InvalidateRect(hwnd, nullptr, FALSE);
          return 0;
        }
        if (gApp->ui.view == ui::ViewKind::Home && !gApp->ui.quick && gApp->ui.isPluginHit(pid) && linkDragged) {
          if (h && h->id != pid && gApp->ui.isPluginHit(h->id)) {
            gApp->ui.movePlugin(pid, h->id);
          } else {
            InvalidateRect(hwnd, nullptr, FALSE);
          }
          return 0;
        }
        if (h && h->id!=pid && gApp->ui.shortcutsOpen()) {
          gApp->ui.moveLink(gApp->ui.linkId(pid),gApp->ui.linkId(h->id));
          return 0;
        }
        if (!linkDragged && h && h->id == pid) {
          gApp->ui.handleClick(dipX, dipY);
        } else if (linkDragged) {
          InvalidateRect(hwnd, nullptr, FALSE);
        }
      }
      return 0;
    }

    case WM_CANCELMODE:
      if (gApp && gApp->ui.pointerBusy()) gApp->ui.cancelPointer();
      break;
    case WM_CAPTURECHANGED: {
      KillTimer(hwnd,TIMER_GROUP_SCROLL);
      if (gApp) {
        gApp->ui.pressedId.clear();
        gApp->ui.rightTarget.clear();
        gApp->ui.linkDragged=false;
        gApp->ui.groupY=-1;
        gApp->ui.draggingGroup=false;
        InvalidateRect(hwnd,nullptr,FALSE);
      }
      return 0;
    }

    case WM_MOUSEHWHEEL:
    case WM_MOUSEWHEEL: {
      if (!gApp) return 0;
      auto &panel = gApp->ui;
      if (panel.pointerBusy() || panel.blurPaused || (GET_KEYSTATE_WPARAM(wp)&(MK_LBUTTON|MK_RBUTTON))) return 0;
      POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
      ScreenToClient(hwnd, &pt);
      RECT client{};
      GetClientRect(hwnd, &client);
      bool horizontal = msg == WM_MOUSEHWHEEL;
      bool header = pt.y < 38.f * panel.getDpi() / 96.f;
      if (panel.view == ui::ViewKind::Home && (horizontal || header) &&
          PtInRect(&client,pt) && panel.renameIndex < 0 && !panel.blurPaused &&
          panel.pressedId.empty() && !(GET_KEYSTATE_WPARAM(wp) & (MK_CONTROL|MK_LBUTTON))) {
        if (gApp->tabWheel.feed(GET_WHEEL_DELTA_WPARAM(wp), GetTickCount64())) {
          KillTimer(hwnd,TIMER_TOOLTIP);
          panel.switchTab(!panel.quick);
        }
        return 0;
      }
      if (horizontal) return 0;
      KillTimer(hwnd, TIMER_TOOLTIP);
      gApp->ui.hoverTip.clear();
      gApp->ui.showHoverTip = false;
      short delta = GET_WHEEL_DELTA_WPARAM(wp);
      RECT rc{};
      GetClientRect(hwnd, &rc);
      float scale = gApp->ui.getDpi() / 96.f;
      float viewH = (rc.bottom - rc.top) / scale - 64.f;
      float maxScroll = std::max(0.f, gApp->ui.contentHeight - viewH);
      float next = gApp->ui.scrollY - (delta / 120.f) * 36.f;
      next = std::max(0.f, std::min(next, maxScroll));
      if (std::fabs(next - gApp->ui.scrollY) > 0.1f) {
        gApp->ui.scrollY = next;
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    }

    case WM_COMMAND: {
      if (gApp && HIWORD(wp) == EN_CHANGE && lp) {
        if (gApp->ui.shortcutsOpen()) gApp->ui.editChanged((HWND)lp);
        else gApp->ui.updateEditScrollBar((HWND)lp);
      }
      return 0;
    }

    case WM_CTLCOLOREDIT: {
      if (!gApp) break;
      HDC dc = (HDC)wp;
      bool dark = gApp->ui.isDarkTheme();
      SetTextColor(dc, dark ? RGB(243, 243, 243) : RGB(24, 24, 24));
      SetBkColor(dc, dark ? RGB(36, 36, 36) : RGB(252, 252, 252));
      if (!gApp->ui.editBgBrush) gApp->ui.applyDwmTheme();
      return (LRESULT)gApp->ui.editBgBrush;
    }

    case WM_KEYDOWN:
    case WM_SYSKEYDOWN: {
      if (!gApp) break;
      UINT vk = (UINT)wp;
      if (vk==VK_ESCAPE && gApp->ui.pointerBusy()) {
        gApp->ui.cancelPointer();
        return 0;
      }
      if (gApp->ui.recordingHotkey) {
        if (vk == VK_ESCAPE) {
          KillTimer(hwnd, TIMER_HOTKEY_SINGLE_COMMIT);
          gApp->ui.recordingHotkey = false;
          gApp->ui.recPendingMod.clear();
          InvalidateRect(hwnd, nullptr, FALSE);
          return 0;
        }
        int mk = modKindFromVk(vk);
        if (mk >= 1 && mk <= 3) {
          KillTimer(hwnd, TIMER_HOTKEY_SINGLE_COMMIT);
          std::string mname = modNameFromKind(mk);
          if (!gApp->ui.recPendingMod.empty() && gApp->ui.recPendingMod != mname) {
            gApp->ui.recPendingMod.clear();
          }
          if (gApp->recModDown != mk) {
            gApp->recModDown = mk;
            gApp->recModDirty = false;
          }
          return 0;
        }
        if (mk == 4) {
          KillTimer(hwnd, TIMER_HOTKEY_SINGLE_COMMIT);
          return 0;
        }

        // Non-modifier key pressed -> build combo string
        KillTimer(hwnd, TIMER_HOTKEY_SINGLE_COMMIT);
        gApp->recModDirty = true;
        std::string keyName = vkToKeyName(vk);
        if (!keyName.empty()) {
          std::string combo;
          if (GetKeyState(VK_CONTROL) & 0x8000) combo += "Ctrl+";
          if (GetKeyState(VK_MENU) & 0x8000) combo += "Alt+";
          if (GetKeyState(VK_SHIFT) & 0x8000) combo += "Shift+";
          if ((GetKeyState(VK_LWIN) & 0x8000) || (GetKeyState(VK_RWIN) & 0x8000)) combo += "Win+";
          // Allow standalone F1-F12 or any modifier+key
          bool isFn = (vk >= VK_F1 && vk <= VK_F12);
          if (!combo.empty() || isFn) {
            combo += keyName;
            gApp->config.hotkey = combo;
            gApp->ui.recordingHotkey = false;
            gApp->ui.recPendingMod.clear();
            updateParsedHotkey();
            gApp->ui.saveAndNotify("快捷键已更新为 " + combo);
          }
        }
        return 0;
      }

      if (vk == VK_ESCAPE) {
        if (!gApp->ui.goBack()) {
          hidePanel();
        }
        return 0;
      }
      if (vk == VK_RETURN && gApp->ui.view == ui::ViewKind::Form) {
        gApp->ui.submitActiveForm();
        return 0;
      }
      break;
    }

    case WM_KEYUP:
    case WM_SYSKEYUP: {
      if (!gApp) break;
      UINT vk = (UINT)wp;
      if (gApp->ui.recordingHotkey) {
        int mk = modKindFromVk(vk);
        if (mk >= 1 && mk <= 3 && gApp->recModDown == mk) {
          if (!gApp->recModDirty) {
            std::string mname = modNameFromKind(mk);
            ULONGLONG now = GetTickCount64();
            if (gApp->ui.recPendingMod == mname && (now - gApp->ui.recPendingTick) <= 500) {
              KillTimer(hwnd, TIMER_HOTKEY_SINGLE_COMMIT);
              std::string combo = mname + "+" + mname;
              gApp->config.hotkey = combo;
              gApp->ui.recordingHotkey = false;
              gApp->ui.recPendingMod.clear();
              updateParsedHotkey();
              gApp->ui.saveAndNotify("快捷键已更新为 双击 " + mname);
            } else {
              gApp->ui.recPendingMod = mname;
              gApp->ui.recPendingTick = now;
              SetTimer(hwnd, TIMER_HOTKEY_SINGLE_COMMIT, 500, nullptr);
              InvalidateRect(hwnd, nullptr, FALSE);
            }
          }
          gApp->recModDown = 0;
          gApp->recModDirty = false;
        }
        return 0;
      }
      break;
    }

    case WM_DPICHANGED: {
      if (gApp && lp) {
        auto *suggested = (const RECT *)lp;
        SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                     suggested->right - suggested->left, suggested->bottom - suggested->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    }

    case WM_SETTINGCHANGE: {
      if (gApp && gApp->config.theme == "system") {
        gApp->ui.applyDwmTheme();
        if (IsWindowVisible(hwnd)) InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    }

    case WM_PAINT: {
      PAINTSTRUCT ps{};
      BeginPaint(hwnd, &ps);
      if (gApp) gApp->ui.paint();
      EndPaint(hwnd, &ps);
      return 0;
    }

    case WM_DESTROY:
      removeTrayIcon();
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

// ============================================================================
// Built-in Verification Modes (--test and --smoke)
// ============================================================================
int runSelfTests() {
  std::wstring baseDir = sys::getExeDir();
  std::wstring pluginsDir = baseDir + L"\\data\\plugins";
  std::wstring cacheDir = baseDir + L"\\build_cache";
  CreateDirectoryW(cacheDir.c_str(),nullptr);
  std::wstring logPath = baseDir + L"\\build_cache\\test-result.txt";

  std::string log;
  auto emit = [&](const std::string &line) {
    log += line + "\n";
  };

  auto plugins = loadAllPlugins(pluginsDir, cacheDir);
  emit("[TEST] Loaded " + std::to_string(plugins.size()) + " plugins from data/plugins/");
  if (plugins.size() < 9) {
    emit("[FAIL] Expected at least 9 built-in plugins, got " + std::to_string(plugins.size()));
    writeFileUtf8(logPath, log);
    return 1;
  }

  std::set<std::string> ids;
  for (auto &t : plugins) ids.insert(t.manifest.id);
  const char *expected[] = {"color-picker", "dissolve-folder", "doc-image-compressor", "filter-files", "open-install-dir", "quick-extract", "copy-file-path", "obsidian-clear-format", "swap-filenames"};
  for (const char *eid : expected) {
    if (!ids.count(eid)) {
      emit(std::string("[FAIL] Missing built-in plugin: ") + eid);
      writeFileUtf8(logPath, log);
      return 1;
    }
  }
  emit("[PASS] All 9 built-in plugins parsed & passed schema validation");

  for (auto &t : plugins) {
    std::string synErr;
    if (!js::checkPluginSyntax(t, synErr)) {
      emit("[FAIL] QuickJS syntax check failed for [" + t.manifest.id + "]: " + synErr);
      writeFileUtf8(logPath, log);
      return 1;
    }
  }
  emit("[PASS] All 9 built-in plugins compiled cleanly in QuickJS-NG");

  // 1. Test QuickJS ES Module async execution + view_kv + context + inputs
  js::RuntimeHostCallbacks cb;
  Plugin kvPlugin;
  kvPlugin.manifest.id = "kv-test";
  kvPlugin.manifest.name = "KV Test";
  kvPlugin.code = R"(
    export async function run({ context, inputs }) {
      const len = context.selection.length;
      return {
        ok: true,
        output: {
          type: "view_kv",
          title: "统计",
          items: [
            { label: "应用", value: context.appName },
            { label: "字数", value: String(len) },
            { label: "模式", value: inputs.mode || "default" }
          ]
        }
      };
    }
  )";
  SnapContext sc;
  sc.appName = "notepad.exe";
  sc.selection = "Hello SnapKit";
  std::map<std::string, Json> inps;
  inps["mode"] = Json::makeStr("fast");
  SnapResult kvRes = js::executePlugin(kvPlugin, sc, inps, cb);
  if (!kvRes.ok || kvRes.output.type != "view_kv" || kvRes.output.kvItems.size() != 3 ||
      kvRes.output.kvItems[1].value != "13" || kvRes.output.kvItems[2].value != "fast") {
    emit("[FAIL] ES Module view_kv test failed: ok=" + std::to_string(kvRes.ok) + " msg=" + kvRes.message);
    writeFileUtf8(logPath, log);
    return 1;
  }
  emit("[PASS] QuickJS-NG ES Module async + view_kv + context/inputs verified");

  // 2. Test QuickJS permission denial & grant + fs.listDir
  Plugin permPlugin;
  permPlugin.manifest.id = "perm-test";
  permPlugin.manifest.name = "Perm Test";
  permPlugin.code = R"(
    export async function run({ context, api }) {
      const ok = await api.fs.exists(context.explorerDir);
      const list = await api.fs.listDir(context.explorerDir);
      return { ok: true, output: { type: "toast", message: "exists=" + ok + ",count=" + list.length } };
    }
  )";
  SnapContext psc;
  psc.explorerDir = toUtf8(pluginsDir);
  psc.hasExplorerDir = true;
  SnapResult denied = js::executePlugin(permPlugin, psc, {}, cb);
  if (denied.ok) {
    emit("[FAIL] Expected permission denial without fs.read");
    writeFileUtf8(logPath, log);
    return 1;
  }
  emit("[PASS] Permission denial enforced: " + denied.message);

  permPlugin.manifest.permissions.insert("fs");
  SnapResult granted = js::executePlugin(permPlugin, psc, {}, cb);
  if (!granted.ok || granted.output.message.find("exists=true,count=") != 0) {
    emit("[FAIL] Expected exists=true with fs, got ok=" + std::to_string(granted.ok) + " msg=" + granted.message);
    writeFileUtf8(logPath, log);
    return 1;
  }
  emit("[PASS] Permission grant & fs.listDir verified: " + granted.output.message);

  // 3. Test hotkey parser (combos + single-tap + double-tap)
  auto h1 = parseHotkeyString("Alt+Space");
  auto h2 = parseHotkeyString("Ctrl+Ctrl");
  auto h3 = parseHotkeyString("Shift+Shift");
  auto h4 = parseHotkeyString("Ctrl");
  auto h5 = parseHotkeyString("Alt");
  if (!h1.valid || h1.isSingleTap || h1.isDoubleTap || !h1.reqAlt || h1.mainVk != VK_SPACE ||
      !h2.valid || !h2.isDoubleTap || h2.tapMod != 1 ||
      !h3.valid || !h3.isDoubleTap || h3.tapMod != 3 ||
      !h4.valid || !h4.isSingleTap || h4.isDoubleTap || h4.tapMod != 1 ||
      !h5.valid || !h5.isSingleTap || h5.isDoubleTap || h5.tapMod != 2) {
    emit("[FAIL] Hotkey parser check failed");
    writeFileUtf8(logPath, log);
    return 1;
  }
  emit("[PASS] Hotkey parser (combos + single-tap + double-tap) verified");

  // 4. Test Config::save / Config::load round-trip (including hasPos)
  std::wstring tmpCfg = cacheDir + L"\\test-config.json";
  Config cOut;
  cOut.defaultQuick = true;
  cOut.hotkey = "Ctrl";
  cOut.columns = 6;
  cOut.pluginOrder = {"open-install-dir", "color-picker"};
  cOut.launchAtStartup = true;
  cOut.hasPos = true;
  cOut.panelX = 420;
  cOut.panelY = 260;
  cOut.save(tmpCfg);
  Config cIn = Config::load(tmpCfg);
  cOut.columns = 0;
  cOut.save(tmpCfg);
  Config cAuto = Config::load(tmpCfg);
  DeleteFileW(tmpCfg.c_str());
  if (!cIn.defaultQuick || cIn.hotkey != "Ctrl" || cIn.columns != 6 || cAuto.columns != 0 ||
      cIn.pluginOrder.size() != 2 || cIn.pluginOrder[0] != "open-install-dir" ||
      cIn.pluginOrder[1] != "color-picker" ||
      !cIn.launchAtStartup || !cIn.hasPos || cIn.panelX != 420 || cIn.panelY != 260) {
    emit("[FAIL] Config save/load round-trip failed");
    writeFileUtf8(logPath, log);
    return 1;
  }
  std::string preserved;
  if (!writeFileUtf8(tmpCfg,"{bad") || Config::load(tmpCfg).save(tmpCfg) ||
      !readFileUtf8(tmpCfg,preserved) || preserved!="{bad") return 31;
  DeleteFileW(tmpCfg.c_str());
  emit("[PASS] Config round-trip and malformed settings preservation");

  // 5. Test execHidden concurrent stdout + >8KB stderr without pipe deadlock
  sys::ExecResult er = sys::execHidden(
      "cmd.exe",
      {"/c", "for /L %i in (1,1,200) do @echo 12345678901234567890123456789012345678901234567890 1>&2 & echo ok"},
      toUtf8(baseDir));
  if (er.code != 0 || er.stderrStr.size() < 8000 || er.stdoutStr.find("ok") == std::string::npos) {
    emit("[FAIL] execHidden dual-pipe test failed: code=" + std::to_string(er.code) +
         " stderr=" + std::to_string(er.stderrStr.size()));
    writeFileUtf8(logPath, log);
    return 1;
  }
  emit("[PASS] execHidden dual-pipe non-deadlock verified (stderr=" +
       std::to_string(er.stderrStr.size()) + "B)");

  // 6. Test parseShortcutSpec (human-readable & AHK syntax)
  {
    std::vector<WORD> mods;
    WORD vk = 0;
    if (!sys::parseShortcutSpec("Ctrl+Shift+V", mods, vk) || mods.size() != 2 || vk != 'V') {
      emit("[FAIL] parseShortcutSpec Ctrl+Shift+V failed");
      writeFileUtf8(logPath, log);
      return 1;
    }
    if (!sys::parseShortcutSpec("Alt+F4", mods, vk) || mods.size() != 1 || vk != VK_F4) {
      emit("[FAIL] parseShortcutSpec Alt+F4 failed");
      writeFileUtf8(logPath, log);
      return 1;
    }
    if (!sys::parseShortcutSpec("^c", mods, vk) || mods.size() != 1 || vk != 'C') {
      emit("[FAIL] parseShortcutSpec ^c failed");
      writeFileUtf8(logPath, log);
      return 1;
    }
    emit("[PASS] parseShortcutSpec (Ctrl+Shift+V / Alt+F4 / ^c) verified");
  }

  // 7. Test checkRequirements("folders") rejects plain files & accepts directories
  {
    Plugin ft;
    ft.manifest.require.push_back("folders");
    SnapContext fctx;
    fctx.files.push_back(toUtf8(baseDir + L"\\PLUGIN_SPEC.md"));
    auto [okFile, msgFile] = checkRequirements(ft, fctx);
    if (okFile) {
      emit("[FAIL] require:folders should reject plain file");
      writeFileUtf8(logPath, log);
      return 1;
    }
    fctx.files.push_back(toUtf8(pluginsDir));
    auto [okDir, msgDir] = checkRequirements(ft, fctx);
    if (!okDir) {
      emit("[FAIL] require:folders should accept directory");
      writeFileUtf8(logPath, log);
      return 1;
    }
    emit("[PASS] checkRequirements(folders) file vs directory distinction verified");
  }

  // 8. Test d2d::parseHexColor (#RGB and #RRGGBB)
  {
    auto fb = d2d::rgba(1, 2, 3, 1.f);
    auto c3 = d2d::parseHexColor("#0f8", fb);
    auto c6 = d2d::parseHexColor("#040D1E", fb);
    auto bad = d2d::parseHexColor("#zzzzzz", fb);
    if (std::fabs(c3.g - 1.0f) > 0.01f || std::fabs(c6.b - (30.f / 255.f)) > 0.01f ||
        std::fabs(bad.r - fb.r) > 0.001f) {
      emit("[FAIL] parseHexColor check failed");
      writeFileUtf8(logPath, log);
      return 1;
    }
    emit("[PASS] parseHexColor (#RGB / #RRGGBB / invalid fallback) verified");
  }

  // 9. Test file-manager app matching (explorer.exe plugins match Arke; arke.exe-only stays scoped)
  {
    Plugin expPlugin, arkeOnlyPlugin, otherPlugin;
    expPlugin.manifest.apps = {"explorer.exe"};
    arkeOnlyPlugin.manifest.apps = {"arke.exe"};
    otherPlugin.manifest.apps = {"notepad.exe"};
    if (!matchesCurrentApp(expPlugin, "explorer.exe") ||
        !matchesCurrentApp(expPlugin, "Arke.exe") ||
        matchesCurrentApp(expPlugin, "notepad.exe") ||
        !matchesCurrentApp(arkeOnlyPlugin, "arke.exe") ||
        matchesCurrentApp(arkeOnlyPlugin, "explorer.exe") ||
        matchesCurrentApp(otherPlugin, "arke.exe")) {
      emit("[FAIL] matchesCurrentApp file-manager compatibility check failed");
      writeFileUtf8(logPath, log);
      return 1;
    }
    emit("[PASS] matchesCurrentApp (explorer.exe <-> arke.exe compatibility + scoping) verified");
  }

  // 10. Test Arke state JSON parser (hwnd match, dual-pane, folder, search, virtual views, malformed)
  {
    const std::string multiWinJson =
        R"({"v":1,"windows":[)"
        R"({"hwnd":"0x1111","active":true,"tabs":[{"active":true,"panes":[{"active":true,"location":{"kind":"home"},"selection":[]}]}]},)"
        R"({"hwnd":"0x2222","active":false,"tabs":[)"
        R"({"active":false,"panes":[{"active":true,"location":{"kind":"folder","path":"C:\\Other"},"selection":[]}]},)"
        R"({"active":true,"panes":[)"
        R"({"active":false,"location":{"kind":"folder","path":"D:\\Left"},"selection":[]},)"
        R"({"active":true,"location":{"kind":"folder","path":"D:\\工作\\项目"},"selection":["D:\\工作\\项目\\报告.docx","D:\\工作\\项目\\附件"]})"
        R"(]}]})"
        R"(]})";
    std::string dir;
    bool hasDir = false;
    std::vector<std::string> files;
    if (!sys::parseArkeStateJson(multiWinJson, (HWND)(uintptr_t)0x2222, dir, hasDir, files) ||
        !hasDir || dir != "D:\\工作\\项目" || files.size() != 2 ||
        files[0] != "D:\\工作\\项目\\报告.docx" || files[1] != "D:\\工作\\项目\\附件") {
      emit("[FAIL] parseArkeStateJson multi-window dual-pane folder test failed");
      writeFileUtf8(logPath, log);
      return 1;
    }
    const std::string searchJson =
        R"({"v":1,"windows":[{"hwnd":"0x3333","active":true,"tabs":[{"active":true,"panes":[)"
        R"({"active":true,"location":{"kind":"search","query":"pdf"},"selection":["D:\\Docs\\a.pdf","sftp://host/b.pdf"]})"
        R"(]}]}]})";
    if (!sys::parseArkeStateJson(searchJson, (HWND)(uintptr_t)0x3333, dir, hasDir, files) ||
        hasDir || !dir.empty() || files.size() != 1 || files[0] != "D:\\Docs\\a.pdf") {
      emit("[FAIL] parseArkeStateJson search view test failed");
      writeFileUtf8(logPath, log);
      return 1;
    }
    const std::string archiveJson =
        R"({"v":1,"windows":[{"hwnd":"0x4444","active":true,"tabs":[{"active":true,"panes":[)"
        R"({"active":true,"location":{"kind":"archive","path":"D:\\pack.zip","inside":""},"selection":[]})"
        R"(]}]}]})";
    if (!sys::parseArkeStateJson(archiveJson, (HWND)(uintptr_t)0x4444, dir, hasDir, files) ||
        hasDir || !files.empty()) {
      emit("[FAIL] parseArkeStateJson archive view test failed");
      writeFileUtf8(logPath, log);
      return 1;
    }
    if (sys::parseArkeStateJson("{broken", nullptr, dir, hasDir, files) || hasDir || !files.empty()) {
      emit("[FAIL] parseArkeStateJson malformed input should return false");
      writeFileUtf8(logPath, log);
      return 1;
    }
    emit("[PASS] parseArkeStateJson (hwnd match, dual-pane, UTF-8 folder, search, archive, malformed) verified");
  }

  // Use a private scratch directory; never write to the user's shortcut list.
  auto scratch=cacheDir+L"\\shortcut-test-"+std::to_wstring(GetCurrentProcessId());
  ui::ShortcutStore store, reload;
  bool passed=CreateDirectoryW(scratch.c_str(),nullptr) && store.load(scratch);
  if (passed) {
    auto local=store.make(baseDir+L"\\SnapKit.exe");
    auto external=store.make(baseDir+L"\\data\\plugins");
    external.name="插件目录";
    passed=external.matches(L"插件") && local.matches(L"snap") &&
           store.commit({external,local}) && reload.load(scratch) &&
           reload.items.size()==2 && reload.items[0].name=="插件目录" &&
           reload.resolve(reload.items[1])==baseDir+L"\\SnapKit.exe";
    if (!passed) emit("[FAIL] create or resolve");
    auto first=reload.items;
    if (passed) {
      auto copy=store.make(reload.disk(first[1]));
      copy.name="副本";
      passed=reload.commit({first[1],first[0],copy}) && store.load(scratch) &&
             store.items.size()==3 && store.items[0].name=="SnapKit" &&
             store.items[2].name=="副本" && store.commit({});
      if (!passed) emit("[FAIL] copy or cleanup");
    }
    if (passed) {
      passed=store.commit({local});
      if (!passed || store.items.empty()) return 34;
      auto f=store.disk(store.items[0]);
      unsigned retries=0;
      auto replaceTestFile=[&]() {
        if (writeFileUtf8(f,"external replacement")) return true;
        DWORD err=GetLastError();
        ++retries;
        emit("[INFO] Test link replacement retry, Windows error "+std::to_string(err));
        SetLastError(err);
        return false;
      };
      passed=store.retryLocal(replaceTestFile) && !store.commit({}) &&
             readFileUtf8(f,preserved) && preserved=="external replacement";
      if (!passed) emit("[FAIL] changed link protection");
      store.deleteLocal(f.c_str());
    }
    std::string raw;
    passed=passed && store.retryLocal([&]{return writeFileUtf8(store.file,"{bad");}) && !store.publish("[]") && !reload.load(scratch) &&
           !reload.commit({}) && readFileUtf8(store.file,raw) && raw=="{bad";
    DeleteFileW(store.file.c_str());
    RemoveDirectoryW(store.dir.c_str());
    RemoveDirectoryW((scratch+L"\\data").c_str());
    RemoveDirectoryW(scratch.c_str());
  }
  if (!passed) {
    emit("[FAIL] Shortcut storage");
    writeFileUtf8(logPath,log);
    return 1;
  }
  // 9. Test Batch 1-3 hardening: JSON depth limit, openUrl scheme guard, fs.stat, packed hotkey, arrange safety
  {
    std::string deep(200, '[');
    deep.append(200, ']');
    Json dj;
    if (Json::parse(deep, dj)) {
      emit("[FAIL] Json::parse should reject >128 nesting depth");
      writeFileUtf8(logPath, log);
      return 1;
    }

    Plugin urlTest;
    urlTest.manifest.id = "url-guard-test";
    urlTest.manifest.name = "URL Guard";
    urlTest.manifest.permissions.insert("url");
    urlTest.code = R"(
      export async function run({ api }) {
        await api.openUrl("cmd.exe");
        return { ok: true, output: { type: "silent" } };
      }
    )";
    SnapResult ures = js::executePlugin(urlTest, sc, {}, cb);
    if (ures.ok) {
      emit("[FAIL] api.openUrl must reject non-http(s) command");
      writeFileUtf8(logPath, log);
      return 1;
    }

    Plugin statTest;
    statTest.manifest.id = "stat-test";
    statTest.manifest.name = "Stat Test";
    statTest.manifest.permissions.insert("fs");
    statTest.code = R"(
      export async function run({ context, api }) {
        const d = await api.fs.stat(context.explorerDir);
        const m = await api.fs.stat(context.explorerDir + "\\__nonexistent_snapkit_test__");
        return { ok: true, output: { type: "toast", message: `${d.exists}:${d.isDir}:${m.exists}` } };
      }
    )";
    SnapResult sres = js::executePlugin(statTest, psc, {}, cb);
    if (!sres.ok || sres.output.message != "true:true:false") {
      emit("[FAIL] api.fs.stat failed: " + sres.message + " / " + sres.output.message);
      writeFileUtf8(logPath, log);
      return 1;
    }

    auto unpacked = unpackParsedHotkey(packParsedHotkey(h1));
    if (!unpacked.valid || unpacked.reqAlt != h1.reqAlt || unpacked.mainVk != h1.mainVk) {
      emit("[FAIL] packParsedHotkey round-trip failed");
      writeFileUtf8(logPath, log);
      return 1;
    }

    ui::ShortcutStore safeStore;
    std::vector<ui::Shortcut> oddList = {{"a", "", L"a.lnk", L"missing_group"}, {"b", "", L"b.lnk", L""}};
    safeStore.arrange(oddList);
    if (oddList.size() != 2 || !oddList[0].group.empty()) {
      emit("[FAIL] ShortcutStore::arrange safety check failed");
      writeFileUtf8(logPath, log);
      return 1;
    }
    emit("[PASS] Hardening checks (JSON depth, openUrl sandbox, fs.stat, packed hotkey, arrange) verified");
  }

  emit("[PASS] Shortcut paths, order, search, corrupt-file protection");
  emit("[ALL TESTS PASSED]");
  writeFileUtf8(logPath, log);
  return 0;
}

int runSmokeTest(HINSTANCE hInst) {
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  AppState app;
  app.hInst = hInst;
  gApp = &app;

  std::wstring baseDir = sys::getExeDir();
  app.ui.baseDir = baseDir;
  // Shortcut mutations below use only the isolated test directory.
  app.ui.pluginsDir = baseDir + L"\\data\\plugins";
  app.ui.configPath = baseDir + L"\\data\\config.json";
  app.ui.cacheDir = sys::getCacheDir();
  app.ui.config = &app.config;
  app.config = Config::load(app.ui.configPath);
  app.ui.refreshPlugins();

  WNDCLASSEXW wc{sizeof(wc)};
  wc.lpfnWndProc = mainWndProc;
  wc.hInstance = hInst;
  wc.lpszClassName = L"SnapKitSmokeWnd";
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  RegisterClassExW(&wc);

  HWND hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"SnapKitSmokeWnd", L"SnapKit",
                              WS_POPUP | WS_CLIPCHILDREN, 100, 100, 328, 320, nullptr, nullptr,
                              hInst, nullptr);
  if (!hwnd) return 1;
  app.hwnd = hwnd;
  app.ui.hwnd = hwnd;
  const UINT dpi=GetDpiForWindow(hwnd);
  auto resizePanel=[&](int width) {
    SetWindowPos(hwnd,nullptr,0,0,MulDiv(width,dpi,96),MulDiv(320,dpi,96),
                 SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOZORDER);
    app.ui.paint();
  };
  resizePanel(328);
  if (app.ui.hits.empty()) return 2;
  // Exercise mutations with a private file, never the user's shortcut directory.
  auto scratch=baseDir+L"\\build_cache\\panel-test-"+std::to_wstring(GetCurrentProcessId());
  CreateDirectoryW((baseDir+L"\\build_cache").c_str(),nullptr);
  if (!CreateDirectoryW(scratch.c_str(),nullptr) || !app.ui.links.load(scratch)) return 7;
  app.ui.addLinks({baseDir+L"\\SnapKit.exe",app.ui.pluginsDir,app.ui.pluginsDir});
  if (app.ui.links.items.size()!=2) return 8;
  app.ui.moveLink(1,0);
  app.ui.renameIndex=0;
  app.ui.query=L"测试插件目录";
  app.ui.finishRename();
  if (!app.ui.links.load(scratch) || app.ui.links.items.size()!=2 ||
      app.ui.links.items[0].name!="测试插件目录" ||
      app.ui.links.resolve(app.ui.links.items[0])!=app.ui.pluginsDir) return 9;
  app.ui.toastMsg.clear();
  app.ui.switchTab(true);
  app.ui.paint();
  if (app.ui.edits.empty() || app.ui.icons.cache.size()!=2) return 3;
  for (auto &icon:app.ui.icons.cache) if (icon.second.data.empty()) return 19;
  SetWindowTextW(app.ui.edits.front().hwnd,L"插件");
  app.ui.paint();
  if (app.ui.query!=L"插件") return 4;
  int matches=0;
  for (auto &hit:app.ui.hits) if (app.ui.linkId(hit.id)>=0) ++matches;
  if (matches!=1 || !app.ui.goBack() || !app.ui.query.empty()) return 5;
  app.ui.removeLink(0);
  if (!app.ui.links.load(scratch) || app.ui.links.items.size()!=1 ||
      app.ui.links.items[0].name!="SnapKit") return 10;
  auto &store=app.ui.links;
  auto work=store.dir+L"\\工作", dev=store.dir+L"\\开发", empty=store.dir+L"\\空组";
  auto nested=work+L"\\二级";
  auto copy=[&](const std::wstring &to){
    return CopyFileW(store.disk(store.items.front()).c_str(),to.c_str(),TRUE)!=FALSE;
  };
  if (!store.folder(work) || !store.folder(dev) || !store.folder(empty) || !store.folder(nested) ||
      !copy(work+L"\\示例.lnk") || !copy(dev+L"\\示例.lnk") || !copy(nested+L"\\忽略.lnk") ||
      !writeFileUtf8(store.file,"[\"SnapKit.lnk\"]") || !store.load(scratch) ||
      store.groups.size()!=3 || store.items.size()!=3 || !store.items.front().group.empty()) return 22;
  app.ui.toastMsg.clear();
  app.ui.paint();
  if (app.ui.groupRows.size()!=2) return 23;
  auto a=app.ui.groupRows[0], b=app.ui.groupRows[1];
  auto wanted=store.groups[b.index];
  app.ui.scrollY=10000;
  app.ui.paint();
  if (app.ui.groupRows.empty() || app.ui.groupRows.back().top>=app.ui.lastBodyBottom) return 32;
  app.ui.scrollY=0;
  app.ui.paint();
  auto point=[&](float y){return MAKELPARAM(MulDiv(230,dpi,96),MulDiv((int)y,dpi,96));};
  auto caption=app.ui.titleAt(19,a.top+7);
  auto common=app.ui.titleAt(19,57);
  if (!caption || caption->group!=store.groups[a.index] || !common || !common->group.empty() ||
      app.ui.titleAt(230,a.top+7)) return 35;
  auto fullRow=app.ui.hitTest(230,a.top+7);
  if (!fullRow || app.ui.groupId(fullRow->id)!=a.index) return 36;
  auto rightClick=[&](LPARAM pos) {
    SendMessageW(hwnd,WM_RBUTTONDOWN,MK_RBUTTON,pos);
    SendMessageW(hwnd,WM_RBUTTONUP,0,pos);
  };
  // A release without its original press must not be a menu or switch.
  auto title=MAKELPARAM(MulDiv(19,dpi,96),MulDiv(int(a.top+7),dpi,96));
  auto blank=point(a.top+7);
  SendMessageW(hwnd,WM_RBUTTONUP,0,blank);
  if (!app.ui.quick) return 50;
  SendMessageW(hwnd,WM_RBUTTONDOWN,MK_RBUTTON,title);
  if (app.ui.rightTarget!="title:"+toUtf8(store.groups[a.index])) return 51;
  SendMessageW(hwnd,WM_RBUTTONUP,0,blank);
  if (!app.ui.quick || app.ui.pointerBusy()) return 52;
  SendMessageW(hwnd,WM_RBUTTONDOWN,MK_RBUTTON,blank);
  SendMessageW(hwnd,WM_MOUSEMOVE,MK_RBUTTON,point(b.top+7));
  SendMessageW(hwnd,WM_RBUTTONUP,0,blank);
  if (!app.ui.quick || app.ui.pointerBusy()) return 53;
  // Both possible orders of a two-button chord cancel the gesture.
  SendMessageW(hwnd,WM_LBUTTONDOWN,MK_LBUTTON,blank);
  SendMessageW(hwnd,WM_MOUSEMOVE,MK_LBUTTON,point(b.top+7));
  SendMessageW(hwnd,WM_RBUTTONDOWN,MK_LBUTTON|MK_RBUTTON,blank);
  SendMessageW(hwnd,WM_LBUTTONUP,MK_RBUTTON,point(b.top+7));
  SendMessageW(hwnd,WM_RBUTTONUP,0,blank);
  if (!app.ui.quick || store.groups[b.index]!=wanted || app.ui.pointerBusy()) return 54;
  SendMessageW(hwnd,WM_RBUTTONDOWN,MK_RBUTTON,blank);
  SendMessageW(hwnd,WM_LBUTTONDOWN,MK_LBUTTON|MK_RBUTTON,blank);
  SendMessageW(hwnd,WM_RBUTTONUP,MK_LBUTTON,blank);
  SendMessageW(hwnd,WM_LBUTTONUP,0,blank);
  if (!app.ui.quick || app.ui.pointerBusy() || GetCapture()==hwnd) return 55;
  for (int cancel=0;cancel<4;++cancel) {
    SendMessageW(hwnd,WM_LBUTTONDOWN,MK_LBUTTON,blank);
    SendMessageW(hwnd,WM_MOUSEMOVE,MK_LBUTTON,point(b.top+7));
    SendMessageW(hwnd,WM_MOUSEWHEEL,MAKEWPARAM(0,-WHEEL_DELTA),0);
    if (app.ui.scrollY!=0 || !app.ui.draggingGroup) return 56;
    if (cancel==0) SendMessageW(hwnd,WM_KEYDOWN,VK_ESCAPE,0);
    if (cancel==1) SendMessageW(hwnd,WM_CANCELMODE,0,0);
    if (cancel==2) ReleaseCapture();
    if (cancel==3) SendMessageW(hwnd,WM_ACTIVATE,WA_INACTIVE,0);
    SendMessageW(hwnd,WM_LBUTTONUP,0,point(b.top+7));
    if (store.groups[b.index]!=wanted || app.ui.pointerBusy() || app.ui.draggingGroup ||
        GetCapture()==hwnd) return 57;
  }
  rightClick(blank);
  if (app.ui.quick) return 37;
  app.ui.paint();
  rightClick(MAKELPARAM(MulDiv(8,dpi,96),MulDiv(210,dpi,96)));
  if (!app.ui.quick) return 38;
  app.ui.paint();
  SendMessageW(hwnd,WM_LBUTTONDOWN,MK_LBUTTON,point(a.top+6));
  SendMessageW(hwnd,WM_LBUTTONUP,0,point(a.top+6));
  if (store.groups[b.index]!=wanted) return 33;
  SendMessageW(hwnd,WM_LBUTTONDOWN,MK_LBUTTON,point(a.top+6));
  SendMessageW(hwnd,WM_MOUSEMOVE,MK_LBUTTON,point(b.top+6));
  app.ui.paint();
  SendMessageW(hwnd,WM_LBUTTONUP,0,point(b.top+6));
  if (!store.load(scratch) || store.items[1].group!=wanted || store.items[0].name!="SnapKit") return 24;
  app.ui.removeLink(0);
  app.ui.toastMsg.clear();
  app.ui.paint();
  if (app.ui.groupRows.size()!=2 || app.ui.groupRows[0].top!=50.f) return 25;
  SetWindowTextW(app.ui.edits.front().hwnd,L"示例");
  app.ui.paint();
  int groupedHits=0;
  for (auto &hit:app.ui.hits) if (app.ui.linkId(hit.id)>=0) ++groupedHits;
  if (groupedHits!=2 || !app.ui.groupRows.empty() || !app.ui.goBack()) return 28;
  auto extra=store.dir+L"\\01追加";
  if (!store.folder(extra) || !store.load(scratch) || store.groups.back()!=L"01追加") return 29;
  RemoveDirectoryW(extra.c_str());
  if (!store.load(scratch) || store.groups.size()!=3) return 30;
  auto renamed=store.items;
  renamed[0].name="改名";
  if (!store.commit(renamed) || !store.load(scratch) || store.items.size()!=2 ||
      store.items[1].name!="示例" || store.items[0].group!=wanted) return 26;
  auto other=store.disk(store.items[1]);
  if (!store.commit({store.items[1]}) || !store.exists(other) || !store.load(scratch) ||
      store.groups.size()!=3 || store.items.size()!=1) return 27;
  // Verify the native submenu, including disabled current group and hidden empty folders.
  auto indexOf=[&](const std::wstring &g) {
    return int(std::find(store.groups.begin(),store.groups.end(),g)-store.groups.begin())+1;
  };
  // Inspect shell requests without running an elevated process.
  using Launch=ui::ShortcutStore::LaunchInfo;
  auto menuFlags=[&](const ui::Shortcut &s,bool program,bool hasTarget){
    HMENU m=app.ui.makeLinkMenu(s);
    if (!m) return false;
    bool admin=GetMenuState(m,app.ui.adminCommand,MF_BYCOMMAND)!=UINT(-1);
    bool copyPath=GetMenuState(m,app.ui.copyPathCommand,MF_BYCOMMAND)!=UINT(-1);
    bool correct=admin==program && copyPath==hasTarget && GetMenuState(m,3,MF_BYCOMMAND)==UINT(-1);
    for (int n=0;n<GetMenuItemCount(m);++n) {
      wchar_t caption[128]{};
      GetMenuStringW(m,n,caption,128,MF_BYPOSITION);
      if (!wcscmp(caption,L"重新定位")) correct=false;
    }
    DestroyMenu(m);
    return correct;
  };
  auto launchTest=[&]() {
    ui::Shortcut sample{"菜单测试","",L"菜单测试.lnk"};
    auto path=store.disk(sample);
    auto exe=baseDir+L"\\SnapKit.exe";
    const wchar_t *args=L"--example \"测试 参数\"";
    IShellLinkW *link=nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&link)))) return false;
    IPersistFile *pf=nullptr;
    bool ok=SUCCEEDED(link->SetPath(exe.c_str())) && SUCCEEDED(link->SetArguments(args)) &&
            SUCCEEDED(link->SetWorkingDirectory(scratch.c_str())) &&
            SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&pf))) && SUCCEEDED(pf->Save(path.c_str(),TRUE));
    if (pf) pf->Release();
    link->Release();
    if (!ok) return false;
    auto info=Launch::read(path);
    SHELLEXECUTEINFOW normal{sizeof(normal)},admin{sizeof(admin)};
    info.prepare(normal,hwnd,path,false);
    info.prepare(admin,hwnd,path,true);
    ok=info.program && !info.missing && menuFlags(sample,true,true) && !normal.lpVerb &&
       normal.lpFile==path && admin.lpVerb && !wcscmp(admin.lpVerb,L"runas") &&
       admin.lpFile==exe && admin.lpParameters && !wcscmp(admin.lpParameters,args) &&
       admin.lpDirectory==scratch && !Launch::absent(ERROR_CANCELLED) && !Launch::absent(ERROR_ACCESS_DENIED);
    if (!store.deleteLocal(path.c_str()) || !ok) return false;
    auto fakeDir=scratch+L"\\folder.exe";
    if (!store.folder(fakeDir)) return false;
    for (auto target:{fakeDir,store.file,app.ui.pluginsDir,scratch+L"\\missing.exe"}) {
      if (!store.createLink(target,path)) return false;
      info=Launch::read(path);
      ok=!info.program && info.missing==(target==scratch+L"\\missing.exe") && menuFlags(sample,false,true);
      if (!store.deleteLocal(path.c_str()) || !ok) return false;
    }
    RemoveDirectoryW(fakeDir.c_str());
    return true;
  };
  if (!launchTest()) return 62;
  auto menu=app.ui.makeLinkMenu(store.items[0]);
  HMENU sub=nullptr;
  for (int n=0;n<GetMenuItemCount(menu) && !sub;++n) sub=GetSubMenu(menu,n);

  UINT state=GetMenuState(sub,indexOf(store.items[0].group),MF_BYPOSITION);
  bool menuOK=sub && GetMenuItemCount(sub)==4 && (state&MF_CHECKED) && (state&MF_GRAYED) &&
      !(GetMenuState(sub,indexOf(L"空组"),MF_BYPOSITION)&MF_GRAYED);
  DestroyMenu(menu);
  if (!menuOK) return 39;
  auto original=store.items[0];
  auto existing=store.disk(original);
  auto originalGroup=original.group;
  app.ui.addLinks({app.ui.pluginsDir},-1,L"空组");
  if (!store.load(scratch) || store.items.size()!=2 || !store.exists(empty+L"\\plugins.lnk")) return 40;
  int id=store.items[0].group==L"空组"?0:1;
  std::string bytes;
  if (!readFileUtf8(store.disk(store.items[id]),bytes)) return 41;
  // Simulate an external order edit, verify the physical move rolls back.
  auto savedOrder=store.loadedOrder;
  if (!writeFileUtf8(store.file,"[]") || store.transfer(id,L"") ||
      !store.exists(empty+L"\\plugins.lnk") || !writeFileUtf8(store.file,savedOrder)) return 42;
  if (!store.transfer(id,L"") || !store.items[0].group.empty() ||
      store.exists(empty+L"\\plugins.lnk") || store.transfer(0,L"..")) return 43;
  if (!store.transfer(0,originalGroup) || !store.load(scratch) ||
      store.items[1].filename!=L"plugins.lnk" || store.disk(store.items[0])!=existing) return 44;
  std::string after;
  if (!readFileUtf8(store.disk(store.items[1]),after) || after!=bytes) return 45;
  if (!store.transfer(1,L"空组")) return 46;
  auto conflict=store.items;
  id=conflict[0].group==L"空组"?0:1;
  conflict[id].name="示例";
  if (!store.commit(conflict) || !store.transfer(id,originalGroup) || !store.load(scratch) ||
      store.items[1].filename!=L"示例 (2).lnk" || !store.exists(existing)) return 47;
  app.ui.switchTab(true);
  app.ui.toastMsg.clear();
  app.ui.paint();
  auto cell=[&](int id) {
    for (auto &hit:app.ui.hits) if (app.ui.linkId(hit.id)==id)
      return MAKELPARAM(MulDiv(int(hit.rc.left+10),dpi,96),MulDiv(int(hit.rc.top+10),dpi,96));
    return LPARAM(0);
  };
  auto start=cell(0), finish=cell(1);
  if (!start || !finish) return 48;
  SendMessageW(hwnd,WM_RBUTTONDOWN,MK_RBUTTON,start);
  if (app.ui.rightTarget!="link:0") return 58;
  SendMessageW(hwnd,WM_CANCELMODE,0,0);
  SendMessageW(hwnd,WM_RBUTTONUP,0,blank);
  if (!app.ui.quick || app.ui.pointerBusy()) return 59;
  SendMessageW(hwnd,WM_LBUTTONDOWN,MK_LBUTTON,start);
  SendMessageW(hwnd,WM_MOUSEMOVE,MK_LBUTTON,finish);
  if (!app.ui.linkDragged) return 60;
  SendMessageW(hwnd,WM_KEYDOWN,VK_ESCAPE,0);
  SendMessageW(hwnd,WM_LBUTTONUP,0,finish);
  if (store.items[0].filename!=L"示例.lnk") return 61;
  SendMessageW(hwnd,WM_LBUTTONDOWN,MK_LBUTTON,start);
  SendMessageW(hwnd,WM_MOUSEMOVE,MK_LBUTTON,finish);
  SendMessageW(hwnd,WM_LBUTTONUP,0,finish);
  if (!store.load(scratch) || store.items[0].filename!=L"示例 (2).lnk") return 49;
  if (!app.ui.links.commit({})) return 18;
  store.deleteLocal((nested+L"\\忽略.lnk").c_str());
  for (auto &path:{nested,empty,work,dev}) RemoveDirectoryW(path.c_str());
  DeleteFileW(app.ui.links.file.c_str());
  RemoveDirectoryW(app.ui.links.dir.c_str());
  RemoveDirectoryW((scratch+L"\\data").c_str());
  RemoveDirectoryW(scratch.c_str());
  app.ui.switchTab(false);
  resizePanel(280);
  auto tab=app.ui.hitTest(88,18);
  if (!tab || tab->id!="tab_quick") return 6;
  auto buttonX = [&](const std::string &id) {
    for (const auto &h : app.ui.hits) if (h.id==id) return h.rc.left;
    return -1.f;
  };
  float addX=buttonX("hdr_create");
  if (buttonX("hdr_reload")<96 || buttonX("hdr_reload")>=addX) return 11;
  POINT pt{MulDiv(72,dpi,96),MulDiv(18,dpi,96)};
  ClientToScreen(hwnd,&pt);
  auto pos=MAKELPARAM(pt.x,pt.y);
  SendMessageW(hwnd,WM_MOUSEWHEEL,MAKEWPARAM(0,WHEEL_DELTA),pos);
  app.ui.paint();
  if (!app.ui.quick || buttonX("hdr_create")!=addX || buttonX("hdr_reload")!=addX-30.f) return 12;
  app.tabWheel={};
  SendMessageW(hwnd,WM_MOUSEHWHEEL,MAKEWPARAM(0,60),pos);
  if (!app.ui.quick) return 13;
  SendMessageW(hwnd,WM_MOUSEHWHEEL,MAKEWPARAM(0,60),pos);
  if (app.ui.quick) return 14;
  app.ui.paint();
  rightClick(MAKELPARAM(MulDiv(8,dpi,96),MulDiv(210,dpi,96)));
  if (!app.ui.quick) return 15;
  AppState::TabWheel burst;
  if (!burst.feed(120,500) || burst.feed(120,620) || !burst.feed(-120,920)) return 16;
  app.ui.switchTab(false);
  app.ui.setView(ui::ViewKind::Settings);
  app.ui.scrollY=app.config.mouseTrigger=="none" ? 168.f : 212.f;
  app.ui.paint();
  if (buttonX("set_default")<0 || buttonX("set_data")<0) return 17;
  // Verify column modes (auto + 3..6) and narrow-panel soft floor
  int savedCols = app.config.columns;
  app.config.columns = 6;
  if (app.ui.effectiveColumns(256.f) != 4 || app.ui.effectiveColumns(304.f) != 5 ||
      app.ui.effectiveColumns(420.f) != 6) return 63;
  app.config.columns = 0;
  if (app.ui.effectiveColumns(256.f) != 3 || app.ui.effectiveColumns(356.f) != 4 ||
      app.ui.effectiveColumns(480.f) != 6) return 64;
  app.config.columns = savedCols;
  // Verify plugin drag-to-reorder in isolated config file (never touch user config.json)
  {
    auto origCfgPath = app.ui.configPath;
    auto origOrder = app.config.pluginOrder;
    auto testCfgPath = baseDir + L"\\build_cache\\plugin-order-test-" + std::to_wstring(GetCurrentProcessId()) + L".json";
    app.ui.configPath = testCfgPath;
    app.config.unreadable = false;
    app.config.pluginOrder.clear();
    app.ui.context.appName = "explorer.exe";
    app.ui.context.appDisplayName = "资源管理器";
    app.ui.context.hasExplorerDir = true;
    app.ui.refreshPlugins();
    app.ui.switchTab(false);
    app.ui.paint();
    auto findHitPt = [&](const std::string &hid) -> LPARAM {
      for (const auto &h : app.ui.hits) {
        if (h.id == hid)
          return MAKELPARAM(MulDiv(int((h.rc.left + h.rc.right) * 0.5f), dpi, 96),
                            MulDiv(int((h.rc.top + h.rc.bottom) * 0.5f), dpi, 96));
      }
      return 0;
    };
    LPARAM g1 = findHitPt("plugin_g:color-picker");
    LPARAM g2 = findHitPt("plugin_g:open-install-dir");
    LPARAM a1 = findHitPt("plugin_a:dissolve-folder");
    if (!g1 || !g2 || !a1) return 65;
    // Cross-section drag must not reorder
    SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, g1);
    SendMessageW(hwnd, WM_MOUSEMOVE, MK_LBUTTON, a1);
    SendMessageW(hwnd, WM_LBUTTONUP, 0, a1);
    if (!app.config.pluginOrder.empty()) return 66;
    // Same-section drag reorders & persists
    SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, g2);
    SendMessageW(hwnd, WM_MOUSEMOVE, MK_LBUTTON, g1);
    SendMessageW(hwnd, WM_LBUTTONUP, 0, g1);
    Config reloaded = Config::load(testCfgPath);
    if (reloaded.pluginOrder.empty() || reloaded.pluginOrder[0] != "open-install-dir") return 67;
    DeleteFileW(testCfgPath.c_str());
    app.ui.configPath = origCfgPath;
    app.config.pluginOrder = origOrder;
    app.ui.refreshPlugins();
  }
  app.ui.releaseRenderResources();
  app.ui.icons.clear();
  sys::trimWorkingSet();
  DestroyWindow(hwnd);
  gApp = nullptr;
  CoUninitialize();
  return 0;
}

} // namespace

// ============================================================================
// WinMain Entry Point
// ============================================================================
int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR cmdLine, int) {
  std::wstring args = cmdLine ? cmdLine : L"";
  if (args==L"--migrate" || args==L"--test" || args==L"--smoke") {
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    bool ok=ui::prepareData(sys::getExeDir());
    int rc=!ok ? 21 : args==L"--test" ? runSelfTests() : args==L"--smoke" ? runSmokeTest(hInst) : 0;
    CoUninitialize();
    return rc;
  }
  HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"Local\\SnapKit_SingleInstance_v2");
  if (hMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
    if (HWND existing = FindWindowW(L"SnapKitPanelWindow", L"SnapKit")) {
      PostMessageW(existing, WM_APP_TRIGGER, 0, 0);
    }
    CloseHandle(hMutex);
    return 0;
  }

  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

  if (!ui::prepareData(sys::getExeDir())) {
    MessageBoxW(nullptr,L"无法初始化数据目录。请检查写入权限和旧版数据，原文件已保留。",L"SnapKit",MB_ICONERROR);
    CoUninitialize();
    return 21;
  }
  INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_STANDARD_CLASSES};
  InitCommonControlsEx(&icc);

  AppState app;
  app.hInst = hInst;
  app.wmTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
  gApp = &app;

  std::wstring baseDir = sys::getExeDir();
  app.ui.baseDir = baseDir;
  app.ui.links.load(baseDir);
  app.ui.pluginsDir = baseDir + L"\\data\\plugins";
  app.ui.configPath = baseDir + L"\\data\\config.json";
  app.ui.cacheDir = sys::getCacheDir();
  app.ui.config = &app.config;

  app.config = Config::load(app.ui.configPath);
  if (!app.config.launchAtStartup && sys::hasStartupShortcut()) {
    app.config.launchAtStartup = true;
    app.config.save(app.ui.configPath);
  }
  if (!app.config.unreadable) sys::syncStartupShortcut(app.config.launchAtStartup);
  else MessageBoxW(nullptr,L"无法读取 data\\config.json，已保留原文件。本次使用默认设置，请修复配置后重新启动。",L"SnapKit",MB_ICONWARNING);
  updateParsedHotkey();
  app.ui.refreshPlugins();

  app.ui.onHidePanel = []() { hidePanel(); };
  app.ui.onConfigChanged = []() {
    updateParsedHotkey();
    if (!gApp->config.unreadable) sys::syncStartupShortcut(gApp->config.launchAtStartup);
  };
  app.ui.onHotkeyRecordingChanged = [](bool rec) {
    if (!rec && gApp) {
      if (gApp->hwnd) KillTimer(gApp->hwnd, TIMER_HOTKEY_SINGLE_COMMIT);
      gApp->recModDown = 0;
      gApp->recModDirty = false;
    }
  };
  app.ui.onSavePositionAndSize = []() { savePanelGeometry(); };

  WNDCLASSEXW wc{sizeof(wc)};
  wc.style = CS_HREDRAW | CS_VREDRAW;
  wc.lpfnWndProc = mainWndProc;
  wc.hInstance = hInst;
  wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(1));
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.lpszClassName = L"SnapKitPanelWindow";
  RegisterClassExW(&wc);

  HWND hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"SnapKitPanelWindow", L"SnapKit",
                              WS_POPUP | WS_CLIPCHILDREN, -10000, -10000, app.config.panelWidth,
                              app.config.panelHeight, nullptr, nullptr, hInst, nullptr);
  if (!hwnd) {
    CoUninitialize();
    if (hMutex) CloseHandle(hMutex);
    return 1;
  }

  app.hwnd = hwnd;
  app.ui.hwnd = hwnd;

  // Win11 Acrylic + Rounded Corners
  MARGINS margins{-1, -1, -1, -1};
  DwmExtendFrameIntoClientArea(hwnd, &margins);
  DWORD corner = 2; // DWMWCP_ROUND
  DwmSetWindowAttribute(hwnd, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &corner, sizeof(corner));
  DWORD backdrop = 3; // DWMSBT_TRANSIENTWINDOW (Acrylic)
  DwmSetWindowAttribute(hwnd, 38 /*DWMWA_SYSTEMBACKDROP_TYPE*/, &backdrop, sizeof(backdrop));
  app.ui.applyDwmTheme();

  addTrayIcon();

  app.hookReadyEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  app.hookThread = CreateThread(nullptr, 0, hookThreadProc, nullptr, 0, &app.hookTid);
  if (app.hookReadyEvent) {
    WaitForSingleObject(app.hookReadyEvent, 1000);
    CloseHandle(app.hookReadyEvent);
    app.hookReadyEvent = nullptr;
  }

  // Immediately trim working set on startup (starts hidden in tray at ~2-3 MB)
  sys::trimWorkingSet();

  MSG msg{};
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
    // A focused shortcut search edit may consume wheel messages.
    if ((msg.message==WM_MOUSEHWHEEL || msg.message==WM_MOUSEWHEEL) &&
        app.ui.shortcutsOpen() && IsChild(hwnd,msg.hwnd)) {
      SendMessageW(hwnd,msg.message,msg.wParam,msg.lParam);
      continue;
    }
    // Allow Escape/Ctrl+A/Enter inside child EDIT controls to behave cleanly
    if (msg.message == WM_KEYDOWN && msg.hwnd != hwnd && IsChild(hwnd, msg.hwnd)) {
      if (msg.wParam==VK_RETURN && app.ui.pointerBusy()) continue;
      if (msg.wParam==VK_RETURN && app.ui.shortcutsOpen()) {
        if (app.ui.renameIndex>=0) app.ui.finishRename();
        else if (!app.ui.query.empty()) {
          for (int i=0;i<(int)app.ui.links.items.size();++i)
            if (app.ui.links.items[i].matches(app.ui.query)) { app.ui.launchLink(i); break; }
        }
        continue;
      }
      if (msg.wParam == VK_TAB && app.ui.edits.size() > 1) {
        bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        size_t curIdx = 0;
        for (size_t i = 0; i < app.ui.edits.size(); ++i) {
          if (app.ui.edits[i].hwnd == msg.hwnd) { curIdx = i; break; }
        }
        size_t nextIdx = shift ? (curIdx + app.ui.edits.size() - 1) % app.ui.edits.size()
                               : (curIdx + 1) % app.ui.edits.size();
        if (app.ui.edits[nextIdx].hwnd) {
          ShowWindow(app.ui.edits[nextIdx].hwnd, SW_SHOW);
          SetFocus(app.ui.edits[nextIdx].hwnd);
          SendMessageW(app.ui.edits[nextIdx].hwnd, EM_SETSEL, 0, -1);
        }
        continue;
      }
      if (msg.wParam == VK_ESCAPE) {
        SendMessageW(hwnd, WM_KEYDOWN, VK_ESCAPE, msg.lParam);
        continue;
      }
      if (msg.wParam == 'A' && (GetKeyState(VK_CONTROL) & 0x8000)) {
        SendMessageW(msg.hwnd, EM_SETSEL, 0, -1);
        continue;
      }
      if (msg.wParam == VK_RETURN && app.ui.view == ui::ViewKind::Form) {
        LONG style = GetWindowLongW(msg.hwnd, GWL_STYLE);
        if (!(style & ES_MULTILINE)) {
          SendMessageW(hwnd, WM_KEYDOWN, VK_RETURN, msg.lParam);
          continue;
        }
      }
    }
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }

  if (app.ui.alive) app.ui.alive->store(false);
  if (app.hookThread) {
    if (app.hookTid) PostThreadMessageW(app.hookTid, WM_QUIT, 0, 0);
    WaitForSingleObject(app.hookThread, 2000);
    CloseHandle(app.hookThread);
    app.hookThread = nullptr;
  }
  removeTrayIcon();
  app.ui.clearEdits();
  app.ui.icons.clear();
  app.ui.renderer.shutdown();
  if (app.ui.editFont) DeleteObject(app.ui.editFont);
  if (app.ui.editMonoFont) DeleteObject(app.ui.editMonoFont);
  if (app.ui.editBgBrush) DeleteObject(app.ui.editBgBrush);
  gApp = nullptr;
  CoUninitialize();
  if (hMutex) CloseHandle(hMutex);
  return 0;
}
