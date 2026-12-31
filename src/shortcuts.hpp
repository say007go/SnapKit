#pragma once
#include "core.hpp"
#include <shlwapi.h>
#include <wincodec.h>
#include <commctrl.h>
#include <commoncontrols.h>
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
  static bool createLink(const std::wstring &target,const std::wstring &dest,
                         const std::wstring &finalDir={}) {
    if (linkFile(target)) return CopyFileW(target.c_str(),dest.c_str(),TRUE)!=FALSE;
    IShellLinkW *link=nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&link)))) return false;
    IPersistFile *pf=nullptr;
    bool ok=false;
    if (SUCCEEDED(link->SetPath(target.c_str())) && SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&pf)))) {
      std::wstring baseDir=finalDir.empty()?dest.substr(0,dest.find_last_of(L'\\')):finalDir;
      DWORD targetAttr=GetFileAttributesW(target.c_str());
      DWORD toAttr=(targetAttr!=INVALID_FILE_ATTRIBUTES && (targetAttr&FILE_ATTRIBUTE_DIRECTORY))
                       ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
      wchar_t rel[MAX_PATH]{};
      if (!baseDir.empty() && PathRelativePathToW(rel,baseDir.c_str(),FILE_ATTRIBUTE_DIRECTORY,
                                                  target.c_str(),toAttr)) {
        link->SetRelativePath(rel,0);
      }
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
  struct LaunchInfo {
    std::wstring target, args, cwd;
    int show=SW_SHOWNORMAL;
    bool missing=false, program=false;
    static std::wstring expand(const std::wstring &value) {
      if (value.find(L'%')==std::wstring::npos) return value;
      DWORD n=ExpandEnvironmentStringsW(value.c_str(),nullptr,0);
      if (!n) return value;
      std::wstring out(n,0);
      if (ExpandEnvironmentStringsW(value.c_str(),out.data(),n)!=n) return value;
      out.pop_back();
      return out;
    }
    static bool absent(DWORD err) {
      return err==ERROR_FILE_NOT_FOUND || err==ERROR_PATH_NOT_FOUND;
    }
    static LaunchInfo read(const std::wstring &path,bool forMenu=false) {
      LaunchInfo result;
      IShellLinkW *link=nullptr;
      if (FAILED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&link)))) return result;
      IPersistFile *pf=nullptr;
      std::wstring buf(32768,0);
      if (SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&pf)))) {
        if (SUCCEEDED(pf->Load(path.c_str(),STGM_READ)) &&
            link->GetPath(buf.data(),(int)buf.size(),nullptr,0)==S_OK && buf[0]) {
          result.target=expand(buf.c_str());
          bool exe=!_wcsicmp(PathFindExtensionW(result.target.c_str()),L".exe");
          // Shell namespace links without a filesystem path still open through Windows.
          if ((!forMenu || exe) && !PathIsRelativeW(result.target.c_str())) {
            DWORD attrs=GetFileAttributesW(result.target.c_str());
            if (attrs==INVALID_FILE_ATTRIBUTES) result.missing=absent(GetLastError());
            else if (exe && !(attrs&FILE_ATTRIBUTE_DIRECTORY)) {
              buf[0]=0;
              if (SUCCEEDED(link->GetArguments(buf.data(),(int)buf.size()))) {
                result.args=buf.c_str();
                buf[0]=0;
                if (SUCCEEDED(link->GetWorkingDirectory(buf.data(),(int)buf.size()))) {
                  result.cwd=expand(buf.c_str());
                  link->GetShowCmd(&result.show);
                  result.program=true;
                }
              }
            }
          }
        }
        pf->Release();
      }
      link->Release();
      return result;
    }
    // All strings referenced by the shell request live in the caller's frame.
    void prepare(SHELLEXECUTEINFOW &se,HWND owner,const std::wstring &path,bool elevate) const {
      se.hwnd=owner;
      se.fMask=SEE_MASK_FLAG_NO_UI;
      se.lpFile=path.c_str();
      se.nShow=SW_SHOWNORMAL;
      if (elevate) {
        se.lpVerb=L"runas";
        se.lpFile=target.c_str();
        se.lpParameters=args.empty()?nullptr:args.c_str();
        se.lpDirectory=cwd.empty()?nullptr:cwd.c_str();
        se.nShow=show;
      }
    }
  };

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
    auto rankOf=[&](const std::wstring &g) -> size_t {
      auto it=ranks.find(g);
      return it!=ranks.end()?it->second:groups.size()+1;
    };
    std::stable_sort(list.begin(),list.end(),[&](auto &a,auto &b){
      return rankOf(a.group)<rankOf(b.group);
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
    uint64_t nonce=GetTickCount64();
    uint32_t seq=0;
    auto retire=[&](const Shortcut &old) {
      auto from=disk(old), to=from+L".old-"+std::to_wstring(nonce)+L"-"+std::to_wstring(++seq);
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
          auto tmp=dir+L"\\.snapkit-"+std::to_wstring(nonce)+L"-"+std::to_wstring(++seq)+L".tmp";
          if (exists(tmp) || !createLink(resolve(s),tmp,parent(s))) return rollback();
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


// Cache decoded premultiplied pixels + per-RenderTarget D2D bitmaps.
struct ShortcutIcons {
  struct Pixels {
    UINT w=0,h=0;
    std::vector<BYTE> data;
    ID2D1Bitmap *d2dBmp=nullptr;
  };
  std::map<std::wstring,Pixels> cache;
  std::deque<std::wstring> fifo;
  ID2D1RenderTarget *boundRt=nullptr;
  IWICImagingFactory *wicFactory=nullptr;

  ~ShortcutIcons() { clear(); }

  void releaseBitmaps() {
    for (auto &[k,p]:cache) {
      if (p.d2dBmp) { p.d2dBmp->Release(); p.d2dBmp=nullptr; }
    }
    boundRt=nullptr;
  }

  void clear() {
    releaseBitmaps();
    cache.clear();
    fifo.clear();
    if (wicFactory) { wicFactory->Release(); wicFactory=nullptr; }
  }

  void prune(const std::set<std::wstring> &keep) {
    for (auto it=cache.begin(); it!=cache.end(); ) {
      if (!keep.count(it->first)) {
        if (it->second.d2dBmp) it->second.d2dBmp->Release();
        it=cache.erase(it);
      } else {
        ++it;
      }
    }
    fifo.erase(std::remove_if(fifo.begin(),fifo.end(),[&](const std::wstring &k){return !keep.count(k);}),fifo.end());
  }

  static HICON extractHighResIcon(const std::wstring &path) {
    SHFILEINFOW info{};
    UINT flags = SHGFI_SYSICONINDEX | SHGFI_LARGEICON;
    if (PathIsUNCW(path.c_str()) || (path.size()>2 && GetDriveTypeW(path.substr(0,3).c_str())==DRIVE_REMOTE))
      flags |= SHGFI_USEFILEATTRIBUTES;
    auto list=(HIMAGELIST)SHGetFileInfoW(path.c_str(),FILE_ATTRIBUTE_NORMAL,&info,sizeof(info),flags);
    if (!list) return nullptr;
    IImageList *iml=nullptr;
    if (SUCCEEDED(SHGetImageList(SHIL_EXTRALARGE,IID_PPV_ARGS(&iml))) && iml) {
      HICON hIcon=nullptr;
      HRESULT hr=iml->GetIcon(info.iIcon,ILD_TRANSPARENT,&hIcon);
      iml->Release();
      if (SUCCEEDED(hr) && hIcon) return hIcon;
    }
    return ImageList_GetIcon(list,info.iIcon,ILD_TRANSPARENT);
  }

  bool draw(ID2D1RenderTarget *rt, const std::wstring &path, D2D1_RECT_F rc) {
    if (boundRt && boundRt!=rt) releaseBitmaps();
    boundRt=rt;
    if (cache.size()>=96 && !cache.count(path)) {
      auto old=cache.find(fifo.front());
      if (old!=cache.end()) {
        if (old->second.d2dBmp) old->second.d2dBmp->Release();
        cache.erase(old);
      }
      fifo.pop_front();
    }
    auto [it,fresh] = cache.try_emplace(path);
    auto &p = it->second;
    if (fresh) {
      fifo.push_back(path);
      if (HICON hIcon=extractHighResIcon(path)) {
        if (!wicFactory) {
          CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&wicFactory));
        }
        if (wicFactory) {
          IWICBitmap *bmp=nullptr;
          if (SUCCEEDED(wicFactory->CreateBitmapFromHICON(hIcon,&bmp))) {
            if (SUCCEEDED(bmp->GetSize(&p.w,&p.h)) && p.w<=256 && p.h<=256) {
              p.data.resize(p.w*p.h*4);
              IWICFormatConverter *conv=nullptr;
              bool copied=false;
              if (SUCCEEDED(wicFactory->CreateFormatConverter(&conv)) && conv) {
                if (SUCCEEDED(conv->Initialize(bmp,GUID_WICPixelFormat32bppPBGRA,WICBitmapDitherTypeNone,
                                               nullptr,0.f,WICBitmapPaletteTypeCustom))) {
                  copied=SUCCEEDED(conv->CopyPixels(nullptr,p.w*4,(UINT)p.data.size(),p.data.data()));
                }
                conv->Release();
              }
              if (!copied && FAILED(bmp->CopyPixels(nullptr,p.w*4,(UINT)p.data.size(),p.data.data()))) {
                p.data.clear();
              }
            }
            bmp->Release();
          }
        }
        DestroyIcon(hIcon);
      }
    }
    if (p.data.empty()) return false;
    if (!p.d2dBmp) {
      auto props=D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED));
      if (FAILED(rt->CreateBitmap(D2D1::SizeU(p.w,p.h),p.data.data(),4*p.w,props,&p.d2dBmp))) return false;
    }
    rt->DrawBitmap(p.d2dBmp,rc,1.f,D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    return true;
  }
};
}
