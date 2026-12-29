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

inline std::string clipboardRead() {
  if (!openClipboardWithRetry()) return {};
  std::string out;
  if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
    if (auto *p = (const wchar_t *)GlobalLock(h)) {
      out = toUtf8(p);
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

inline bool fsExists(const std::string &path) {
  DWORD attr = GetFileAttributesW(toWide(path).c_str());
  return attr != INVALID_FILE_ATTRIBUTES;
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

inline void revealInExplorer(const std::string &path) {
  std::wstring arg = L"/select,\"" + toWide(path) + L"\"";
  ShellExecuteW(nullptr, L"open", L"explorer.exe", arg.c_str(), nullptr, SW_SHOWNORMAL);
}

inline void openUrl(const std::string &url) {
  ShellExecuteW(nullptr, L"open", toWide(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

inline std::string pickPathDialog(HWND owner, bool isFolder) {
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
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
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

inline ExecResult execHidden(const std::string &cmd, const std::vector<std::string> &args,
                             const std::string &cwd) {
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

  STARTUPINFOW si{};
  si.cb = sizeof(si);
  si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
  si.wShowWindow = SW_HIDE;
  si.hStdOutput = outW;
  si.hStdError = errW;
  si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);

  PROCESS_INFORMATION pi{};
  std::wstring wcwd = cwd.empty() ? getExeDir() : toWide(cwd);
  std::vector<wchar_t> mutableCmd(cmdLine.begin(), cmdLine.end());
  mutableCmd.push_back(L'\0');

  BOOL ok = CreateProcessW(nullptr, mutableCmd.data(), nullptr, nullptr, TRUE,
                           CREATE_NO_WINDOW, nullptr, wcwd.c_str(), &si, &pi);
  CloseHandle(outW);
  CloseHandle(errW);

  if (!ok) {
    CloseHandle(outR);
    CloseHandle(errR);
    res.code = -1;
    res.stderrStr = "无法启动命令: " + cmd;
    return res;
  }

  auto drainPipe = [](HANDLE h, std::string &dst) {
    char buf[4096];
    DWORD avail = 0;
    while (PeekNamedPipe(h, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
      DWORD toRead = avail < sizeof(buf) ? avail : (DWORD)sizeof(buf);
      DWORD n = 0;
      if (!ReadFile(h, buf, toRead, &n, nullptr) || n == 0) break;
      dst.append(buf, n);
    }
  };

  constexpr ULONGLONG kTimeoutMs = 60000;
  ULONGLONG startTick = GetTickCount64();
  bool timedOut = false;
  for (;;) {
    drainPipe(outR, res.stdoutStr);
    drainPipe(errR, res.stderrStr);
    DWORD wr = WaitForSingleObject(pi.hProcess, 15);
    if (wr == WAIT_OBJECT_0) break;
    if (GetTickCount64() - startTick >= kTimeoutMs) {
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
    res.stderrStr += "命令执行超时 (60s)";
  } else {
    DWORD ec = 0;
    GetExitCodeProcess(pi.hProcess, &ec);
    res.code = (int)ec;
  }

  CloseHandle(outR);
  CloseHandle(errR);
  CloseHandle(pi.hProcess);
  CloseHandle(pi.hThread);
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
  std::wstring wurl = toWide(url);
  URL_COMPONENTS uc{};
  uc.dwStructSize = sizeof(uc);
  wchar_t host[256]{}, path[2048]{};
  uc.lpszHostName = host;
  uc.dwHostNameLength = 256;
  uc.lpszUrlPath = path;
  uc.dwUrlPathLength = 2048;
  if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) {
    r.error = "无效的 URL";
    return r;
  }

  HINTERNET hSess = WinHttpOpen(L"SnapKit/2.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!hSess) { r.error = "WinHTTP 初始化失败"; return r; }
  WinHttpSetTimeouts(hSess, 5000, 5000, 10000, 10000);
  HINTERNET hConn = WinHttpConnect(hSess, host, uc.nPort, 0);
  if (!hConn) { WinHttpCloseHandle(hSess); r.error = "连接主机失败"; return r; }

  DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
  std::wstring wmethod = toWide(method.empty() ? "GET" : method);
  HINTERNET hReq = WinHttpOpenRequest(hConn, wmethod.c_str(), path, nullptr,
                                      WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
  if (!hReq) {
    WinHttpCloseHandle(hConn);
    WinHttpCloseHandle(hSess);
    r.error = "创建请求失败";
    return r;
  }

  std::wstring hdrs;
  for (auto &kv : headers) hdrs += toWide(kv.first + ": " + kv.second + "\r\n");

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
    DWORD avail = 0;
    while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
      std::string chunk(avail, 0);
      DWORD rd = 0;
      if (WinHttpReadData(hReq, chunk.data(), avail, &rd) && rd > 0) {
        r.body.append(chunk.data(), rd);
      } else {
        break;
      }
    }
  } else {
    r.error = "网络请求失败";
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
  if (!targetHwnd) { err = "未记录到活动资源管理器窗口"; return false; }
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
              if (!s.empty()) return s;
            }
          }
        }
      }
    }
  }
  return appName.empty() ? "当前应用" : appName;
}

inline SnapContext captureForegroundContext(HWND hwnd) {
  SnapContext ctx;
  ctx.clipboard = clipboardRead();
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
  } else {
    ctx.appDisplayName = getAppDisplayName(ctx.appName, ctx.appPath);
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

struct EyedropperState {
  bool done = false;
  bool cancelled = false;
  COLORREF color = 0;
  HWND overlay = nullptr;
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
    case WM_SETCURSOR:
      SetCursor(LoadCursorW(nullptr, IDC_CROSS));
      return TRUE;
    case WM_MOUSEMOVE: {
      POINT pt{};
      GetCursorPos(&pt);
      HDC sdc = GetDC(nullptr);
      st->color = GetPixel(sdc, pt.x, pt.y);
      ReleaseDC(nullptr, sdc);
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    }
    case WM_LBUTTONDOWN: {
      POINT pt{};
      GetCursorPos(&pt);
      HDC sdc = GetDC(nullptr);
      st->color = GetPixel(sdc, pt.x, pt.y);
      ReleaseDC(nullptr, sdc);
      st->done = true;
      st->cancelled = false;
      return 0;
    }
    case WM_RBUTTONDOWN:
      st->done = true;
      st->cancelled = true;
      return 0;
    case WM_CAPTURECHANGED:
      if ((HWND)lp != hwnd) {
        st->done = true;
        st->cancelled = true;
      }
      return 0;
    case WM_ACTIVATE:
      if (LOWORD(wp) == WA_INACTIVE) {
        st->done = true;
        st->cancelled = true;
      }
      return 0;
    case WM_KEYDOWN:
      if (wp == VK_ESCAPE) {
        st->done = true;
        st->cancelled = true;
      }
      return 0;
    case WM_PAINT: {
      PAINTSTRUCT ps{};
      HDC dc = BeginPaint(hwnd, &ps);
      RECT rc{};
      GetClientRect(hwnd, &rc);
      // Fill with transparent color key (RGB(1,2,3))
      HBRUSH keyBr = CreateSolidBrush(RGB(1, 2, 3));
      FillRect(dc, &rc, keyBr);
      DeleteObject(keyBr);

      POINT pt{};
      GetCursorPos(&pt);
      ScreenToClient(hwnd, &pt);
      int bx = pt.x + 20, by = pt.y + 20;
      if (bx + 116 > rc.right) bx = pt.x - 136;
      if (by + 44 > rc.bottom) by = pt.y - 64;

      // Clean Win11 floating pill preview near cursor
      HBRUSH bg = CreateSolidBrush(RGB(32, 32, 32));
      HPEN pen = CreatePen(PS_SOLID, 1, RGB(90, 90, 90));
      HGDIOBJ ob = SelectObject(dc, bg);
      HGDIOBJ op = SelectObject(dc, pen);
      RoundRect(dc, bx, by, bx + 112, by + 36, 10, 10);
      SelectObject(dc, ob);
      SelectObject(dc, op);
      DeleteObject(bg);
      DeleteObject(pen);

      HBRUSH sw = CreateSolidBrush(st->color);
      RECT swRc{bx + 8, by + 8, bx + 28, by + 28};
      FillRect(dc, &swRc, sw);
      DeleteObject(sw);

      char hexBuf[16];
      std::snprintf(hexBuf, sizeof(hexBuf), "#%02X%02X%02X", GetRValue(st->color),
                    GetGValue(st->color), GetBValue(st->color));
      std::wstring whex = toWide(hexBuf);
      SetBkMode(dc, TRANSPARENT);
      SetTextColor(dc, RGB(245, 245, 245));
      HFONT f = CreateFontW(-14, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                            CLEARTYPE_QUALITY, 0, L"Consolas");
      HGDIOBJ of = SelectObject(dc, f);
      RECT txRc{bx + 36, by + 8, bx + 108, by + 28};
      DrawTextW(dc, whex.c_str(), -1, &txRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
      SelectObject(dc, of);
      DeleteObject(f);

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
  int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
  int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
  int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
  int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);

  HWND ov = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
                            L"SnapKitEyedropper", L"", WS_POPUP, vx, vy, vw, vh,
                            nullptr, nullptr, GetModuleHandleW(nullptr), &st);
  if (!ov) return {};
  SetLayeredWindowAttributes(ov, RGB(1, 2, 3), 255, LWA_COLORKEY);
  ShowWindow(ov, SW_SHOW);
  SetForegroundWindow(ov);
  SetCapture(ov);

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

  ReleaseCapture();
  DestroyWindow(ov);
  if (st.cancelled) return {};
  return colorRefToPicked(st.color);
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

inline void sendShortcutToWindow(HWND targetHwnd, const std::string &shortcut) {
  if (targetHwnd && IsWindow(targetHwnd)) SetForegroundWindow(targetHwnd);
  Sleep(35);
  std::vector<WORD> mods;
  WORD mainVk = 0;
  size_t i = 0;
  while (i < shortcut.size()) {
    char c = shortcut[i];
    if (c == '^') { mods.push_back(VK_CONTROL); ++i; continue; }
    if (c == '!') { mods.push_back(VK_MENU); ++i; continue; }
    if (c == '+') { mods.push_back(VK_SHIFT); ++i; continue; }
    if (c == '#') { mods.push_back(VK_LWIN); ++i; continue; }
    std::string rest = toLower(shortcut.substr(i));
    if (rest == "enter" || rest == "{enter}") mainVk = VK_RETURN;
    else if (rest == "tab" || rest == "{tab}") mainVk = VK_TAB;
    else if (rest == "esc" || rest == "{esc}") mainVk = VK_ESCAPE;
    else if (rest == "space" || rest == "{space}") mainVk = VK_SPACE;
    else if (rest.size() == 1) mainVk = (WORD)VkKeyScanA(rest[0]) & 0xFF;
    break;
  }
  if (!mainVk) return;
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
