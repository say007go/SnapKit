#pragma once
#include "shortcuts.hpp"

namespace sk::ui {
// Copy legacy inputs without changing them. Existing data always takes precedence.
inline bool prepareData(const std::wstring &base) {
  using Store=ShortcutStore;
  const auto data=base+L"\\data", plugins=data+L"\\plugins", old=base+L"\\tools";
  const auto cfg=data+L"\\config.json", previous=base+L"\\config.json";
  const auto legacy=base+L"\\shortcuts.json", marker=data+L"\\.imported-v2";
  if (!Store::folder(data) || !Store::folder(plugins) || !Store::folder(data+L"\\shortcuts")) return false;
  bool importing=!Store::exists(marker);
  if (!Store::exists(cfg)) {
    if (importing && Store::exists(previous)) {
      if (!CopyFileW(previous.c_str(),cfg.c_str(),TRUE)) return false;
    } else if (!Config{}.save(cfg)) return false;
  }
  if (!importing || (!Store::exists(old) && !Store::exists(previous) && !Store::exists(legacy))) return true;
  if (Store::exists(old)) {
    WIN32_FIND_DATAW fd{};
    HANDLE h=FindFirstFileW((old+L"\\*").c_str(),&fd);
    if (h==INVALID_HANDLE_VALUE) return false;
    bool ok=true;
    do {
      std::wstring name=fd.cFileName;
      if (name==L"." || name==L".." || !(fd.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) ||
          (fd.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)) continue;
      auto from=old+L"\\"+name, to=plugins+L"\\"+name;
      auto manifest=from+L"\\tool.json";
      if (!Store::exists(manifest)) manifest=from+L"\\plugin.json";
      if (!Store::exists(manifest) || !Store::exists(from+L"\\main.js")) continue;
      if (Store::exists(to+L"\\plugin.json")) continue;
      if (!Store::folder(to) || (!Store::exists(to+L"\\main.js") &&
          !CopyFileW((from+L"\\main.js").c_str(),(to+L"\\main.js").c_str(),TRUE)) ||
          !CopyFileW(manifest.c_str(),(to+L"\\plugin.json").c_str(),TRUE)) { ok=false; break; }
    } while (FindNextFileW(h,&fd));
    DWORD err=GetLastError();
    FindClose(h);
    if (!ok || err!=ERROR_NO_MORE_FILES) return false;
  }
  if (Store::exists(legacy)) {
    Store store;
    Json doc;
    std::string raw;
    if (!store.load(base) || !readFileUtf8(legacy,raw) || !Json::parse(raw,doc)) return false;
    auto list=doc.find("shortcuts");
    if (!list || list->type!=Json::Array) return false;
    auto next=store.items;
    for (auto &row:list->arr) {
      Shortcut s{row.getStr("name"),row.getStr("path")};
      if (s.name.empty() || s.path.empty()) return false;
      auto p=store.resolve(s);
      if (!_wcsnicmp(p.c_str(),(old+L"\\").c_str(),old.size()+1))
        s.path=toUtf8(plugins+p.substr(old.size()));
      bool exists=false;
      for (auto &entry:store.items)
        if (entry.name==s.name && !_wcsicmp(store.resolve(entry).c_str(),store.resolve(s).c_str())) exists=true;
      if (!exists) next.push_back(s);
    }
    if (!store.commit(std::move(next))) return false;
  }
  if (!writeFileUtf8(marker,"2.2.0\n")) return false;
  SetFileAttributesW(marker.c_str(),FILE_ATTRIBUTE_HIDDEN);
  return true;
}
}
