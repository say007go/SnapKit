#include "core.hpp"
#include "d2d.hpp"
#include "js_engine.hpp"
#include "sys.hpp"
#include "ui.hpp"

#include <commctrl.h>
#include <windowsx.h>
#include <shellapi.h>

namespace {

using namespace sk;

constexpr UINT WM_APP_TRAY = WM_APP + 1;
constexpr UINT WM_APP_TRIGGER = WM_APP + 2;

constexpr UINT_PTR TIMER_TOAST = 9001;
constexpr UINT_PTR TIMER_BLUR_HIDE = 9002;
constexpr UINT_PTR TIMER_MOUSE_LONGPRESS = 9003;
constexpr UINT_PTR TIMER_HOTKEY_SINGLE_COMMIT = 9004;
constexpr UINT_PTR TIMER_TOOLTIP = 9005;

constexpr UINT ID_TRAY_OPEN = 1001;
constexpr UINT ID_TRAY_TOOLS = 1002;
constexpr UINT ID_TRAY_RELOAD = 1003;
constexpr UINT ID_TRAY_EXIT = 1004;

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

  HHOOK kbHook = nullptr;
  HHOOK mouseHook = nullptr;

  // Single/double-tap modifier tracking in WH_KEYBOARD_LL
  int dtDownMod = 0;
  bool dtOtherKeyPressed = false;
  ULONGLONG dtDownTick = 0;
  int dtLastTapMod = 0;
  ULONGLONG dtLastTapTick = 0;

  // Combo hotkey repeat suppression
  UINT comboHeldVk = 0;

  // Hotkey recording modifier tracking
  int recModDown = 0;
  bool recModDirty = false;

  // Mouse trigger tracking (strict DOWN/UP pairing in WH_MOUSE_LL)
  bool mouseBtnDown = false;
  bool mouseLongConsumed = false;
  bool mouseForwardedDown = false;
  bool mouseSwallowUp = false;
  std::string mouseActiveTrigger;
  POINT mouseDownPt{};
  bool trackingMouseLeave = false;
};

AppState *gApp = nullptr;

void updateParsedHotkey() {
  if (!gApp) return;
  gApp->parsedHotkey = parseHotkeyString(gApp->config.hotkey);
  gApp->dtDownMod = 0;
  gApp->dtOtherKeyPressed = false;
  gApp->dtDownTick = 0;
  gApp->dtLastTapMod = 0;
  gApp->dtLastTapTick = 0;
  gApp->comboHeldVk = 0;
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
  // Release D2D render target + trim working set for ultra-low background RAM (~2-3 MB)
  gApp->ui.renderer.releaseTarget();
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
  if (!gApp || !gApp->hwnd) return;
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
  gApp->ui.context = sys::captureForegroundContext(prev);
  gApp->ui.setView(ui::ViewKind::Home);

  // Determine target position & DPI-scaled size
  POINT cursorPt{};
  GetCursorPos(&cursorPt);
  HMONITOR hm = MonitorFromPoint(cursorPt, MONITOR_DEFAULTTONEAREST);
  MONITORINFO mi{sizeof(mi)};
  GetMonitorInfoW(hm, &mi);

  float scale = getMonitorDpi(hm, gApp->hwnd) / 96.f;
  int wPx = std::max(280, (int)std::round(gApp->config.panelWidth * scale));
  int hPx = std::max(260, (int)std::round(gApp->config.panelHeight * scale));

  int x = 0, y = 0;
  if (gApp->config.popupPosition == "center") {
    x = mi.rcWork.left + (mi.rcWork.right - mi.rcWork.left - wPx) / 2;
    y = mi.rcWork.top + (mi.rcWork.bottom - mi.rcWork.top - hPx) / 2;
  } else if (gApp->config.popupPosition == "last" && gApp->config.hasPos &&
             gApp->config.panelX >= -30000 && gApp->config.panelY >= -30000) {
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
// Low-Level Keyboard & Mouse Hooks
// ============================================================================
LRESULT CALLBACK lowLevelKeyboardProc(int nCode, WPARAM wp, LPARAM lp) {
  if (nCode == HC_ACTION && gApp && !gApp->ui.recordingHotkey && !gApp->ui.blurPaused &&
      gApp->parsedHotkey.valid) {
    auto *kb = (KBDLLHOOKSTRUCT *)lp;
    if (!(kb->flags & LLKHF_INJECTED)) {
      bool isDown = (wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN);
      bool isUp = (wp == WM_KEYUP || wp == WM_SYSKEYUP);
      UINT vk = kb->vkCode;
      int mk = modKindFromVk(vk);

      if (gApp->parsedHotkey.isSingleTap) {
        int targetMod = gApp->parsedHotkey.tapMod;
        if (isDown) {
          if (mk == targetMod) {
            if (gApp->dtDownMod != targetMod) {
              gApp->dtDownMod = targetMod;
              gApp->dtOtherKeyPressed = false;
              gApp->dtDownTick = GetTickCount64();
            }
          } else {
            gApp->dtOtherKeyPressed = true;
          }
        } else if (isUp && mk == targetMod) {
          if (gApp->dtDownMod == targetMod && !gApp->dtOtherKeyPressed &&
              (GetTickCount64() - gApp->dtDownTick) <= 600) {
            PostMessageW(gApp->hwnd, WM_APP_TRIGGER, 1, 0);
          }
          gApp->dtDownMod = 0;
          gApp->dtOtherKeyPressed = false;
        }
      } else if (gApp->parsedHotkey.isDoubleTap) {
        int targetMod = gApp->parsedHotkey.tapMod;
        if (isDown) {
          if (mk == targetMod) {
            if (gApp->dtDownMod != targetMod) {
              gApp->dtDownMod = targetMod;
              gApp->dtOtherKeyPressed = false;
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
              PostMessageW(gApp->hwnd, WM_APP_TRIGGER, 1, 0);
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
      } else if (isDown && vk == gApp->parsedHotkey.mainVk) {
        if (gApp->comboHeldVk == vk) {
          return 1; // Suppress auto-repeat while combo key is held
        }
        bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
        bool alt = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
        bool shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
        bool win = ((GetAsyncKeyState(VK_LWIN) & 0x8000) != 0) ||
                   ((GetAsyncKeyState(VK_RWIN) & 0x8000) != 0);
        if (ctrl == gApp->parsedHotkey.reqCtrl && alt == gApp->parsedHotkey.reqAlt &&
            shift == gApp->parsedHotkey.reqShift && win == gApp->parsedHotkey.reqWin) {
          gApp->comboHeldVk = vk;
          PostMessageW(gApp->hwnd, WM_APP_TRIGGER, 1, 0);
          return 1; // Swallow matched combo
        }
      }
    }
  }
  return CallNextHookEx(nullptr, nCode, wp, lp);
}

void injectMouseTrigger(const std::string &trigger, bool sendDown, bool sendUp) {
  INPUT in[2]{};
  UINT n = 0;
  DWORD downFlag = 0, upFlag = 0, xData = 0;
  if (trigger == "MButton") {
    downFlag = MOUSEEVENTF_MIDDLEDOWN;
    upFlag = MOUSEEVENTF_MIDDLEUP;
  } else if (trigger == "XButton1") {
    downFlag = MOUSEEVENTF_XDOWN;
    upFlag = MOUSEEVENTF_XUP;
    xData = XBUTTON1;
  } else if (trigger == "XButton2") {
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

bool matchMouseEvent(const std::string &mt, WPARAM wp, const MSLLHOOKSTRUCT *ms,
                     bool &isDown, bool &isUp) {
  isDown = false;
  isUp = false;
  if (mt == "MButton") {
    isDown = (wp == WM_MBUTTONDOWN);
    isUp = (wp == WM_MBUTTONUP);
  } else if (mt == "XButton1") {
    WORD xb = HIWORD(ms->mouseData);
    isDown = (wp == WM_XBUTTONDOWN && xb == XBUTTON1);
    isUp = (wp == WM_XBUTTONUP && xb == XBUTTON1);
  } else if (mt == "XButton2") {
    WORD xb = HIWORD(ms->mouseData);
    isDown = (wp == WM_XBUTTONDOWN && xb == XBUTTON2);
    isUp = (wp == WM_XBUTTONUP && xb == XBUTTON2);
  }
  return isDown || isUp;
}

LRESULT CALLBACK lowLevelMouseProc(int nCode, WPARAM wp, LPARAM lp) {
  if (nCode == HC_ACTION && gApp) {
    auto *ms = (MSLLHOOKSTRUCT *)lp;
    if (!(ms->flags & LLMHF_INJECTED)) {
      if (!gApp->ui.recordingHotkey && !gApp->ui.blurPaused && gApp->dtDownMod != 0 &&
          (wp == WM_LBUTTONDOWN || wp == WM_RBUTTONDOWN || wp == WM_MBUTTONDOWN ||
           wp == WM_XBUTTONDOWN || wp == WM_MOUSEWHEEL || wp == WM_MOUSEHWHEEL)) {
        gApp->dtOtherKeyPressed = true;
        gApp->dtLastTapMod = 0;
      }

      // 1. Always finish any in-flight tracked button press so DOWN/UP stay strictly paired
      if (gApp->mouseBtnDown || gApp->mouseSwallowUp) {
        const std::string &activeMt =
            !gApp->mouseActiveTrigger.empty() ? gApp->mouseActiveTrigger : gApp->config.mouseTrigger;

        // If user starts dragging before long-press fires, forward DOWN immediately for native drag
        if (gApp->mouseBtnDown && !gApp->mouseLongConsumed && !gApp->mouseForwardedDown &&
            wp == WM_MOUSEMOVE) {
          int dx = ms->pt.x - gApp->mouseDownPt.x;
          int dy = ms->pt.y - gApp->mouseDownPt.y;
          if (dx * dx + dy * dy > 144) { // > 12px drag threshold
            KillTimer(gApp->hwnd, TIMER_MOUSE_LONGPRESS);
            gApp->mouseForwardedDown = true;
            injectMouseTrigger(activeMt, true, false);
          }
        }

        bool isDown = false, isUp = false;
        if (matchMouseEvent(activeMt, wp, ms, isDown, isUp) && isUp) {
          if (gApp->mouseSwallowUp) {
            gApp->mouseSwallowUp = false;
            gApp->mouseActiveTrigger.clear();
            return 1; // Paired swallow with short-press DOWN
          }
          if (gApp->mouseBtnDown) {
            bool consumed = gApp->mouseLongConsumed;
            bool forwarded = gApp->mouseForwardedDown;
            std::string trig = activeMt;
            gApp->mouseBtnDown = false;
            gApp->mouseLongConsumed = false;
            gApp->mouseForwardedDown = false;
            gApp->mouseActiveTrigger.clear();
            KillTimer(gApp->hwnd, TIMER_MOUSE_LONGPRESS);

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

      // 2. Start new mouse trigger only when not recording hotkey / not in modal blurPaused
      if (!gApp->ui.recordingHotkey && !gApp->ui.blurPaused &&
          gApp->config.mouseTrigger != "none") {
        bool matchDown = false, matchUp = false;
        matchMouseEvent(gApp->config.mouseTrigger, wp, ms, matchDown, matchUp);
        if (matchDown) {
          if (gApp->config.mouseLongPress) {
            gApp->mouseBtnDown = true;
            gApp->mouseLongConsumed = false;
            gApp->mouseForwardedDown = false;
            gApp->mouseSwallowUp = false;
            gApp->mouseActiveTrigger = gApp->config.mouseTrigger;
            gApp->mouseDownPt = ms->pt;
            SetTimer(gApp->hwnd, TIMER_MOUSE_LONGPRESS, 250, nullptr);
            return 1; // Swallow DOWN; either long-press consumes both or short-click replays pair
          } else {
            gApp->mouseSwallowUp = true;
            gApp->mouseActiveTrigger = gApp->config.mouseTrigger;
            PostMessageW(gApp->hwnd, WM_APP_TRIGGER, 1, 0);
            return 1; // Swallow DOWN; matching UP will also be swallowed
          }
        }
      }
    }
  }
  return CallNextHookEx(nullptr, nCode, wp, lp);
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
  AppendMenuW(m, MF_STRING, ID_TRAY_TOOLS, L"打开插件目录");
  AppendMenuW(m, MF_STRING, ID_TRAY_RELOAD, L"刷新插件列表");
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
  } else if (cmd == ID_TRAY_TOOLS) {
    ShellExecuteW(nullptr, L"open", L"explorer.exe",
                  (L"\"" + gApp->ui.toolsDir + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
  } else if (cmd == ID_TRAY_RELOAD) {
    gApp->ui.refreshTools();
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
      } else if (wp == TIMER_MOUSE_LONGPRESS) {
        KillTimer(hwnd, TIMER_MOUSE_LONGPRESS);
        if (gApp->mouseBtnDown && !gApp->mouseForwardedDown) {
          gApp->mouseLongConsumed = true;
          showPanel(true);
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
      if (!gApp->trackingMouseLeave) {
        TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
        TrackMouseEvent(&tme);
        gApp->trackingMouseLeave = true;
      }
      float scale = gApp->ui.getDpi() / 96.f;
      float dipX = GET_X_LPARAM(lp) / scale;
      float dipY = GET_Y_LPARAM(lp) / scale;
      const auto *h = gApp->ui.hitTest(dipX, dipY);
      std::string nid = (h && !h->disabled) ? h->id : "";
      std::string ntip = h ? h->tooltip : "";
      bool needPaint = false;
      if (nid != gApp->ui.hoverId) {
        gApp->ui.hoverId = nid;
        needPaint = true;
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

    case WM_LBUTTONDOWN: {
      if (!gApp) return 0;
      KillTimer(hwnd, TIMER_TOOLTIP);
      gApp->ui.hoverTip.clear();
      gApp->ui.showHoverTip = false;
      SetFocus(hwnd);
      float scale = gApp->ui.getDpi() / 96.f;
      float dipX = GET_X_LPARAM(lp) / scale;
      float dipY = GET_Y_LPARAM(lp) / scale;
      const auto *h = gApp->ui.hitTest(dipX, dipY);
      gApp->ui.pressedId = (h && !h->disabled) ? h->id : "";
      if (!gApp->ui.pressedId.empty()) SetCapture(hwnd);
      return 0;
    }

    case WM_LBUTTONUP: {
      if (!gApp) return 0;
      std::string pid = std::move(gApp->ui.pressedId);
      gApp->ui.pressedId.clear();
      if (GetCapture() == hwnd) ReleaseCapture();
      if (!pid.empty()) {
        float scale = gApp->ui.getDpi() / 96.f;
        float dipX = GET_X_LPARAM(lp) / scale;
        float dipY = GET_Y_LPARAM(lp) / scale;
        const auto *h = gApp->ui.hitTest(dipX, dipY);
        if (h && !h->disabled && h->id == pid) {
          gApp->ui.handleClick(dipX, dipY);
        }
      }
      return 0;
    }

    case WM_CAPTURECHANGED: {
      if (gApp) gApp->ui.pressedId.clear();
      return 0;
    }

    case WM_MOUSEWHEEL: {
      if (!gApp) return 0;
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
        gApp->ui.updateEditScrollBar((HWND)lp);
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
  std::wstring toolsDir = baseDir + L"\\tools";
  std::wstring cacheDir = sys::getCacheDir();
  std::wstring logPath = baseDir + L"\\build_cache\\test-result.txt";

  std::string log;
  auto emit = [&](const std::string &line) {
    log += line + "\n";
  };

  auto tools = loadAllTools(toolsDir, cacheDir);
  emit("[TEST] Loaded " + std::to_string(tools.size()) + " plugins from tools/");
  if (tools.size() < 5) {
    emit("[FAIL] Expected at least 5 built-in plugins, got " + std::to_string(tools.size()));
    writeFileUtf8(logPath, log);
    return 1;
  }

  std::set<std::string> ids;
  for (auto &t : tools) ids.insert(t.manifest.id);
  const char *expected[] = {"color-picker", "dissolve-folder", "filter-files", "open-install-dir", "quick-extract"};
  for (const char *eid : expected) {
    if (!ids.count(eid)) {
      emit(std::string("[FAIL] Missing built-in plugin: ") + eid);
      writeFileUtf8(logPath, log);
      return 1;
    }
  }
  emit("[PASS] All 5 built-in plugins parsed & passed schema validation");

  // 1. Test QuickJS ES Module async execution + view_kv + context + inputs
  js::RuntimeHostCallbacks cb;
  Tool kvTool;
  kvTool.manifest.id = "kv-test";
  kvTool.manifest.name = "KV Test";
  kvTool.code = R"(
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
  SnapResult kvRes = js::executePlugin(kvTool, sc, inps, cb);
  if (!kvRes.ok || kvRes.output.type != "view_kv" || kvRes.output.kvItems.size() != 3 ||
      kvRes.output.kvItems[1].value != "13" || kvRes.output.kvItems[2].value != "fast") {
    emit("[FAIL] ES Module view_kv test failed: ok=" + std::to_string(kvRes.ok) + " msg=" + kvRes.message);
    writeFileUtf8(logPath, log);
    return 1;
  }
  emit("[PASS] QuickJS-NG ES Module async + view_kv + context/inputs verified");

  // 2. Test QuickJS permission denial & grant + fs.listDir
  Tool permTool;
  permTool.manifest.id = "perm-test";
  permTool.manifest.name = "Perm Test";
  permTool.code = R"(
    export async function run({ context, api }) {
      const ok = await api.fs.exists(context.explorerDir);
      const list = await api.fs.listDir(context.explorerDir);
      return { ok: true, output: { type: "toast", message: "exists=" + ok + ",count=" + list.length } };
    }
  )";
  SnapContext psc;
  psc.explorerDir = toUtf8(toolsDir);
  psc.hasExplorerDir = true;
  SnapResult denied = js::executePlugin(permTool, psc, {}, cb);
  if (denied.ok) {
    emit("[FAIL] Expected permission denial without fs.read");
    writeFileUtf8(logPath, log);
    return 1;
  }
  emit("[PASS] Permission denial enforced: " + denied.message);

  permTool.manifest.permissions.insert("fs");
  SnapResult granted = js::executePlugin(permTool, psc, {}, cb);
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
  cOut.hotkey = "Ctrl";
  cOut.launchAtStartup = true;
  cOut.hasPos = true;
  cOut.panelX = 420;
  cOut.panelY = 260;
  cOut.save(tmpCfg);
  Config cIn = Config::load(tmpCfg);
  DeleteFileW(tmpCfg.c_str());
  if (cIn.hotkey != "Ctrl" || !cIn.launchAtStartup || !cIn.hasPos ||
      cIn.panelX != 420 || cIn.panelY != 260) {
    emit("[FAIL] Config save/load round-trip failed");
    writeFileUtf8(logPath, log);
    return 1;
  }
  emit("[PASS] Config save/load round-trip verified");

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
    Tool ft;
    ft.manifest.require.push_back("folders");
    SnapContext fctx;
    fctx.files.push_back(toUtf8(baseDir + L"\\PLUGIN_SPEC.md"));
    auto [okFile, msgFile] = checkRequirements(ft, fctx);
    if (okFile) {
      emit("[FAIL] require:folders should reject plain file");
      writeFileUtf8(logPath, log);
      return 1;
    }
    fctx.files.push_back(toUtf8(toolsDir));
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
  app.ui.toolsDir = baseDir + L"\\tools";
  app.ui.configPath = baseDir + L"\\config.json";
  app.ui.cacheDir = sys::getCacheDir();
  app.ui.config = &app.config;
  app.config = Config::load(app.ui.configPath);
  app.ui.refreshTools();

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
  app.ui.paint();
  app.ui.renderer.releaseTarget();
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
  if (args.find(L"--test") != std::wstring::npos) {
    return runSelfTests();
  }
  if (args.find(L"--smoke") != std::wstring::npos) {
    return runSmokeTest(hInst);
  }

  HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"Local\\SnapKit_SingleInstance_v2");
  if (hMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
    CloseHandle(hMutex);
    return 0;
  }

  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

  INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_STANDARD_CLASSES};
  InitCommonControlsEx(&icc);

  AppState app;
  app.hInst = hInst;
  app.wmTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
  gApp = &app;

  std::wstring baseDir = sys::getExeDir();
  app.ui.baseDir = baseDir;
  app.ui.toolsDir = baseDir + L"\\tools";
  app.ui.configPath = baseDir + L"\\config.json";
  app.ui.cacheDir = sys::getCacheDir();
  app.ui.config = &app.config;

  app.config = Config::load(app.ui.configPath);
  if (!app.config.launchAtStartup && sys::hasStartupShortcut()) {
    app.config.launchAtStartup = true;
    app.config.save(app.ui.configPath);
  }
  sys::syncStartupShortcut(app.config.launchAtStartup);
  updateParsedHotkey();
  app.ui.refreshTools();

  app.ui.onHidePanel = []() { hidePanel(); };
  app.ui.onConfigChanged = []() {
    updateParsedHotkey();
    sys::syncStartupShortcut(gApp->config.launchAtStartup);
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

  app.kbHook = SetWindowsHookExW(WH_KEYBOARD_LL, lowLevelKeyboardProc, hInst, 0);
  app.mouseHook = SetWindowsHookExW(WH_MOUSE_LL, lowLevelMouseProc, hInst, 0);

  // Immediately trim working set on startup (starts hidden in tray at ~2-3 MB)
  sys::trimWorkingSet();

  MSG msg{};
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
    // Allow Escape/Ctrl+A/Enter inside child EDIT controls to behave cleanly
    if (msg.message == WM_KEYDOWN && msg.hwnd != hwnd && IsChild(hwnd, msg.hwnd)) {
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

  if (app.kbHook) UnhookWindowsHookEx(app.kbHook);
  if (app.mouseHook) UnhookWindowsHookEx(app.mouseHook);
  removeTrayIcon();
  app.ui.clearEdits();
  app.ui.renderer.shutdown();
  if (app.ui.editFont) DeleteObject(app.ui.editFont);
  if (app.ui.editBgBrush) DeleteObject(app.ui.editBgBrush);
  gApp = nullptr;
  CoUninitialize();
  if (hMutex) CloseHandle(hMutex);
  return 0;
}
