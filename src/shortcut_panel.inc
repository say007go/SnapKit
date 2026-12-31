  // PanelUI shortcut page. Keep the native edit focused for IME input.
  ShortcutStore links;
  ShortcutIcons icons;
  bool quick = false;
  int renameIndex = -1;
  std::wstring query;
  bool shortcutsOpen() const { return quick && view == ViewKind::Home; }
  static int linkId(const std::string &id) {
    return id.rfind("link:",0)==0 ? atoi(id.c_str()+5) : -1;
  }
  void switchTab(bool shortcuts) {
    quick = shortcuts;
    if (!shortcuts && !contextCaptured) {
      context = sys::captureForegroundContext(prevHwnd);
      contextCaptured = true;
    }
    setView(ViewKind::Home);
    SetFocus(hwnd);
  }
  void editChanged(HWND edit) {
    if (!shortcutsOpen() || edits.empty() || edits.front().hwnd!=edit) return;
    if (pointerBusy()) cancelPointer();
    std::wstring text(GetWindowTextLengthW(edit)+1,0);
    text.resize(GetWindowTextW(edit,text.data(),(int)text.size()));
    query = text;
    scrollY = 0;
    InvalidateRect(hwnd,nullptr,FALSE);
  }
  bool saveLinks(std::vector<Shortcut> next) {
    if (!links.commit(std::move(next))) {
      showToast("保存失败，请刷新后重试",true);
      return false;
    }
    std::set<std::wstring> keep;
    for (const auto &it:links.items) keep.insert(links.disk(it));
    icons.prune(keep);
    hits.clear();
    hoverTip.clear();
    hoverId.clear();
    showHoverTip = false;
    InvalidateRect(hwnd,nullptr,FALSE);
    return true;
  }
  void addLinks(const std::vector<std::wstring> &paths, int replace=-1, std::wstring group={}) {
    if (replace>=0) group=links.items[replace].group;
    if (!links.availableGroup(group)) { showToast("分组已变化，请刷新",true); return; }
    auto next=links.items;
    int added=0;
    for (auto &path:paths) {
      if (path.empty()) continue;
      auto s=links.make(path);
      s.group=group;
      bool duplicate=false;
      if (ShortcutStore::linkFile(path)) {
        for (const auto &existing:next)
          if (!_wcsicmp(links.disk(existing).c_str(),path.c_str())) duplicate=true;
      }
      for (int i=0;i<(int)next.size();++i)
        if (i!=replace && next[i].group==group && !_wcsicmp(links.resolve(next[i]).c_str(),path.c_str())) duplicate=true;
      if (duplicate) continue;
      if (replace>=0) next[replace].path=s.path;
      else next.push_back(s);
      ++added;
    }
    if (!added) { showToast("快捷方式已存在"); return; }
    if (saveLinks(std::move(next))) {
      if (!links.load(links.root)) {
        showToast("已写入，刷新快捷方式失败",true);
        return;
      }
      switchTab(true);
      showToast(replace>=0 ? "已更新目标" : "已添加 "+std::to_string(added)+" 个快捷方式");
    }
  }
  void pickLink(int replace=-1, std::wstring group={}, int choice=-1) {
    if (choice<0) choice=popupChoice({{"file","文件或程序"},{"dir","文件夹"}},"");
    if (choice<0) return;
    blurPaused=true;
    auto path=sys::pickPathDialog(hwnd,choice==1,true);
    blurPaused=false;
    if (!path.empty()) addLinks({toWide(path)},replace,group);
  }
  void removeLink(int i) {
    auto next=links.items;
    next.erase(next.begin()+i);
    if (saveLinks(std::move(next))) {
      scrollY=0;
      showToast("已移除快捷方式");
    }
  }
  struct TitleHit { D2D1_RECT_F rect; std::wstring group; };
  std::vector<TitleHit> titleHits;
  const TitleHit *titleAt(float x,float y) const {
    if (!shortcutsOpen() || renameIndex>=0 || y>=lastBodyBottom) return nullptr;
    for (const auto &t:titleHits)
      if (x>=t.rect.left && x<t.rect.right && y>=t.rect.top && y<t.rect.bottom) return &t;
    return nullptr;
  }
  // Use identical hit testing for both ends of a secondary click.
  std::string secondaryAt(float x,float y) const {
    if (view!=ViewKind::Home || blurPaused || renameIndex>=0) return {};
    RECT client{};
    GetClientRect(hwnd,&client);
    if (x<0 || x>=client.right*96.f/getDpi() || y<0 || y>=lastBodyBottom) return {};
    if (auto title=titleAt(x,y)) return "title:"+toUtf8(title->group);
    auto hit=hitTest(x,y);
    if (hit && (hit->id=="hdr_reload" || (quick && linkId(hit->id)>=0))) return hit->id;
    if ((!hit || groupId(hit->id)>=0) && y>=38 && query.empty()) return "blank";
    return {};
  }
  void groupMenu(std::wstring group) {
    int choice=popupChoice({{"file","添加文件或程序"},{"dir","添加文件夹"},{"open","打开分组目录"}},"");
    if (choice<0) return;
    if (!links.availableGroup(group)) { showToast("分组已变化，请刷新",true); return; }
    if (choice==2) openDirectory(group.empty()?links.dir:links.dir+L"\\"+group);
    else pickLink(-1,group,choice);
  }
  static constexpr UINT moveBase=100;
  static constexpr UINT adminCommand=5;
  static constexpr UINT copyPathCommand=6;
  HMENU makeLinkMenu(const Shortcut &item) const {
    const auto &current=item.group;
    HMENU menu=CreatePopupMenu();
    if (!menu) return nullptr;
    auto info=ShortcutStore::LaunchInfo::read(links.disk(item),true);
    if (info.program) {
      AppendMenuW(menu,MF_STRING,adminCommand,L"以管理员身份运行");
      AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
    }
    AppendMenuW(menu,MF_STRING,1,L"重命名");
    AppendMenuW(menu,MF_STRING,2,L"打开所在位置");
    if (!info.target.empty()) {
      AppendMenuW(menu,MF_STRING,copyPathCommand,L"复制绝对路径");
    }
    if (!links.groups.empty()) {
      HMENU sub=CreatePopupMenu();
      if (sub) {
        for (size_t k=0;k<=links.groups.size();++k) {
          std::wstring g=k?links.groups[k-1]:L"";
          std::wstring text=k?(g==L"常用"?L"常用（文件夹）":g):L"常用";
          for (size_t p=0;(p=text.find(L'&',p))!=std::wstring::npos;p+=2) text.insert(p,L"&");
          AppendMenuW(sub,MF_STRING|(current==g?MF_CHECKED|MF_GRAYED:0),moveBase+k,text.c_str());
        }
        if (!AppendMenuW(menu,MF_POPUP,(UINT_PTR)sub,L"移动到")) DestroyMenu(sub);
      }
    }
    AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
    AppendMenuW(menu,MF_STRING,4,L"移除快捷方式");
    return menu;
  }
  void transferLink(int i,std::wstring group) {
    if (!links.transfer(i,group)) { showToast("移动失败，请刷新并检查目录",true); return; }
    icons.clear();
    switchTab(true);
    showToast(group.empty()?"已移至常用":"已移至 "+toUtf8(group));
  }
  void linkMenu(int i) {
    if (i<0 || i>=(int)links.items.size() || renameIndex>=0) return;
    HMENU menu=makeLinkMenu(links.items[i]);
    if (!menu) return;
    POINT pt{};
    GetCursorPos(&pt);
    blurPaused=true;
    UINT command=TrackPopupMenuEx(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,pt.x,pt.y,hwnd,nullptr);
    blurPaused=false;
    DestroyMenu(menu);
    if (!command) return;
    if (command>=moveBase) {
      size_t k=command-moveBase;
      if (k<=links.groups.size()) transferLink(i,k?links.groups[k-1]:L"");
      return;
    }
    if (command==adminCommand) { launchLink(i,true); return; }
    if (command==1) {
      switchTab(true);
      renameIndex=i;
      query=toWide(links.items[i].name);
    } else if (command==2) sys::revealInExplorer(toUtf8(links.resolve(links.items[i])));
    else if (command==copyPathCommand) {
      auto target=ShortcutStore::LaunchInfo::read(links.disk(links.items[i]),true).target;
      if (target.empty()) showToast("该快捷方式没有对应的文件路径",true);
      else if (sys::clipboardWrite(toUtf8(target))) showToast("已复制绝对路径");
      else showToast("写入剪贴板失败",true);
    }
    else if (command==4) removeLink(i);
  }
  void finishRename() {
    if (renameIndex<0) return;
    auto first=query.find_first_not_of(L" \t");
    if (first==std::wstring::npos) { showToast("请输入名称",true); return; }
    auto next=links.items;
    next[renameIndex].name=toUtf8(query.substr(first,query.find_last_not_of(L" \t")-first+1));
    if (saveLinks(std::move(next))) switchTab(true);
  }
  void moveLink(int from,int to) {
    if (from<0 || to<0 || from==to || from>=(int)links.items.size() || to>=(int)links.items.size()) return;
    if (!query.empty()) { showToast("请先退出搜索再排序"); return; }
    auto next=links.items;
    if (next[from].group!=next[to].group) { showToast("请在同一分组内排序"); return; }
    auto item=next[from];
    next.erase(next.begin()+from);
    next.insert(next.begin()+to,item);
    if (!links.publish(links.orderData(next))) { showToast("无法保存排序",true); return; }
    links.items.swap(next);
    hits.clear();
    hoverId.clear();
    InvalidateRect(hwnd,nullptr,FALSE);
  }
  void repairLink(int i) {
    TASKDIALOG_BUTTON actions[]={{101,L"重新定位"},{102,L"移除快捷方式"}};
    TASKDIALOGCONFIG dialog{sizeof(dialog)};
    dialog.hwndParent=hwnd;
    dialog.dwFlags=TDF_ALLOW_DIALOG_CANCELLATION|TDF_POSITION_RELATIVE_TO_WINDOW;
    dialog.dwCommonButtons=TDCBF_CANCEL_BUTTON;
    dialog.pszWindowTitle=L"SnapKit";
    dialog.pszMainInstruction=L"目标不存在或已移动";
    std::wstring msg=L"找不到「"+toWide(links.items[i].name)+L"」的目标。请选择新位置，或从面板移除该快捷方式。";
    dialog.pszContent=msg.c_str();
    dialog.cButtons=2;
    dialog.pButtons=actions;
    dialog.nDefaultButton=IDCANCEL;
    int choice=IDCANCEL;
    blurPaused=true;
    auto hr=TaskDialogIndirect(&dialog,&choice,nullptr,nullptr);
    blurPaused=false;
    if (FAILED(hr)) { showToast("无法显示修复选项，请刷新后重试",true); return; }
    if (choice==101) pickLink(i);
    else if (choice==102) removeLink(i);
  }
  void launchLink(int i,bool elevate=false) {
    if (i<0 || i>=(int)links.items.size()) return;
    const auto &s=links.items[i];
    if (!links.unchanged(s)) { showToast("快捷方式已变动，请刷新",true); return; }
    auto path=links.disk(s);
    auto info=ShortcutStore::LaunchInfo::read(path);
    if (info.missing) { repairLink(i); return; }
    if (elevate && !info.program) { showToast("无法读取程序快捷方式",true); return; }
    SHELLEXECUTEINFOW se{sizeof(se)};
    info.prepare(se,hwnd,path,elevate);
    blurPaused=true;
    BOOL ok=ShellExecuteExW(&se);
    DWORD err=GetLastError();
    blurPaused=false;
    if (ok) { if (!pinned && onHidePanel) onHidePanel(); return; }
    if (err==ERROR_CANCELLED) return;
    // Missing working directories or file associations do not imply a broken target.
    if (ShortcutStore::LaunchInfo::absent(err) && ShortcutStore::LaunchInfo::read(path).missing)
      repairLink(i);
    else showToast("无法打开，请检查权限、工作目录或文件关联",true);
  }

  struct GroupRow { int index; float top,bottom; };
  std::vector<GroupRow> groupRows;
  float groupY=-1, groupStart=-1;
  bool draggingGroup=false;
  static int groupId(const std::string &id) {
    return id.rfind("group:",0)==0 ? atoi(id.c_str()+6) : -1;
  }
  int groupTarget(float y) const {
    if (y<38 || y>=lastBodyBottom || groupRows.empty()) return -1;
    for (auto &row:groupRows) if (y<row.bottom) return row.index;
    return groupRows.back().index;
  }
  void dropGroup(int from,float y) {
    int to=groupTarget(y);
    if (shortcutsOpen() && query.empty() && renameIndex<0 && to>=0 && to!=from) {
      if (!links.moveGroup(from,to)) showToast("无法保存分组顺序",true);
      hits.clear();
      hoverId.clear();
    }
    InvalidateRect(hwnd,nullptr,FALSE);
  }
  void paintLinks(const d2d::Theme &th,float x,float &y,float cw,float scale) {
    titleHits.clear();
    bool rename=renameIndex>=0, bar=rename || !query.empty();
    float top=50.f;
    if (bar) {
      renderer.fillRR(D2D1::RectF(x,top,x+cw-38,top+30),5,th.surfaceCard);
      renderer.drawIcon(rename?"rename":"search",x+15,top+15,16,th.textSecondary);
      paintButton(th,D2D1::RectF(x+cw-34,top,x+cw,top+30),
                  "link_done",rename?"保存":"清空",rename);
    }
    bool fresh=edits.empty();
    ensureEditControl("quick_input",toUtf8(query),bar?D2D1::RectF(x+30,55,x+cw-44,76):
                      D2D1::RectF(x+30,55,x+52,76),false,scale,"",false,!bar);
    if (fresh && !edits.empty()) {
      SendMessageW(edits[0].hwnd,EM_SETLIMITTEXT,256,0);
      if (rename) SendMessageW(edits[0].hwnd,EM_SETSEL,0,-1);
    }
    if (rename) {
      renderer.drawText(L"输入新名称，按 Enter 保存或 Esc 取消",D2D1::RectF(x,94,x+cw,122),th.textSecondary,12,400,1);
      y+=80;
      return;
    }
    if (bar) { y+=40; top+=40; }
    int cols=effectiveColumns(cw);
    float bw=(cw-6*(cols-1))/cols;
    // Compute the filtered extent before painting, including after a resize.
    std::vector<int> visible;
    visible.reserve(links.items.size());
    int inGroup=0;
    float extent=0;
    for (int i=0;i<(int)links.items.size();++i) {
      const auto &entry=links.items[i];
      if (!entry.matches(query)) continue;
      if (visible.empty() || links.items[visible.back()].group!=entry.group) {
        extent+=30;
        inGroup=0;
      }
      if (inGroup++%cols==0) extent+=74;
      visible.push_back(i);
    }
    scrollY=std::clamp(scrollY,0.f,std::max(0.f,top+extent+12-lastBodyBottom));
    y=top-scrollY;
    groupRows.clear();
    int count=0, total=0, index=-1;
    std::wstring current;
    auto finishGroup=[&](){
      if (!count) return;
      y+=((count+cols-1)/cols)*74+8;
      if (index>=0 && !bar) groupRows.back().bottom=y;
      count=0;
    };
    renderer.rt->PushAxisAlignedClip(D2D1::RectF(x-1,top-1,x+cw+1,lastBodyBottom),D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    for (int i:visible) {
      const auto &s=links.items[i];
      if (!total || current!=s.group) {
        finishGroup();
        current=s.group;
        index=current.empty() ? -1 : int(std::find(links.groups.begin(),links.groups.end(),current)-links.groups.begin());
        auto title=current.empty()?L"常用":current;
        bool draggable=index>=0 && !bar;
        auto id="group:"+std::to_string(index);
        bool active=draggable && (hoverId==id || pressedId==id);
        if (draggable) {
          groupRows.push_back({index,y,y});
          if (y+19>top && y<lastBodyBottom)
            hits.push_back({D2D1::RectF(x,std::max(top,y-2),x+cw,y+19),id,"",false,false});
        }
        if (y+16>top && y<lastBodyBottom) {
          // Secondary click is text-only. The full-width primary drag hit above stays intact.
          float width=std::min(cw-22,renderer.measureTextWidth(title,11,600));
          titleHits.push_back({D2D1::RectF(x+2,std::max(y,top),x+2+width,y+16),current});
          renderer.drawText(title,D2D1::RectF(x+2,y,x+cw-20,y+16),active?th.accent:th.textSecondary,11,600);
        }
        if (active) {
          renderer.brush->SetColor(th.textSecondary);
          for (int a=0;a<2;++a) for (int b=0;b<3;++b)
            renderer.rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x+cw-12+a*4,y+4+b*4),1,1),renderer.brush);
        }
        y+=22;
      }
      ++total;
      float bx=x+(count%cols)*(bw+6), by=y+(count/cols)*74;
      ++count;
      if (by+68<top || by>=lastBodyBottom) continue;
      auto path=links.disk(s);
      auto rc=D2D1::RectF(bx,by,bx+bw,by+68);
      auto id="link:"+std::to_string(i);
      auto hit=rc;
      hit.top=std::max(hit.top,top);
      hits.push_back({hit,id,s.name,false,false});
      bool hov=hoverId==id;
      bool draggingSelf=(pressedId==id && linkDragged);
      renderer.fillRR(rc,6,draggingSelf?th.surfaceCardActive:(hov?th.surfaceCardHover:th.surfaceCard));
      renderer.drawRR(rc,6,draggingSelf?th.accent:(hov && linkId(pressedId)>=0?th.accent:(hov?th.strokeStrong:th.strokeSubtle)),1);
      float cx=bx+bw/2;
      if (!icons.draw(renderer.rt,path,D2D1::RectF(cx-11,by+13,cx+11,by+35)))
        renderer.drawIcon("link",cx,by+24,20,th.textPrimary);
      renderer.drawText(toWide(s.name),D2D1::RectF(bx+4,by+42,bx+bw-4,by+62),
                        draggingSelf?th.textSecondary:th.textPrimary,12,400,1);
    }
    finishGroup();
    int from=draggingGroup?groupId(pressedId):-1, to=groupTarget(groupY);
    if (from>=0 && to>=0 && to!=from) {
      for (auto &r:groupRows) if (r.index==to) {
        float line=from<to?r.bottom-7:r.top-5;
        line=std::clamp(line,top,lastBodyBottom-2);
        renderer.fillRR(D2D1::RectF(x,line,x+cw,line+2),1,th.accent);
      }
    }
    if (!total) {
      auto hint=!links.valid ? L"请检查快捷方式目录和 order.json" :
                bar ? L"没有匹配的快捷方式" : L"点击右上角 + 或拖入文件、文件夹和程序";
      renderer.drawText(hint,D2D1::RectF(x,top+36,x+cw,top+92),th.textSecondary,12,400,1);
    }
    renderer.rt->PopAxisAlignedClip();
  }
