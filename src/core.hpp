#pragma once
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace sk {

// ============================================================================
// UTF-8 <-> UTF-16 Utilities
// ============================================================================
inline std::wstring toWide(const std::string &s) {
  if (s.empty()) return {};
  int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
  if (n <= 0) return {};
  std::wstring w(n, 0);
  MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
  return w;
}

inline std::string toUtf8(const std::wstring &w) {
  if (w.empty()) return {};
  int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
  if (n <= 0) return {};
  std::string s(n, 0);
  WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
  return s;
}

inline std::string toLower(std::string s) {
  for (char &c : s)
    if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
  return s;
}

inline std::string trim(const std::string &s) {
  size_t a = 0, b = s.size();
  while (a < b && (unsigned char)s[a] <= ' ') ++a;
  while (b > a && (unsigned char)s[b - 1] <= ' ') --b;
  return s.substr(a, b - a);
}

inline bool readFileUtf8(const std::wstring &path, std::string &out) {
  HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                         nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  LARGE_INTEGER sz{};
  if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 0 || sz.QuadPart > 32 * 1024 * 1024) {
    CloseHandle(h);
    return false;
  }
  out.resize((size_t)sz.QuadPart);
  DWORD read = 0;
  BOOL ok = sz.QuadPart == 0 ? TRUE : ReadFile(h, out.data(), (DWORD)sz.QuadPart, &read, nullptr);
  CloseHandle(h);
  if (!ok) return false;
  out.resize(read);
  if (out.size() >= 3 && (unsigned char)out[0] == 0xEF && (unsigned char)out[1] == 0xBB &&
      (unsigned char)out[2] == 0xBF) {
    out.erase(0, 3);
  }
  return true;
}

inline bool writeFileUtf8(const std::wstring &path, const std::string &content) {
  HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                         FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  DWORD written = 0;
  BOOL ok = content.empty() ? TRUE
                            : WriteFile(h, content.data(), (DWORD)content.size(), &written, nullptr);
  CloseHandle(h);
  return ok != FALSE && written==content.size();
}

// ============================================================================
// Lightweight Zero-Dependency JSON Parser & Serializer
// ============================================================================
struct Json {
  enum Type { Null, Bool, Number, String, Array, Object };
  Type type = Null;
  bool b = false;
  double num = 0;
  std::string str;
  std::vector<Json> arr;
  std::vector<std::pair<std::string, Json>> obj;

  static Json makeNull() { return {}; }
  static Json makeBool(bool v) { Json j; j.type = Bool; j.b = v; return j; }
  static Json makeNum(double v) { Json j; j.type = Number; j.num = v; return j; }
  static Json makeStr(std::string v) { Json j; j.type = String; j.str = std::move(v); return j; }
  static Json makeArr() { Json j; j.type = Array; return j; }
  static Json makeObj() { Json j; j.type = Object; return j; }

  const Json *find(const std::string &k) const {
    if (type != Object) return nullptr;
    for (auto &kv : obj)
      if (kv.first == k) return &kv.second;
    return nullptr;
  }
  void set(const std::string &k, Json v) {
    if (type != Object) type = Object;
    for (auto &kv : obj) {
      if (kv.first == k) { kv.second = std::move(v); return; }
    }
    obj.emplace_back(k, std::move(v));
  }
  std::string getStr(const std::string &k, const std::string &def = "") const {
    auto *p = find(k);
    return (p && p->type == String) ? p->str : def;
  }
  bool getBool(const std::string &k, bool def = false) const {
    auto *p = find(k);
    if (!p) return def;
    if (p->type == Bool) return p->b;
    if (p->type == Number) return p->num != 0;
    return def;
  }
  double getNum(const std::string &k, double def = 0) const {
    auto *p = find(k);
    return (p && p->type == Number) ? p->num : def;
  }

  static void appendEscaped(std::string &out, const std::string &s) {
    out.push_back('"');
    for (unsigned char c : s) {
      switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
          if (c < 0x20) {
            char buf[8];
            std::snprintf(buf, sizeof(buf), "\\u%04x", c);
            out += buf;
          } else {
            out.push_back((char)c);
          }
      }
    }
    out.push_back('"');
  }

  void dumpImpl(std::string &out, int indent, int depth) const {
    auto pad = [&](int d) {
      if (indent > 0) out.append((size_t)(d * indent), ' ');
    };
    switch (type) {
      case Null: out += "null"; break;
      case Bool: out += (b ? "true" : "false"); break;
      case Number: {
        char buf[64];
        if (std::isfinite(num) && std::floor(num) == num && std::fabs(num) < 1e15)
          std::snprintf(buf, sizeof(buf), "%.0f", num);
        else
          std::snprintf(buf, sizeof(buf), "%.15g", num);
        out += buf;
        break;
      }
      case String: appendEscaped(out, str); break;
      case Array: {
        out.push_back('[');
        for (size_t i = 0; i < arr.size(); ++i) {
          if (i) out.push_back(',');
          if (indent > 0) { out.push_back('\n'); pad(depth + 1); }
          arr[i].dumpImpl(out, indent, depth + 1);
        }
        if (indent > 0 && !arr.empty()) { out.push_back('\n'); pad(depth); }
        out.push_back(']');
        break;
      }
      case Object: {
        out.push_back('{');
        for (size_t i = 0; i < obj.size(); ++i) {
          if (i) out.push_back(',');
          if (indent > 0) { out.push_back('\n'); pad(depth + 1); }
          appendEscaped(out, obj[i].first);
          out += (indent > 0 ? ": " : ":");
          obj[i].second.dumpImpl(out, indent, depth + 1);
        }
        if (indent > 0 && !obj.empty()) { out.push_back('\n'); pad(depth); }
        out.push_back('}');
        break;
      }
    }
  }

  std::string dump(int indent = 2) const {
    std::string out;
    dumpImpl(out, indent, 0);
    return out;
  }

  struct Parser {
    const char *p, *end;
    void ws() {
      while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) ++p;
    }
    bool parseStr(std::string &out) {
      if (p >= end || *p != '"') return false;
      ++p;
      out.clear();
      while (p < end) {
        char c = *p++;
        if (c == '"') return true;
        if (c == '\\') {
          if (p >= end) return false;
          char e = *p++;
          switch (e) {
            case '"': out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/': out.push_back('/'); break;
            case 'b': out.push_back('\b'); break;
            case 'f': out.push_back('\f'); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'u': {
              if (p + 4 > end) return false;
              unsigned int cp = 0;
              for (int i = 0; i < 4; ++i) {
                char h = p[i];
                cp <<= 4;
                if (h >= '0' && h <= '9') cp |= (h - '0');
                else if (h >= 'a' && h <= 'f') cp |= (h - 'a' + 10);
                else if (h >= 'A' && h <= 'F') cp |= (h - 'A' + 10);
                else return false;
              }
              p += 4;
              if (cp >= 0xD800 && cp <= 0xDBFF && p + 6 <= end && p[0] == '\\' && p[1] == 'u') {
                unsigned int lo = 0;
                bool ok = true;
                for (int i = 0; i < 4; ++i) {
                  char h = p[2 + i];
                  lo <<= 4;
                  if (h >= '0' && h <= '9') lo |= (h - '0');
                  else if (h >= 'a' && h <= 'f') lo |= (h - 'a' + 10);
                  else if (h >= 'A' && h <= 'F') lo |= (h - 'A' + 10);
                  else ok = false;
                }
                if (ok && lo >= 0xDC00 && lo <= 0xDFFF) {
                  cp = 0x10000 + (((cp - 0xD800) << 10) | (lo - 0xDC00));
                  p += 6;
                }
              }
              if (cp < 0x80) out.push_back((char)cp);
              else if (cp < 0x800) {
                out.push_back((char)(0xC0 | (cp >> 6)));
                out.push_back((char)(0x80 | (cp & 0x3F)));
              } else if (cp < 0x10000) {
                out.push_back((char)(0xE0 | (cp >> 12)));
                out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
                out.push_back((char)(0x80 | (cp & 0x3F)));
              } else {
                out.push_back((char)(0xF0 | (cp >> 18)));
                out.push_back((char)(0x80 | ((cp >> 12) & 0x3F)));
                out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
                out.push_back((char)(0x80 | (cp & 0x3F)));
              }
              break;
            }
            default: return false;
          }
        } else {
          out.push_back(c);
        }
      }
      return false;
    }
    bool parseVal(Json &out, int depth = 0) {
      if (depth > 128) return false;
      ws();
      if (p >= end) return false;
      char c = *p;
      if (c == '"') {
        out.type = String;
        return parseStr(out.str);
      }
      if (c == '{') {
        ++p;
        out.type = Object;
        ws();
        if (p < end && *p == '}') { ++p; return true; }
        while (p < end) {
          ws();
          std::string key;
          if (!parseStr(key)) return false;
          ws();
          if (p >= end || *p != ':') return false;
          ++p;
          Json val;
          if (!parseVal(val, depth + 1)) return false;
          out.set(key, std::move(val));
          ws();
          if (p < end && *p == ',') { ++p; continue; }
          if (p < end && *p == '}') { ++p; return true; }
          return false;
        }
        return false;
      }
      if (c == '[') {
        ++p;
        out.type = Array;
        ws();
        if (p < end && *p == ']') { ++p; return true; }
        while (p < end) {
          Json val;
          if (!parseVal(val, depth + 1)) return false;
          out.arr.push_back(std::move(val));
          ws();
          if (p < end && *p == ',') { ++p; continue; }
          if (p < end && *p == ']') { ++p; return true; }
          return false;
        }
        return false;
      }
      if (c == 't' && end - p >= 4 && std::memcmp(p, "true", 4) == 0) {
        p += 4; out = makeBool(true); return true;
      }
      if (c == 'f' && end - p >= 5 && std::memcmp(p, "false", 5) == 0) {
        p += 5; out = makeBool(false); return true;
      }
      if (c == 'n' && end - p >= 4 && std::memcmp(p, "null", 4) == 0) {
        p += 4; out = makeNull(); return true;
      }
      if (c == '-' || (c >= '0' && c <= '9')) {
        char *ep = nullptr;
        double v = std::strtod(p, &ep);
        if (ep == p) return false;
        p = ep;
        out = makeNum(v);
        return true;
      }
      return false;
    }
  };

  static bool parse(const std::string &src, Json &out) {
    Parser pr{src.data(), src.data() + src.size()};
    if (!pr.parseVal(out)) return false;
    pr.ws();
    return pr.p == pr.end;
  }
};

// ============================================================================
// Domain Data Structures (100% compatible with PLUGIN_SPEC.md & config.json)
// ============================================================================
struct Config {
  std::string hotkey = "Alt+Space";
  std::string mouseTrigger = "none"; // none | MButton | XButton1 | XButton2
  bool mouseLongPress = true;
  bool ignoreFullscreen = true;
  std::string popupPosition = "cursor"; // cursor | center | last
  std::string theme = "system";         // system | light | dark
  int columns = 3;                      // 0(auto) | 3 | 4 | 5 | 6
  bool hideOnBlur = true;
  bool launchAtStartup = false;
  bool defaultQuick = false;
  bool showGlobalWhenContextMatches = true;
  int panelWidth = 328;
  int panelHeight = 320;
  bool hasPos = false;
  int panelX = 0;
  int panelY = 0;
  std::vector<std::string> pluginOrder;

  bool unreadable=false;
  static Config load(const std::wstring &path) {
    Config c;
    std::string raw;
    Json j;
    if (!readFileUtf8(path, raw) || !Json::parse(raw, j) || j.type != Json::Object) {
      // prepareData creates missing files. Never overwrite malformed user settings.
      c.unreadable=true;
      return c;
    }
    c.hotkey = j.getStr("hotkey", "Alt+Space");
    c.mouseTrigger = j.getStr("mouseTrigger", "none");
    c.mouseLongPress = j.getBool("mouseLongPress", true);
    c.ignoreFullscreen = j.getBool("ignoreFullscreen", true);
    c.defaultQuick = j.getStr("defaultPanel", "plugins") == "shortcuts";
    c.popupPosition = j.getStr("popupPosition", "cursor");
    c.theme = j.getStr("theme", "system");
    if (auto *col = j.find("columns")) {
      if (col->type == Json::String && toLower(col->str) == "auto") {
        c.columns = 0;
      } else if (col->type == Json::Number) {
        int v = (int)col->num;
        c.columns = (v == 0) ? 0 : std::clamp(v, 3, 6);
      }
    }
    c.hideOnBlur = j.getBool("hideOnBlur", true);
    c.launchAtStartup = j.getBool("launchAtStartup", false);
    c.showGlobalWhenContextMatches = j.getBool("showGlobalWhenContextMatches", true);
    c.panelWidth = std::max(280, (int)j.getNum("panelWidth", 328));
    c.panelHeight = std::max(260, (int)j.getNum("panelHeight", 320));
    if (j.find("panelX") && j.find("panelY")) {
      c.hasPos = true;
      c.panelX = (int)j.getNum("panelX", 0);
      c.panelY = (int)j.getNum("panelY", 0);
    }
    if (auto *po = j.find("pluginOrder"); po && po->type == Json::Array) {
      std::set<std::string> seen;
      for (auto &it : po->arr) {
        if (it.type == Json::String && !it.str.empty() && seen.insert(it.str).second) {
          c.pluginOrder.push_back(it.str);
        }
      }
    }
    return c;
  }

  bool save(const std::wstring &path) const {
    Json j = Json::makeObj();
    j.set("hotkey", Json::makeStr(hotkey));
    j.set("mouseTrigger", Json::makeStr(mouseTrigger));
    j.set("mouseLongPress", Json::makeBool(mouseLongPress));
    j.set("ignoreFullscreen", Json::makeBool(ignoreFullscreen));
    j.set("defaultPanel", Json::makeStr(defaultQuick ? "shortcuts" : "plugins"));
    j.set("popupPosition", Json::makeStr(popupPosition));
    j.set("theme", Json::makeStr(theme));
    j.set("columns", Json::makeNum(columns));
    j.set("hideOnBlur", Json::makeBool(hideOnBlur));
    j.set("launchAtStartup", Json::makeBool(launchAtStartup));
    j.set("showGlobalWhenContextMatches", Json::makeBool(showGlobalWhenContextMatches));
    j.set("panelWidth", Json::makeNum(panelWidth));
    j.set("panelHeight", Json::makeNum(panelHeight));
    if (hasPos) {
      j.set("panelX", Json::makeNum(panelX));
      j.set("panelY", Json::makeNum(panelY));
    }
    if (!pluginOrder.empty()) {
      Json arr = Json::makeArr();
      for (const auto &id : pluginOrder) arr.arr.push_back(Json::makeStr(id));
      j.set("pluginOrder", std::move(arr));
    }
    if (unreadable) return false;
    auto tmp=path+L".tmp";
    auto raw=j.dump(2)+"\n";
    std::string check;
    return writeFileUtf8(tmp,raw) && readFileUtf8(tmp,check) && check==raw &&
           MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
  }
};

struct InputOption {
  std::string value;
  std::string label;
};

struct InputField {
  std::string key;
  std::string label;
  std::string type; // text | textarea | number | select | toggle | path
  std::string placeholder;
  std::string defaultStr;
  bool defaultBool = false;
  bool required = false;
  bool hasMin = false;
  double minVal = 0.0;
  bool hasMax = false;
  double maxVal = 0.0;
  std::string pathKind = "file"; // file | folder
  std::vector<InputOption> options;
};

struct PluginManifest {
  std::string id;
  std::string name;
  std::string description;
  std::string icon;
  std::string category;
  std::vector<std::string> apps;
  std::vector<std::string> require;
  std::string mode; // action | form | view
  std::vector<InputField> inputs;
  std::set<std::string> permissions;
};

struct Plugin {
  PluginManifest manifest;
  std::string code;
  std::wstring dirPath;
};

struct SnapContext {
  std::string appName;
  std::string appDisplayName;
  std::string appPath;
  bool hasAppPath = false;
  std::string windowTitle;
  std::string explorerDir;
  bool hasExplorerDir = false;
  std::vector<std::string> files;
  bool folderChecked = false;
  bool hasSelectedFolder = false;
  std::string selection;
  std::string clipboard;
};

struct KvItem {
  std::string label;
  std::string value;
  bool copyable = true;
};

struct ListItem {
  std::string title;
  std::string subtitle;
  std::string value;
};

struct SnapOutput {
  std::string type; // silent | toast | copy | copy_and_toast | paste | view_text | view_kv | view_list | view_table
  std::string message;
  std::string text;
  std::string title;
  bool monospace = true;
  std::string swatch;
  std::vector<KvItem> kvItems;
  std::vector<ListItem> listItems;
  std::vector<std::string> columns;
  std::vector<std::vector<std::string>> rows;
};

struct SnapResult {
  bool ok = false;
  std::string message;
  SnapOutput output;
};

// ============================================================================
// Official 70 Fluent Icon Whitelist & Plugin Scanner
// ============================================================================
inline const std::set<std::string> &allowedIcons() {
  static const std::set<std::string> s = {
      "apps", "flash", "sparkle", "search", "filter", "settings", "wrench",
      "pin", "star", "history", "clock", "calculator", "translate", "info",
      "checkmark-circle", "dismiss-circle",
      "folder", "folder-open", "folder-add", "folder-arrow-up", "folder-arrow-right",
      "folder-zip", "archive", "document", "document-text", "document-copy",
      "document-search", "arrow-export", "arrow-import", "delete", "rename", "open",
      "clipboard", "clipboard-paste", "clipboard-text", "copy", "cut",
      "text-case-title", "text-align-left", "text-bullet-list", "code-text",
      "braces", "number-symbol", "broom",
      "color", "eyedropper", "image", "image-edit", "screenshot", "crop",
      "resize-image", "camera", "play", "speaker",
      "window", "window-apps", "window-dev-tools", "desktop", "terminal",
      "code", "bug", "globe", "link", "qr-code", "lock-closed", "key",
      "arrow-sync", "power"
  };
  return s;
}

inline bool isKebabCase(const std::string &s) {
  if (s.size() < 2 || s.size() > 48) return false;
  bool prevDash = true;
  for (char c : s) {
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
      prevDash = false;
    } else if (c == '-') {
      if (prevDash) return false;
      prevDash = true;
    } else {
      return false;
    }
  }
  return !prevDash;
}

inline std::vector<Plugin> loadAllPlugins(const std::wstring &pluginsDir, const std::wstring &cacheDir,
                                      std::vector<std::string> *outErrors = nullptr) {
  std::vector<Plugin> plugins;
  std::vector<std::string> errors;

  WIN32_FIND_DATAW fd{};
  HANDLE hf = FindFirstFileW((pluginsDir + L"\\*").c_str(), &fd);
  if (hf != INVALID_HANDLE_VALUE) {
    do {
      if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
      std::wstring folderW = fd.cFileName;
      if (folderW.empty() || folderW[0] == L'.' || folderW[0] == L'_') continue;
      std::string folder = toUtf8(folderW);
      std::wstring dir = pluginsDir + L"\\" + folderW;
      std::wstring mPath = dir + L"\\plugin.json";
      std::wstring cPath = dir + L"\\main.js";

      std::string mRaw, code;
      if (!readFileUtf8(mPath, mRaw) || !readFileUtf8(cPath, code)) {
        errors.push_back("[" + folder + "] 缺少 plugin.json 或 main.js");
        continue;
      }
      Json j;
      if (!Json::parse(mRaw, j) || j.type != Json::Object) {
        errors.push_back("[" + folder + "] plugin.json 解析失败或根节点不是对象");
        continue;
      }

      Plugin t;
      t.dirPath = dir;
      t.code = std::move(code);
      t.manifest.id = j.getStr("id");
      t.manifest.name = j.getStr("name");
      t.manifest.description = j.getStr("description");
      t.manifest.icon = j.getStr("icon");
      t.manifest.category = j.getStr("category", "通用");
      t.manifest.mode = j.getStr("mode");

      if (t.manifest.id != folder || !isKebabCase(t.manifest.id)) {
        errors.push_back("[" + folder + "] id 必须与文件夹名一致且为 kebab-case");
        continue;
      }
      if (trim(t.manifest.name).empty()) {
        errors.push_back("[" + folder + "] 缺少插件名称 name");
        continue;
      }
      if (!allowedIcons().count(t.manifest.icon)) {
        errors.push_back("[" + folder + "] 图标不在官方 Fluent 白名单中: " + t.manifest.icon);
        continue;
      }
      if (t.manifest.mode != "action" && t.manifest.mode != "form" && t.manifest.mode != "view") {
        errors.push_back("[" + folder + "] mode 必须为 action / form / view");
        continue;
      }

      if (auto *apps = j.find("apps"); apps && apps->type == Json::Array) {
        for (auto &a : apps->arr)
          if (a.type == Json::String && !a.str.empty()) t.manifest.apps.push_back(a.str);
      }
      if (t.manifest.apps.empty()) {
        errors.push_back("[" + folder + "] apps 必须为非空数组");
        continue;
      }

      static const std::set<std::string> kAllowedReqs = {
          "selection", "clipboard", "files", "folders", "explorer_dir"};
      static const std::set<std::string> kAllowedPerms = {
          "clipboard", "fs", "trash", "reveal", "explorer", "color", "exec", "http", "keys", "url"};
      static const std::set<std::string> kAllowedInputTypes = {
          "text", "textarea", "number", "select", "toggle", "path"};

      bool badMeta = false;
      if (auto *req = j.find("require"); req && req->type == Json::Array) {
        for (auto &r : req->arr) {
          if (r.type != Json::String || !kAllowedReqs.count(r.str)) {
            errors.push_back("[" + folder + "] require 包含不支持的值: " + (r.type == Json::String ? r.str : "<非字符串>"));
            badMeta = true;
            break;
          }
          t.manifest.require.push_back(r.str);
        }
      }
      if (badMeta) continue;

      if (auto *perms = j.find("permissions"); perms && perms->type == Json::Array) {
        for (auto &p : perms->arr) {
          if (p.type != Json::String || !kAllowedPerms.count(p.str)) {
            errors.push_back("[" + folder + "] permissions 包含不支持的权限: " + (p.type == Json::String ? p.str : "<非字符串>"));
            badMeta = true;
            break;
          }
          t.manifest.permissions.insert(p.str);
        }
      }
      if (badMeta) continue;

      std::set<std::string> seenInputKeys;
      if (auto *inps = j.find("inputs"); inps && inps->type == Json::Array) {
        for (auto &f : inps->arr) {
          if (f.type != Json::Object) {
            errors.push_back("[" + folder + "] inputs 项必须为对象");
            badMeta = true;
            break;
          }
          InputField fld;
          fld.key = trim(f.getStr("key"));
          fld.label = trim(f.getStr("label"));
          fld.type = f.getStr("type", "text");
          if (fld.key.empty() || !seenInputKeys.insert(fld.key).second) {
            errors.push_back("[" + folder + "] inputs 存在空 key 或重复 key: " + fld.key);
            badMeta = true;
            break;
          }
          if (!kAllowedInputTypes.count(fld.type)) {
            errors.push_back("[" + folder + "] inputs 包含不支持的控件类型: " + fld.type);
            badMeta = true;
            break;
          }
          fld.placeholder = f.getStr("placeholder");
          fld.required = f.getBool("required", false);
          if (auto *mn = f.find("min"); mn && mn->type == Json::Number) {
            fld.hasMin = true;
            fld.minVal = mn->num;
          }
          if (auto *mx = f.find("max"); mx && mx->type == Json::Number) {
            fld.hasMax = true;
            fld.maxVal = mx->num;
          }
          fld.pathKind = f.getStr("pathKind", "file");
          if (auto *dv = f.find("default")) {
            if (dv->type == Json::Bool) fld.defaultBool = dv->b;
            else if (dv->type == Json::String) fld.defaultStr = dv->str;
            else if (dv->type == Json::Number) fld.defaultStr = dv->dump(0);
          }
          if (auto *opts = f.find("options"); opts && opts->type == Json::Array) {
            for (auto &o : opts->arr) {
              if (o.type == Json::Object)
                fld.options.push_back({o.getStr("value"), o.getStr("label")});
            }
          }
          if (fld.type == "select" && fld.options.empty()) {
            errors.push_back("[" + folder + "] select 字段缺少有效 options: " + fld.key);
            badMeta = true;
            break;
          }
          t.manifest.inputs.push_back(std::move(fld));
        }
      }
      if (badMeta) continue;
      if (t.manifest.mode == "form" && (t.manifest.inputs.empty() || t.manifest.inputs.size() > 5)) {
        errors.push_back("[" + folder + "] form 模式必须提供 1~5 个 inputs 字段");
        continue;
      }

      plugins.push_back(std::move(t));
    } while (FindNextFileW(hf, &fd));
    FindClose(hf);
  }

  std::sort(plugins.begin(), plugins.end(),
            [](const Plugin &a, const Plugin &b) { return a.manifest.id < b.manifest.id; });

  std::wstring logPath = cacheDir + L"\\plugin-errors.log";
  if (!errors.empty()) {
    CreateDirectoryW(cacheDir.c_str(), nullptr);
    std::string text = "SnapKit 插件加载错误:\r\n";
    for (auto &e : errors) text += "- " + e + "\r\n";
    writeFileUtf8(logPath, text);
  } else {
    DeleteFileW(logPath.c_str());
  }
  if (outErrors) *outErrors = errors;
  return plugins;
}

inline bool isGlobalPlugin(const Plugin &t) {
  for (auto &a : t.manifest.apps)
    if (a == "*") return true;
  return false;
}

inline bool isSupportedFileManagerApp(const std::string &lowApp) {
  return lowApp == "explorer.exe" || lowApp == "arke.exe";
}

inline bool matchesCurrentApp(const Plugin &t, const std::string &appName) {
  if (appName.empty()) return false;
  std::string cur = toLower(appName);
  for (auto &a : t.manifest.apps) {
    if (a == "*") continue;
    std::string rule = toLower(a);
    if (rule == cur) return true;
    if (rule == "explorer.exe" && isSupportedFileManagerApp(cur)) return true;
  }
  return false;
}

inline std::pair<bool, std::string> checkRequirements(const Plugin &t, const SnapContext &ctx) {
  for (auto &r : t.manifest.require) {
    if (r == "selection" && ctx.selection.empty()) return {false, "需要先选中文本"};
    if (r == "clipboard" && ctx.clipboard.empty()) return {false, "剪贴板为空"};
    if (r == "files" && ctx.files.empty()) return {false, "需在文件管理器中选中文件"};
    if (r == "folders") {
      bool hasFolder = ctx.folderChecked ? ctx.hasSelectedFolder : false;
      if (!ctx.folderChecked) {
        for (const auto &p : ctx.files) {
          DWORD attr = GetFileAttributesW(toWide(p).c_str());
          if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
            hasFolder = true;
            break;
          }
        }
      }
      if (!hasFolder) return {false, "需在文件管理器中选中文件夹"};
    }
    if (r == "explorer_dir" && !ctx.hasExplorerDir) return {false, "仅在文件管理器窗口可用"};
  }
  return {true, ""};
}

} // namespace sk
