#pragma once
#include "core.hpp"
#include <commdlg.h>
#include <dwmapi.h>
#include <exdisp.h>
#include <psapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <winver.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <winhttp.h>

#include <cstdlib>
#include <mutex>
#include <unordered_map>

namespace sk::sys {

inline void trimWorkingSet() {
  EmptyWorkingSet(GetCurrentProcess());
}

inline std::wstring getExeDir() {
  wchar_t buf[MAX_PATH]{};
  GetModuleFileNameW(nullptr, buf, MAX_PATH);
  PathRemoveFileSpecW(buf);
  return buf;
}

inline std::wstring getCacheDir() {
  wchar_t buf[MAX_PATH]{};
  if (GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH) > 0) {
    return std::wstring(buf) + L"\\SnapKit";
  }
  GetTempPathW(MAX_PATH, buf);
  return std::wstring(buf) + L"SnapKit";
}

inline bool isSystemDarkMode() {
  DWORD val = 1, sz = sizeof(val);
  if (RegGetValueW(HKEY_CURRENT_USER,
                   L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                   L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &val, &sz) == ERROR_SUCCESS) {
    return val == 0;
  }
  return false;
}

// ============================================================================
// Clipboard
// ============================================================================
inline bool openClipboardWithRetry() {
  for (int i = 0; i < 4; ++i) {
    if (OpenClipboard(nullptr)) return true;
    Sleep(10);
  }
  return false;
}

inline std::string clipboardRead(size_t maxChars = 0) {
  if (!IsClipboardFormatAvailable(CF_UNICODETEXT)) return {};
  if (!openClipboardWithRetry()) return {};
  std::string out;
  if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
    if (auto *p = (const wchar_t *)GlobalLock(h)) {
      if (maxChars > 0) {
        size_t len = wcsnlen(p, maxChars);
        out = toUtf8(std::wstring(p, len));
      } else {
        out = toUtf8(p);
      }
      GlobalUnlock(h);
    }
  }
  CloseClipboard();
  return out;
}

inline bool clipboardWrite(const std::string &text) {
  std::wstring w = toWide(text);
  if (!openClipboardWithRetry()) return false;
  EmptyClipboard();
  size_t bytes = (w.size() + 1) * sizeof(wchar_t);
  HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
  if (!h) {
    CloseClipboard();
    return false;
  }
  void *dst = GlobalLock(h);
  if (!dst) {
    GlobalFree(h);
    CloseClipboard();
    return false;
  }
  std::memcpy(dst, w.c_str(), bytes);
  GlobalUnlock(h);
  if (!SetClipboardData(CF_UNICODETEXT, h)) {
    GlobalFree(h);
    CloseClipboard();
    return false;
  }
  CloseClipboard();
  return true;
}

// ============================================================================
// File System & Recycle Bin
// ============================================================================
struct DirEntry {
  std::string name;
  std::string path;
  bool isDir = false;
  uint64_t size = 0;
};

struct FileStat {
  bool exists = false;
  bool isDir = false;
  uint64_t size = 0;
};

inline bool fsExists(const std::string &path) {
  DWORD attr = GetFileAttributesW(toWide(path).c_str());
  return attr != INVALID_FILE_ATTRIBUTES;
}

inline FileStat fsStat(const std::string &path) {
  FileStat st{};
  WIN32_FILE_ATTRIBUTE_DATA fad{};
  if (!GetFileAttributesExW(toWide(path).c_str(), GetFileExInfoStandard, &fad)) return st;
  st.exists = true;
  st.isDir = (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
  st.size = st.isDir ? 0 : ((uint64_t(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow);
  return st;
}

inline bool fsListDir(const std::string &dirPath, std::vector<DirEntry> &out, std::string &err) {
  std::wstring wdir = toWide(dirPath);
  DWORD attr = GetFileAttributesW(wdir.c_str());
  if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
    err = "目录不存在: " + dirPath;
    return false;
  }
  while (!wdir.empty() && (wdir.back() == L'\\' || wdir.back() == L'/')) wdir.pop_back();
  WIN32_FIND_DATAW fd{};
  HANDLE hf = FindFirstFileW((wdir + L"\\*").c_str(), &fd);
  if (hf == INVALID_HANDLE_VALUE) {
    err = "无法读取目录: " + dirPath;
    return false;
  }
  do {
    if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
    DirEntry e;
    e.name = toUtf8(fd.cFileName);
    e.path = toUtf8(wdir + L"\\" + fd.cFileName);
    e.isDir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    e.size = (uint64_t(fd.nFileSizeHigh) << 32) | fd.nFileSizeLow;
    out.push_back(std::move(e));
  } while (FindNextFileW(hf, &fd));
  FindClose(hf);
  return true;
}

inline bool fsMove(const std::string &src, const std::string &dst, std::string &err) {
  if (!MoveFileExW(toWide(src).c_str(), toWide(dst).c_str(), MOVEFILE_COPY_ALLOWED)) {
    err = "移动失败: " + src;
    return false;
  }
  return true;
}

inline bool fsMkdir(const std::string &dirPath, std::string &err) {
  int r = SHCreateDirectoryExW(nullptr, toWide(dirPath).c_str(), nullptr);
  if (r != ERROR_SUCCESS && r != ERROR_ALREADY_EXISTS && r != ERROR_FILE_EXISTS) {
    err = "创建目录失败: " + dirPath;
    return false;
  }
  return true;
}

inline bool trashPath(const std::string &path, std::string &err) {
  std::wstring w = toWide(path);
  w.push_back(L'\0');
  w.push_back(L'\0');
  SHFILEOPSTRUCTW op{};
  op.wFunc = FO_DELETE;
  op.pFrom = w.c_str();
  op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
  if (SHFileOperationW(&op) != 0 || op.fAnyOperationsAborted) {
    err = "移入回收站失败: " + path;
    return false;
  }
  return true;
}

// ============================================================================
// Arke File Manager Integration (Official WM_COPYDATA JSON v1 Protocol)
// ============================================================================
inline constexpr ULONG_PTR ARKE_COPYDATA_MAGIC = 0x454B5241; // "ARKE"

inline bool isArkeMainWindow(HWND hwnd) {
  if (!hwnd) return false;
  HWND root = GetAncestor(hwnd, GA_ROOT);
  if (!root) root = hwnd;
  wchar_t cls[64]{};
  if (GetClassNameW(root, cls, 64) <= 0) return false;
  return wcscmp(cls, L"ArkeWindow") == 0;
}

inline LRESULT CALLBACK arkeIpcWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  if (msg == WM_NCCREATE) {
    auto *cs = (const CREATESTRUCTW *)lp;
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
    return TRUE;
  }
  if (msg == WM_COPYDATA) {
    auto *cds = (const COPYDATASTRUCT *)lp;
    auto *out = (std::string *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (out && cds && cds->dwData == ARKE_COPYDATA_MAGIC &&
        cds->lpData && cds->cbData > 0 && cds->cbData <= 16 * 1024 * 1024) {
      out->assign((const char *)cds->lpData, (size_t)cds->cbData);
      return TRUE;
    }
    return FALSE;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

inline bool queryArkeViaCopyData(HWND targetHwnd, const std::string &reqJson,
                                 std::string &replyJson, UINT timeoutMs = 1500) {
  replyJson.clear();
  if (!targetHwnd || reqJson.empty()) return false;
  HWND root = GetAncestor(targetHwnd, GA_ROOT);
  if (!root) root = targetHwnd;
  if (!isArkeMainWindow(root)) return false;

  static std::once_flag regOnce;
  static const wchar_t *kClassName = L"SnapKitArkeIpcMsg";
  HINSTANCE hInst = GetModuleHandleW(nullptr);
  std::call_once(regOnce, [&]() {
    WNDCLASSW wc{};
    wc.lpfnWndProc = arkeIpcWndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = kClassName;
    RegisterClassW(&wc);
  });

  HWND msgWin = CreateWindowExW(0, kClassName, L"", 0, 0, 0, 0, 0,
                                HWND_MESSAGE, nullptr, hInst, &replyJson);
  if (!msgWin) return false;

  COPYDATASTRUCT cds{};
  cds.dwData = ARKE_COPYDATA_MAGIC;
  cds.cbData = (DWORD)reqJson.size();
  cds.lpData = (PVOID)reqJson.data();

  DWORD_PTR res = 0;
  LRESULT sent = SendMessageTimeoutW(root, WM_COPYDATA, (WPARAM)msgWin, (LPARAM)&cds,
                                     SMTO_ABORTIFHUNG, timeoutMs, &res);
  DestroyWindow(msgWin);
  return sent != 0 && res != 0 && !replyJson.empty();
}

inline bool parseArkeStateJson(const std::string &replyJson, HWND targetHwnd,
                               std::string &outDir, bool &outHasDir,
                               std::vector<std::string> &outFiles) {
  outDir.clear();
  outHasDir = false;
  outFiles.clear();

  Json parsed;
  if (!Json::parse(replyJson, parsed) || parsed.type != Json::Object) return false;
  const Json *windows = parsed.find("windows");
  if (!windows || windows->type != Json::Array || windows->arr.empty()) return false;

  const Json *matchedWin = nullptr;
  const Json *activeWin = nullptr;
  uintptr_t wantHwnd = (uintptr_t)targetHwnd;
  for (const auto &w : windows->arr) {
    if (w.type != Json::Object) continue;
    if (!activeWin && w.getBool("active", false)) activeWin = &w;
    if (wantHwnd != 0) {
      std::string hs = w.getStr("hwnd");
      if (!hs.empty()) {
        char *endPtr = nullptr;
        unsigned long long val = std::strtoull(hs.c_str(), &endPtr, 16);
        if (endPtr != hs.c_str() && (uintptr_t)val == wantHwnd) {
          matchedWin = &w;
          break;
        }
      }
    }
  }
  const Json *win = matchedWin ? matchedWin : (activeWin ? activeWin : &windows->arr[0]);
  if (!win || win->type != Json::Object) return false;

  const Json *tabs = win->find("tabs");
  if (!tabs || tabs->type != Json::Array || tabs->arr.empty()) return false;
  const Json *tab = &tabs->arr[0];
  for (const auto &t : tabs->arr) {
    if (t.type == Json::Object && t.getBool("active", false)) {
      tab = &t;
      break;
    }
  }

  const Json *panes = tab->find("panes");
  if (!panes || panes->type != Json::Array || panes->arr.empty()) return false;
  const Json *pane = &panes->arr[0];
  for (const auto &p : panes->arr) {
    if (p.type == Json::Object && p.getBool("active", false)) {
      pane = &p;
      break;
    }
  }

  const Json *loc = pane->find("location");
  if (!loc || loc->type != Json::Object) return false;
  std::string kind = loc->getStr("kind");

  auto readLocalSelection = [&](bool filterRemoteUrls) {
    const Json *sel = pane->find("selection");
    if (!sel || sel->type != Json::Array) return;
    for (const auto &item : sel->arr) {
      if (item.type != Json::String || item.str.empty()) continue;
      if (filterRemoteUrls && item.str.find("://") != std::string::npos) continue;
      outFiles.push_back(item.str);
    }
  };

  if (kind == "folder") {
    std::string p = loc->getStr("path");
    if (!p.empty()) {
      outDir = std::move(p);
      outHasDir = true;
    }
    readLocalSelection(false);
    return true;
  }
  if (kind == "search") {
    // Search view has no single directory for folder-level filtering,
    // but selected local files can still be acted upon by file plugins.
    readLocalSelection(true);
    return true;
  }
  // Virtual views (home, recycle_bin, archive, remote, other): safely empty.
  return true;
}

inline bool openInArke(HWND arkeHwnd, const std::string &path, bool newTab,
                       const std::vector<std::string> *selectNames,
                       std::string *errOut = nullptr) {
  if (!arkeHwnd || path.empty()) return false;
  std::string normPath = path;
  for (char &c : normPath)
    if (c == '/') c = '\\';

  Json req = Json::makeObj();
  req.set("v", Json::makeNum(1));
  req.set("cmd", Json::makeStr("open"));
  req.set("path", Json::makeStr(normPath));
  req.set("new_tab", Json::makeBool(newTab));
  if (selectNames && !selectNames->empty()) {
    Json arr = Json::makeArr();
    for (const auto &n : *selectNames) {
      if (!n.empty()) arr.arr.push_back(Json::makeStr(n));
    }
    if (!arr.arr.empty()) req.set("select", std::move(arr));
  }

  std::string reply;
  if (!queryArkeViaCopyData(arkeHwnd, req.dump(0), reply, 2000)) {
    if (errOut) *errOut = "无法与 Arke 通信（窗口无响应或权限隔离）";
    return false;
  }
  Json parsed;
  bool parsedOk = Json::parse(reply, parsed);
  if (parsedOk && parsed.type == Json::Object && parsed.getBool("ok", false)) {
    if (IsIconic(arkeHwnd)) ShowWindow(arkeHwnd, SW_RESTORE);
    return true;
  }
  if (errOut) {
    if (parsedOk && parsed.type == Json::Object) {
      if (const Json *e = parsed.find("error"); e && e->type == Json::Object) {
        std::string msg = e->getStr("message");
        std::string code = e->getStr("code");
        *errOut = !msg.empty() ? ("Arke 返回错误: " + msg)
                               : (!code.empty() ? ("Arke 返回错误: " + code) : "Arke 操作失败");
        return false;
      }
    }
    *errOut = "Arke 返回格式异常";
  }
  return false;
}

inline bool openFolderInFileManager(HWND owner, const std::wstring &folderPath) {
  if (folderPath.empty()) return false;
  if (HWND arke = FindWindowW(L"ArkeWindow", nullptr)) {
    if (openInArke(arke, toUtf8(folderPath), true, nullptr, nullptr)) return true;
  }
  return (INT_PTR)ShellExecuteW(owner, L"open", folderPath.c_str(), nullptr, nullptr, SW_SHOWNORMAL) > 32;
}

inline void revealInExplorer(const std::string &path) {
  if (path.empty()) return;
  if (HWND arke = FindWindowW(L"ArkeWindow", nullptr)) {
    if (openInArke(arke, path, true, nullptr, nullptr)) return;
  }
  std::wstring arg = L"/select,\"" + toWide(path) + L"\"";
  ShellExecuteW(nullptr, L"open", L"explorer.exe", arg.c_str(), nullptr, SW_SHOWNORMAL);
}

inline bool isHttpOrHttpsUrl(const std::string &url) {
  std::string t = trim(url);
  std::string low = toLower(t);
  return low.rfind("http://", 0) == 0 || low.rfind("https://", 0) == 0;
}

inline bool openUrl(const std::string &url) {
  std::string t = trim(url);
  if (!isHttpOrHttpsUrl(t)) return false;
  return (INT_PTR)ShellExecuteW(nullptr, L"open", toWide(t).c_str(), nullptr, nullptr, SW_SHOWNORMAL) > 32;
}

inline std::string pickPathDialog(HWND owner, bool isFolder, bool keepLink=false) {
  if (isFolder) {
    IFileOpenDialog *dlg = nullptr;
    std::string result;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL,
                                   IID_IFileOpenDialog, (void **)&dlg))) {
      DWORD opts = 0;
      dlg->GetOptions(&opts);
      dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
      dlg->SetTitle(L"选择文件夹");
      if (SUCCEEDED(dlg->Show(owner))) {
        IShellItem *item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item))) {
          PWSTR psz = nullptr;
          if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &psz))) {
            result = toUtf8(psz);
            CoTaskMemFree(psz);
          }
          item->Release();
        }
      }
      dlg->Release();
    }
    return result;
  } else {
    wchar_t buf[4096]{};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFile = buf;
    ofn.nMaxFile = 4096;
    ofn.lpstrFilter = L"所有文件 (*.*)\0*.*\0";
    ofn.lpstrTitle = L"选择文件";
    ofn.Flags = (keepLink ? OFN_NODEREFERENCELINKS : 0) | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&ofn)) return toUtf8(buf);
    return {};
  }
}

// ============================================================================
// Silent Subprocess Execution (CreateProcessW + Anonymous Pipes)
// ============================================================================
struct ExecResult {
  int code = -1;
  std::string stdoutStr;
  std::string stderrStr;
};

inline std::wstring quoteWinArg(const std::wstring &arg) {
  if (arg.empty()) return L"\"\"";
  bool need = false;
  for (wchar_t c : arg)
    if (c == L' ' || c == L'\t' || c == L'"' || c == L'&' || c == L'|' || c == L'^') { need = true; break; }
  if (!need) return arg;
  std::wstring out = L"\"";
  size_t bs = 0;
  for (wchar_t c : arg) {
    if (c == L'\\') {
      ++bs;
    } else if (c == L'"') {
      out.append(bs * 2 + 1, L'\\');
      out.push_back(L'"');
      bs = 0;
    } else {
      out.append(bs, L'\\');
      out.push_back(c);
      bs = 0;
    }
  }
  out.append(bs * 2, L'\\');
  out.push_back(L'"');
  return out;
}

inline bool isValidUtf8(const std::string &s) {
  size_t i = 0, n = s.size();
  while (i < n) {
    unsigned char c = (unsigned char)s[i];
    if (c < 0x80) { ++i; continue; }
    size_t len = 0;
    if ((c & 0xE0) == 0xC0 && c >= 0xC2) len = 2;
    else if ((c & 0xF0) == 0xE0) len = 3;
    else if ((c & 0xF8) == 0xF0 && c <= 0xF4) len = 4;
    else return false;
    if (i + len > n) return false;
    for (size_t k = 1; k < len; ++k) {
      if (((unsigned char)s[i + k] & 0xC0) != 0x80) return false;
    }
    i += len;
  }
  return true;
}

inline std::string ensureUtf8FromConsole(const std::string &raw) {
  if (raw.empty() || isValidUtf8(raw)) return raw;
  int wn = MultiByteToWideChar(CP_ACP, 0, raw.data(), (int)raw.size(), nullptr, 0);
  if (wn <= 0) return raw;
  std::wstring w(wn, 0);
  MultiByteToWideChar(CP_ACP, 0, raw.data(), (int)raw.size(), w.data(), wn);
  return toUtf8(w);
}

inline ExecResult execHidden(const std::string &cmd, const std::vector<std::string> &args,
                             const std::string &cwd, ULONGLONG timeoutMs = 60000) {
  timeoutMs = std::clamp<ULONGLONG>(timeoutMs, 5000, 300000);
  ExecResult res;
  SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
  HANDLE outR = nullptr, outW = nullptr, errR = nullptr, errW = nullptr;
  if (!CreatePipe(&outR, &outW, &sa, 0)) return res;
  if (!CreatePipe(&errR, &errW, &sa, 0)) { CloseHandle(outR); CloseHandle(outW); return res; }
  SetHandleInformation(outR, HANDLE_FLAG_INHERIT, 0);
  SetHandleInformation(errR, HANDLE_FLAG_INHERIT, 0);

  std::wstring cmdLine = quoteWinArg(toWide(cmd));
  for (auto &a : args) {
    cmdLine.push_back(L' ');
    cmdLine += quoteWinArg(toWide(a));
  }

  HANDLE nulIn = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                             &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
  si.wShowWindow = SW_HIDE;
  si.hStdOutput = outW;
  si.hStdError = errW;
  si.hStdInput = (nulIn != INVALID_HANDLE_VALUE) ? nulIn : nullptr;

  PROCESS_INFORMATION pi{};
  std::wstring wcwd = cwd.empty() ? getExeDir() : toWide(cwd);
  std::vector<wchar_t> mutableCmd(cmdLine.begin(), cmdLine.end());
  mutableCmd.push_back(L'\0');

  BOOL ok = CreateProcessW(nullptr, mutableCmd.data(), nullptr, nullptr, TRUE,
                           CREATE_NO_WINDOW, nullptr, wcwd.c_str(), &si, &pi);
  CloseHandle(outW);
  CloseHandle(errW);
  if (nulIn != INVALID_HANDLE_VALUE) CloseHandle(nulIn);

  if (!ok) {
    CloseHandle(outR);
    CloseHandle(errR);
    res.code = -1;
    res.stderrStr = "无法启动命令: " + cmd;
    return res;
  }

  constexpr size_t kMaxExecStream = 16 * 1024 * 1024;
  auto drainPipe = [](HANDLE h, std::string &dst) {
    char buf[4096];
    DWORD avail = 0;
    while (PeekNamedPipe(h, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
      DWORD toRead = avail < sizeof(buf) ? avail : (DWORD)sizeof(buf);
      DWORD n = 0;
      if (!ReadFile(h, buf, toRead, &n, nullptr) || n == 0) break;
      if (dst.size() < kMaxExecStream) {
        size_t keep = std::min<size_t>(n, kMaxExecStream - dst.size());
        dst.append(buf, keep);
      }
    }
  };

  ULONGLONG startTick = GetTickCount64();
  bool timedOut = false;
  for (;;) {
    drainPipe(outR, res.stdoutStr);
    drainPipe(errR, res.stderrStr);
    DWORD wr = WaitForSingleObject(pi.hProcess, 15);
    if (wr == WAIT_OBJECT_0) break;
    if (GetTickCount64() - startTick >= timeoutMs) {
      timedOut = true;
      TerminateProcess(pi.hProcess, 1);
      WaitForSingleObject(pi.hProcess, 1000);
      break;
    }
  }
  drainPipe(outR, res.stdoutStr);
  drainPipe(errR, res.stderrStr);
  if (timedOut) {
    res.code = -1;
    if (!res.stderrStr.empty()) res.stderrStr += "\n";
    res.stderrStr += "命令执行超时 (" + std::to_string(timeoutMs / 1000) + "s)";
  } else {
    DWORD ec = 0;
    GetExitCodeProcess(pi.hProcess, &ec);
    res.code = (int)ec;
  }

  CloseHandle(outR);
  CloseHandle(errR);
  CloseHandle(pi.hProcess);
  CloseHandle(pi.hThread);
  res.stdoutStr = ensureUtf8FromConsole(res.stdoutStr);
  res.stderrStr = ensureUtf8FromConsole(res.stderrStr);
  return res;
}

// ============================================================================
// WinHTTP Fetch (for api.http.fetch)
// ============================================================================
struct HttpResult {
  int status = 0;
  bool ok = false;
  std::string body;
  std::string error;
};

inline HttpResult httpFetch(const std::string &url, const std::string &method,
                            const std::string &body,
                            const std::vector<std::pair<std::string, std::string>> &headers) {
  HttpResult r;
  std::string trimmedUrl = trim(url);
  if (!isHttpOrHttpsUrl(trimmedUrl)) {
    r.error = "仅支持 http:// 或 https:// 协议";
    return r;
  }
  std::wstring wurl = toWide(trimmedUrl);
  URL_COMPONENTS uc{};
  uc.dwStructSize = sizeof(uc);
  std::vector<wchar_t> hostBuf(std::max<size_t>(256, wurl.size() + 1), 0);
  std::vector<wchar_t> pathBuf(std::max<size_t>(2048, wurl.size() + 1), 0);
  uc.lpszHostName = hostBuf.data();
  uc.dwHostNameLength = (DWORD)hostBuf.size();
  uc.lpszUrlPath = pathBuf.data();
  uc.dwUrlPathLength = (DWORD)pathBuf.size();
  if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc) ||
      (uc.nScheme != INTERNET_SCHEME_HTTP && uc.nScheme != INTERNET_SCHEME_HTTPS)) {
    r.error = "无效的 URL";
    return r;
  }

  HINTERNET hSess = WinHttpOpen(L"SnapKit/2.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!hSess) {
    hSess = WinHttpOpen(L"SnapKit/2.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  }
  if (!hSess) { r.error = "WinHTTP 初始化失败"; return r; }
  WinHttpSetTimeouts(hSess, 5000, 5000, 10000, 10000);
#ifdef WINHTTP_OPTION_DECOMPRESSION
  DWORD decomp = WINHTTP_DECOMPRESSION_FLAG_ALL;
  WinHttpSetOption(hSess, WINHTTP_OPTION_DECOMPRESSION, &decomp, sizeof(decomp));
#endif
  HINTERNET hConn = WinHttpConnect(hSess, hostBuf.data(), uc.nPort, 0);
  if (!hConn) { WinHttpCloseHandle(hSess); r.error = "连接主机失败"; return r; }

  DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
  std::wstring wmethod = toWide(method.empty() ? "GET" : method);
  HINTERNET hReq = WinHttpOpenRequest(hConn, wmethod.c_str(), pathBuf.data(), nullptr,
                                      WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
  if (!hReq) {
    WinHttpCloseHandle(hConn);
    WinHttpCloseHandle(hSess);
    r.error = "创建请求失败";
    return r;
  }

  std::wstring hdrs;
  for (auto &kv : headers) {
    if (kv.first.find('\r') != std::string::npos || kv.first.find('\n') != std::string::npos ||
        kv.second.find('\r') != std::string::npos || kv.second.find('\n') != std::string::npos) {
      WinHttpCloseHandle(hReq);
      WinHttpCloseHandle(hConn);
      WinHttpCloseHandle(hSess);
      r.error = "请求头包含非法换行字符";
      return r;
    }
    hdrs += toWide(kv.first + ": " + kv.second + "\r\n");
  }

  BOOL sent = WinHttpSendRequest(hReq, hdrs.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : hdrs.c_str(),
                                 (DWORD)hdrs.size(),
                                 body.empty() ? WINHTTP_NO_REQUEST_DATA : (LPVOID)body.data(),
                                 (DWORD)body.size(), (DWORD)body.size(), 0);
  if (sent && WinHttpReceiveResponse(hReq, nullptr)) {
    DWORD st = 0, stSz = sizeof(st);
    WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &st, &stSz, WINHTTP_NO_HEADER_INDEX);
    r.status = (int)st;
    r.ok = (st >= 200 && st < 300);
    constexpr size_t kMaxHttpBody = 16 * 1024 * 1024;
    DWORD avail = 0;
    while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
      if (r.body.size() + avail > kMaxHttpBody) {
        r.error = "响应内容超过 16MB 限制";
        r.ok = false;
        break;
      }
      std::string chunk(avail, 0);
      DWORD rd = 0;
      if (WinHttpReadData(hReq, chunk.data(), avail, &rd) && rd > 0) {
        r.body.append(chunk.data(), rd);
      } else {
        break;
      }
    }
  } else {
    r.error = "网络请求失败 (code=" + std::to_string(GetLastError()) + ")";
  }

  WinHttpCloseHandle(hReq);
  WinHttpCloseHandle(hConn);
  WinHttpCloseHandle(hSess);
  return r;
}

// ============================================================================
// Shell COM: Explorer Active Tab Context & Batch Selection (Win11 Multi-Tab)
// ============================================================================
inline HWND findActiveExplorerTab(HWND explorerHwnd) {
  return FindWindowExW(explorerHwnd, nullptr, L"ShellTabWindowClass", nullptr);
}

inline bool isDesktopWindow(HWND hwnd) {
  if (!hwnd) return false;
  HWND root = GetAncestor(hwnd, GA_ROOT);
  if (!root) root = hwnd;
  wchar_t cls[64]{};
  if (GetClassNameW(root, cls, 64) <= 0) return false;
  return wcscmp(cls, L"Progman") == 0 || wcscmp(cls, L"WorkerW") == 0;
}

inline bool isExplorerFolderWindow(HWND hwnd) {
  if (!hwnd) return false;
  HWND root = GetAncestor(hwnd, GA_ROOT);
  if (!root) root = hwnd;
  wchar_t cls[64]{};
  if (GetClassNameW(root, cls, 64) <= 0) return false;
  return wcscmp(cls, L"CabinetWClass") == 0 || wcscmp(cls, L"ExploreWClass") == 0;
}

inline IFolderView2 *openDesktopFolderView(IShellWindows *sw) {
  if (!sw) return nullptr;
  VARIANT vtEmpty{};
  VariantInit(&vtEmpty);
  long hwndDummy = 0;
  IDispatch *disp = nullptr;
  if (FAILED(sw->FindWindowSW(&vtEmpty, &vtEmpty, SWC_DESKTOP, &hwndDummy, SWFO_NEEDDISPATCH, &disp)) ||
      !disp) {
    return nullptr;
  }
  IFolderView2 *fv = nullptr;
  IServiceProvider *sp = nullptr;
  if (SUCCEEDED(disp->QueryInterface(IID_IServiceProvider, (void **)&sp)) && sp) {
    IShellBrowser *sb = nullptr;
    if (SUCCEEDED(sp->QueryService(SID_STopLevelBrowser, IID_IShellBrowser, (void **)&sb)) && sb) {
      IShellView *sv = nullptr;
      if (SUCCEEDED(sb->QueryActiveShellView(&sv)) && sv) {
        sv->QueryInterface(IID_IFolderView2, (void **)&fv);
        sv->Release();
      }
      sb->Release();
    }
    sp->Release();
  }
  disp->Release();
  return fv;
}

inline bool extractFolderViewContext(IFolderView2 *fv, bool fallbackDesktop,
                                     std::string &outDir, std::vector<std::string> &outFiles) {
  if (!fv) return false;
  bool found = false;
  IPersistFolder2 *pf = nullptr;
  if (SUCCEEDED(fv->GetFolder(IID_IPersistFolder2, (void **)&pf)) && pf) {
    PIDLIST_ABSOLUTE pidl = nullptr;
    if (SUCCEEDED(pf->GetCurFolder(&pidl)) && pidl) {
      wchar_t pathBuf[MAX_PATH]{};
      if (SHGetPathFromIDListW(pidl, pathBuf)) {
        outDir = toUtf8(pathBuf);
        found = true;
      }
      CoTaskMemFree(pidl);
    }
    pf->Release();
  }
  if (!found && fallbackDesktop) {
    PWSTR deskDir = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Desktop, 0, nullptr, &deskDir)) && deskDir) {
      outDir = toUtf8(deskDir);
      CoTaskMemFree(deskDir);
      found = true;
    }
  }
  if (found) {
    IShellItemArray *sia = nullptr;
    if (SUCCEEDED(fv->GetSelection(FALSE, &sia)) && sia) {
      DWORD sc = 0;
      sia->GetCount(&sc);
      for (DWORD k = 0; k < sc; ++k) {
        IShellItem *si = nullptr;
        if (SUCCEEDED(sia->GetItemAt(k, &si)) && si) {
          PWSTR psz = nullptr;
          if (SUCCEEDED(si->GetDisplayName(SIGDN_FILESYSPATH, &psz)) && psz) {
            outFiles.push_back(toUtf8(psz));
            CoTaskMemFree(psz);
          }
          si->Release();
        }
      }
      sia->Release();
    }
  }
  return found;
}

inline void selectFolderViewItems(IFolderView2 *fv, const std::set<std::string> &nameSet) {
  if (!fv) return;
  int itemCount = 0;
  fv->ItemCount(SVGIO_ALLVIEW, &itemCount);
  bool first = true;
  for (int idx = 0; idx < itemCount; ++idx) {
    IShellItem *si = nullptr;
    if (SUCCEEDED(fv->GetItem(idx, IID_IShellItem, (void **)&si)) && si) {
      PWSTR psz = nullptr;
      if (SUCCEEDED(si->GetDisplayName(SIGDN_FILESYSPATH, &psz)) && psz) {
        std::wstring full(psz);
        CoTaskMemFree(psz);
        size_t slash = full.find_last_of(L"\\/");
        std::string fname = toUtf8(slash == std::wstring::npos ? full : full.substr(slash + 1));
        if (nameSet.count(toLower(fname))) {
          DWORD flags = first ? (SVSI_SELECT | SVSI_DESELECTOTHERS | SVSI_ENSUREVISIBLE)
                              : SVSI_SELECT;
          fv->SelectItem(idx, flags);
          first = false;
        }
      }
      si->Release();
    }
  }
}

inline bool queryExplorerContext(HWND targetHwnd, std::string &outDir,
                                 std::vector<std::string> &outFiles) {
  IShellWindows *sw = nullptr;
  if (FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_ALL, IID_IShellWindows,
                              (void **)&sw)) ||
      !sw) {
    return false;
  }

  if (isDesktopWindow(targetHwnd)) {
    bool ok = false;
    if (IFolderView2 *fv = openDesktopFolderView(sw)) {
      ok = extractFolderViewContext(fv, true, outDir, outFiles);
      fv->Release();
    }
    sw->Release();
    return ok;
  }

  HWND activeTab = findActiveExplorerTab(targetHwnd);
  long count = 0;
  sw->get_Count(&count);
  bool found = false;

  for (long i = 0; i < count && !found; ++i) {
    VARIANT vi;
    VariantInit(&vi);
    vi.vt = VT_I4;
    vi.lVal = i;
    IDispatch *disp = nullptr;
    if (FAILED(sw->Item(vi, &disp)) || !disp) continue;

    IWebBrowserApp *wba = nullptr;
    if (SUCCEEDED(disp->QueryInterface(IID_IWebBrowserApp, (void **)&wba)) && wba) {
      SHANDLE_PTR hwndPtr = 0;
      if (SUCCEEDED(wba->get_HWND(&hwndPtr)) && (HWND)hwndPtr == targetHwnd) {
        IServiceProvider *sp = nullptr;
        if (SUCCEEDED(wba->QueryInterface(IID_IServiceProvider, (void **)&sp)) && sp) {
          IShellBrowser *sb = nullptr;
          if (SUCCEEDED(sp->QueryService(SID_STopLevelBrowser, IID_IShellBrowser, (void **)&sb)) &&
              sb) {
            HWND tabHwnd = nullptr;
            sb->GetWindow(&tabHwnd);
            if (!activeTab || !tabHwnd || tabHwnd == activeTab) {
              IShellView *sv = nullptr;
              if (SUCCEEDED(sb->QueryActiveShellView(&sv)) && sv) {
                IFolderView2 *fv = nullptr;
                if (SUCCEEDED(sv->QueryInterface(IID_IFolderView2, (void **)&fv)) && fv) {
                  found = extractFolderViewContext(fv, false, outDir, outFiles);
                  fv->Release();
                }
                sv->Release();
              }
            }
            sb->Release();
          }
          sp->Release();
        }
      }
      wba->Release();
    }
    disp->Release();
  }

  sw->Release();
  return found;
}

inline bool selectExplorerItems(HWND targetHwnd, const std::vector<std::string> &fileNames,
                                std::string &err) {
  if (!targetHwnd) { err = "未记录到活动文件管理器窗口"; return false; }

  HWND root = GetAncestor(targetHwnd, GA_ROOT);
  if (!root) root = targetHwnd;
  if (isArkeMainWindow(root)) {
    std::string stateReply;
    if (!queryArkeViaCopyData(root, R"({"v":1,"cmd":"state","selection":false})", stateReply, 1500)) {
      err = "无法读取 Arke 当前目录（窗口无响应或权限隔离）";
      return false;
    }
    std::string curDir;
    bool hasDir = false;
    std::vector<std::string> ignoredFiles;
    if (!parseArkeStateJson(stateReply, root, curDir, hasDir, ignoredFiles) || !hasDir || curDir.empty()) {
      err = "Arke 当前标签页不是本地文件夹";
      return false;
    }
    return openInArke(root, curDir, false, &fileNames, &err);
  }

  std::set<std::string> nameSet;
  for (auto &n : fileNames) nameSet.insert(toLower(n));

  IShellWindows *sw = nullptr;
  if (FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_ALL, IID_IShellWindows,
                              (void **)&sw)) ||
      !sw) {
    err = "无法访问资源管理器 COM 接口";
    return false;
  }

  if (isDesktopWindow(targetHwnd)) {
    bool ok = false;
    if (IFolderView2 *fv = openDesktopFolderView(sw)) {
      selectFolderViewItems(fv, nameSet);
      fv->Release();
      ok = true;
    }
    sw->Release();
    if (ok) {
      SetForegroundWindow(targetHwnd);
      return true;
    }
    err = "未找到桌面视图";
    return false;
  }

  HWND activeTab = findActiveExplorerTab(targetHwnd);
  long count = 0;
  sw->get_Count(&count);
  bool ok = false;

  for (long i = 0; i < count && !ok; ++i) {
    VARIANT vi;
    VariantInit(&vi);
    vi.vt = VT_I4;
    vi.lVal = i;
    IDispatch *disp = nullptr;
    if (FAILED(sw->Item(vi, &disp)) || !disp) continue;

    IWebBrowserApp *wba = nullptr;
    if (SUCCEEDED(disp->QueryInterface(IID_IWebBrowserApp, (void **)&wba)) && wba) {
      SHANDLE_PTR hwndPtr = 0;
      if (SUCCEEDED(wba->get_HWND(&hwndPtr)) && (HWND)hwndPtr == targetHwnd) {
        IServiceProvider *sp = nullptr;
        if (SUCCEEDED(wba->QueryInterface(IID_IServiceProvider, (void **)&sp)) && sp) {
          IShellBrowser *sb = nullptr;
          if (SUCCEEDED(sp->QueryService(SID_STopLevelBrowser, IID_IShellBrowser, (void **)&sb)) &&
              sb) {
            HWND tabHwnd = nullptr;
            sb->GetWindow(&tabHwnd);
            if (!activeTab || !tabHwnd || tabHwnd == activeTab) {
              IShellView *sv = nullptr;
              if (SUCCEEDED(sb->QueryActiveShellView(&sv)) && sv) {
                IFolderView2 *fv = nullptr;
                if (SUCCEEDED(sv->QueryInterface(IID_IFolderView2, (void **)&fv)) && fv) {
                  selectFolderViewItems(fv, nameSet);
                  ok = true;
                  fv->Release();
                }
                sv->Release();
              }
            }
            sb->Release();
          }
          sp->Release();
        }
      }
      wba->Release();
    }
    disp->Release();
  }
  sw->Release();
  if (ok) {
    SetForegroundWindow(targetHwnd);
    return true;
  }
  err = "未找到对应的资源管理器窗口";
  return false;
}

inline std::string getAppDisplayName(const std::string &appName, const std::string &appPath) {
  std::string low = toLower(appName);
  if (low == "explorer.exe") return "资源管理器";
  if (low == "notepad.exe") return "记事本";
  if (low == "mspaint.exe") return "画图";
  if (low == "windowsterminal.exe") return "终端";
  if (low == "cmd.exe") return "命令提示符";
  if (low == "powershell.exe" || low == "pwsh.exe") return "PowerShell";
  if (low == "taskmgr.exe") return "任务管理器";

  if (!appPath.empty()) {
    static std::unordered_map<std::string, std::string> displayNameCache;
    std::string cacheKey = toLower(appPath);
    if (auto it = displayNameCache.find(cacheKey); it != displayNameCache.end()) {
      return it->second;
    }
    std::string resolved;
    std::wstring wp = toWide(appPath);
    DWORD handle = 0;
    DWORD sz = GetFileVersionInfoSizeW(wp.c_str(), &handle);
    if (sz > 0 && sz < 4 * 1024 * 1024) {
      std::vector<BYTE> buf(sz);
      if (GetFileVersionInfoW(wp.c_str(), 0, sz, buf.data())) {
        struct LangCP { WORD lang; WORD cp; };
        std::vector<LangCP> langs;
        LangCP *trans = nullptr;
        UINT tlen = 0;
        if (VerQueryValueW(buf.data(), L"\\VarFileInfo\\Translation", (LPVOID *)&trans, &tlen) &&
            trans && tlen >= sizeof(LangCP)) {
          size_t n = tlen / sizeof(LangCP);
          for (size_t i = 0; i < n; ++i) langs.push_back(trans[i]);
        }
        langs.push_back({0x0804, 0x04B0});
        langs.push_back({0x0409, 0x04B0});
        langs.push_back({0x0409, 0x04E4});

        const wchar_t *keys[] = {L"FileDescription", L"ProductName"};
        for (const wchar_t *k : keys) {
          for (auto &lc : langs) {
            wchar_t sub[128];
            swprintf_s(sub, L"\\StringFileInfo\\%04x%04x\\%s", lc.lang, lc.cp, k);
            wchar_t *val = nullptr;
            UINT vlen = 0;
            if (VerQueryValueW(buf.data(), sub, (LPVOID *)&val, &vlen) && val && vlen > 0) {
              std::string s = trim(toUtf8(val));
              if (!s.empty()) { resolved = std::move(s); break; }
            }
          }
          if (!resolved.empty()) break;
        }
      }
    }
    if (resolved.empty()) resolved = appName.empty() ? "当前应用" : appName;
    if (displayNameCache.size() >= 128) displayNameCache.clear();
    displayNameCache[cacheKey] = resolved;
    return resolved;
  }
  return appName.empty() ? "当前应用" : appName;
}

inline SnapContext captureForegroundContext(HWND hwnd) {
  SnapContext ctx;
  ctx.clipboard = clipboardRead(524288);
  if (!hwnd) return ctx;

  wchar_t titleBuf[512]{};
  if (GetWindowTextW(hwnd, titleBuf, 512) > 0) ctx.windowTitle = toUtf8(titleBuf);

  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  if (pid) {
    HANDLE hp = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (hp) {
      wchar_t pathBuf[MAX_PATH]{};
      DWORD sz = MAX_PATH;
      if (QueryFullProcessImageNameW(hp, 0, pathBuf, &sz)) {
        ctx.appPath = toUtf8(pathBuf);
        ctx.hasAppPath = true;
        wchar_t *fn = PathFindFileNameW(pathBuf);
        if (fn) ctx.appName = toUtf8(fn);
      }
      CloseHandle(hp);
    }
  }
  if (toLower(ctx.appName) == "explorer.exe") {
    HWND root = GetAncestor(hwnd, GA_ROOT);
    if (!root) root = hwnd;
    if (isExplorerFolderWindow(root)) {
      ctx.appDisplayName = "资源管理器";
      std::string dir;
      std::vector<std::string> files;
      if (queryExplorerContext(root, dir, files)) {
        ctx.explorerDir = std::move(dir);
        ctx.hasExplorerDir = true;
        ctx.files = std::move(files);
      }
    } else if (isDesktopWindow(root)) {
      ctx.appDisplayName = "桌面";
      std::string dir;
      std::vector<std::string> files;
      if (queryExplorerContext(root, dir, files)) {
        ctx.explorerDir = std::move(dir);
        ctx.hasExplorerDir = true;
        ctx.files = std::move(files);
      }
    } else {
      // Other explorer.exe shell windows (taskbar, tray, notifications, operation dialogs, etc.)
      // should not masquerade as File Explorer or Desktop.
      ctx.appName.clear();
      ctx.appPath.clear();
      ctx.hasAppPath = false;
      ctx.appDisplayName.clear();
    }
  } else if (toLower(ctx.appName) == "arke.exe") {
    HWND root = GetAncestor(hwnd, GA_ROOT);
    if (!root) root = hwnd;
    ctx.appDisplayName = "Arke";
    if (isArkeMainWindow(root)) {
      std::string reply;
      if (queryArkeViaCopyData(root, R"({"v":1,"cmd":"state"})", reply, 1500)) {
        std::string dir;
        bool hasDir = false;
        std::vector<std::string> files;
        if (parseArkeStateJson(reply, root, dir, hasDir, files)) {
          if (hasDir && !dir.empty()) {
            ctx.explorerDir = std::move(dir);
            ctx.hasExplorerDir = true;
          }
          ctx.files = std::move(files);
        }
      }
    }
  } else {
    ctx.appDisplayName = getAppDisplayName(ctx.appName, ctx.appPath);
  }
  ctx.folderChecked = true;
  for (const auto &p : ctx.files) {
    DWORD attr = GetFileAttributesW(toWide(p).c_str());
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
      ctx.hasSelectedFolder = true;
      break;
    }
  }
  return ctx;
}

// ============================================================================
// Native Screen Eyedropper (Magnifier + HEX preview, zero WebView2 dependency)
// ============================================================================
struct PickedColor {
  bool ok = false;
  std::string hex;
  std::string rgb;
  std::string hsl;
};

inline PickedColor colorRefToPicked(COLORREF c) {
  int r = GetRValue(c), g = GetGValue(c), b = GetBValue(c);
  char hexBuf[16], rgbBuf[32], hslBuf[40];
  std::snprintf(hexBuf, sizeof(hexBuf), "#%02X%02X%02X", r, g, b);
  std::snprintf(rgbBuf, sizeof(rgbBuf), "rgb(%d, %d, %d)", r, g, b);
  double rn = r / 255.0, gn = g / 255.0, bn = b / 255.0;
  double mx = std::max({rn, gn, bn}), mn = std::min({rn, gn, bn}), d = mx - mn;
  double h = 0, s = 0, l = (mx + mn) / 2.0;
  if (d > 1e-9) {
    s = d / (1.0 - std::fabs(2.0 * l - 1.0));
    if (mx == rn) h = 60.0 * std::fmod((gn - bn) / d, 6.0);
    else if (mx == gn) h = 60.0 * ((bn - rn) / d + 2.0);
    else h = 60.0 * ((rn - gn) / d + 4.0);
    if (h < 0) h += 360.0;
  }
  std::snprintf(hslBuf, sizeof(hslBuf), "hsl(%d, %d%%, %d%%)", (int)std::round(h),
                (int)std::round(s * 100.0), (int)std::round(l * 100.0));
  return {true, hexBuf, rgbBuf, hslBuf};
}

inline float getMonitorDpiSys(HMONITOR hm, HWND fallbackHwnd) {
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

struct EyedropperState {
  bool ready = false;
  bool done = false;
  bool cancelled = false;
  COLORREF color = 0;
  int vx = 0, vy = 0, vw = 0, vh = 0;
  POINT curPt{}; // client coords (0..vw-1, 0..vh-1)
  HDC snapDC = nullptr;
  HBITMAP snapBmp = nullptr;
  HGDIOBJ snapOld = nullptr;
  const uint32_t *pixels = nullptr;
  HDC bufDC = nullptr;
  HBITMAP bufBmp = nullptr;
  HGDIOBJ bufOld = nullptr;
  RECT prevCardRc{};
  bool hasPrevCard = false;
  float cachedScale = 0.f;
  HFONT fHex = nullptr;
  HFONT fRgb = nullptr;
  HBRUSH cardBg = nullptr;
  HPEN cardPen = nullptr;
  HPEN gridPen = nullptr;
  HBRUSH blkBr = nullptr;
  HBRUSH whtBr = nullptr;
  HBRUSH swBorder = nullptr;

  void releaseGdiCache() {
    if (fHex) { DeleteObject(fHex); fHex = nullptr; }
    if (fRgb) { DeleteObject(fRgb); fRgb = nullptr; }
    if (cardBg) { DeleteObject(cardBg); cardBg = nullptr; }
    if (cardPen) { DeleteObject(cardPen); cardPen = nullptr; }
    if (gridPen) { DeleteObject(gridPen); gridPen = nullptr; }
    if (blkBr) { DeleteObject(blkBr); blkBr = nullptr; }
    if (whtBr) { DeleteObject(whtBr); whtBr = nullptr; }
    if (swBorder) { DeleteObject(swBorder); swBorder = nullptr; }
    cachedScale = 0.f;
  }

  void ensureGdiCache(float scale) {
    if (std::fabs(cachedScale - scale) < 0.01f && fHex) return;
    releaseGdiCache();
    auto S = [&](float v) { return std::max(1, (int)std::round(v * scale)); };
    fHex = CreateFontW(-S(13.f), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                       CLEARTYPE_QUALITY, 0, L"Consolas");
    fRgb = CreateFontW(-S(10.5f), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                       CLEARTYPE_QUALITY, 0, L"Consolas");
    cardBg = CreateSolidBrush(RGB(28, 28, 28));
    cardPen = CreatePen(PS_SOLID, S(1.f), RGB(96, 96, 96));
    gridPen = CreatePen(PS_SOLID, 1, RGB(60, 60, 60));
    blkBr = CreateSolidBrush(RGB(0, 0, 0));
    whtBr = CreateSolidBrush(RGB(255, 255, 255));
    swBorder = CreateSolidBrush(RGB(140, 140, 140));
    cachedScale = scale;
  }

  RECT computeCardRect(HWND hwnd, float &outScale, int &outCell, int &outPad, int &outInfoH) const {
    POINT spt{vx + curPt.x, vy + curPt.y};
    HMONITOR hm = MonitorFromPoint(spt, MONITOR_DEFAULTTONEAREST);
    outScale = std::max(1.0f, getMonitorDpiSys(hm, hwnd) / 96.f);
    auto S = [&](float v) { return std::max(1, (int)std::round(v * outScale)); };
    MONITORINFO mi{sizeof(mi)};
    RECT monRc{0, 0, vw, vh};
    if (GetMonitorInfoW(hm, &mi)) {
      monRc.left = mi.rcMonitor.left - vx;
      monRc.top = mi.rcMonitor.top - vy;
      monRc.right = mi.rcMonitor.right - vx;
      monRc.bottom = mi.rcMonitor.bottom - vy;
    }
    constexpr int kGrid = 11;
    outCell = S(11.f);
    int gridPx = outCell * kGrid;
    outPad = S(8.f);
    outInfoH = S(34.f);
    int cardW = gridPx + outPad * 2;
    int cardH = gridPx + outPad * 3 + outInfoH;
    int offset = S(20.f);

    int bx = curPt.x + offset;
    int by = curPt.y + offset;
    if (bx + cardW > monRc.right - S(8.f)) bx = curPt.x - offset - cardW;
    if (by + cardH > monRc.bottom - S(8.f)) by = curPt.y - offset - cardH;
    bx = std::max<int>(monRc.left + S(4.f), std::min<int>(bx, monRc.right - cardW - S(4.f)));
    by = std::max<int>(monRc.top + S(4.f), std::min<int>(by, monRc.bottom - cardH - S(4.f)));
    return RECT{bx, by, bx + cardW, by + cardH};
  }

  void invalidateCard(HWND hwnd) {
    float sc = 1.f;
    int cell = 11, pad = 8, infoH = 34;
    RECT nextRc = computeCardRect(hwnd, sc, cell, pad, infoH);
    InflateRect(&nextRc, 4, 4);
    if (hasPrevCard) {
      RECT dirty{};
      UnionRect(&dirty, &prevCardRc, &nextRc);
      InvalidateRect(hwnd, &dirty, FALSE);
    } else {
      InvalidateRect(hwnd, nullptr, FALSE);
    }
  }

  COLORREF pixelAt(int cx, int cy) const {
    if (!pixels || vw <= 0 || vh <= 0) return 0;
    cx = std::max(0, std::min(cx, vw - 1));
    cy = std::max(0, std::min(cy, vh - 1));
    uint32_t px = pixels[(size_t)cy * (size_t)vw + (size_t)cx];
    return RGB((px >> 16) & 0xFF, (px >> 8) & 0xFF, px & 0xFF);
  }

  void updateFromScreenPoint(POINT spt) {
    curPt.x = std::max(0, std::min((int)(spt.x - vx), vw - 1));
    curPt.y = std::max(0, std::min((int)(spt.y - vy), vh - 1));
    color = pixelAt(curPt.x, curPt.y);
  }
};

inline LRESULT CALLBACK eyedropperProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  auto *st = (EyedropperState *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
  if (msg == WM_CREATE) {
    auto *cs = (CREATESTRUCTW *)lp;
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
    return 0;
  }
  if (!st) return DefWindowProcW(hwnd, msg, wp, lp);
  switch (msg) {
    case WM_ERASEBKGND:
      return 1;
    case WM_SETCURSOR:
      SetCursor(LoadCursorW(nullptr, IDC_CROSS));
      return TRUE;
    case WM_MOUSEMOVE: {
      POINT pt{};
      GetCursorPos(&pt);
      st->updateFromScreenPoint(pt);
      st->invalidateCard(hwnd);
      return 0;
    }
    case WM_LBUTTONDOWN: {
      POINT pt{};
      GetCursorPos(&pt);
      st->updateFromScreenPoint(pt);
      st->done = true;
      st->cancelled = false;
      return 0;
    }
    case WM_RBUTTONDOWN:
      st->done = true;
      st->cancelled = true;
      return 0;
    case WM_ACTIVATE:
      if (!st->done && st->ready && LOWORD(wp) == WA_INACTIVE) {
        st->done = true;
        st->cancelled = true;
      }
      return 0;
    case WM_KEYDOWN: {
      if (wp == VK_ESCAPE) {
        st->done = true;
        st->cancelled = true;
        return 0;
      }
      if (wp == VK_RETURN || wp == VK_SPACE) {
        st->done = true;
        st->cancelled = false;
        return 0;
      }
      int dx = 0, dy = 0;
      if (wp == VK_LEFT) dx = -1;
      else if (wp == VK_RIGHT) dx = 1;
      else if (wp == VK_UP) dy = -1;
      else if (wp == VK_DOWN) dy = 1;
      if (dx != 0 || dy != 0) {
        POINT pt{};
        GetCursorPos(&pt);
        pt.x = std::max(st->vx, std::min((int)pt.x + dx, st->vx + st->vw - 1));
        pt.y = std::max(st->vy, std::min((int)pt.y + dy, st->vy + st->vh - 1));
        SetCursorPos(pt.x, pt.y);
        st->updateFromScreenPoint(pt);
        st->invalidateCard(hwnd);
        return 0;
      }
      return 0;
    }
    case WM_PAINT: {
      PAINTSTRUCT ps{};
      HDC dc = BeginPaint(hwnd, &ps);
      HDC drawDC = st->bufDC ? st->bufDC : dc;

      RECT dirty = ps.rcPaint;
      if (dirty.right <= dirty.left || dirty.bottom <= dirty.top) {
        dirty = {0, 0, st->vw, st->vh};
      }
      int dw = dirty.right - dirty.left;
      int dh = dirty.bottom - dirty.top;

      if (st->snapDC) {
        BitBlt(drawDC, dirty.left, dirty.top, dw, dh, st->snapDC, dirty.left, dirty.top, SRCCOPY);
      }

      float scale = 1.f;
      int cell = 11, pad = 8, infoH = 34;
      RECT cardRc = st->computeCardRect(hwnd, scale, cell, pad, infoH);
      st->ensureGdiCache(scale);
      auto S = [&](float v) { return std::max(1, (int)std::round(v * scale)); };

      constexpr int kGrid = 11;
      constexpr int kHalf = kGrid / 2;
      int gridPx = cell * kGrid;
      int bx = cardRc.left, by = cardRc.top;
      int cardW = cardRc.right - cardRc.left;
      int cardH = cardRc.bottom - cardRc.top;

      // Card container
      HGDIOBJ ob = SelectObject(drawDC, st->cardBg);
      HGDIOBJ op = SelectObject(drawDC, st->cardPen);
      int rad = S(8.f);
      RoundRect(drawDC, bx, by, bx + cardW, by + cardH, rad, rad);
      SelectObject(drawDC, ob);
      SelectObject(drawDC, op);

      // 11x11 pixel magnifier using stock DC_BRUSH (zero GDI allocs per frame)
      int gx0 = bx + pad;
      int gy0 = by + pad;
      HBRUSH dcBrush = (HBRUSH)GetStockObject(DC_BRUSH);
      for (int gy = 0; gy < kGrid; ++gy) {
        int sy = st->curPt.y + (gy - kHalf);
        for (int gx = 0; gx < kGrid; ++gx) {
          int sx = st->curPt.x + (gx - kHalf);
          COLORREF c = (sx >= 0 && sx < st->vw && sy >= 0 && sy < st->vh)
                           ? st->pixelAt(sx, sy)
                           : RGB(20, 20, 20);
          SetDCBrushColor(drawDC, c);
          RECT pr{gx0 + gx * cell, gy0 + gy * cell, gx0 + (gx + 1) * cell, gy0 + (gy + 1) * cell};
          FillRect(drawDC, &pr, dcBrush);
        }
      }

      // Subtle grid lines
      HGDIOBJ ogp = SelectObject(drawDC, st->gridPen);
      for (int i = 0; i <= kGrid; ++i) {
        MoveToEx(drawDC, gx0 + i * cell, gy0, nullptr);
        LineTo(drawDC, gx0 + i * cell, gy0 + gridPx);
        MoveToEx(drawDC, gx0, gy0 + i * cell, nullptr);
        LineTo(drawDC, gx0 + gridPx, gy0 + i * cell);
      }
      SelectObject(drawDC, ogp);

      // Center pixel highlight (outer dark + inner white)
      RECT cRc{gx0 + kHalf * cell, gy0 + kHalf * cell, gx0 + (kHalf + 1) * cell + 1,
               gy0 + (kHalf + 1) * cell + 1};
      FrameRect(drawDC, &cRc, st->blkBr);
      InflateRect(&cRc, -1, -1);
      FrameRect(drawDC, &cRc, st->whtBr);

      // Bottom info bar: swatch with border + HEX & RGB
      int iy = gy0 + gridPx + pad;
      int swSz = S(26.f);
      RECT swRc{gx0, iy + (infoH - swSz) / 2, gx0 + swSz, iy + (infoH - swSz) / 2 + swSz};
      SetDCBrushColor(drawDC, st->color);
      FillRect(drawDC, &swRc, dcBrush);
      FrameRect(drawDC, &swRc, st->swBorder);

      int r = GetRValue(st->color), g = GetGValue(st->color), b = GetBValue(st->color);
      char hexBuf[16], rgbBuf[32];
      std::snprintf(hexBuf, sizeof(hexBuf), "#%02X%02X%02X", r, g, b);
      std::snprintf(rgbBuf, sizeof(rgbBuf), "%d, %d, %d", r, g, b);

      SetBkMode(drawDC, TRANSPARENT);
      int txX = swRc.right + S(8.f);
      int txR = bx + cardW - pad;

      HGDIOBJ of = SelectObject(drawDC, st->fHex);
      SetTextColor(drawDC, RGB(248, 248, 248));
      RECT hexRc{txX, iy, txR, iy + S(18.f)};
      std::wstring whex = toWide(hexBuf);
      DrawTextW(drawDC, whex.c_str(), -1, &hexRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

      SelectObject(drawDC, st->fRgb);
      SetTextColor(drawDC, RGB(180, 180, 180));
      RECT rgbRc{txX, iy + S(17.f), txR, iy + infoH};
      std::wstring wrgb = toWide(rgbBuf);
      DrawTextW(drawDC, wrgb.c_str(), -1, &rgbRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
      SelectObject(drawDC, of);

      st->prevCardRc = cardRc;
      InflateRect(&st->prevCardRc, 4, 4);
      st->hasPrevCard = true;

      if (st->bufDC) {
        BitBlt(dc, dirty.left, dirty.top, dw, dh, st->bufDC, dirty.left, dirty.top, SRCCOPY);
      }
      EndPaint(hwnd, &ps);
      return 0;
    }
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

inline PickedColor pickScreenColor() {
  static bool reg = false;
  if (!reg) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = eyedropperProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_CROSS);
    wc.lpszClassName = L"SnapKitEyedropper";
    RegisterClassW(&wc);
    reg = true;
  }

  EyedropperState st{};
  st.vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
  st.vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
  st.vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
  st.vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
  if (st.vw <= 0 || st.vh <= 0) return {};

  // Capture entire virtual desktop into a 32-bit top-down DIBSection
  HDC screenDC = GetDC(nullptr);
  if (!screenDC) return {};

  BITMAPINFO bmi{};
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = st.vw;
  bmi.bmiHeader.biHeight = -st.vh; // top-down
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;

  void *dibBits = nullptr;
  st.snapDC = CreateCompatibleDC(screenDC);
  st.snapBmp = CreateDIBSection(screenDC, &bmi, DIB_RGB_COLORS, &dibBits, nullptr, 0);
  if (!st.snapDC || !st.snapBmp || !dibBits) {
    if (st.snapBmp) DeleteObject(st.snapBmp);
    if (st.snapDC) DeleteDC(st.snapDC);
    ReleaseDC(nullptr, screenDC);
    return {};
  }
  st.snapOld = SelectObject(st.snapDC, st.snapBmp);
  st.pixels = (const uint32_t *)dibBits;
  BitBlt(st.snapDC, 0, 0, st.vw, st.vh, screenDC, st.vx, st.vy, SRCCOPY | CAPTUREBLT);

  st.bufDC = CreateCompatibleDC(screenDC);
  st.bufBmp = CreateCompatibleBitmap(screenDC, st.vw, st.vh);
  if (st.bufDC && st.bufBmp) {
    st.bufOld = SelectObject(st.bufDC, st.bufBmp);
  }
  ReleaseDC(nullptr, screenDC);

  POINT initPt{};
  GetCursorPos(&initPt);
  st.updateFromScreenPoint(initPt);

  // Opaque topmost full-virtual-screen window showing the frozen desktop snapshot:
  // zero click-through, zero flicker, instant O(1) pixel reads across multi-monitor setups.
  HWND ov = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"SnapKitEyedropper", L"", WS_POPUP,
                            st.vx, st.vy, st.vw, st.vh, nullptr, nullptr, GetModuleHandleW(nullptr),
                            &st);
  if (!ov) {
    if (st.bufDC) { if (st.bufOld) SelectObject(st.bufDC, st.bufOld); DeleteDC(st.bufDC); }
    if (st.bufBmp) DeleteObject(st.bufBmp);
    SelectObject(st.snapDC, st.snapOld);
    DeleteObject(st.snapBmp);
    DeleteDC(st.snapDC);
    return {};
  }

  SetWindowPos(ov, HWND_TOPMOST, st.vx, st.vy, st.vw, st.vh, SWP_SHOWWINDOW);
  BringWindowToTop(ov);
  SetForegroundWindow(ov);
  SetFocus(ov);
  UpdateWindow(ov);
  st.ready = true;

  MSG msg{};
  while (!st.done) {
    BOOL gm = GetMessageW(&msg, nullptr, 0, 0);
    if (gm <= 0) {
      if (gm == 0) PostQuitMessage((int)msg.wParam);
      st.cancelled = true;
      break;
    }
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }

  bool finalCancelled = st.cancelled;
  COLORREF finalColor = st.color;
  SetWindowLongPtrW(ov, GWLP_USERDATA, 0);
  DestroyWindow(ov);
  st.releaseGdiCache();
  if (st.bufDC) {
    if (st.bufOld) SelectObject(st.bufDC, st.bufOld);
    DeleteDC(st.bufDC);
  }
  if (st.bufBmp) DeleteObject(st.bufBmp);
  SelectObject(st.snapDC, st.snapOld);
  DeleteObject(st.snapBmp);
  DeleteDC(st.snapDC);

  if (finalCancelled) return {};
  return colorRefToPicked(finalColor);
}

// ============================================================================
// SendKeys / PasteText / Startup Shortcut / Monitor Helpers
// ============================================================================
inline void sendCtrlV() {
  INPUT in[4]{};
  in[0].type = INPUT_KEYBOARD; in[0].ki.wVk = VK_CONTROL;
  in[1].type = INPUT_KEYBOARD; in[1].ki.wVk = 'V';
  in[2].type = INPUT_KEYBOARD; in[2].ki.wVk = 'V'; in[2].ki.dwFlags = KEYEVENTF_KEYUP;
  in[3].type = INPUT_KEYBOARD; in[3].ki.wVk = VK_CONTROL; in[3].ki.dwFlags = KEYEVENTF_KEYUP;
  SendInput(4, in, sizeof(INPUT));
}

inline void pasteTextToWindow(HWND targetHwnd, const std::string &text) {
  clipboardWrite(text);
  if (targetHwnd && IsWindow(targetHwnd)) SetForegroundWindow(targetHwnd);
  Sleep(40);
  sendCtrlV();
}

inline WORD parseShortcutKeyToken(const std::string &tokRaw) {
  std::string t = toLower(trim(tokRaw));
  if (t.size() >= 2 && t.front() == '{' && t.back() == '}') t = t.substr(1, t.size() - 2);
  if (t.empty()) return 0;
  if (t == "enter" || t == "return") return VK_RETURN;
  if (t == "tab") return VK_TAB;
  if (t == "esc" || t == "escape") return VK_ESCAPE;
  if (t == "space") return VK_SPACE;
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
  if (t.size() >= 2 && t[0] == 'f') {
    int fn = std::atoi(t.c_str() + 1);
    if (fn >= 1 && fn <= 12) return (WORD)(VK_F1 + fn - 1);
  }
  if (t.size() == 1) {
    SHORT vk = VkKeyScanA(t[0]);
    if (vk != -1) return (WORD)(vk & 0xFF);
  }
  return 0;
}

inline bool parseShortcutSpec(const std::string &shortcut, std::vector<WORD> &mods, WORD &mainVk) {
  mods.clear();
  mainVk = 0;
  std::string s = trim(shortcut);
  if (s.empty()) return false;

  // Support human-readable "Ctrl+Shift+V" / "Alt+F4" / "Enter" syntax
  bool hasHumanMod = (s.find('+') != std::string::npos && s[0] != '+');
  if (hasHumanMod) {
    size_t pos = 0;
    while (pos < s.size()) {
      size_t plus = s.find('+', pos);
      std::string part = (plus == std::string::npos) ? s.substr(pos) : s.substr(pos, plus - pos);
      std::string pl = toLower(trim(part));
      if (pl == "ctrl" || pl == "control") mods.push_back(VK_CONTROL);
      else if (pl == "alt") mods.push_back(VK_MENU);
      else if (pl == "shift") mods.push_back(VK_SHIFT);
      else if (pl == "win" || pl == "super" || pl == "meta") mods.push_back(VK_LWIN);
      else mainVk = parseShortcutKeyToken(pl);
      if (plus == std::string::npos) break;
      pos = plus + 1;
    }
    if (mainVk != 0) return true;
    mods.clear();
  }

  // Fallback: AutoHotkey-like "^+v", "!{f4}", "{enter}"
  size_t i = 0;
  while (i < s.size()) {
    char c = s[i];
    if (c == '^') { mods.push_back(VK_CONTROL); ++i; continue; }
    if (c == '!') { mods.push_back(VK_MENU); ++i; continue; }
    if (c == '+') { mods.push_back(VK_SHIFT); ++i; continue; }
    if (c == '#') { mods.push_back(VK_LWIN); ++i; continue; }
    mainVk = parseShortcutKeyToken(s.substr(i));
    break;
  }
  return mainVk != 0;
}

inline void sendShortcutToWindow(HWND targetHwnd, const std::string &shortcut) {
  std::vector<WORD> mods;
  WORD mainVk = 0;
  if (!parseShortcutSpec(shortcut, mods, mainVk)) return;
  if (targetHwnd && IsWindow(targetHwnd)) SetForegroundWindow(targetHwnd);
  Sleep(35);
  std::vector<INPUT> in;
  for (WORD m : mods) { INPUT x{}; x.type = INPUT_KEYBOARD; x.ki.wVk = m; in.push_back(x); }
  { INPUT x{}; x.type = INPUT_KEYBOARD; x.ki.wVk = mainVk; in.push_back(x); }
  { INPUT x{}; x.type = INPUT_KEYBOARD; x.ki.wVk = mainVk; x.ki.dwFlags = KEYEVENTF_KEYUP; in.push_back(x); }
  for (auto it = mods.rbegin(); it != mods.rend(); ++it) {
    INPUT x{}; x.type = INPUT_KEYBOARD; x.ki.wVk = *it; x.ki.dwFlags = KEYEVENTF_KEYUP; in.push_back(x);
  }
  SendInput((UINT)in.size(), in.data(), sizeof(INPUT));
}

inline std::wstring getStartupShortcutPath() {
  PWSTR startupDir = nullptr;
  if (FAILED(SHGetKnownFolderPath(FOLDERID_Startup, 0, nullptr, &startupDir)) || !startupDir) return L"";
  std::wstring lnkPath = std::wstring(startupDir) + L"\\SnapKit.lnk";
  CoTaskMemFree(startupDir);
  return lnkPath;
}

inline bool hasStartupShortcut() {
  std::wstring lnkPath = getStartupShortcutPath();
  if (lnkPath.empty()) return false;
  DWORD attr = GetFileAttributesW(lnkPath.c_str());
  return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

inline void syncStartupShortcut(bool enabled) {
  std::wstring lnkPath = getStartupShortcutPath();
  if (lnkPath.empty()) return;

  if (!enabled) {
    DeleteFileW(lnkPath.c_str());
    return;
  }
  wchar_t exePath[MAX_PATH]{};
  GetModuleFileNameW(nullptr, exePath, MAX_PATH);
  std::wstring dir = getExeDir();

  IShellLinkW *sl = nullptr;
  if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                 IID_IShellLinkW, (void **)&sl)) && sl) {
    sl->SetPath(exePath);
    sl->SetWorkingDirectory(dir.c_str());
    sl->SetDescription(L"SnapKit");
    sl->SetIconLocation(exePath, 0);
    IPersistFile *pf = nullptr;
    if (SUCCEEDED(sl->QueryInterface(IID_IPersistFile, (void **)&pf)) && pf) {
      pf->Save(lnkPath.c_str(), TRUE);
      pf->Release();
    }
    sl->Release();
  }
}

inline bool isFullscreenWindow(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) return false;
  wchar_t cls[128]{};
  GetClassNameW(hwnd, cls, 128);
  if (wcscmp(cls, L"Progman") == 0 || wcscmp(cls, L"WorkerW") == 0 ||
      wcscmp(cls, L"Shell_TrayWnd") == 0 || wcscmp(cls, L"Shell_SecondaryTrayWnd") == 0) {
    return false;
  }
  RECT wr{};
  if (!GetWindowRect(hwnd, &wr)) return false;
  HMONITOR hm = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
  MONITORINFO mi{sizeof(mi)};
  if (!GetMonitorInfoW(hm, &mi)) return false;
  return wr.left <= mi.rcMonitor.left && wr.top <= mi.rcMonitor.top &&
         wr.right >= mi.rcMonitor.right && wr.bottom >= mi.rcMonitor.bottom;
}

inline POINT clampToMonitorWorkArea(int x, int y, int w, int h) {
  POINT pt{x, y};
  HMONITOR hm = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
  MONITORINFO mi{sizeof(mi)};
  if (!GetMonitorInfoW(hm, &mi)) return pt;
  RECT wa = mi.rcWork;
  if (x + w > wa.right) x = std::max<int>(wa.left, x - w - 24);
  if (y + h > wa.bottom) y = std::max<int>(wa.top, y - h - 24);
  x = std::max<int>(wa.left, std::min<int>(x, wa.right - w));
  y = std::max<int>(wa.top, std::min<int>(y, wa.bottom - h));
  return {x, y};
}

} // namespace sk::sys
