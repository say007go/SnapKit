#pragma once
#include "core.hpp"
#include "sys.hpp"
#include <functional>

extern "C" {
#include "vendor/quickjs/quickjs.h"
}

namespace sk::js {

struct RuntimeHostCallbacks {
  HWND prevHwnd = nullptr;
  std::function<void()> beforePickColor;
  std::function<void(bool)> afterPickColor;
  std::function<sys::PickedColor()> pickColorOnUi;
  std::function<void()> hidePanel;
};

struct ExecEnv {
  const Plugin *plugin = nullptr;
  RuntimeHostCallbacks cb;
  ULONGLONG cpuDeadline = 0;
  bool timeoutPaused = false;
  bool timedOut = false;
};

inline int jsInterruptHandler(JSRuntime *, void *opaque) {
  auto *env = (ExecEnv *)opaque;
  if (!env || env->timeoutPaused) return 0;
  if (env->cpuDeadline != 0 && GetTickCount64() > env->cpuDeadline) {
    env->timedOut = true;
    return 1;
  }
  return 0;
}

inline std::string jsToString(JSContext *ctx, JSValueConst val) {
  if (JS_IsUndefined(val) || JS_IsNull(val)) return {};
  const char *s = JS_ToCString(ctx, val);
  if (!s) return {};
  std::string out(s);
  JS_FreeCString(ctx, s);
  return out;
}

inline std::string jsExceptionString(JSContext *ctx) {
  JSValue ex = JS_GetException(ctx);
  std::string msg;
  if (JS_IsObject(ex)) {
    JSValue m = JS_GetPropertyStr(ctx, ex, "message");
    if (!JS_IsUndefined(m)) msg = jsToString(ctx, m);
    JS_FreeValue(ctx, m);
  }
  if (msg.empty()) msg = jsToString(ctx, ex);
  JS_FreeValue(ctx, ex);
  return msg.empty() ? "插件执行发生未知错误" : msg;
}

inline JSValue makeResolvedPromise(JSContext *ctx, JSValue val) {
  JSValue funcs[2];
  JSValue p = JS_NewPromiseCapability(ctx, funcs);
  if (JS_IsException(p)) {
    JS_FreeValue(ctx, val);
    return p;
  }
  JSValue r = JS_Call(ctx, funcs[0], JS_UNDEFINED, 1, &val);
  JS_FreeValue(ctx, r);
  JS_FreeValue(ctx, val);
  JS_FreeValue(ctx, funcs[0]);
  JS_FreeValue(ctx, funcs[1]);
  return p;
}

inline JSValue makeRejectedPromise(JSContext *ctx, const std::string &errMsg) {
  JSValue funcs[2];
  JSValue p = JS_NewPromiseCapability(ctx, funcs);
  if (JS_IsException(p)) return p;
  JSValue errObj = JS_NewError(ctx);
  JS_SetPropertyStr(ctx, errObj, "message", JS_NewString(ctx, errMsg.c_str()));
  JSValue r = JS_Call(ctx, funcs[1], JS_UNDEFINED, 1, &errObj);
  JS_FreeValue(ctx, r);
  JS_FreeValue(ctx, errObj);
  JS_FreeValue(ctx, funcs[0]);
  JS_FreeValue(ctx, funcs[1]);
  return p;
}

inline bool checkPerm(JSContext *ctx, const char *perm, JSValue &outErr) {
  auto *env = (ExecEnv *)JS_GetContextOpaque(ctx);
  if (!env || !env->plugin || !env->plugin->manifest.permissions.count(perm)) {
    outErr = makeRejectedPromise(ctx, std::string("插件未在 plugin.json 中声明权限: ") + perm);
    return false;
  }
  return true;
}

// ============================================================================
// Permissioned API Bindings
// ============================================================================
inline JSValue api_clipboard_read(JSContext *ctx, JSValueConst, int, JSValueConst *) {
  JSValue err;
  if (!checkPerm(ctx, "clipboard", err)) return err;
  std::string t = sys::clipboardRead();
  return makeResolvedPromise(ctx, JS_NewStringLen(ctx, t.data(), t.size()));
}

inline JSValue api_clipboard_write(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
  JSValue err;
  if (!checkPerm(ctx, "clipboard", err)) return err;
  std::string t = argc > 0 ? jsToString(ctx, argv[0]) : "";
  if (!sys::clipboardWrite(t)) return makeRejectedPromise(ctx, "写入剪贴板失败（正被其他程序占用）");
  return makeResolvedPromise(ctx, JS_UNDEFINED);
}

inline JSValue api_fs_listDir(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
  JSValue err;
  if (!checkPerm(ctx, "fs", err)) return err;
  std::string dir = argc > 0 ? jsToString(ctx, argv[0]) : "";
  std::vector<sys::DirEntry> entries;
  std::string emsg;
  if (!sys::fsListDir(dir, entries, emsg)) return makeRejectedPromise(ctx, emsg);
  JSValue arr = JS_NewArray(ctx);
  for (uint32_t i = 0; i < (uint32_t)entries.size(); ++i) {
    JSValue o = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, o, "name", JS_NewString(ctx, entries[i].name.c_str()));
    JS_SetPropertyStr(ctx, o, "path", JS_NewString(ctx, entries[i].path.c_str()));
    JS_SetPropertyStr(ctx, o, "isDir", JS_NewBool(ctx, entries[i].isDir));
    JS_SetPropertyStr(ctx, o, "size", JS_NewFloat64(ctx, (double)entries[i].size));
    JS_SetPropertyUint32(ctx, arr, i, o);
  }
  return makeResolvedPromise(ctx, arr);
}

inline JSValue api_fs_move(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
  JSValue err;
  if (!checkPerm(ctx, "fs", err)) return err;
  std::string src = argc > 0 ? jsToString(ctx, argv[0]) : "";
  std::string dst = argc > 1 ? jsToString(ctx, argv[1]) : "";
  std::string emsg;
  if (!sys::fsMove(src, dst, emsg)) return makeRejectedPromise(ctx, emsg);
  return makeResolvedPromise(ctx, JS_UNDEFINED);
}

inline JSValue api_fs_mkdir(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
  JSValue err;
  if (!checkPerm(ctx, "fs", err)) return err;
  std::string dir = argc > 0 ? jsToString(ctx, argv[0]) : "";
  std::string emsg;
  if (!sys::fsMkdir(dir, emsg)) return makeRejectedPromise(ctx, emsg);
  return makeResolvedPromise(ctx, JS_UNDEFINED);
}

inline JSValue api_fs_exists(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
  JSValue err;
  if (!checkPerm(ctx, "fs", err)) return err;
  std::string p = argc > 0 ? jsToString(ctx, argv[0]) : "";
  return makeResolvedPromise(ctx, JS_NewBool(ctx, sys::fsExists(p)));
}

inline JSValue api_fs_stat(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
  JSValue err;
  if (!checkPerm(ctx, "fs", err)) return err;
  std::string p = argc > 0 ? jsToString(ctx, argv[0]) : "";
  sys::FileStat st = sys::fsStat(p);
  JSValue o = JS_NewObject(ctx);
  JS_SetPropertyStr(ctx, o, "exists", JS_NewBool(ctx, st.exists));
  JS_SetPropertyStr(ctx, o, "isDir", JS_NewBool(ctx, st.isDir));
  JS_SetPropertyStr(ctx, o, "size", JS_NewFloat64(ctx, (double)st.size));
  return makeResolvedPromise(ctx, o);
}

inline JSValue api_fs_readText(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
  JSValue err;
  if (!checkPerm(ctx, "fs", err)) return err;
  std::string p = argc > 0 ? jsToString(ctx, argv[0]) : "";
  std::string content;
  if (!readFileUtf8(toWide(p), content)) return makeRejectedPromise(ctx, "读取文件失败: " + p);
  return makeResolvedPromise(ctx, JS_NewStringLen(ctx, content.data(), content.size()));
}

inline JSValue api_fs_writeText(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
  JSValue err;
  if (!checkPerm(ctx, "fs", err)) return err;
  std::string p = argc > 0 ? jsToString(ctx, argv[0]) : "";
  std::string content = argc > 1 ? jsToString(ctx, argv[1]) : "";
  if (!writeFileUtf8(toWide(p), content)) return makeRejectedPromise(ctx, "写入文件失败: " + p);
  return makeResolvedPromise(ctx, JS_UNDEFINED);
}

inline JSValue api_trash(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
  JSValue err;
  if (!checkPerm(ctx, "trash", err)) return err;
  std::string p = argc > 0 ? jsToString(ctx, argv[0]) : "";
  std::string emsg;
  if (!sys::trashPath(p, emsg)) return makeRejectedPromise(ctx, emsg);
  return makeResolvedPromise(ctx, JS_UNDEFINED);
}

inline JSValue api_reveal(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
  JSValue err;
  if (!checkPerm(ctx, "reveal", err)) return err;
  std::string p = argc > 0 ? jsToString(ctx, argv[0]) : "";
  sys::revealInExplorer(p);
  return makeResolvedPromise(ctx, JS_UNDEFINED);
}

inline JSValue api_explorer_select(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
  JSValue err;
  if (!checkPerm(ctx, "explorer", err)) return err;
  auto *env = (ExecEnv *)JS_GetContextOpaque(ctx);
  std::vector<std::string> names;
  if (argc > 0 && JS_IsArray(argv[0])) {
    JSValue lenV = JS_GetPropertyStr(ctx, argv[0], "length");
    uint32_t len = 0;
    JS_ToUint32(ctx, &len, lenV);
    JS_FreeValue(ctx, lenV);
    for (uint32_t i = 0; i < len; ++i) {
      JSValue it = JS_GetPropertyUint32(ctx, argv[0], i);
      names.push_back(jsToString(ctx, it));
      JS_FreeValue(ctx, it);
    }
  }
  std::string emsg;
  if (!sys::selectExplorerItems(env->cb.prevHwnd, names, emsg))
    return makeRejectedPromise(ctx, emsg);
  return makeResolvedPromise(ctx, JS_UNDEFINED);
}

inline JSValue api_pickColor(JSContext *ctx, JSValueConst, int, JSValueConst *) {
  JSValue err;
  if (!checkPerm(ctx, "color", err)) return err;
  auto *env = (ExecEnv *)JS_GetContextOpaque(ctx);
  env->timeoutPaused = true;
  sys::PickedColor pc;
  if (env->cb.pickColorOnUi) {
    pc = env->cb.pickColorOnUi();
  } else {
    if (env->cb.beforePickColor) env->cb.beforePickColor();
    pc = sys::pickScreenColor();
    if (env->cb.afterPickColor) env->cb.afterPickColor(pc.ok);
  }
  env->cpuDeadline = GetTickCount64() + 15000;
  env->timeoutPaused = false;
  if (!pc.ok) return makeResolvedPromise(ctx, JS_NULL);
  JSValue o = JS_NewObject(ctx);
  JS_SetPropertyStr(ctx, o, "hex", JS_NewString(ctx, pc.hex.c_str()));
  JS_SetPropertyStr(ctx, o, "rgb", JS_NewString(ctx, pc.rgb.c_str()));
  JS_SetPropertyStr(ctx, o, "hsl", JS_NewString(ctx, pc.hsl.c_str()));
  return makeResolvedPromise(ctx, o);
}

inline JSValue api_exec(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
  JSValue err;
  if (!checkPerm(ctx, "exec", err)) return err;
  std::string cmd = argc > 0 ? jsToString(ctx, argv[0]) : "";
  std::vector<std::string> args;
  if (argc > 1 && JS_IsArray(argv[1])) {
    JSValue lenV = JS_GetPropertyStr(ctx, argv[1], "length");
    uint32_t len = 0;
    JS_ToUint32(ctx, &len, lenV);
    JS_FreeValue(ctx, lenV);
    for (uint32_t i = 0; i < len; ++i) {
      JSValue it = JS_GetPropertyUint32(ctx, argv[1], i);
      args.push_back(jsToString(ctx, it));
      JS_FreeValue(ctx, it);
    }
  }
  std::string cwd;
  ULONGLONG timeoutMs = 60000;
  if (argc > 2 && JS_IsObject(argv[2])) {
    JSValue cw = JS_GetPropertyStr(ctx, argv[2], "cwd");
    cwd = jsToString(ctx, cw);
    JS_FreeValue(ctx, cw);
    JSValue tm = JS_GetPropertyStr(ctx, argv[2], "timeoutMs");
    if (JS_IsNumber(tm)) {
      double tv = 60000.0;
      if (JS_ToFloat64(ctx, &tv, tm) == 0 && std::isfinite(tv) && tv > 0.0) {
        timeoutMs = (ULONGLONG)std::clamp(tv, 5000.0, 300000.0);
      }
    }
    JS_FreeValue(ctx, tm);
  }
  auto *env = (ExecEnv *)JS_GetContextOpaque(ctx);
  if (env) env->timeoutPaused = true;
  sys::ExecResult r = sys::execHidden(cmd, args, cwd, timeoutMs);
  if (env) {
    env->cpuDeadline = GetTickCount64() + 15000;
    env->timeoutPaused = false;
  }
  JSValue o = JS_NewObject(ctx);
  JS_SetPropertyStr(ctx, o, "code", JS_NewInt32(ctx, r.code));
  JS_SetPropertyStr(ctx, o, "stdout", JS_NewStringLen(ctx, r.stdoutStr.data(), r.stdoutStr.size()));
  JS_SetPropertyStr(ctx, o, "stderr", JS_NewStringLen(ctx, r.stderrStr.data(), r.stderrStr.size()));
  return makeResolvedPromise(ctx, o);
}

inline JSValue api_openUrl(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
  JSValue err;
  if (!checkPerm(ctx, "url", err)) return err;
  std::string url = argc > 0 ? jsToString(ctx, argv[0]) : "";
  if (!sys::openUrl(url)) {
    return makeRejectedPromise(ctx, "仅支持打开有效的 http:// 或 https:// 链接");
  }
  return makeResolvedPromise(ctx, JS_UNDEFINED);
}

inline JSValue api_sendKeys(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
  JSValue err;
  if (!checkPerm(ctx, "keys", err)) return err;
  auto *env = (ExecEnv *)JS_GetContextOpaque(ctx);
  if (env->cb.hidePanel) env->cb.hidePanel();
  if (argc > 0) sys::sendShortcutToWindow(env->cb.prevHwnd, jsToString(ctx, argv[0]));
  return makeResolvedPromise(ctx, JS_UNDEFINED);
}

inline JSValue api_pasteText(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
  JSValue err;
  if (!checkPerm(ctx, "keys", err)) return err;
  auto *env = (ExecEnv *)JS_GetContextOpaque(ctx);
  if (env->cb.hidePanel) env->cb.hidePanel();
  if (argc > 0) sys::pasteTextToWindow(env->cb.prevHwnd, jsToString(ctx, argv[0]));
  return makeResolvedPromise(ctx, JS_UNDEFINED);
}

inline JSValue httpResp_text(JSContext *ctx, JSValueConst thisVal, int, JSValueConst *) {
  JSValue b = JS_GetPropertyStr(ctx, thisVal, "_body");
  return makeResolvedPromise(ctx, b);
}

inline JSValue httpResp_json(JSContext *ctx, JSValueConst thisVal, int, JSValueConst *) {
  JSValue b = JS_GetPropertyStr(ctx, thisVal, "_body");
  std::string s = jsToString(ctx, b);
  JS_FreeValue(ctx, b);
  JSValue parsed = JS_ParseJSON(ctx, s.data(), s.size(), "<http.json>");
  if (JS_IsException(parsed)) return makeRejectedPromise(ctx, jsExceptionString(ctx));
  return makeResolvedPromise(ctx, parsed);
}

inline JSValue api_http_fetch(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
  JSValue err;
  if (!checkPerm(ctx, "http", err)) return err;
  std::string url = argc > 0 ? jsToString(ctx, argv[0]) : "";
  std::string method = "GET", body;
  std::vector<std::pair<std::string, std::string>> headers;
  if (argc > 1 && JS_IsObject(argv[1])) {
    JSValue m = JS_GetPropertyStr(ctx, argv[1], "method");
    if (JS_IsString(m)) method = jsToString(ctx, m);
    JS_FreeValue(ctx, m);
    JSValue b = JS_GetPropertyStr(ctx, argv[1], "body");
    if (JS_IsString(b)) body = jsToString(ctx, b);
    JS_FreeValue(ctx, b);
    JSValue h = JS_GetPropertyStr(ctx, argv[1], "headers");
    if (JS_IsObject(h)) {
      JSPropertyEnum *tab = nullptr;
      uint32_t len = 0;
      if (JS_GetOwnPropertyNames(ctx, &tab, &len, h, JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) == 0) {
        for (uint32_t i = 0; i < len; ++i) {
          const char *k = JS_AtomToCString(ctx, tab[i].atom);
          JSValue v = JS_GetProperty(ctx, h, tab[i].atom);
          if (k) {
            headers.emplace_back(k, jsToString(ctx, v));
            JS_FreeCString(ctx, k);
          }
          JS_FreeValue(ctx, v);
          JS_FreeAtom(ctx, tab[i].atom);
        }
        js_free(ctx, tab);
      }
    }
    JS_FreeValue(ctx, h);
  }
  auto *env = (ExecEnv *)JS_GetContextOpaque(ctx);
  if (env) env->timeoutPaused = true;
  sys::HttpResult r = sys::httpFetch(url, method, body, headers);
  if (env) {
    env->cpuDeadline = GetTickCount64() + 15000;
    env->timeoutPaused = false;
  }
  if (!r.error.empty()) return makeRejectedPromise(ctx, r.error);
  JSValue resp = JS_NewObject(ctx);
  JS_SetPropertyStr(ctx, resp, "ok", JS_NewBool(ctx, r.ok));
  JS_SetPropertyStr(ctx, resp, "status", JS_NewInt32(ctx, r.status));
  JS_SetPropertyStr(ctx, resp, "_body", JS_NewStringLen(ctx, r.body.data(), r.body.size()));
  JS_SetPropertyStr(ctx, resp, "text", JS_NewCFunction(ctx, httpResp_text, "text", 0));
  JS_SetPropertyStr(ctx, resp, "json", JS_NewCFunction(ctx, httpResp_json, "json", 0));
  return makeResolvedPromise(ctx, resp);
}

inline JSValue buildApiObject(JSContext *ctx) {
  JSValue api = JS_NewObject(ctx);

  JSValue clip = JS_NewObject(ctx);
  JS_SetPropertyStr(ctx, clip, "readText", JS_NewCFunction(ctx, api_clipboard_read, "readText", 0));
  JS_SetPropertyStr(ctx, clip, "writeText", JS_NewCFunction(ctx, api_clipboard_write, "writeText", 1));
  JS_SetPropertyStr(ctx, api, "clipboard", clip);

  JSValue fs = JS_NewObject(ctx);
  JS_SetPropertyStr(ctx, fs, "listDir", JS_NewCFunction(ctx, api_fs_listDir, "listDir", 1));
  JS_SetPropertyStr(ctx, fs, "move", JS_NewCFunction(ctx, api_fs_move, "move", 2));
  JS_SetPropertyStr(ctx, fs, "mkdir", JS_NewCFunction(ctx, api_fs_mkdir, "mkdir", 1));
  JS_SetPropertyStr(ctx, fs, "exists", JS_NewCFunction(ctx, api_fs_exists, "exists", 1));
  JS_SetPropertyStr(ctx, fs, "stat", JS_NewCFunction(ctx, api_fs_stat, "stat", 1));
  JS_SetPropertyStr(ctx, fs, "readText", JS_NewCFunction(ctx, api_fs_readText, "readText", 1));
  JS_SetPropertyStr(ctx, fs, "writeText", JS_NewCFunction(ctx, api_fs_writeText, "writeText", 2));
  JS_SetPropertyStr(ctx, api, "fs", fs);

  JSValue exp = JS_NewObject(ctx);
  JS_SetPropertyStr(ctx, exp, "select", JS_NewCFunction(ctx, api_explorer_select, "select", 1));
  JS_SetPropertyStr(ctx, api, "explorer", exp);

  JSValue http = JS_NewObject(ctx);
  JS_SetPropertyStr(ctx, http, "fetch", JS_NewCFunction(ctx, api_http_fetch, "fetch", 2));
  JS_SetPropertyStr(ctx, api, "http", http);

  JS_SetPropertyStr(ctx, api, "trash", JS_NewCFunction(ctx, api_trash, "trash", 1));
  JS_SetPropertyStr(ctx, api, "reveal", JS_NewCFunction(ctx, api_reveal, "reveal", 1));
  JS_SetPropertyStr(ctx, api, "pickColor", JS_NewCFunction(ctx, api_pickColor, "pickColor", 0));
  JS_SetPropertyStr(ctx, api, "exec", JS_NewCFunction(ctx, api_exec, "exec", 3));
  JS_SetPropertyStr(ctx, api, "openUrl", JS_NewCFunction(ctx, api_openUrl, "openUrl", 1));
  JS_SetPropertyStr(ctx, api, "sendKeys", JS_NewCFunction(ctx, api_sendKeys, "sendKeys", 1));
  JS_SetPropertyStr(ctx, api, "pasteText", JS_NewCFunction(ctx, api_pasteText, "pasteText", 1));
  return api;
}

inline JSValue buildContextObject(JSContext *ctx, const SnapContext &sc) {
  JSValue o = JS_NewObject(ctx);
  JS_SetPropertyStr(ctx, o, "appName", JS_NewString(ctx, sc.appName.c_str()));
  JS_SetPropertyStr(ctx, o, "appPath",
                    sc.hasAppPath ? JS_NewString(ctx, sc.appPath.c_str()) : JS_NULL);
  JS_SetPropertyStr(ctx, o, "windowTitle", JS_NewString(ctx, sc.windowTitle.c_str()));
  JS_SetPropertyStr(ctx, o, "explorerDir",
                    sc.hasExplorerDir ? JS_NewString(ctx, sc.explorerDir.c_str()) : JS_NULL);
  JSValue files = JS_NewArray(ctx);
  for (uint32_t i = 0; i < (uint32_t)sc.files.size(); ++i)
    JS_SetPropertyUint32(ctx, files, i, JS_NewString(ctx, sc.files[i].c_str()));
  JS_SetPropertyStr(ctx, o, "files", files);
  JS_SetPropertyStr(ctx, o, "selection", JS_NewString(ctx, sc.selection.c_str()));
  JS_SetPropertyStr(ctx, o, "clipboard",
                    JS_NewStringLen(ctx, sc.clipboard.data(), sc.clipboard.size()));
  return o;
}

inline JSValue buildInputsObject(JSContext *ctx, const std::map<std::string, Json> &inputs) {
  JSValue o = JS_NewObject(ctx);
  for (auto &[k, v] : inputs) {
    if (v.type == Json::Null) JS_SetPropertyStr(ctx, o, k.c_str(), JS_NULL);
    else if (v.type == Json::Bool) JS_SetPropertyStr(ctx, o, k.c_str(), JS_NewBool(ctx, v.b));
    else if (v.type == Json::Number) JS_SetPropertyStr(ctx, o, k.c_str(), JS_NewFloat64(ctx, v.num));
    else JS_SetPropertyStr(ctx, o, k.c_str(), JS_NewStringLen(ctx, v.str.data(), v.str.size()));
  }
  return o;
}

inline JSModuleDef *pluginModuleLoader(JSContext *ctx, const char *moduleName, void *opaque) {
  auto *code = (const std::string *)opaque;
  if (!code || std::strcmp(moduleName, "plugin://main.js") != 0) {
    JS_ThrowReferenceError(ctx, "不支持加载外部模块: %s", moduleName);
    return nullptr;
  }
  JSValue fn = JS_Eval(ctx, code->data(), code->size(), "main.js",
                       JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
  if (JS_IsException(fn)) return nullptr;
  auto *m = (JSModuleDef *)JS_VALUE_GET_PTR(fn);
  JS_FreeValue(ctx, fn);
  return m;
}

inline SnapResult parseSnapResult(JSContext *ctx, JSValue val) {
  SnapResult res;
  if (!JS_IsObject(val)) {
    res.ok = false;
    res.message = "插件返回格式不符合 PLUGIN_SPEC 规范";
    return res;
  }
  JSValue okV = JS_GetPropertyStr(ctx, val, "ok");
  if (!JS_IsBool(okV)) {
    JS_FreeValue(ctx, okV);
    res.ok = false;
    res.message = "插件返回格式不符合 PLUGIN_SPEC 规范";
    return res;
  }
  res.ok = JS_ToBool(ctx, okV) > 0;
  JS_FreeValue(ctx, okV);

  if (!res.ok) {
    JSValue m = JS_GetPropertyStr(ctx, val, "message");
    res.message = jsToString(ctx, m);
    JS_FreeValue(ctx, m);
    if (res.message.empty()) res.message = "插件执行失败";
    return res;
  }

  JSValue outV = JS_GetPropertyStr(ctx, val, "output");
  if (!JS_IsObject(outV)) {
    JS_FreeValue(ctx, outV);
    res.output.type = "silent";
    return res;
  }

  auto getStrProp = [&](const char *k) {
    JSValue v = JS_GetPropertyStr(ctx, outV, k);
    std::string s = jsToString(ctx, v);
    JS_FreeValue(ctx, v);
    return s;
  };
  res.output.type = getStrProp("type");
  res.output.message = getStrProp("message");
  res.output.text = getStrProp("text");
  res.output.title = getStrProp("title");
  res.output.swatch = getStrProp("swatch");

  JSValue monoV = JS_GetPropertyStr(ctx, outV, "monospace");
  if (JS_IsBool(monoV)) res.output.monospace = JS_ToBool(ctx, monoV) > 0;
  JS_FreeValue(ctx, monoV);

  JSValue itemsV = JS_GetPropertyStr(ctx, outV, "items");
  if (JS_IsArray(itemsV)) {
    JSValue lenV = JS_GetPropertyStr(ctx, itemsV, "length");
    uint32_t len = 0;
    JS_ToUint32(ctx, &len, lenV);
    JS_FreeValue(ctx, lenV);
    for (uint32_t i = 0; i < len; ++i) {
      JSValue it = JS_GetPropertyUint32(ctx, itemsV, i);
      if (JS_IsObject(it)) {
        if (res.output.type == "view_kv") {
          KvItem kv;
          JSValue lv = JS_GetPropertyStr(ctx, it, "label");
          JSValue vv = JS_GetPropertyStr(ctx, it, "value");
          JSValue cv = JS_GetPropertyStr(ctx, it, "copyable");
          kv.label = jsToString(ctx, lv);
          kv.value = jsToString(ctx, vv);
          kv.copyable = !JS_IsBool(cv) || JS_ToBool(ctx, cv) > 0;
          JS_FreeValue(ctx, lv); JS_FreeValue(ctx, vv); JS_FreeValue(ctx, cv);
          res.output.kvItems.push_back(std::move(kv));
        } else if (res.output.type == "view_list") {
          ListItem li;
          JSValue tv = JS_GetPropertyStr(ctx, it, "title");
          JSValue sv = JS_GetPropertyStr(ctx, it, "subtitle");
          JSValue vv = JS_GetPropertyStr(ctx, it, "value");
          li.title = jsToString(ctx, tv);
          li.subtitle = jsToString(ctx, sv);
          li.value = jsToString(ctx, vv);
          JS_FreeValue(ctx, tv); JS_FreeValue(ctx, sv); JS_FreeValue(ctx, vv);
          res.output.listItems.push_back(std::move(li));
        }
      }
      JS_FreeValue(ctx, it);
    }
  }
  JS_FreeValue(ctx, itemsV);

  if (res.output.type == "view_table") {
    JSValue colsV = JS_GetPropertyStr(ctx, outV, "columns");
    if (JS_IsArray(colsV)) {
      JSValue lenV = JS_GetPropertyStr(ctx, colsV, "length");
      uint32_t len = 0;
      JS_ToUint32(ctx, &len, lenV);
      JS_FreeValue(ctx, lenV);
      for (uint32_t i = 0; i < len; ++i) {
        JSValue c = JS_GetPropertyUint32(ctx, colsV, i);
        res.output.columns.push_back(jsToString(ctx, c));
        JS_FreeValue(ctx, c);
      }
    }
    JS_FreeValue(ctx, colsV);

    JSValue rowsV = JS_GetPropertyStr(ctx, outV, "rows");
    if (JS_IsArray(rowsV)) {
      JSValue lenV = JS_GetPropertyStr(ctx, rowsV, "length");
      uint32_t len = 0;
      JS_ToUint32(ctx, &len, lenV);
      JS_FreeValue(ctx, lenV);
      for (uint32_t i = 0; i < len; ++i) {
        JSValue rv = JS_GetPropertyUint32(ctx, rowsV, i);
        std::vector<std::string> row;
        if (JS_IsArray(rv)) {
          JSValue rlV = JS_GetPropertyStr(ctx, rv, "length");
          uint32_t rl = 0;
          JS_ToUint32(ctx, &rl, rlV);
          JS_FreeValue(ctx, rlV);
          for (uint32_t j = 0; j < rl; ++j) {
            JSValue cell = JS_GetPropertyUint32(ctx, rv, j);
            row.push_back(jsToString(ctx, cell));
            JS_FreeValue(ctx, cell);
          }
        }
        JS_FreeValue(ctx, rv);
        res.output.rows.push_back(std::move(row));
      }
    }
    JS_FreeValue(ctx, rowsV);
  }

  JS_FreeValue(ctx, outV);
  return res;
}

inline bool checkPluginSyntax(const Plugin &plugin, std::string &errOut) {
  JSRuntime *rt = JS_NewRuntime();
  if (!rt) {
    errOut = "无法初始化 QuickJS 运行时";
    return false;
  }
  JSContext *ctx = JS_NewContext(rt);
  JSValue fn = JS_Eval(ctx, plugin.code.data(), plugin.code.size(), "main.js",
                       JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
  bool ok = !JS_IsException(fn);
  if (!ok) errOut = jsExceptionString(ctx);
  else JS_FreeValue(ctx, fn);
  JS_FreeContext(ctx);
  JS_FreeRuntime(rt);
  return ok;
}

inline SnapResult executePlugin(const Plugin &plugin, const SnapContext &sc,
                                const std::map<std::string, Json> &inputs,
                                const RuntimeHostCallbacks &cb) {
  SnapResult result;
  JSRuntime *rt = JS_NewRuntime();
  if (!rt) {
    result.ok = false;
    result.message = "无法初始化 QuickJS 运行时";
    return result;
  }
  JS_SetMemoryLimit(rt, 32 * 1024 * 1024);
  JS_SetMaxStackSize(rt, 1024 * 1024);
  JS_SetModuleLoaderFunc(rt, nullptr, pluginModuleLoader, (void *)&plugin.code);

  JSContext *ctx = JS_NewContext(rt);
  ExecEnv env{&plugin, cb, GetTickCount64() + 15000, false, false};
  JS_SetContextOpaque(ctx, &env);
  JS_SetInterruptHandler(rt, jsInterruptHandler, &env);

  JSValue global = JS_GetGlobalObject(ctx);
  JS_SetPropertyStr(ctx, global, "__sk_context", buildContextObject(ctx, sc));
  JS_SetPropertyStr(ctx, global, "__sk_inputs", buildInputsObject(ctx, inputs));
  JS_SetPropertyStr(ctx, global, "__sk_api", buildApiObject(ctx));
  JS_FreeValue(ctx, global);

  static const char *bootstrapCode = R"(
    globalThis.console = { log() {}, info() {}, warn() {}, error() {}, debug() {} };
    globalThis.__sk_done = false;
    globalThis.__sk_err = null;
    globalThis.__sk_res = null;
    import("plugin://main.js")
      .then(async (mod) => {
        if (typeof mod.run !== "function") {
          throw new Error("插件缺少导出的 run() 函数");
        }
        globalThis.__sk_res = await mod.run({
          context: Object.freeze(__sk_context),
          inputs: __sk_inputs,
          api: __sk_api
        });
        globalThis.__sk_done = true;
      })
      .catch((e) => {
        globalThis.__sk_err = e && e.message ? String(e.message) : String(e);
        globalThis.__sk_done = true;
      });
  )";

  JSValue evalRes = JS_Eval(ctx, bootstrapCode, std::strlen(bootstrapCode), "<bootstrap>",
                            JS_EVAL_TYPE_MODULE);
  if (JS_IsException(evalRes)) {
    result.ok = false;
    result.message = env.timedOut ? "插件执行超时（可能存在死循环）" : jsExceptionString(ctx);
  } else {
    JS_FreeValue(ctx, evalRes);
    JSContext *pctx = nullptr;
    int guard = 0;
    while (JS_ExecutePendingJob(rt, &pctx) > 0 && ++guard < 10000) {}

    if (env.timedOut) {
      result.ok = false;
      result.message = "插件执行超时（可能存在死循环）";
    } else {
      JSValue g = JS_GetGlobalObject(ctx);
      JSValue errV = JS_GetPropertyStr(ctx, g, "__sk_err");
      JSValue resV = JS_GetPropertyStr(ctx, g, "__sk_res");
      if (!JS_IsNull(errV) && !JS_IsUndefined(errV)) {
        result.ok = false;
        result.message = jsToString(ctx, errV);
      } else {
        result = parseSnapResult(ctx, resV);
      }
      JS_FreeValue(ctx, errV);
      JS_FreeValue(ctx, resV);
      JS_FreeValue(ctx, g);
    }
  }

  JS_FreeContext(ctx);
  JS_FreeRuntime(rt);
  return result;
}

} // namespace sk::js
