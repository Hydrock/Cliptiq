#include "../LocaleNative.hpp"
#include "../SaveFeedback.hpp"
#include "cliptiq/editor.hpp"
#include "ApplicationIcon.hpp"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
// clang-format off
#include <windows.h>
#include <commctrl.h>
#include <windowsx.h>
#include <richedit.h>
#include "DesktopStyle.hpp"
#include <oleidl.h>
#include <shlobj.h>
// clang-format on
#include <algorithm>
#include <atomic>
#include <stdexcept>
namespace cliptiq {
namespace {
std::wstring wide(const std::string &s) {
  int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(),
                              int(s.size()), nullptr, 0);
  std::wstring out(n, 0);
  if (n)
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), int(s.size()),
                        out.data(), n);
  return out;
}
std::string text(HWND w, bool multiline = false) {
  int n = GetWindowTextLengthW(w);
  std::wstring raw(std::size_t(n) + 1, 0);
  GetWindowTextW(w, raw.data(), n + 1);
  int count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, raw.data(), n,
                                  nullptr, 0, nullptr, nullptr);
  if (n && !count)
    throw std::runtime_error("Invalid Unicode in editor input");
  std::string out(count, 0);
  if (count)
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, raw.data(), n,
                        out.data(), count, nullptr, nullptr);
  if (multiline) {
    std::string normalized;
    normalized.reserve(out.size());
    for (std::size_t i = 0; i < out.size(); ++i) {
      if (out[i] == '\r') {
        normalized += '\n';
        if (i + 1 < out.size() && out[i + 1] == '\n')
          ++i;
      } else
        normalized += out[i];
    }
    return normalized;
  }
  return out;
}
CLIPFORMAT move_format() {
  static auto id =
      CLIPFORMAT(RegisterClipboardFormatW(L"Cliptiq.SnippetMove.v1"));
  return id;
}
struct DragData final : IDataObject {
  std::atomic<ULONG> refs{1};
  std::string token;
  explicit DragData(std::uint64_t value) : token(std::to_string(value)) {}
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **out) override {
    if (!out)
      return E_POINTER;
    *out = nullptr;
    if (id == IID_IUnknown || id == IID_IDataObject) {
      *out = static_cast<IDataObject *>(this);
      AddRef();
      return S_OK;
    }
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
  ULONG STDMETHODCALLTYPE Release() override {
    auto n = --refs;
    if (!n)
      delete this;
    return n;
  }
  HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC *f) override {
    return f && f->cfFormat == move_format() && (f->tymed & TYMED_HGLOBAL) &&
                   f->dwAspect == DVASPECT_CONTENT && f->lindex == -1
               ? S_OK
               : DV_E_FORMATETC;
  }
  HRESULT STDMETHODCALLTYPE GetData(FORMATETC *f, STGMEDIUM *out) override {
    if (!out)
      return E_POINTER;
    *out = {};
    if (QueryGetData(f) != S_OK)
      return DV_E_FORMATETC;
    auto memory = GlobalAlloc(GMEM_MOVEABLE, token.size() + 1);
    if (!memory)
      return E_OUTOFMEMORY;
    auto bytes = GlobalLock(memory);
    if (!bytes) {
      GlobalFree(memory);
      return E_OUTOFMEMORY;
    }
    memcpy(bytes, token.c_str(), token.size() + 1);
    GlobalUnlock(memory);
    out->tymed = TYMED_HGLOBAL;
    out->hGlobal = memory;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC *, STGMEDIUM *) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC *,
                                                  FORMATETC *out) override {
    if (out)
      out->ptd = nullptr;
    return DATA_S_SAMEFORMATETC;
  }
  HRESULT STDMETHODCALLTYPE SetData(FORMATETC *, STGMEDIUM *, BOOL) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD direction,
                                          IEnumFORMATETC **out) override {
    if (direction != DATADIR_GET)
      return E_NOTIMPL;
    FORMATETC f{move_format(), nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    return SHCreateStdEnumFmtEtc(1, &f, out);
  }
  HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC *, DWORD, IAdviseSink *,
                                    DWORD *) override {
    return OLE_E_ADVISENOTSUPPORTED;
  }
  HRESULT STDMETHODCALLTYPE DUnadvise(DWORD) override {
    return OLE_E_ADVISENOTSUPPORTED;
  }
  HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA **) override {
    return OLE_E_ADVISENOTSUPPORTED;
  }
};
struct DragSource final : IDropSource {
  std::atomic<ULONG> refs{1};
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **out) override {
    if (!out)
      return E_POINTER;
    *out = nullptr;
    if (id == IID_IUnknown || id == IID_IDropSource) {
      *out = static_cast<IDropSource *>(this);
      AddRef();
      return S_OK;
    }
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
  ULONG STDMETHODCALLTYPE Release() override {
    auto n = --refs;
    if (!n)
      delete this;
    return n;
  }
  HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL escape,
                                              DWORD keys) override {
    return escape                 ? DRAGDROP_S_CANCEL
           : !(keys & MK_LBUTTON) ? DRAGDROP_S_DROP
                                  : S_OK;
  }
  HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD) override {
    return DRAGDROP_S_USEDEFAULTCURSORS;
  }
};
} // namespace
struct NativeSnippetEditor::State : std::enable_shared_from_this<State> {
  DWORD owner = GetCurrentThreadId();
  HWND window = nullptr, tree = nullptr, body = nullptr,
       enabled = nullptr, message = nullptr,
       undo = nullptr, redo = nullptr, addSnippet = nullptr;
  HFONT font = nullptr, bold = nullptr, small_font = nullptr, symbols = nullptr;
  RECT library{}, document{};
  bool high_contrast = false;
  int px(int value) const { return MulDiv(value,font_dpi,96); }
  unsigned font_dpi=0;
  HMODULE rich = nullptr;
  HRESULT ole = E_FAIL;
  std::shared_ptr<SnippetEditorSession> model;
  bool updating = false;
  std::map<HTREEITEM, SnippetItemId> nodes;
  std::uint64_t drag = 0;
  std::optional<SnippetItemId> dragged;
  IDataObject *activeData = nullptr;
  struct DropTarget final : IDropTarget {
    std::atomic<ULONG> refs{1};
    std::weak_ptr<State> state;
    explicit DropTarget(std::weak_ptr<State> s) : state(std::move(s)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **out) override {
      if (!out)
        return E_POINTER;
      *out = nullptr;
      if (id == IID_IUnknown || id == IID_IDropTarget) {
        *out = static_cast<IDropTarget *>(this);
        AddRef();
        return S_OK;
      }
      return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
      auto n = --refs;
      if (!n)
        delete this;
      return n;
    }
    bool accepted = false;
    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject *data, DWORD, POINTL point,
                                        DWORD *effect) override {
      auto s = state.lock();
      accepted = s && data == s->activeData && s->drag;
      return DragOver(0, point, effect);
    }
    HRESULT STDMETHODCALLTYPE DragOver(DWORD, POINTL point,
                                       DWORD *effect) override {
      if (!effect)
        return E_POINTER;
      auto s = state.lock();
      *effect = DROPEFFECT_NONE;
      if (!s || !accepted)
        return S_OK;
      auto where = s->location(point);
      if (where) {
        *effect = DROPEFFECT_MOVE;
        POINT p{point.x, point.y};
        ScreenToClient(s->tree, &p);
        RECT area{};
        GetClientRect(s->tree, &area);
        if (p.y < 16)
          SendMessageW(s->tree, WM_VSCROLL, SB_LINEUP, 0);
        else if (p.y > area.bottom - 16)
          SendMessageW(s->tree, WM_VSCROLL, SB_LINEDOWN, 0);
      }
      return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragLeave() override {
      accepted = false;
      if (auto s = state.lock()) {
        TreeView_SetInsertMark(s->tree, nullptr, FALSE);
        TreeView_SelectDropTarget(s->tree, nullptr);
      }
      return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Drop(IDataObject *data, DWORD, POINTL point,
                                   DWORD *effect) override {
      if (!effect)
        return E_POINTER;
      *effect = DROPEFFECT_NONE;
      auto s = state.lock();
      if (!s || !accepted || data != s->activeData)
        return S_OK;
      auto where = s->location(point);
      if (!where)
        return S_OK;
      FORMATETC f{move_format(), nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
      STGMEDIUM memory{};
      if (FAILED(data->GetData(&f, &memory)))
        return S_OK;
      bool valid = false;
      if (memory.tymed == TYMED_HGLOBAL && GlobalSize(memory.hGlobal) <= 32) {
        auto bytes = static_cast<const char *>(GlobalLock(memory.hGlobal));
        auto expected = std::to_string(s->drag);
        if (bytes && GlobalSize(memory.hGlobal) >= expected.size() + 1)
          valid = memcmp(bytes, expected.c_str(), expected.size() + 1) == 0;
        if (bytes)
          GlobalUnlock(memory.hGlobal);
      }
      ReleaseStgMedium(&memory);
      if (!valid)
        return S_OK;
      auto r =
          s->model->finish_drag(s->drag, where->first, where->second, true);
      s->drag = 0;
      s->dragged.reset();
      s->status(r);
      if (r) {
        *effect = DROPEFFECT_MOVE;
        s->rebuild();
      }
      DragLeave();
      return S_OK;
    }
  } *target = nullptr;
  bool embedded = false;
  int pending_command = 0;
  std::function<void(const SnippetId &)> copy;
  void close() {
    if (tree && target)
      RevokeDragDrop(tree);
    if (target) {
      target->Release();
      target = nullptr;
    }
    if (tree) {
      auto images = TreeView_GetImageList(tree, TVSIL_STATE);
      TreeView_SetImageList(tree, nullptr, TVSIL_STATE);
      if (images)
        ImageList_Destroy(images);
    }
    if (window && IsWindow(window))
      DestroyWindow(window);
    window = tree = body = enabled = undo = redo = addSnippet = message = nullptr;
  }
  ~State() {
    close();
    for(auto face:{font,bold,small_font,symbols})if(face)DeleteObject(face);
    if (rich)
      FreeLibrary(rich);
    if (SUCCEEDED(ole))
      OleUninitialize();
  }
  SaveFeedback feedback;
  using Phase = SaveFeedback::Phase;
  using Event = SaveFeedback::Event;
  RECT spinner{};
  unsigned frame = 0;
  void render_status() {
    if (!message) return;
    SetWindowTextW(message, wide(feedback.label()).c_str());
    layout();
  }
  void status(Result<void> r, Event event = Event::Change) {
    if (feedback.update(r, *model, event)) render_status();
  }
  void poll() {
    if(!model || !window) return;
    auto result=model->poll_saves();
    if(!result) {pending_command=0;status(result.error());}
    else if(result.value()) {status({}, Event::Completed);selected_label();}
    else if (feedback.tick(*model)) render_status();
    if (feedback.phase == Phase::Saving) {
      auto next = unsigned(GetTickCount64() / 75 % 12);
      if (next != frame) {
        frame = next;
        InvalidateRect(window, &spinner, FALSE);
      }
    }
    history();
    if(pending_command && !model->saving()) {
      int command=pending_command;pending_command=0;
      if(!model->has_unsaved())perform(command);
    }
  }
  void history() {
    EnableWindow(undo, model->can_undo());
    EnableWindow(redo, model->can_redo());
    auto selected=model->selected();
    if(auto button=GetDlgItem(window,515))EnableWindow(button,selected && selected->kind==SnippetItemKind::Snippet);
  }
  bool confirm_close() {
    if(model && model->saving()) {status(Error{ErrorCode::Busy,"Save pending; wait before closing"});return false;}

    if (!model || !model->has_unsaved())
      return true;
    if (MessageBoxW(
            window, L"Discard the unsaved draft? Choose No to keep editing.",
            L"Cliptiq", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
      return false;
    auto loaded = model->reload();
    status(loaded, Event::Selection);
    if (loaded)
      rebuild();
    return bool(loaded);
  }
  void detail() {

    updating = true;
    auto selected = model->selected();
    bool folder = selected && selected->kind == SnippetItemKind::Folder;
    EnableWindow(enabled, bool(selected));
    SendMessageW(enabled, BM_SETCHECK,
                 model->enabled() ? BST_CHECKED : BST_UNCHECKED, 0);
    EnableWindow(body, selected && !folder);
    SetWindowTextW(body, wide(model->content()).c_str());
    SendMessageW(body, EM_EMPTYUNDOBUFFER, 0, 0);
    EnableWindow(addSnippet, bool(selected));
    EnableWindow(GetDlgItem(window,509),bool(selected));
    ShowWindow(body,selected&&!folder?SW_SHOW:SW_HIDE);
    InvalidateRect(window,nullptr,FALSE);
    history();
    updating = false;
  }
  HTREEITEM insert(HTREEITEM parent, const SnippetItemId &id,
                   const std::string &label, bool enabled) {
    auto text = wide(label.empty() ? "Untitled" : label);
    TVINSERTSTRUCTW data{};
    data.hParent = parent;
    data.hInsertAfter = TVI_LAST;
    data.item.mask = TVIF_TEXT | TVIF_STATE;
    data.item.pszText = text.data();
    data.item.stateMask = TVIS_STATEIMAGEMASK;
    data.item.state = INDEXTOSTATEIMAGEMASK(enabled ? 2 : 1);
    // Let the tree measure folder names with the same font it draws.
    if(id.kind==SnippetItemKind::Folder){
      data.item.stateMask|=TVIS_BOLD;
      data.item.state|=TVIS_BOLD;
    }
    auto handle = reinterpret_cast<HTREEITEM>(SendMessageW(
        tree, TVM_INSERTITEMW, 0, reinterpret_cast<LPARAM>(&data)));
    if (handle)
      nodes[handle] = id;
    return handle;
  }
  void rebuild() {
    updating = true;
    TreeView_DeleteAllItems(tree);
    nodes.clear();
    std::map<std::string, HTREEITEM> parents;
    for (auto &f : model->folders())
      parents[f.id] =
          insert(TVI_ROOT, {SnippetItemKind::Folder, f.id}, f.title, f.enabled);
    for (auto &s : model->snippets()) {
      auto parent = parents.find(s.folder_id);
      if (parent == parents.end()) {
        parents[s.folder_id] =
            insert(TVI_ROOT, {SnippetItemKind::Folder, ""},
                   "Unfiled legacy items: move to a folder", false);
        parent = parents.find(s.folder_id);
      }
      insert(parent->second, {SnippetItemKind::Snippet, s.id}, s.title,
             s.enabled);
    }
    for (auto &p : parents)
      TreeView_Expand(tree, p.second, TVE_EXPAND);
    auto selected = model->selected();
    if (selected)
      for (auto &n : nodes)
        if (n.second.kind == selected->kind &&
            n.second.value == selected->value) {
          TreeView_SelectItem(tree, n.first);
          TreeView_EnsureVisible(tree, n.first);
          break;
        }
    updating = false;
    detail();
  }
  void selected_label() {
    auto selected = TreeView_GetSelection(tree);
    if (selected) {
      auto text = wide(model->title().empty() ? "Untitled" : model->title());
      TVITEMW item{};
      item.hItem = selected;
      item.mask = TVIF_TEXT | TVIF_STATE;
      item.pszText = text.data();
      item.stateMask = TVIS_STATEIMAGEMASK;
      item.state = INDEXTOSTATEIMAGEMASK(model->enabled() ? 2 : 1);
      updating = true;
      SendMessageW(tree, TVM_SETITEMW, 0, reinterpret_cast<LPARAM>(&item));
      InvalidateRect(window,&document,FALSE);
      updating = false;
    }
    history();
  }
  void restore_selection() {
    auto selected=model->selected();HTREEITEM item=nullptr;
    if(selected) for(auto& pair:nodes)
      if(pair.second.kind==selected->kind && pair.second.value==selected->value) {item=pair.first;break;}
    updating=true;TreeView_SelectItem(tree,item);updating=false;
  }
  void rename_selected() {
    auto item=TreeView_GetSelection(tree);
    if(item){SetFocus(tree);TreeView_EditLabel(tree,item);}
  }
  void perform(int command) {

    auto keep = shared_from_this();
    Result<void> r;
    if(command==515) {
      if(TreeView_GetEditControl(tree))TreeView_EndEditLabelNow(tree,FALSE);
      if(model->saving()){pending_command=515;status({});return;}
      if(model->has_unsaved()){status(Error{ErrorCode::Busy,"Unsaved draft retained; correct the save error before copying"});return;}
      auto selected=model->selected();
      if(selected && selected->kind==SnippetItemKind::Snippet && copy)copy(selected->value);
      return;
    }
    if (command == 507 || command == 508) {
      auto added = command == 507 ? model->add_folder() : model->add_snippet();
      if (!added)
        r = added.error();
      else {
        rebuild();
        rename_selected();
      }
    } else if (command == 509) {
      bool yes =
          MessageBoxW(
              window,
              lw(L"Delete selected item? A folder also deletes its snippets."),
              L"Cliptiq", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES;
      if (!yes) return;
      r = model->erase_selected(yes);
      if (r)
        rebuild();
    } else if (command == 510 || command == 511) {
      r = command == 510 ? model->undo() : model->redo();
      if (r)
        detail();

    } else if (command == 503) {
      r = model->enable(SendMessageW(enabled, BM_GETCHECK, 0, 0) ==
                        BST_CHECKED);
      if (r)
        selected_label();
      else
        SendMessageW(enabled, BM_SETCHECK,
                     model->enabled() ? BST_CHECKED : BST_UNCHECKED, 0);
    }
    status(r);
  }
  void theme() {
    using namespace windows::style;
    HIGHCONTRASTW hc{sizeof(hc)};
    high_contrast=SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(hc),&hc,0) &&
                  (hc.dwFlags&HCF_HIGHCONTRASTON);
    TreeView_SetBkColor(tree,high_contrast?GetSysColor(COLOR_WINDOW):paper);
    TreeView_SetTextColor(tree,high_contrast?GetSysColor(COLOR_WINDOWTEXT):ink);
    SendMessageW(body,EM_SETBKGNDCOLOR,high_contrast,paper);
    RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
  }
  void layout() {
    if(!window||!tree||!message)return;
    RECT area{};GetClientRect(window,&area);
    unsigned dpi=GetDpiForWindow(window);if(!dpi)dpi=96;
    if(dpi!=font_dpi){
      font_dpi=dpi;
      auto make=[&](int size,int weight,const wchar_t* family=L"Segoe UI"){
        return CreateFontW(-px(size),0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
                           0,0,CLEARTYPE_QUALITY,0,family);
      };
      auto old={font,bold,small_font,symbols};
      font=make(13,FW_NORMAL);
      bold=make(13,FW_SEMIBOLD);
      small_font=make(12,FW_NORMAL);
      symbols=make(16,FW_NORMAL,L"Segoe MDL2 Assets");
      for(auto child=GetWindow(window,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT))
        SendMessageW(child,WM_SETFONT,reinterpret_cast<WPARAM>(child==message?small_font:font),TRUE);
      for(auto face:old)if(face)DeleteObject(face);
      TreeView_SetItemHeight(tree,px(32));
      TreeView_SetIndent(tree,px(16));
    }
    const int margin=GetParent(window)?0:px(16);
    int right=area.right-margin,width=right-margin;
    auto place=[](HWND w,int x,int y,int cx,int cy){
      MoveWindow(w,x,y,std::max(1,cx),std::max(1,cy),TRUE);
    };
    auto dc=GetDC(window);auto previous=SelectObject(dc,font);
    auto measure=[&](HWND w){
      wchar_t title[192]{};int n=GetWindowTextW(w,title,192);
      SIZE size{};GetTextExtentPoint32W(dc,title,n,&size);
      return int(size.cx);
    };
    // Keep creation and undo groups together at narrow widths.
    const int gap=px(6),buttonHeight=px(30);
    int widths[5]{},total=4*gap;
    for(int i=0;i<5;++i){
      widths[i]=measure(GetDlgItem(window,507+i))+px(36);
      total+=widths[i];
    }
    bool wrap=total+px(6)>width;
    int x=margin,y=margin;
    for(int i=0;i<5;++i){
      if(i==3){
        x=right-widths[3]-widths[4]-gap;
        if(wrap)y+=buttonHeight+gap;
      }
      place(GetDlgItem(window,507+i),x,y,widths[i],buttonHeight);
      x+=widths[i]+gap;
    }
    int top=y+buttonHeight+px(14);
    auto copyButton=GetDlgItem(window,515);
    int copyWidth=copyButton?std::max(px(124),measure(copyButton)+px(46)):0;
    int inset = feedback.phase == Phase::Saving ? px(24) : 0;
    int messageWidth=std::max(1,width-copyWidth-px(16)-inset);
    SelectObject(dc,small_font);
    std::wstring note(GetWindowTextLengthW(message)+1,0);
    GetWindowTextW(message,note.data(),int(note.size()));
    RECT bounds{0,0,messageWidth,0};
    DrawTextW(dc,note.c_str(),-1,&bounds,DT_CALCRECT|DT_WORDBREAK|DT_NOPREFIX);
    int footer=std::max(px(32),int(bounds.bottom));
    int bottom=area.bottom-margin-footer-px(12);
    int split=margin+std::clamp(width*35/100,px(204),px(320));
    library={margin,top,split,bottom};
    document={split+px(16),top,right,bottom};
    int start=top+px(44);
    place(tree,margin+px(6),start+px(6),split-margin-px(12),bottom-start-px(12));
    int toggleWidth=measure(enabled)+px(50);
    place(enabled,right-toggleWidth-px(10),top+px(6),toggleWidth,px(32));
    place(body,document.left+px(14),start+px(12),right-document.left-px(28),bottom-start-px(24));
    if(copyButton)place(copyButton,right-copyWidth,bottom+px(12),copyWidth,px(32));
    int center = bottom + px(12) + footer / 2;
    spinner = {margin, center-px(9), margin+px(18), center+px(9)};
    place(message,margin+inset,bottom+px(12)+(footer-bounds.bottom)/2,messageWidth,bounds.bottom);
    SelectObject(dc,previous);ReleaseDC(window,dc);
    InvalidateRect(window,nullptr,FALSE);
  }
  void paint(HDC dc){
    using namespace windows::style;
    RECT area{};GetClientRect(window,&area);
    auto bg=high_contrast?GetSysColor(COLOR_WINDOW):paper;
    auto fg=high_contrast?GetSysColor(COLOR_WINDOWTEXT):ink;
    auto muted=high_contrast?fg:secondary;
    auto border=high_contrast?fg:line;
    box(dc,area,bg,bg);
    if(!model||!tree||!font_dpi||!enabled)return;
    if (feedback.phase == Phase::Saving) {
      auto pen = CreatePen(PS_SOLID, px(2), high_contrast ? fg : accent);
      auto old = SelectObject(dc, pen);
      int x = spinner.left + px(9), y = spinner.top + px(9);
      // Arc draws just the ring segment, without a line from the current point.
      static constexpr int offsets[] = {0, 5, 9, 10, 9, 5, 0, -5, -9, -10, -9, -5};
      auto dx = [&](int i) { return offsets[(frame + i) % 12]; };
      Arc(dc, x-px(7), y-px(7), x+px(7), y+px(7),
          x+dx(0), y-dx(3), x+dx(3), y-dx(6));
      SelectObject(dc, old);
      DeleteObject(pen);
    }
    for(auto r:{library,document}){
      box(dc,r,high_contrast?bg:group,border,px(8));
      RECT content=r;content.top+=px(44);
      box(dc,content,bg,border,px(8));
      box(dc,{r.left+1,content.top+1,r.right-1,content.top+px(10)},bg,bg);
      box(dc,{r.left+1,content.top,r.right-1,content.top+1},border,border);
    }
    RECT title=library;title.left+=px(14);title.bottom=title.top+px(44);
    draw(dc,symbols,high_contrast?fg:icon_ink,title,L"\uE8B7");
    title.left+=px(24);draw(dc,bold,fg,title,lw(L"Folders"));
    if(model->selected()){
      RECT rename=title;rename.left=rename.right-px(34);
      draw(dc,small_font,muted,rename,L"F2");
    }
    RECT toggle{};GetWindowRect(enabled,&toggle);
    MapWindowPoints(nullptr,window,reinterpret_cast<POINT*>(&toggle),2);
    title.left=document.left+px(14);title.right=toggle.left-px(8);
    auto name=wide(model->title());
    draw(dc,bold,fg,title,name.empty()?lw(L"Content"):name.c_str());
    auto selection=model->selected();
    if(!selection||selection->kind==SnippetItemKind::Folder){
      auto hint=model->folders().empty()?lw(L"Create a folder to add your first snippet."):
                selection?lw(L"Select a snippet or add one to this folder."):lw(L"Select a snippet to edit its text.");
      auto r=document;r.top+=px(44);InflateRect(&r,-px(24),0);
      auto old=SelectObject(dc,font);
      int center=(r.top+r.bottom)/2;
      RECT tile{(r.left+r.right)/2-px(22),center-px(46),(r.left+r.right)/2+px(22),center-px(2)};
      box(dc,tile,high_contrast?bg:group,border,px(8));
      SelectObject(dc,symbols);SetTextColor(dc,high_contrast?fg:icon_ink);SetBkMode(dc,TRANSPARENT);
      DrawTextW(dc,L"\uE8A5",-1,&tile,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
      SelectObject(dc,font);r.top=center+px(10);
      DrawTextW(dc,hint,-1,&r,DT_CENTER|DT_WORDBREAK|DT_NOPREFIX);
      SelectObject(dc,old);
    }
  }
  std::optional<std::pair<FolderId, std::size_t>> location(POINTL point) {

    if (!drag || !dragged)
      return {};
    POINT p{point.x, point.y};
    ScreenToClient(tree, &p);
    TVHITTESTINFO hit{};
    hit.pt = p;
    auto node = TreeView_HitTest(tree, &hit);
    if (!node) {
      if (dragged->kind == SnippetItemKind::Folder)
        return std::make_pair(FolderId{}, snippet_append);
      return {};
    }
    auto found = nodes.find(node);
    if (found == nodes.end() || found->second.value.empty())
      return {};
    auto item = found->second;
    RECT rect{};
    TreeView_GetItemRect(tree, node, &rect, TRUE);
    bool after = p.y > (rect.top + rect.bottom) / 2;
    FolderId folder;
    std::size_t index = 0;
    if (dragged->kind == SnippetItemKind::Folder) {
      auto destination = item.value;
      if (item.kind == SnippetItemKind::Snippet)
        for (auto &h : model->snippets())
          if (h.id == item.value)
            destination = h.folder_id;
      std::size_t source = 0;
      for (std::size_t n = 0; n < model->folders().size(); ++n) {
        if (model->folders()[n].id == destination)
          index = n;
        if (model->folders()[n].id == dragged->value)
          source = n;
      }
      if (after)
        ++index;
      if (source < index)
        --index;
      TreeView_SetInsertMark(tree, node, after);
    } else if (item.kind == SnippetItemKind::Folder) {
      folder = item.value;
      index = snippet_append;
      TreeView_SelectDropTarget(tree, node);
    } else {
      for (auto &h : model->snippets())
        if (h.id == item.value)
          folder = h.folder_id;
      std::size_t source = snippet_append;
      for (auto &h : model->snippets())
        if (h.folder_id == folder) {
          if (h.id == dragged->value)
            source = index;
          if (h.id == item.value)
            break;
          ++index;
        }
      if (after)
        ++index;
      if (source < index)
        --index;
      TreeView_SetInsertMark(tree, node, after);
    }
    return std::make_pair(folder, index);
  }
  void begin(HTREEITEM node) {

    auto keep = shared_from_this();
    auto item = nodes.find(node);
    if (!target || item == nodes.end() || item->second.value.empty())
      return;
    dragged = item->second;
    auto started = model->begin_drag(*dragged);
    if (!started) {
      status(started.error());
      return;
    }
    drag = started.value();
    auto data = new DragData(drag);
    auto source = new DragSource;
    activeData = data;
    DWORD effect = 0;
    DoDragDrop(data, source, DROPEFFECT_MOVE, &effect);
    activeData = nullptr;
    source->Release();
    data->Release();
    if (drag)
      model->finish_drag(drag, "", 0, false);
    drag = 0;
    dragged.reset();
    TreeView_SetInsertMark(tree, nullptr, FALSE);
    TreeView_SelectDropTarget(tree, nullptr);
  }
  static LRESULT CALLBACK edit_proc(HWND w, UINT msg, WPARAM key, LPARAM lp,
                                    UINT_PTR, DWORD_PTR data) {
    auto s = reinterpret_cast<State *>(data);
    if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) {
      bool control = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
      if (w == s->body && control && (key == 'Z' || key == 'Y')) {
        s->perform(key == 'Y' || (GetKeyState(VK_SHIFT) & 0x8000) ? 511 : 510);
        return 0;
      }

      if (w == s->tree) {
        if(s->copy && (key==VK_RETURN || (control&&key=='C'))){s->perform(515);return 0;}
        if (key == VK_SPACE) {
          auto selected = TreeView_GetSelection(s->tree);
          if (selected) {
            s->updating = true;
            TreeView_SetCheckState(s->tree, selected,
                                   !TreeView_GetCheckState(s->tree, selected));
            s->updating = false;
            SendMessageW(s->window, WM_APP + 1, 0,
                         reinterpret_cast<LPARAM>(selected));
          }
          return 0;
        }
        if (key == VK_DELETE) {
          s->perform(509);
          return 0;
        }
        if (key == VK_F2) {
          s->rename_selected();
          return 0;
        }
        if (control && key == 'N') {
          s->perform(GetKeyState(VK_SHIFT) & 0x8000 ? 507 : 508);
          return 0;
        }
      }
    }
    if (w == s->body && msg == WM_CHAR && (GetKeyState(VK_CONTROL) & 0x8000) &&
        (key == 26 || key == 25))
      return 0;
    return DefSubclassProc(w, msg, key, lp);
  }
  void draw_action(const DRAWITEMSTRUCT& d){
    using namespace windows::style;
    const wchar_t *icons[]={L"\uE8F4",L"\uE710",L"\uE74D",L"\uE7A7",L"\uE7A6"};
    const bool copyAction=d.CtlID==515;
    if(!copyAction&&(d.CtlID<507||d.CtlID>511))return;
    auto glyph=copyAction?L"\uE8C8":icons[d.CtlID-507];
    bool disabled=d.itemState&ODS_DISABLED,pressed=d.itemState&ODS_SELECTED;
    auto bg=high_contrast?GetSysColor(COLOR_WINDOW):paper;
    auto fg=high_contrast?GetSysColor(disabled?COLOR_GRAYTEXT:COLOR_WINDOWTEXT):
            disabled?disabled_ink:ink;
    auto dc=d.hDC;int saved=SaveDC(dc);
    RECT r=d.rcItem;
    box(dc,r,bg,bg);
    if(copyAction&&!high_contrast){box(dc,r,line,line,px(5));r.bottom-=px(1);}
    if(d.CtlID!=509||pressed||high_contrast)box(dc,r,pressed&&!high_contrast?line:bg,high_contrast?fg:
        d.itemState&ODS_FOCUS?accent:disabled?line:RGB(216,216,216),px(5));
    wchar_t label[192]{};int n=GetWindowTextW(d.hwndItem,label,192);
    auto face=copyAction?bold:font;
    SelectObject(dc,face);SIZE size{};GetTextExtentPoint32W(dc,label,n,&size);
    r.left+=std::max(px(6),(int(r.right-r.left-size.cx)-px(22))/2);
    draw(dc,symbols,high_contrast||disabled?fg:copyAction?accent:icon_ink,r,glyph);
    r.left+=px(22);draw(dc,face,fg,r,label);
    if((d.itemState&ODS_FOCUS)&&!(d.itemState&ODS_NOFOCUSRECT)){
      r=d.rcItem;InflateRect(&r,-3,-3);DrawFocusRect(dc,&r);
    }
    RestoreDC(dc,saved);
  }
  static LRESULT CALLBACK proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    auto s = reinterpret_cast<State *>(GetWindowLongPtrW(w, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
      s = static_cast<State *>(
          reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
      SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s));
    }
    if (!s)
      return DefWindowProcW(w, msg, wp, lp);
    try {
      if(msg==WM_PAINT){
        PAINTSTRUCT ps{};auto dc=BeginPaint(w,&ps);
        s->paint(dc);EndPaint(w,&ps);return 0;
      }
      if(msg==WM_PRINTCLIENT){s->paint(reinterpret_cast<HDC>(wp));return 0;}
      if(msg==WM_DRAWITEM&&reinterpret_cast<DRAWITEMSTRUCT*>(lp)->CtlType==ODT_BUTTON){
        s->draw_action(*reinterpret_cast<DRAWITEMSTRUCT*>(lp));return TRUE;
      }
      if(msg==WM_CTLCOLORSTATIC&&reinterpret_cast<HWND>(lp)==s->message&&!s->high_contrast){
        auto dc = reinterpret_cast<HDC>(wp);
        auto phase = s->feedback.phase;
        SetTextColor(dc, phase == Phase::Saved ? RGB(17,108,63) :
                         phase == Phase::Failed ? RGB(170,32,32) :
                         phase == Phase::Saving ? windows::style::accent : windows::style::secondary);
        SetBkColor(dc,windows::style::paper);return reinterpret_cast<LRESULT>(GetStockObject(WHITE_BRUSH));
      }
      if((msg==WM_SETTINGCHANGE||msg==WM_THEMECHANGED)&&s->tree)s->theme();
      if(msg==WM_DPICHANGED&&!GetParent(w)){
        auto r=reinterpret_cast<RECT*>(lp);
        SetWindowPos(w,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);
      }
      if(msg==WM_NOTIFY&&reinterpret_cast<NMHDR*>(lp)->hwndFrom==s->tree&&
         reinterpret_cast<NMHDR*>(lp)->code==NM_CUSTOMDRAW&&!s->high_contrast){
        auto item=reinterpret_cast<NMTVCUSTOMDRAW*>(lp);
        if(item->nmcd.dwDrawStage==CDDS_PREPAINT)return CDRF_NOTIFYITEMDRAW;
        if(item->nmcd.dwDrawStage==CDDS_ITEMPREPAINT){
          auto node=reinterpret_cast<HTREEITEM>(item->nmcd.dwItemSpec);
          bool current=TreeView_GetSelection(s->tree)==node;
          item->clrText=windows::style::ink;
          item->clrTextBk=current?RGB(231,231,231):windows::style::paper;
        }
        return CDRF_DODEFAULT;
      }
      if (msg == WM_SIZE||msg==WM_DPICHANGED_AFTERPARENT) {
        s->layout();
        return 0;
      }
      if (msg == WM_GETMINMAXINFO) {
        auto info = reinterpret_cast<MINMAXINFO *>(lp);
        auto dpi=GetDpiForWindow(w);if(!dpi)dpi=96;
        info->ptMinTrackSize = {MulDiv(700,dpi,96),MulDiv(500,dpi,96)};
        return 0;
      }
      if (msg == WM_CLOSE) {
        if (s->confirm_close())
          ShowWindow(w, SW_HIDE);
        return 0;
      }
      if (msg == WM_COMMAND || msg == WM_NOTIFY || msg == WM_APP + 1) {
        auto keep = s->weak_from_this().lock();
        if (!keep)
          return DefWindowProcW(w, msg, wp, lp);
        if (s->updating)
          return 0;

        if (msg == WM_COMMAND) {
          int id = LOWORD(wp);
          if (id == 504 && HIWORD(wp) == EN_CHANGE) {
            auto r = s->model->queue_content(text(s->body, true));
            s->status(r);
            if (r)
              s->selected_label();
            s->history();
            return 0;
          }
          if (id == 503 || (id >= 507 && id <= 511) || id == 515) {
            s->perform(id);
            return 0;
          }
        }
        if (msg == WM_NOTIFY) {
          auto header = reinterpret_cast<NMHDR *>(lp);
          if (header->hwndFrom == s->tree) {
            if(header->code==TVN_BEGINLABELEDITW){
              auto info=reinterpret_cast<NMTVDISPINFOW*>(lp);
              auto found=s->nodes.find(info->item.hItem);
              auto selected=s->model->selected();
              if(found==s->nodes.end()||found->second.value.empty()||!selected||
                found->second.value!=selected->value||found->second.kind!=selected->kind)return TRUE;
              auto edit=TreeView_GetEditControl(s->tree);
              SendMessageW(edit,EM_SETLIMITTEXT,4096,0);
              return FALSE;
            }
            if(header->code==TVN_ENDLABELEDITW){
              auto info=reinterpret_cast<NMTVDISPINFOW*>(lp);
              if(!info->item.pszText||!info->item.pszText[0])return FALSE;
              auto edit=TreeView_GetEditControl(s->tree);
              auto result=s->model->queue_title(text(edit));
              s->status(result);s->history();return result?TRUE:FALSE;
            }
            if(header->code==NM_DBLCLK){
              auto position=GetMessagePos();POINT point{GET_X_LPARAM(position),GET_Y_LPARAM(position)};
              ScreenToClient(s->tree,&point);TVHITTESTINFO hit{};hit.pt=point;
              auto item=TreeView_HitTest(s->tree,&hit);
              if(item && (hit.flags&TVHT_ONITEMLABEL)){s->rename_selected();return TRUE;}
            }

            if (header->code == TVN_SELCHANGINGW && s->model->has_unsaved()) {
              s->status(Error{
                  ErrorCode::Busy,
                  "Unsaved draft: correct it before navigating"});
              return TRUE;
            }
            if (header->code == TVN_SELCHANGEDW) {
              auto info = reinterpret_cast<NMTREEVIEWW *>(lp);
              auto found = s->nodes.find(info->itemNew.hItem);
              std::optional<SnippetItemId> item;
              if (found != s->nodes.end() && !found->second.value.empty())
                item = found->second;
              auto r = s->model->select(item);
              s->status(r, SaveFeedback::Event::Selection);
              if (r)
                s->detail();
              else s->restore_selection();
              return 0;
            }
            if (header->code == TVN_BEGINDRAGW) {
              s->begin(reinterpret_cast<NMTREEVIEWW *>(lp)->itemNew.hItem);
              return 0;
            }
            if (header->code == NM_CLICK) {
              auto packed = GetMessagePos();
              POINT point{GET_X_LPARAM(packed), GET_Y_LPARAM(packed)};
              ScreenToClient(s->tree, &point);
              TVHITTESTINFO hit{};
              hit.pt = point;
              auto node = TreeView_HitTest(s->tree, &hit);
              if (node && (hit.flags & TVHT_ONITEMSTATEICON))
                PostMessageW(w, WM_APP + 1, 0, reinterpret_cast<LPARAM>(node));
            }
          }
        }
        if (msg == WM_APP + 1) {
          auto node = reinterpret_cast<HTREEITEM>(lp);
          auto found = s->nodes.find(node);
          if (found != s->nodes.end() && !found->second.value.empty()) {
            auto r = s->model->select(found->second);
            if (r)
              r = s->model->enable(TreeView_GetCheckState(s->tree, node) != 0);
            s->status(r);
            if (r) {
              s->updating = true;
              TreeView_SelectItem(s->tree, node);
              s->updating = false;
              s->detail();
            } else {
              bool active = false;
              auto item = found->second;
              if (item.kind == SnippetItemKind::Folder) {
                for (auto &f : s->model->folders())
                  if (f.id == item.value)
                    active = f.enabled;
              } else {
                for (auto &h : s->model->snippets())
                  if (h.id == item.value)
                    active = h.enabled;
              }
              s->updating = true;
              TreeView_SetCheckState(s->tree, node, active);
              s->updating = false;
            }
          }
          return 0;
        }
      }
    } catch (const std::exception &) {
      if (msg == WM_COMMAND && HIWORD(wp) == EN_CHANGE) {
        if (LOWORD(wp) == 504)
          s->model->queue_content(std::string("\xc0\x80", 2));
      }
      s->status(Error{ErrorCode::Internal,
                      "Editor operation failed; reload to recover"});
      return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
  }
};
NativeSnippetEditor::NativeSnippetEditor()
    : state_(std::make_shared<State>()) {}
NativeSnippetEditor::~NativeSnippetEditor() = default;
Result<void>
NativeSnippetEditor::show(std::shared_ptr<SnippetEditorSession> model) {
  return show_embedded(std::move(model),0,{});
}
Result<void> NativeSnippetEditor::show_embedded(std::shared_ptr<SnippetEditorSession> model,
    std::uintptr_t parent, std::function<void(const SnippetId &)> copy) {
  auto s = state_;
  if (GetCurrentThreadId() != s->owner)
    return Error{ErrorCode::InvalidArgument, "Editor requires owner thread"};
  if (!model)
    return Error{ErrorCode::InvalidArgument, "No editor session"};
  if (s->window && s->model && s->model->has_unsaved())
    return Error{ErrorCode::Busy, "Unsaved draft retained in existing editor"};
  s->close();
  s->model = std::move(model);
  s->feedback = {};
  s->embedded=parent!=0;s->copy=std::move(copy);s->pending_command=0;
  auto background=s->model->background_saves();if(!background) return background;
  if (!s->rich)
    s->rich =
        LoadLibraryExW(L"Msftedit.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  if (!s->rich)
    return Error{ErrorCode::Unsupported,
                 "System plain-text control unavailable"};
  if (s->ole == E_FAIL)
    s->ole = OleInitialize(nullptr);
  INITCOMMONCONTROLSEX init{sizeof(init), ICC_TREEVIEW_CLASSES};
  InitCommonControlsEx(&init);
  WNDCLASSW wc{};
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpfnWndProc = State::proc;
  wc.lpszClassName = L"Cliptiq.SnippetEditor.v1";
  wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
  wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
  RegisterClassW(&wc);
  auto dpi=GetDpiForSystem();
  s->window = CreateWindowExW(WS_EX_CONTROLPARENT, wc.lpszClassName,
                              lw(L"Cliptiq Snippets"), parent ? WS_CHILD|WS_CLIPCHILDREN : WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
                              parent?0:CW_USEDEFAULT, parent?0:CW_USEDEFAULT, MulDiv(920,dpi,96), MulDiv(700,dpi,96), reinterpret_cast<HWND>(parent),
                              nullptr, wc.hInstance, s.get());
  if (!s->window)
    return Error{ErrorCode::Io, "Cannot create editor window"};
  windows::set_application_icons(s->window);
  s->font_dpi=0;
  auto control = [&](const wchar_t *type, const wchar_t *text, int id,
                     DWORD style, DWORD extra = 0) -> HWND {
    auto w = CreateWindowExW(
        extra, type, text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style, 0, 0,
        100, 26, s->window, reinterpret_cast<HMENU>(std::uintptr_t(id)),
        wc.hInstance, nullptr);
    return w;
  };
  const wchar_t *names[] = {lw(L"Add Folder"),
                            lw(L"Add Snippet"),
                            lw(L"Delete…"),
                            lw(L"Undo"),
                            lw(L"Redo")
  };
  for (int n = 0; n < int(sizeof(names) / sizeof(names[0])); ++n) {
    auto button = control(L"BUTTON", names[n], 507 + n, BS_OWNERDRAW);
    if (n == 1)
      s->addSnippet = button;
    if (n == 3)
      s->undo = button;
    if (n == 4)
      s->redo = button;
  }
  s->tree = control(WC_TREEVIEWW, L"", 501,
                    TVS_EDITLABELS | TVS_HASBUTTONS | TVS_FULLROWSELECT | TVS_LINESATROOT |
                        TVS_SHOWSELALWAYS);
  // Initialize state images before inserting saved check states. Enabling
  // checkboxes during creation can reset them on the first paint.
  SetWindowLongPtrW(s->tree,GWL_STYLE,GetWindowLongPtrW(s->tree,GWL_STYLE)|TVS_CHECKBOXES);
  s->enabled = control(L"BUTTON", lw(L"Enabled in menu"), 503, BS_AUTOCHECKBOX);
  s->body = control(MSFTEDIT_CLASS, L"", 504,
                    ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL);
  if (!s->tree || !s->body)
    return Error{ErrorCode::Io, "Cannot create editor controls"};
  SendMessageW(s->body, EM_SETTEXTMODE, TM_PLAINTEXT, 0);
  SendMessageW(s->body, EM_SETUNDOLIMIT, 0, 0);
  SendMessageW(s->body, EM_EXLIMITTEXT, 0, 16 * 1024 * 1024);
  SendMessageW(s->body, EM_SETEVENTMASK, 0, ENM_CHANGE);
  SetWindowSubclass(s->enabled,windows::style::paint_button,2,2);
  if(parent)control(L"BUTTON",lw(L"Copy"),515,BS_OWNERDRAW);
  s->message = control(L"STATIC",
                       wide(s->feedback.label()).c_str(),
                       513, SS_NOPREFIX);
  SetWindowSubclass(s->tree, State::edit_proc, 1,
                    reinterpret_cast<DWORD_PTR>(s.get()));
  SetWindowSubclass(s->body, State::edit_proc, 1,
                    reinterpret_cast<DWORD_PTR>(s.get()));
  if (SUCCEEDED(s->ole)) {
    s->target = new State::DropTarget(s);
    if (FAILED(RegisterDragDrop(s->tree, s->target))) {
      s->target->Release();
      s->target = nullptr;
    }
  }
  s->theme();
  if(parent){RECT bounds{};GetClientRect(reinterpret_cast<HWND>(parent),&bounds);MoveWindow(s->window,0,0,bounds.right,bounds.bottom,TRUE);}
  s->layout();
  s->rebuild();
  if (!s->target)
    s->status(
        Error{ErrorCode::Unsupported,
              "OLE drag unavailable; restart editor on a normal desktop"});
  ShowWindow(s->window, SW_SHOW);
  return {};
}
bool NativeSnippetEditor::pre_translate(std::uintptr_t message) {
  auto s=state_;
  if(!message || !s->window || GetCurrentThreadId()!=s->owner)return false;
  auto& msg=*reinterpret_cast<MSG*>(message);
  auto edit=TreeView_GetEditControl(s->tree);
  if(edit && msg.hwnd==edit && msg.message==WM_KEYDOWN &&
     (msg.wParam==VK_RETURN||msg.wParam==VK_ESCAPE)) {
    TreeView_EndEditLabelNow(s->tree,msg.wParam==VK_ESCAPE);return true;
  }
  return false;
}
Result<void> NativeSnippetEditor::process_events() {
  auto s = state_;
  if (GetCurrentThreadId() != s->owner)
    return Error{ErrorCode::InvalidArgument, "Editor requires owner thread"};
  MSG msg{};
  for (unsigned n = 0;
       n < 64 && s->window && PeekMessageW(&msg, s->window, 0, 0, PM_REMOVE);
       ++n) {
    if(pre_translate(reinterpret_cast<std::uintptr_t>(&msg)))continue;
    if (!IsDialogMessageW(s->window, &msg)) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
  }
  s->poll();
  return {};
}
Result<bool> NativeSnippetEditor::can_close() { return !state_->window || state_->confirm_close(); }
void NativeSnippetEditor::unmount() {state_->close();state_->pending_command=0;state_->copy={};}
Result<bool> NativeSnippetEditor::request_close() {
  auto s = state_;
  if (!s->window)
    return true;
  if (!s->confirm_close())
    return false;
  ShowWindow(s->window, SW_HIDE);
  return true;
}
std::uintptr_t NativeSnippetEditor::native_handle() const {
  return reinterpret_cast<std::uintptr_t>(state_->window);
}
bool NativeSnippetEditor::record_chord(const KeyChord &) { return false; }
} // namespace cliptiq
