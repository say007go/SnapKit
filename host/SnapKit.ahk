#Requires AutoHotkey v2.0
#SingleInstance Force
Persistent
InstallKeybdHook()

#Include lib\Json.ahk
#Include vendor\WebView2\WebView2.ahk

; ============================================================================
; SnapKit — AutoHotkey v2 + WebView2 极致绿色便携宿主
; ============================================================================

global DEFAULT_PANEL_W := 328
global DEFAULT_PANEL_H := 320
global gPanelW := 328
global gPanelH := 320
global gSizeDirty := false
global BASE_DIR := A_IsCompiled ? A_ScriptDir : RegExReplace(A_ScriptDir, "\\host$", "")
global CONFIG_PATH := BASE_DIR "\config.json"
global TOOLS_DIR := BASE_DIR "\tools"
global UI_DIR := BASE_DIR "\ui"
global CACHE_DIR := (EnvGet("LOCALAPPDATA") != "" ? EnvGet("LOCALAPPDATA") : A_Temp) "\SnapKit"
global WEBVIEW_DATA_DIR := CACHE_DIR "\webview"

global gConfig := LoadConfig()
global gPanelGui := ""
global gPanelHwnd := 0
global gWvc := ""
global gWv := ""
global gMsgToken := ""
global gWvCreating := false
global gWvSuspended := false
global gPanelVisible := false
global gBlurPaused := false
global gPinned := false
global gActiveHotkeys := []
global gActiveMouseKey := ""
global gHotkeyPaused := false
global gLastTapMod := ""
global gLastTapTick := 0
global gLastPosX := ""
global gLastPosY := ""
global gPrevHwnd := 0
global gLastContext := Map()
global IDLE_SUSPEND_MS := 3000
global IDLE_DESTROY_MS := 300000

global ALLOWED_ICONS := Map(
    "apps", 1, "flash", 1, "sparkle", 1, "search", 1, "filter", 1, "settings", 1, "wrench", 1,
    "pin", 1, "star", 1, "history", 1, "clock", 1, "calculator", 1, "translate", 1, "info", 1,
    "checkmark-circle", 1, "dismiss-circle", 1,
    "folder", 1, "folder-open", 1, "folder-add", 1, "folder-arrow-up", 1, "folder-arrow-right", 1,
    "folder-zip", 1, "archive", 1, "document", 1, "document-text", 1, "document-copy", 1,
    "document-search", 1, "arrow-export", 1, "arrow-import", 1, "delete", 1, "rename", 1, "open", 1,
    "clipboard", 1, "clipboard-paste", 1, "clipboard-text", 1, "copy", 1, "cut", 1,
    "text-case-title", 1, "text-align-left", 1, "text-bullet-list", 1, "code-text", 1,
    "braces", 1, "number-symbol", 1, "broom", 1,
    "color", 1, "eyedropper", 1, "image", 1, "image-edit", 1, "screenshot", 1, "crop", 1,
    "resize-image", 1, "camera", 1, "play", 1, "speaker", 1,
    "window", 1, "window-apps", 1, "window-dev-tools", 1, "desktop", 1, "terminal", 1,
    "code", 1, "bug", 1, "globe", 1, "link", 1, "qr-code", 1, "lock-closed", 1, "key", 1,
    "arrow-sync", 1, "power", 1
)

try {
    InitPortableDirs()
    InitTrayMenu()
    InitPanelWindow()
    RegisterGlobalHotkey()
} catch as err {
    errMsg := "SnapKit 启动失败:`n" err.Message "`n行号: " err.Line "`n文件: " err.File
    try {
        if !DirExist(CACHE_DIR)
            DirCreate(CACHE_DIR)
        FileAppend(errMsg "`n", CACHE_DIR "\startup.log", "UTF-8")
    }
    MsgBox(errMsg, "SnapKit 错误", "Icon!")
    ExitApp(1)
}

; ============================================================================
; 1. 绿色目录与托盘初始化
; ============================================================================
InitPortableDirs() {
    if !DirExist(TOOLS_DIR)
        DirCreate(TOOLS_DIR)
    if !DirExist(WEBVIEW_DATA_DIR)
        DirCreate(WEBVIEW_DATA_DIR)
}

InitTrayMenu() {
    icoPath := A_IsCompiled ? A_ScriptFullPath : (BASE_DIR "\host\snapkit.ico")
    if FileExist(icoPath)
        try TraySetIcon(icoPath)
    A_IconTip := "SnapKit"
    A_TrayMenu.Delete()
    A_TrayMenu.Add("打开 SnapKit", (*) => TogglePanel())
    A_TrayMenu.Add("打开插件目录", (*) => Run('explorer.exe "' TOOLS_DIR '"'))
    A_TrayMenu.Add("刷新插件列表", (*) => (gWv ? PushHostEvent("snapkit://tools-updated", "") : ""))
    A_TrayMenu.Add("打开调试工具", (*) => OpenDevToolsSafe())
    A_TrayMenu.Add()
    A_TrayMenu.Add("退出", (*) => ExitApp())
    A_TrayMenu.Default := "打开 SnapKit"
}

; ============================================================================
; 2. 创建 Win11 Acrylic 浮窗与便携 WebView2
; ============================================================================
InitPanelWindow() {
    global gPanelGui, gPanelHwnd, gPanelW, gPanelH, gLastPosX, gLastPosY, gConfig
    gPanelW := Max(280, Integer(gConfig.Get("panelWidth", DEFAULT_PANEL_W)))
    gPanelH := Max(260, Integer(gConfig.Get("panelHeight", DEFAULT_PANEL_H)))
    if gConfig.Has("panelX") && gConfig.Has("panelY") {
        gLastPosX := Integer(gConfig["panelX"])
        gLastPosY := Integer(gConfig["panelY"])
    }

    ; Pure borderless Win11 window (no +Resize / WS_THICKFRAME, so zero outer thick border ever)
    gPanelGui := Gui("-Caption +AlwaysOnTop +ToolWindow", "SnapKit")
    gPanelHwnd := gPanelGui.Hwnd
    gPanelGui.MarginX := 0
    gPanelGui.MarginY := 0
    gPanelGui.BackColor := "000000"
    gPanelGui.Show("w" gPanelW " h" gPanelH " Hide")

    ApplyWin11Style(gPanelHwnd)

    ; Auto-hide on blur & clean exit
    OnMessage(0x0006, OnWindowActivate)
    OnExit(OnAppExit)

    ; L0 Cold-start: defer WebView2 creation until first panel open, keeping startup RAM minimal (~3-6 MB)
    TrimSelfMemory()
}

EnsureWebViewReady() {
    global gPanelHwnd, gWvc, gWv, gMsgToken, gWvCreating, gWvSuspended
    if gWvc && gWv
        return true
    if gWvCreating
        return false

    gWvCreating := true
    try {
        dllPath := BASE_DIR "\host\vendor\WebView2\64bit\WebView2Loader.dll"
        if !FileExist(dllPath) {
            dllPath := WEBVIEW_DATA_DIR "\WebView2Loader.dll"
            if !FileExist(dllPath)
                FileInstall("vendor\WebView2\64bit\WebView2Loader.dll", WEBVIEW_DATA_DIR "\WebView2Loader.dll", 1)
        }

        ; Lean Chromium args: disable GPU process (~85MB saving), extensions, background services, and cap V8 heap
        opts := {
            AdditionalBrowserArguments: "--disable-gpu --disable-gpu-compositing --disable-extensions --disable-background-networking --disable-component-update --disable-sync --disable-translate --disable-spell-checking --disable-features=msSmartScreenProtection,Translate,OptimizationHints,MediaRouter,CalculateNativeWinOcclusion --renderer-process-limit=1 --js-flags=--max-old-space-size=32",
            AllowSingleSignOnUsingOSPrimaryAccount: false,
            IsCustomCrashReportingEnabled: true,
            EnableTrackingPrevention: false,
            AreBrowserExtensionsEnabled: false
        }

        gWvc := WebView2.CreateControllerAsync(gPanelHwnd, opts, WEBVIEW_DATA_DIR, "", dllPath).await2()
        gWv := gWvc.CoreWebView2
        gWvc.DefaultBackgroundColor := 0x00000000 ; transparent for Win11 Acrylic
        gWvc.Fill()
        gWvc.IsVisible := true

        try {
            s := gWv.Settings
            s.AreDefaultContextMenusEnabled := false
            s.AreBrowserAcceleratorKeysEnabled := false
            s.IsStatusBarEnabled := false
            s.IsZoomControlEnabled := false
            s.IsBuiltInErrorPageEnabled := false
            s.IsSwipeNavigationEnabled := false
            s.IsPinchZoomEnabled := false
            s.IsGeneralAutofillEnabled := false
            s.IsPasswordAutosaveEnabled := false
        }

        ; Map virtual host https://snapkit.local/ -> ui/ (zero-build native ES Modules)
        gWv.SetVirtualHostNameToFolderMapping("snapkit.local", UI_DIR, 1)
        gMsgToken := gWv.WebMessageReceived(OnWebMessage)
        gWv.Navigate("https://snapkit.local/index.html")
        gWvSuspended := false
        return true
    } finally {
        gWvCreating := false
    }
}

OpenDevToolsSafe() {
    global gWv
    if !gWv
        ShowPanelAtCursor()
    if gWv
        try gWv.OpenDevToolsWindow()
}

SuspendWebView() {
    global gPanelVisible, gBlurPaused, gWv, gWvSuspended
    if gPanelVisible || gBlurPaused || !gWv
        return
    try gWv.MemoryUsageTargetLevel := 1 ; COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_LOW
    try {
        gWv.TrySuspendAsync()
        gWvSuspended := true
    }
    TrimSelfMemory()
}

DestroyWebViewIfIdle() {
    global gPanelVisible, gBlurPaused, gPinned, gWvc, gWv, gMsgToken, gWvSuspended
    if gPanelVisible || gBlurPaused || gPinned || !gWvc
        return
    try gWvc.Close()
    gWvc := ""
    gWv := ""
    gMsgToken := ""
    gWvSuspended := false
    TrimSelfMemory()
}

TrimSelfMemory() {
    try DllCall("psapi\EmptyWorkingSet", "ptr", DllCall("kernel32\GetCurrentProcess", "ptr"))
}

OnAppExit(*) {
    global gWvc
    SetTimer(SuspendWebView, 0)
    SetTimer(DestroyWebViewIfIdle, 0)
    OnMessage(0x0006, OnWindowActivate, 0)
    if IsSet(gWvc) && gWvc
        try gWvc.Close()
}

DoEdgeResize(edge) {
    global gPanelHwnd, gWvc, gPanelW, gPanelH, gLastPosX, gLastPosY, gSizeDirty
    if !IsSet(gPanelHwnd) || !gPanelHwnd
        return

    CoordMode("Mouse", "Screen")
    MouseGetPos(&startMx, &startMy)
    WinGetPos(&startX, &startY, &startW, &startH, "ahk_id " gPanelHwnd)

    scale := A_ScreenDPI / 96.0
    minW := Round(280 * scale)
    minH := Round(260 * scale)
    lastX := startX, lastY := startY, lastW := startW, lastH := startH

    ; edge: 10=L, 11=R, 12=T, 13=TL, 14=TR, 15=B, 16=BL, 17=BR
    hasL := (edge = 10 || edge = 13 || edge = 16)
    hasR := (edge = 11 || edge = 14 || edge = 17)
    hasT := (edge = 12 || edge = 13 || edge = 14)
    hasB := (edge = 15 || edge = 16 || edge = 17)

    while GetKeyState("LButton", "P") {
        MouseGetPos(&mx, &my)
        dx := mx - startMx
        dy := my - startMy

        nx := startX, ny := startY, nw := startW, nh := startH
        if hasR
            nw := Max(minW, startW + dx)
        if hasL {
            nw := Max(minW, startW - dx)
            nx := startX + (startW - nw)
        }
        if hasB
            nh := Max(minH, startH + dy)
        if hasT {
            nh := Max(minH, startH - dy)
            ny := startY + (startH - nh)
        }

        if nx != lastX || ny != lastY || nw != lastW || nh != lastH {
            DllCall("user32\MoveWindow", "ptr", gPanelHwnd, "int", nx, "int", ny, "int", nw, "int", nh, "int", 1)
            if IsSet(gWvc) && gWvc
                try gWvc.Fill()
            lastX := nx, lastY := ny, lastW := nw, lastH := nh
        }
        Sleep(8)
    }

    if lastW != startW || lastH != startH || lastX != startX || lastY != startY {
        gPanelW := Max(280, Round(lastW / scale))
        gPanelH := Max(260, Round(lastH / scale))
        gLastPosX := lastX
        gLastPosY := lastY
        gSizeDirty := true
    }
}

ApplyWin11Style(hwnd) {
    ; Extend DWM glass frame across entire client area for true Win11 Acrylic
    margins := Buffer(16, 0)
    NumPut("int", -1, "int", -1, "int", -1, "int", -1, margins)
    DllCall("dwmapi\DwmExtendFrameIntoClientArea", "ptr", hwnd, "ptr", margins)
    ; DWMWA_WINDOW_CORNER_PREFERENCE (33) = DWMWCP_ROUND (2)
    corner := 2
    DllCall("dwmapi\DwmSetWindowAttribute", "ptr", hwnd, "uint", 33, "int*", corner, "uint", 4)
    ; DWMWA_SYSTEMBACKDROP_TYPE (38) = DWMSBT_TRANSIENTWINDOW / Acrylic (3)
    backdrop := 3
    DllCall("dwmapi\DwmSetWindowAttribute", "ptr", hwnd, "uint", 38, "int*", backdrop, "uint", 4)
    ApplyWin11DarkMode(hwnd)
}

ApplyWin11DarkMode(hwnd) {
    global gConfig
    theme := String(gConfig.Get("theme", "system"))
    if theme = "dark"
        dark := 1
    else if theme = "light"
        dark := 0
    else {
        ; Read Windows AppsUseLightTheme (0 = dark, 1 = light)
        lightVal := 1
        try lightVal := RegRead("HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize", "AppsUseLightTheme")
        dark := (lightVal = 0) ? 1 : 0
    }
    ; DWMWA_USE_IMMERSIVE_DARK_MODE (20)
    DllCall("dwmapi\DwmSetWindowAttribute", "ptr", hwnd, "uint", 20, "int*", dark, "uint", 4)
}

OnWindowActivate(wParam, lParam, msg, hwnd) {
    global gPanelHwnd, gPanelVisible, gBlurPaused, gPinned, gConfig
    if !IsSet(gPanelHwnd) || !gPanelHwnd || !IsSet(gPanelVisible) || !gPanelVisible || gBlurPaused || gPinned || hwnd != gPanelHwnd
        return
    if (wParam & 0xFFFF) = 0 && gConfig.Get("hideOnBlur", true) {
        SetTimer(HidePanel, -60)
    }
}

; ============================================================================
; 3. 全局热键、鼠标触发、开机自启与面板显隐定位
; ============================================================================
RegisterGlobalHotkey(throwOnError := false) {
    global gConfig, gActiveHotkeys, gActiveMouseKey, gHotkeyPaused, gLastTapMod, gLastTapTick

    prevHotkeys := gActiveHotkeys
    prevMouseKey := gActiveMouseKey

    for hk in gActiveHotkeys {
        try Hotkey(hk, "Off")
    }
    gActiveHotkeys := []
    gHotkeyPaused := false
    gLastTapMod := ""
    gLastTapTick := 0

    if gActiveMouseKey != "" {
        try Hotkey(gActiveMouseKey, "Off")
        gActiveMouseKey := ""
    }

    rawHk := String(gConfig.Get("hotkey", "Alt+Space"))
    doubleMod := ParseDoubleTapModifier(rawHk)
    if doubleMod != "" {
        specs := GetDoubleTapSpecs(doubleMod)
        registered := []
        try {
            for spec in specs {
                Hotkey(spec, (*) => OnDoubleTapModifier(doubleMod), "On")
                registered.Push(spec)
            }
            gActiveHotkeys := registered
        } catch {
            for spec in registered
                try Hotkey(spec, "Off")
            RestoreHotkeys(prevHotkeys)
            if throwOnError
                throw Error("双击修饰键注册失败: " rawHk)
        }
    } else {
        hk := ConvertHotkeyToAhk(rawHk)
        if hk != "" {
            try {
                Hotkey(hk, (*) => TriggerToggle(), "On")
                gActiveHotkeys := [hk]
            } catch {
                RestoreHotkeys(prevHotkeys)
                if throwOnError
                    throw Error("快捷键注册失败（可能被占用或格式不支持）: " rawHk)
            }
        }
    }

    mouseKey := String(gConfig.Get("mouseTrigger", "none"))
    if mouseKey = "MButton" || mouseKey = "XButton1" || mouseKey = "XButton2" {
        triggerSpec := "~" mouseKey
        try {
            Hotkey(triggerSpec, (*) => OnMouseTrigger(mouseKey), "On")
            gActiveMouseKey := triggerSpec
        } catch {
            if prevMouseKey != "" {
                try {
                    Hotkey(prevMouseKey, (*) => OnMouseTrigger(SubStr(prevMouseKey, 2)), "On")
                    gActiveMouseKey := prevMouseKey
                }
            }
            if throwOnError
                throw Error("鼠标触发注册失败: " mouseKey)
        }
    }

    SyncStartupShortcut(!!gConfig.Get("launchAtStartup", false))
}

RestoreHotkeys(hotkeys) {
    global gActiveHotkeys
    restored := []
    for hk in hotkeys {
        try {
            Hotkey(hk, "On")
            restored.Push(hk)
        }
    }
    gActiveHotkeys := restored
}

SetHotkeyPaused(paused) {
    global gActiveHotkeys, gHotkeyPaused
    gHotkeyPaused := !!paused
    stateStr := gHotkeyPaused ? "Off" : "On"
    for hk in gActiveHotkeys {
        try Hotkey(hk, stateStr)
    }
}

ParseDoubleTapModifier(str) {
    s := StrLower(Trim(String(str)))
    if s = "ctrl+ctrl" || s = "control+control"
        return "Ctrl"
    if s = "alt+alt"
        return "Alt"
    if s = "shift+shift"
        return "Shift"
    return ""
}

GetDoubleTapSpecs(modName) {
    switch modName {
        case "Ctrl": return ["~LCtrl up", "~RCtrl up"]
        case "Alt": return ["~LAlt up", "~RAlt up"]
        case "Shift": return ["~LShift up", "~RShift up"]
    }
    return []
}

OnDoubleTapModifier(modName) {
    global gHotkeyPaused, gLastTapMod, gLastTapTick
    if gHotkeyPaused
        return

    prior := StrLower(A_PriorKey)
    isCleanTap := false
    if modName = "Ctrl"
        isCleanTap := (prior = "lcontrol" || prior = "rcontrol")
    else if modName = "Alt"
        isCleanTap := (prior = "lalt" || prior = "ralt")
    else if modName = "Shift"
        isCleanTap := (prior = "lshift" || prior = "rshift")

    if !isCleanTap {
        gLastTapMod := ""
        gLastTapTick := 0
        return
    }

    now := A_TickCount
    if gLastTapMod = modName && (now - gLastTapTick) <= 400 {
        gLastTapMod := ""
        gLastTapTick := 0
        TriggerToggle()
    } else {
        gLastTapMod := modName
        gLastTapTick := now
    }
}

OnMouseTrigger(mouseKey) {
    global gConfig
    if gConfig.Get("mouseLongPress", true) {
        ; Hold >= 250ms to trigger SnapKit so normal middle/side clicks remain unaffected
        if KeyWait(mouseKey, "T0.25")
            return
    }
    TriggerToggle()
}

TriggerToggle() {
    global gConfig, gPanelVisible
    if !gPanelVisible && gConfig.Get("ignoreFullscreen", true) {
        hwnd := WinExist("A")
        if IsFullscreenWindow(hwnd)
            return
    }
    TogglePanel()
}

IsFullscreenWindow(hwnd) {
    if !hwnd
        return false
    try {
        cls := WinGetClass("ahk_id " hwnd)
        if cls = "Progman" || cls = "WorkerW" || cls = "Shell_TrayWnd" || cls = "Shell_SecondaryTrayWnd"
            return false
        WinGetPos(&wx, &wy, &ww, &wh, "ahk_id " hwnd)
        if ww <= 0 || wh <= 0
            return false
        cx := wx + (ww / 2)
        cy := wy + (wh / 2)
        count := MonitorGetCount()
        loop count {
            MonitorGet(A_Index, &ml, &mt, &mr, &mb)
            if cx >= ml && cx <= mr && cy >= mt && cy <= mb {
                return (wx <= ml && wy <= mt && (wx + ww) >= mr && (wy + wh) >= mb)
            }
        }
        return (wx <= 0 && wy <= 0 && ww >= A_ScreenWidth && wh >= A_ScreenHeight)
    }
    return false
}

SyncStartupShortcut(enabled) {
    lnkPath := A_Startup "\SnapKit.lnk"
    if !enabled {
        if FileExist(lnkPath)
            try FileDelete(lnkPath)
        return
    }
    targetExe := A_IsCompiled ? A_ScriptFullPath : (BASE_DIR "\host\vendor\AutoHotkey64.exe")
    targetArgs := A_IsCompiled ? "" : ('"' BASE_DIR '\host\SnapKit.ahk"')
    icoPath := A_IsCompiled ? A_ScriptFullPath : (FileExist(BASE_DIR "\host\snapkit.ico") ? (BASE_DIR "\host\snapkit.ico") : "")
    try FileCreateShortcut(targetExe, lnkPath, BASE_DIR, targetArgs, "SnapKit", icoPath)
}

ConvertHotkeyToAhk(str) {
    static keyMap := Map(
        "ArrowUp", "Up",
        "ArrowDown", "Down",
        "ArrowLeft", "Left",
        "ArrowRight", "Right",
        "PageUp", "PgUp",
        "PageDown", "PgDn",
        "Delete", "Del",
        "Insert", "Ins",
        "Backspace", "BS",
        "Escape", "Esc",
        " ", "Space"
    )
    parts := StrSplit(Trim(String(str)), "+")
    if parts.Length = 0
        return ""
    mods := ""
    key := ""
    for i, part in parts {
        p := Trim(part)
        if i < parts.Length {
            switch StrLower(p) {
                case "ctrl", "control": mods .= "^"
                case "alt": mods .= "!"
                case "shift": mods .= "+"
                case "win", "meta": mods .= "#"
            }
        } else {
            key := keyMap.Has(p) ? keyMap[p] : p
        }
    }
    return mods key
}

TogglePanel() {
    global gPanelVisible
    if gPanelVisible {
        HidePanel()
        return
    }
    ShowPanelAtCursor()
}

HidePanel() {
    global gPanelGui, gWvc, gPanelVisible, gLastPosX, gLastPosY, gPanelW, gPanelH, gSizeDirty, gConfig, gHotkeyPaused
    if gHotkeyPaused
        SetHotkeyPaused(false)
    posChanged := false
    if gPanelGui && gPanelVisible {
        try {
            gPanelGui.GetPos(&gx, &gy)
            if gLastPosX != gx || gLastPosY != gy
                posChanged := true
            gLastPosX := gx
            gLastPosY := gy
        }
    }
    if gSizeDirty || posChanged {
        gSizeDirty := false
        gConfig["panelWidth"] := gPanelW
        gConfig["panelHeight"] := gPanelH
        if gLastPosX != "" && gLastPosY != "" {
            gConfig["panelX"] := gLastPosX
            gConfig["panelY"] := gLastPosY
        }
        try SaveConfig(gConfig)
    }
    gPanelVisible := false
    if gWvc
        try gWvc.IsVisible := false
    if gPanelGui
        gPanelGui.Hide()
    ; Schedule L2 quick suspend (3s) and L3 deep idle release (5m)
    SetTimer(SuspendWebView, -IDLE_SUSPEND_MS)
    SetTimer(DestroyWebViewIfIdle, -IDLE_DESTROY_MS)
}

ShowPanelAtCursor() {
    global gPanelGui, gWvc, gWv, gWvSuspended, gPanelVisible, gBlurPaused, gPrevHwnd, gLastContext, gConfig, gLastPosX, gLastPosY, gPanelW, gPanelH

    SetTimer(SuspendWebView, 0)
    SetTimer(DestroyWebViewIfIdle, 0)

    activeHwnd := WinExist("A")
    gPrevHwnd := (activeHwnd && activeHwnd != gPanelHwnd) ? activeHwnd : 0
    gLastContext := CaptureForegroundContext(gPrevHwnd)

    scale := A_ScreenDPI / 96.0
    physW := Round(gPanelW * scale)
    physH := Round(gPanelH * scale)
    mode := String(gConfig.Get("popupPosition", "cursor"))

    if mode = "last" && gLastPosX != "" && gLastPosY != "" {
        pos := ClampToMonitorWorkArea(gLastPosX, gLastPosY, physW, physH)
    } else if mode = "center" {
        MonitorGetWorkArea(, &left, &top, &right, &bottom)
        pos := { x: left + Round((right - left - physW) / 2), y: top + Round((bottom - top - physH) / 2) }
    } else {
        CoordMode("Mouse", "Screen")
        MouseGetPos(&mx, &my)
        pos := ClampToMonitorWorkArea(mx + 12, my + 12, physW, physH)
    }

    gBlurPaused := false
    gPanelGui.Show("x" pos.x " y" pos.y " w" gPanelW " h" gPanelH)

    wasCreated := (gWvc != "" && gWv != "")
    if !wasCreated {
        EnsureWebViewReady()
    } else {
        if gWvSuspended {
            try gWv.Resume()
            gWvSuspended := false
        }
        try gWv.MemoryUsageTargetLevel := 0 ; COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_NORMAL
    }

    if gWvc {
        try gWvc.IsVisible := true
        try gWvc.Fill()
        try gWvc.NotifyParentWindowPositionChanged()
    }
    if wasCreated
        PushHostEvent("snapkit://panel-opened", gLastContext)
    gPanelVisible := true
}

ClampToMonitorWorkArea(x, y, w, h) {
    count := MonitorGetCount()
    loop count {
        MonitorGetWorkArea(A_Index, &left, &top, &right, &bottom)
        if x >= left && x <= right && y >= top && y <= bottom {
            if x + w > right
                x := Max(left, x - w - 24)
            if y + h > bottom
                y := Max(top, y - h - 24)
            x := Max(left, Min(x, right - w))
            y := Max(top, Min(y, bottom - h))
            return { x: x, y: y }
        }
    }
    ; Fallback to primary monitor work area if saved coordinates are off-screen (e.g. disconnected monitor)
    MonitorGetWorkArea(, &left, &top, &right, &bottom)
    x := Max(left, Min(x, right - w))
    y := Max(top, Min(y, bottom - h))
    return { x: x, y: y }
}

; ============================================================================
; 4. 前景窗口与 Windows 资源管理器 Shell COM 上下文采集
; ============================================================================
CaptureForegroundContext(hwnd) {
    ctx := Map(
        "appName", "",
        "appPath", Json.Null(),
        "windowTitle", "",
        "explorerDir", Json.Null(),
        "files", [],
        "selection", "",
        "clipboard", A_Clipboard
    )
    if !hwnd
        return ctx

    try ctx["windowTitle"] := WinGetTitle("ahk_id " hwnd)
    try ctx["appName"] := WinGetProcessName("ahk_id " hwnd)
    try ctx["appPath"] := WinGetProcessPath("ahk_id " hwnd)

    if StrLower(ctx["appName"]) = "explorer.exe" {
        exp := QueryExplorerWindow(hwnd)
        if exp {
            ctx["explorerDir"] := exp.dir
            ctx["files"] := exp.files
        }
    }
    return ctx
}

QueryExplorerWindow(targetHwnd) {
    try {
        shell := ComObject("Shell.Application")
        activeTab := 0
        try activeTab := ControlGetHwnd("ShellTabWindowClass1", "ahk_id " targetHwnd)

        for win in shell.Windows {
            if win.HWND != targetHwnd
                continue
            ; Win11 multi-tab: match active tab if available
            if activeTab {
                try {
                    sp := ComObjQuery(win, "{6D5140C1-7436-11CE-8034-00AA006009FA}")
                    sb := ComObjQuery(sp, "{4C96BE40-915C-11CF-99D3-00AA004AE837}", "{000214E2-0000-0000-C000-000000000046}")
                    tabHwnd := 0
                    ComCall(3, sb, "ptr*", &tabHwnd)
                    if tabHwnd && tabHwnd != activeTab
                        continue
                }
            }

            dirPath := win.Document.Folder.Self.Path
            selected := []
            for item in win.Document.SelectedItems {
                selected.Push(item.Path)
            }
            return { dir: dirPath, files: selected }
        }
    }
    return ""
}

SelectExplorerItems(targetHwnd, fileNames) {
    if !targetHwnd
        throw Error("未记录到活动资源管理器窗口")

    nameSet := Map()
    for n in fileNames
        nameSet[StrLower(String(n))] := true

    shell := ComObject("Shell.Application")
    activeTab := 0
    try activeTab := ControlGetHwnd("ShellTabWindowClass1", "ahk_id " targetHwnd)

    for win in shell.Windows {
        if win.HWND != targetHwnd
            continue
        if activeTab {
            try {
                sp := ComObjQuery(win, "{6D5140C1-7436-11CE-8034-00AA006009FA}")
                sb := ComObjQuery(sp, "{4C96BE40-915C-11CF-99D3-00AA004AE837}", "{000214E2-0000-0000-C000-000000000046}")
                tabHwnd := 0
                ComCall(3, sb, "ptr*", &tabHwnd)
                if tabHwnd && tabHwnd != activeTab
                    continue
            }
        }

        doc := win.Document
        first := true
        for item in doc.Folder.Items {
            SplitPath(item.Path, &fileName)
            if nameSet.Has(StrLower(fileName)) {
                ; SVSI_SELECT (1) | SVSI_DESELECTOTHERS (4) | SVSI_ENSUREVISIBLE (8)
                flags := first ? (1 | 4 | 8) : 1
                doc.SelectItem(item, flags)
                first := false
            }
        }
        try WinActivate("ahk_id " targetHwnd)
        return true
    }
    throw Error("未找到对应的资源管理器窗口")
}

; ============================================================================
; 5. 配置读取与插件扫描校验
; ============================================================================
LoadConfig() {
    defaults := Map(
        "hotkey", "Alt+Space",
        "mouseTrigger", "none",
        "mouseLongPress", Json.Bool(true),
        "ignoreFullscreen", Json.Bool(true),
        "popupPosition", "cursor",
        "theme", "system",
        "columns", 3,
        "hideOnBlur", Json.Bool(true),
        "launchAtStartup", Json.Bool(false),
        "showGlobalWhenContextMatches", Json.Bool(true)
    )
    if !FileExist(CONFIG_PATH) {
        SaveConfig(defaults)
        return defaults
    }
    try {
        raw := FileRead(CONFIG_PATH, "UTF-8")
        parsed := Json.Parse(raw)
        if parsed is Map
            return parsed
    }
    return defaults
}

SaveConfig(cfg) {
    boolKeys := ["hideOnBlur", "ignoreFullscreen", "launchAtStartup", "mouseLongPress", "showGlobalWhenContextMatches"]
    out := Map()
    for k, v in cfg
        out[k] := v
    for bk in boolKeys {
        if out.Has(bk) && !(out[bk] is Json.Bool)
            out[bk] := Json.Bool(!!out[bk])
    }
    if FileExist(CONFIG_PATH)
        FileDelete(CONFIG_PATH)
    FileAppend(Json.Stringify(out), CONFIG_PATH, "UTF-8-RAW")
}

LoadAllTools() {
    tools := []
    errLogPath := CACHE_DIR "\plugin-errors.log"
    errors := []
    if !DirExist(TOOLS_DIR)
        return tools

    loop files, TOOLS_DIR "\*", "D" {
        folderName := A_LoopFileName
        if SubStr(folderName, 1, 1) = "_" || SubStr(folderName, 1, 1) = "."
            continue

        manifestPath := A_LoopFileFullPath "\tool.json"
        mainPath := A_LoopFileFullPath "\main.js"
        if !FileExist(manifestPath) || !FileExist(mainPath) {
            errors.Push("[" folderName "] 缺少 tool.json 或 main.js")
            continue
        }

        try {
            manifest := Json.Parse(FileRead(manifestPath, "UTF-8"))
            reason := ValidateManifestReason(folderName, manifest)
            if reason != "" {
                errors.Push("[" folderName "] " reason)
                continue
            }
            code := FileRead(mainPath, "UTF-8")
            tools.Push(Map("manifest", manifest, "code", code))
        } catch as err {
            errors.Push("[" folderName "] 解析失败: " err.Message)
            continue
        }
    }

    if errors.Length > 0 {
        try {
            if !DirExist(CACHE_DIR)
                DirCreate(CACHE_DIR)
            if FileExist(errLogPath)
                FileDelete(errLogPath)
            logText := "SnapKit 插件加载错误 (" FormatTime(, "yyyy-MM-dd HH:mm:ss") "):`r`n"
            for e in errors
                logText .= "- " e "`r`n"
            FileAppend(logText, errLogPath, "UTF-8")
        }
    } else if FileExist(errLogPath) {
        try FileDelete(errLogPath)
    }
    return tools
}

ValidateManifestReason(folderName, manifest) {
    if !(manifest is Map)
        return "tool.json 根节点不是有效 JSON 对象"
    id := manifest.Get("id", "")
    name := manifest.Get("name", "")
    icon := manifest.Get("icon", "")
    mode := manifest.Get("mode", "")
    apps := manifest.Get("apps", "")

    if id != folderName || !RegExMatch(id, "^[a-z0-9]+(-[a-z0-9]+)*$")
        return "id 必须与文件夹名一致且为 kebab-case（当前: " id "）"
    if Trim(String(name)) = ""
        return "缺少插件名称 name"
    if !ALLOWED_ICONS.Has(icon)
        return "图标不在官方 Fluent 白名单中（当前: " icon "）"
    if !(mode = "action" || mode = "form" || mode = "view")
        return "mode 必须为 action / form / view（当前: " mode "）"
    if !(apps is Array) || apps.Length = 0
        return "apps 必须为非空数组"
    if mode = "form" {
        inputs := manifest.Get("inputs", "")
        if !(inputs is Array) || inputs.Length = 0 || inputs.Length > 5
            return "form 模式必须提供 1~5 个 inputs 字段"
    }
    return ""
}

; ============================================================================
; 6. WebView2 RPC 通信分发
; ============================================================================
PushHostEvent(eventName, payload) {
    global gWv
    if !gWv
        return
    msg := Map("event", eventName, "payload", payload)
    gWv.PostWebMessageAsJson(Json.Stringify(msg))
}

SendRpcReply(id, ok, dataOrErr) {
    global gWv
    if !gWv
        return
    msg := ok
        ? Map("id", id, "ok", Json.Bool(true), "data", dataOrErr)
        : Map("id", id, "ok", Json.Bool(false), "error", String(dataOrErr))
    gWv.PostWebMessageAsJson(Json.Stringify(msg))
}

OnWebMessage(sender, args) {
    raw := args.WebMessageAsJson
    try {
        req := Json.Parse(raw)
        id := req.Get("id", "")
        cmd := req.Get("cmd", "")
        cmdArgs := req.Get("args", Map())
        result := DispatchCommand(cmd, cmdArgs)
        SendRpcReply(id, true, result)
    } catch as err {
        id := ""
        try id := Json.Parse(raw).Get("id", "")
        SendRpcReply(id, false, err.Message)
    }
}

DispatchCommand(cmd, a) {
    global gConfig, gPrevHwnd, gPanelGui, gWvc, gPanelVisible, gPinned, gBlurPaused, gPanelW, gPanelH, gLastPosX, gLastPosY

    switch cmd {
        case "cmd_get_config":
            gConfig := LoadConfig()
            return gConfig

        case "cmd_get_context":
            return gLastContext

        case "cmd_get_paths":
            return Map("baseDir", BASE_DIR, "toolsDir", TOOLS_DIR, "cacheDir", CACHE_DIR)

        case "cmd_save_config":
            newCfg := a.Get("config", "")
            if !(newCfg is Map)
                throw Error("无效的配置对象")
            newCfg["panelWidth"] := gPanelW
            newCfg["panelHeight"] := gPanelH
            if gLastPosX != "" && gLastPosY != "" {
                newCfg["panelX"] := gLastPosX
                newCfg["panelY"] := gLastPosY
            }
            prevCfg := gConfig
            gConfig := newCfg
            try {
                RegisterGlobalHotkey(true)
            } catch as err {
                gConfig := prevCfg
                throw err
            }
            SaveConfig(gConfig)
            if gPanelGui
                ApplyWin11DarkMode(gPanelGui.Hwnd)
            return true

        case "cmd_set_pinned":
            gPinned := !!a.Get("pinned", false)
            return true

        case "cmd_open_tools_dir":
            Run('explorer.exe "' TOOLS_DIR '"')
            return true

        case "cmd_open_config_file":
            Run('notepad.exe "' CONFIG_PATH '"')
            return true

        case "cmd_list_tools":
            return LoadAllTools()

        case "cmd_hide_panel":
            HidePanel()
            return true

        case "cmd_start_drag":
            if gPanelGui {
                DllCall("user32\ReleaseCapture")
                PostMessage(0x00A1, 2, 0, gPanelGui.Hwnd) ; WM_NCLBUTTONDOWN + HTCAPTION
            }
            return true

        case "cmd_start_resize":
            edge := Integer(a.Get("edge", 0))
            if gPanelHwnd && edge >= 10 && edge <= 17 {
                SetTimer(() => DoEdgeResize(edge), -1)
            }
            return true

        case "cmd_set_blur_pause":
            gBlurPaused := !!a.Get("paused", false)
            return true

        case "cmd_set_hotkey_pause":
            SetHotkeyPaused(!!a.Get("paused", false))
            return true

        case "cmd_ensure_visible":
            if gPanelGui {
                gPanelGui.Show()
                if gWvc {
                    try gWvc.IsVisible := true
                    try gWvc.Fill()
                }
                gPanelVisible := true
            }
            return true

        case "cmd_clipboard_read":
            return A_Clipboard

        case "cmd_clipboard_write":
            A_Clipboard := String(a.Get("text", ""))
            return true

        case "cmd_fs_list_dir":
            dirPath := String(a.Get("dirPath", ""))
            if !DirExist(dirPath)
                throw Error("目录不存在: " dirPath)
            entries := []
            loop files, dirPath "\*", "FD" {
                isDir := InStr(A_LoopFileAttrib, "D") > 0
                entries.Push(Map(
                    "name", A_LoopFileName,
                    "path", A_LoopFileFullPath,
                    "isDir", Json.Bool(isDir),
                    "size", A_LoopFileSize
                ))
            }
            return entries

        case "cmd_fs_move":
            src := String(a.Get("srcPath", ""))
            dst := String(a.Get("destPath", ""))
            if DirExist(src)
                DirMove(src, dst, "R")
            else
                FileMove(src, dst, false)
            return true

        case "cmd_fs_mkdir":
            DirCreate(String(a.Get("dirPath", "")))
            return true

        case "cmd_fs_exists":
            p := String(a.Get("path", ""))
            return Json.Bool(FileExist(p) != "")

        case "cmd_fs_read_text":
            return FileRead(String(a.Get("path", "")), "UTF-8")

        case "cmd_fs_write_text":
            p := String(a.Get("path", ""))
            if FileExist(p)
                FileDelete(p)
            FileAppend(String(a.Get("content", "")), p, "UTF-8-RAW")
            return true

        case "cmd_trash_path":
            FileRecycle(String(a.Get("path", "")))
            return true

        case "cmd_reveal_in_explorer":
            p := String(a.Get("path", ""))
            Run('explorer.exe /select,"' p '"')
            return true

        case "cmd_explorer_select":
            SelectExplorerItems(gPrevHwnd, a.Get("fileNames", []))
            return true

        case "cmd_pick_path":
            kind := String(a.Get("pathKind", "file"))
            gBlurPaused := true
            selected := ""
            try {
                if kind = "folder"
                    selected := DirSelect(, 3, "选择文件夹")
                else
                    selected := FileSelect(1, , "选择文件")
            } finally {
                gBlurPaused := false
            }
            if gPanelGui {
                gPanelGui.Show()
                if gWvc {
                    try gWvc.IsVisible := true
                    try gWvc.Fill()
                }
                gPanelVisible := true
            }
            return selected

        case "cmd_pick_color_fallback":
            CoordMode("Mouse", "Screen")
            CoordMode("Pixel", "Screen")
            MouseGetPos(&mx, &my)
            hex := PixelGetColor(mx, my)
            return "#" SubStr(hex, 3)

        case "cmd_exec":
            return RunHiddenCommand(
                String(a.Get("command", "")),
                a.Get("args", []),
                a.Get("cwd", "")
            )

        case "cmd_open_url":
            Run(String(a.Get("url", "")))
            return true

        case "cmd_send_keys":
            HidePanel()
            if gPrevHwnd
                try WinActivate("ahk_id " gPrevHwnd)
            Sleep(30)
            Send(String(a.Get("shortcut", "")))
            return true

        case "cmd_paste_text":
            A_Clipboard := String(a.Get("text", ""))
            HidePanel()
            if gPrevHwnd
                try WinActivate("ahk_id " gPrevHwnd)
            Sleep(30)
            Send("^v")
            return true

        default:
            throw Error("未知宿主命令: " cmd)
    }
}

RunHiddenCommand(command, args, cwd := "") {
    static seq := 0
    seq += 1
    cmdLine := QuoteArg(command)
    if args is Array {
        for arg in args
            cmdLine .= " " QuoteArg(String(arg))
    }

    tag := A_TickCount "_" seq
    tmpOut := A_Temp "\snapkit_out_" tag ".txt"
    tmpErr := A_Temp "\snapkit_err_" tag ".txt"
    fullCmd := A_ComSpec ' /c "chcp 65001 >nul && ' cmdLine ' > "' tmpOut '" 2> "' tmpErr '""'

    exitCode := RunWait(fullCmd, cwd != "" ? cwd : BASE_DIR, "Hide")
    stdout := FileExist(tmpOut) ? FileRead(tmpOut, "UTF-8") : ""
    stderr := FileExist(tmpErr) ? FileRead(tmpErr, "UTF-8") : ""
    try FileDelete(tmpOut)
    try FileDelete(tmpErr)

    return Map("code", exitCode, "stdout", stdout, "stderr", stderr)
}

QuoteArg(s) {
    if s = ""
        return '""'
    if !RegExMatch(s, '[\s"&()^%;,|<>]')
        return s
    return '"' StrReplace(s, '"', '\"') '"'
}
