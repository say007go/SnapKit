#pragma once
#include "core.hpp"
#include <shlwapi.h>
#include <wincodec.h>
#include <commctrl.h>
#include <deque>

namespace sk::ui {
struct Shortcut {
  std::string name, path;
  std::wstring filename, group;
  mutable std::wstring cachedTarget;
  FILETIME written{};
  DWORD bytes=0;
  bool matches(const std::wstring &q) const {
    return q.empty() || StrStrIW(toWide(name).c_str(), q.c_str()) != nullptr;
  }
};

struct ShortcutStore {
  std::wstring root, file;
  std::vector<Shortcut> items;
  bool valid = true;

  std::wstring resolve(const Shortcut &s) const {
    // Directory enumeration supplies all list metadata. Resolve only on demand.
    if (s.path.empty() && !s.filename.empty()) {
      if (s.cachedTarget.empty()) {
        s.cachedTarget=targetOf(disk(s));
        if (s.cachedTarget.empty()) s.cachedTarget=disk(s);
      }
      return s.cachedTarget;
    }
    auto p = toWide(s.path);
    return PathIsRelativeW(p.c_str()) ? root + L"\\" + p : p;
  }
  Shortcut make(std::wstring p) const {
    while (p.size() > 3 && p.back() == L'\\') p.pop_back();
    std::wstring name = PathFindFileNameW(p.c_str());
    if (name.empty() || p.size() == 3) name = p;
    auto ext = PathFindExtensionW(name.c_str());
    if (!_wcsicmp(ext,L".lnk") || !_wcsicmp(ext,L".exe")) name.resize(ext-name.c_str());
    if (name.empty()) name = p;
    if (p.size() > root.size() && p[root.size()] == L'\\' &&
        !_wcsnicmp(p.c_str(),root.c_str(),root.size())) p.erase(0,root.size()+1);
    return {toUtf8(name),toUtf8(p)};
  }
  std::wstring dir;
  static bool exists(const std::wstring &p) { return GetFileAttributesW(p.c_str())!=INVALID_FILE_ATTRIBUTES; }
  static bool folder(const std::wstring &p) {
    return CreateDirectoryW(p.c_str(),nullptr) ||
      (exists(p) && (GetFileAttributesW(p.c_str())&FILE_ATTRIBUTE_DIRECTORY));
  }
  static bool linkFile(const std::wstring &p) {
    return !_wcsicmp(PathFindExtensionW(p.c_str()),L".lnk");
  }
  std::wstring parent(const Shortcut &s) const { return s.group.empty()?dir:dir+L"\\"+s.group; }
  std::wstring disk(const Shortcut &s) const { return parent(s)+L"\\"+s.filename; }

  // Preserve arguments, custom icons and working directories of existing links.
  static bool createLink(const std::wstring &target,const std::wstring &dest) {
    if (linkFile(target)) return CopyFileW(target.c_str(),dest.c_str(),TRUE)!=FALSE;
    IShellLinkW *link=nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&link)))) return false;
    IPersistFile *pf=nullptr;
    bool ok=false;
    if (SUCCEEDED(link->SetPath(target.c_str())) && SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&pf)))) {
      link->SetRelativePath(dest.c_str(),0);
      if (!_wcsicmp(PathFindExtensionW(target.c_str()),L".exe")) {
        auto parent=target.substr(0,target.find_last_of(L'\\'));
        link->SetWorkingDirectory(parent.c_str());
      }
      ok=SUCCEEDED(pf->Save(dest.c_str(),TRUE));
      pf->Release();
    }
    link->Release();
    return ok;
  }
  static std::wstring targetOf(const std::wstring &path) {
    IShellLinkW *link=nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&link)))) return {};
    IPersistFile *pf=nullptr;
    std::wstring target;
    if (SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&pf)))) {
      wchar_t buf[32768]{};
      if (SUCCEEDED(pf->Load(path.c_str(),STGM_READ)) &&
          SUCCEEDED(link->GetPath(buf,32768,nullptr,SLGP_RAWPATH))) target=buf;
      pf->Release();
    }
    link->Release();
    return target;
  }
  std::vector<std::wstring> groups;
  static std::wstring key(const Shortcut &s) {
    return s.group.empty()?s.filename:s.group+L"/"+s.filename;
  }
  void arrange(std::vector<Shortcut> &list) const {
    std::map<std::wstring,size_t> ranks{{L"",0}};
    for (size_t i=0;i<groups.size();++i) ranks[groups[i]]=i+1;
    std::stable_sort(list.begin(),list.end(),[&](auto &a,auto &b){
      return ranks.at(a.group)<ranks.at(b.group);
    });
  }
  std::string orderData(const std::vector<Shortcut> &list) const {
    Json order=Json::makeObj(), names=Json::makeArr(), files=Json::makeArr();
    for (auto &g:groups) names.arr.push_back(Json::makeStr(toUtf8(g)));
    for (auto &s:list) files.arr.push_back(Json::makeStr(toUtf8(key(s))));
    order.set("groups",std::move(names));
    order.set("items",std::move(files));
    return order.dump(2)+"\n";
  }
  std::string loadedOrder;
  bool publish(const std::string &data) {
    std::string current;
    if (!valid || (exists(file) && !readFileUtf8(file,current)) || current!=loadedOrder) return false;
    auto tmp=file+L".tmp";
    std::string check;
    if (!writeFileUtf8(tmp,data) || !readFileUtf8(tmp,check) || check!=data ||
        !moveLocal(tmp.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) return false;
    loadedOrder=data;
    return true;
  }
  bool moveGroup(int from,int to) {
    if (!valid || from<0 || to<0 || from==to || std::max(from,to)>=(int)groups.size()) return false;
    auto saved=groups;
    auto g=groups[from];
    groups.erase(groups.begin()+from);
    groups.insert(groups.begin()+to,g);
    auto next=items;
    arrange(next);
    if (!publish(orderData(next))) { groups.swap(saved); return false; }
    items.swap(next);
    return true;
  }
  bool load(const std::wstring &base) {
    root=base;
    dir=root+L"\\data\\shortcuts";
    file=dir+L"\\order.json";
    valid=false;
    items.clear();
    groups.clear();
    if (!folder(root+L"\\data") || !folder(dir)) return false;
    // Only directory entries can become launch targets. Ignore junctions and nested folders.
    std::map<std::wstring,Shortcut> found;
    std::set<std::wstring> folders;
    auto scan=[&](const std::wstring &group) {
      auto path=group.empty()?dir:dir+L"\\"+group;
      WIN32_FIND_DATAW fd{};
      HANDLE h=FindFirstFileW((path+L"\\*").c_str(),&fd);
      if (h==INVALID_HANDLE_VALUE) return GetLastError()==ERROR_FILE_NOT_FOUND;
      do {
        std::wstring f=fd.cFileName;
        if (f==L"." || f==L".." || (fd.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)) continue;
        if (fd.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) {
          if (group.empty()) folders.insert(f);
          continue;
        }
        if (!linkFile(f)) continue;
        Shortcut s{toUtf8(f.substr(0,f.size()-4)),{},f,group};
        s.written=fd.ftLastWriteTime;
        s.bytes=fd.nFileSizeLow;
        found.emplace(key(s),s);
      } while (FindNextFileW(h,&fd));
      DWORD err=GetLastError();
      FindClose(h);
      return err==ERROR_NO_MORE_FILES;
    };
    if (!scan(L"")) return false;
    for (auto &g:folders) if (!scan(g)) return false;
    std::string raw;
    Json order=Json::makeArr();
    if (exists(file) && (!readFileUtf8(file,raw) || !Json::parse(raw,order))) return false;
    const Json *files=&order;
    if (order.type==Json::Object) {
      auto names=order.find("groups");
      files=order.find("items");
      if (!names || names->type!=Json::Array || !files) return false;
      for (auto &v:names->arr) {
        if (v.type!=Json::String) return false;
        auto g=toWide(v.str);
        if (folders.erase(g)) groups.push_back(g);
      }
    }
    if (files->type!=Json::Array) return false;
    std::vector<std::wstring> added(folders.begin(),folders.end());
    std::sort(added.begin(),added.end(),[](auto &a,auto &b){return StrCmpLogicalW(a.c_str(),b.c_str())<0;});
    groups.insert(groups.end(),added.begin(),added.end());
    for (auto &v:files->arr) {
      if (v.type!=Json::String) return false;
      auto it=found.find(toWide(v.str));
      if (it!=found.end()) { items.push_back(it->second); found.erase(it); }
    }
    for (auto &kv:found) items.push_back(kv.second);
    arrange(items);
    loadedOrder=raw;
    valid=true;
    // Record newly discovered groups (including empty ones) before the next refresh.
    if (!groups.empty() || order.type==Json::Object) {
      auto data=orderData(items);
      if (data!=raw) publish(data);
    }
    return true;
  }

  static std::wstring safeName(std::string text) {
    auto n=toWide(text);
    for (auto &ch:n) if (ch<32 || wcschr(L"<>:\"/\\|?*",ch)) ch=L'_';
    if (n.size()>160) n.resize(160);
    while (!n.empty() && (n.back()==L'.' || n.back()==L' ' || IS_HIGH_SURROGATE(n.back()))) n.pop_back();
    if (n.empty()) n=L"快捷方式";
    auto stem=n.substr(0,n.find(L'.'));
    CharUpperBuffW(stem.data(),(DWORD)stem.size());
    if (stem==L"CON" || stem==L"NUL" || stem==L"PRN" || stem==L"AUX" ||
        (stem.size()==4 && (stem.substr(0,3)==L"COM" || stem.substr(0,3)==L"LPT") && iswdigit(stem[3]))) n=L"_"+n;
    return n;
  }
  // Sync clients and Shell icon handlers can briefly hold a newly saved link.
  template<class F> static bool retryLocal(F action) {
    for (DWORD pause=8;;pause*=2) {
      if (action()) return true;
      DWORD err=GetLastError();
      if (pause>256 || (err!=ERROR_SHARING_VIOLATION && err!=ERROR_LOCK_VIOLATION &&
                        err!=ERROR_ACCESS_DENIED)) return false;
      Sleep(pause);
    }
  }
  static bool moveLocal(LPCWSTR from,LPCWSTR to,DWORD flags=0) {
    return retryLocal([&]{ return MoveFileExW(from,to,flags); });
  }
  static bool deleteLocal(LPCWSTR path) {
    return retryLocal([&]{ return DeleteFileW(path); });
  }
  // Refuse a stale rename/removal after Explorer replaces the underlying file.
  bool unchanged(const Shortcut &s) const {
    WIN32_FILE_ATTRIBUTE_DATA fd{};
    return GetFileAttributesExW(disk(s).c_str(),GetFileExInfoStandard,&fd) &&
      !(fd.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)) &&
      fd.nFileSizeLow==s.bytes && CompareFileTime(&s.written,&fd.ftLastWriteTime)==0;
  }
  bool availableGroup(const std::wstring &group) const {
    if (!valid || (!group.empty() && std::find(groups.begin(),groups.end(),group)==groups.end())) return false;
    DWORD flags=GetFileAttributesW((group.empty()?dir:dir+L"\\"+group).c_str());
    return flags!=INVALID_FILE_ATTRIBUTES && (flags&FILE_ATTRIBUTE_DIRECTORY) &&
           !(flags&FILE_ATTRIBUTE_REPARSE_POINT);
  }
  // Move the link itself. Never reconstruct its target, arguments, or icon.
  bool transfer(size_t i,const std::wstring &group) {
    if (i>=items.size() || items[i].group==group || !availableGroup(group) ||
        !availableGroup(items[i].group) || !unchanged(items[i])) return false;
    auto next=items;
    auto moved=next[i];
    next.erase(next.begin()+i);
    auto source=disk(moved);
    moved.group=group;
    auto stem=toWide(moved.name);
    for (int n=2;exists(disk(moved));++n) {
      if (n>10000) return false;
      auto label=stem+L" ("+std::to_wstring(n)+L")";
      moved.filename=label+L".lnk";
      moved.name=toUtf8(label);
    }
    auto destination=disk(moved);
    moved.cachedTarget.clear();
    next.push_back(moved);
    arrange(next);
    auto order=orderData(next);
    // No replace flag: even a file created after the check above is protected.
    if (!moveLocal(source.c_str(),destination.c_str())) return false;
    if (!publish(order)) {
      if (!moveLocal(destination.c_str(),source.c_str())) load(root);
      return false;
    }
    items.swap(next);
    return true;
  }

  bool commit(std::vector<Shortcut> next) {
    if (!valid) return false;
    // File operations are reversible until the order file is published.
    struct Change { std::wstring before,after; };
    std::vector<Change> changes;
    std::vector<std::wstring> retired;
    auto rollback=[&]() {
      for (auto it=changes.rbegin();it!=changes.rend();++it) {
        if (it->before.empty()) deleteLocal(it->after.c_str());
        else moveLocal(it->after.c_str(),it->before.c_str());
      }
      return false;
    };
    auto retire=[&](const Shortcut &old) {
      auto from=disk(old), to=from+L".old-"+std::to_wstring(GetTickCount64());
      if (!moveLocal(from.c_str(),to.c_str())) return false;
      changes.push_back({from,to});
      retired.push_back(to);
      return true;
    };
    std::map<std::wstring,Shortcut*> retained;
    for (auto &s:next) if (!s.filename.empty()) retained.emplace(key(s),&s);
    for (auto &old:items) {
      auto pos=retained.find(key(old));
      auto it=pos==retained.end()?nullptr:pos->second;
      if ((!it || it->name!=old.name || it->path!=old.path) && !unchanged(old)) return rollback();
      if (!it || it->path!=old.path) {
        if (!retire(old)) return rollback();
        if (it) it->filename.clear();
      }
    }
    for (auto &s:next) {
      auto old=disk(s);

      if (s.filename.empty() || toUtf8(s.filename.substr(0,s.filename.size()-4))!=s.name) {
        auto stem=safeName(s.name), name=stem;
        for (int i=2;exists(parent(s)+L"\\"+name+L".lnk");++i) {
          if (!s.filename.empty() && !_wcsicmp((name+L".lnk").c_str(),s.filename.c_str())) break;
          if (i>10000) return rollback();
          name=stem+L" ("+std::to_wstring(i)+L")";
        }
        bool fresh=s.filename.empty();
        s.name=toUtf8(name);
        s.filename=name+L".lnk";
        auto dest=disk(s);
        if (fresh) {
          auto tmp=dir+L"\\.snapkit-"+std::to_wstring(GetTickCount64())+L".tmp";
          if (exists(tmp) || !createLink(resolve(s),tmp)) return rollback();
          if (!moveLocal(tmp.c_str(),dest.c_str())) { deleteLocal(tmp.c_str()); return rollback(); }
          changes.push_back({L"",dest});
        } else if (old!=dest) {
          if (!moveLocal(old.c_str(),dest.c_str())) return rollback();
          changes.push_back({old,dest});
        }
        WIN32_FILE_ATTRIBUTE_DATA fd{};
        if (!GetFileAttributesExW(dest.c_str(),GetFileExInfoStandard,&fd)) return rollback();
        s.written=fd.ftLastWriteTime;
        s.bytes=fd.nFileSizeLow;
        s.cachedTarget.clear();
      }
    }
    arrange(next);
    if (!publish(orderData(next))) return rollback();
    for (auto &p:retired) deleteLocal(p.c_str());
    items.swap(next);
    return true;
  }
};


// Cache decoded pixels only. Direct2D targets are recreated each time the panel hides.
struct ShortcutIcons {
  struct Pixels { UINT w=0,h=0; std::vector<BYTE> data; };
  std::map<std::wstring,Pixels> cache;
  std::deque<std::wstring> fifo;
  void clear() { cache.clear(); fifo.clear(); }
  bool draw(ID2D1RenderTarget *rt, const std::wstring &path, D2D1_RECT_F rc) {
    if (cache.size()>=96 && !cache.count(path)) {
      cache.erase(fifo.front());
      fifo.pop_front();
    }
    auto [it,fresh] = cache.try_emplace(path);
    auto &p = it->second;
    if (fresh) {
      fifo.push_back(path);
      SHFILEINFOW info{};
      UINT flags = SHGFI_SYSICONINDEX | SHGFI_LARGEICON;
      if (PathIsUNCW(path.c_str()) || (path.size()>2 && GetDriveTypeW(path.substr(0,3).c_str())==DRIVE_REMOTE))
        flags |= SHGFI_USEFILEATTRIBUTES;
      auto list=(HIMAGELIST)SHGetFileInfoW(path.c_str(),FILE_ATTRIBUTE_NORMAL,&info,sizeof(info),flags);
      if (list) info.hIcon=ImageList_GetIcon(list,info.iIcon,ILD_TRANSPARENT);
      if (info.hIcon) {
        IWICImagingFactory *factory=nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,
                                      IID_PPV_ARGS(&factory)))) {
          IWICBitmap *bmp=nullptr;
          if (SUCCEEDED(factory->CreateBitmapFromHICON(info.hIcon,&bmp))) {
            if (SUCCEEDED(bmp->GetSize(&p.w,&p.h)) && p.w<=256 && p.h<=256) {
              p.data.resize(p.w*p.h*4);
              if (FAILED(bmp->CopyPixels(nullptr,p.w*4,(UINT)p.data.size(),p.data.data()))) p.data.clear();
            }
            bmp->Release();
          }
          factory->Release();
        }
        DestroyIcon(info.hIcon);
      }
    }
    if (p.data.empty()) return false;
    ID2D1Bitmap *bmp=nullptr;
    auto props=D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED));
    if (FAILED(rt->CreateBitmap(D2D1::SizeU(p.w,p.h),p.data.data(),4*p.w,props,&bmp))) return false;
    rt->DrawBitmap(bmp,rc);
    bmp->Release();
    return true;
  }
};
}
