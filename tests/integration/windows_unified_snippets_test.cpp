#include "cliptiq/editor.hpp"
#include "cliptiq/native_menu.hpp"
#include "../../platform/windows/Workspace.hpp"
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <filesystem>
#include <chrono>
#include <thread>
#include <iostream>
#include <stdexcept>
using namespace cliptiq;
void check(bool x,const char* m){if(!x)throw std::runtime_error(m);}
template<class T>T take(Result<T> r){if(!r)throw std::runtime_error(r.error().message);return std::move(r.value());}
int main(){try{
 auto path=std::filesystem::temp_directory_path()/("cliptiq-unified-"+std::to_string(GetCurrentProcessId())+".db");
 struct Cleanup{std::filesystem::path p;~Cleanup(){std::error_code e;std::filesystem::remove(p,e);}} cleanup{path};
 auto store=take(open_store(path.u8string()));auto folder=take(create_folder(store,"Folder"));
 Snippet doc;doc.folder_id=folder;doc.title="Snippet";doc.content="Before";doc.enabled=false;auto id=take(save_snippet(store,doc));
 auto session=std::make_shared<SnippetEditorSession>(store);check(bool(session->reload()),"reload");check(bool(session->select(SnippetItemId{SnippetItemKind::Snippet,id})),"select");
 NativeSnippetEditor editor;unsigned copies=0,mounts=0,updates=0;std::string copied;
 NativeMenuOptions options;options.workspace_enabled=true;options.start_hidden=true;
 options.workspace_snippets=[&](std::uintptr_t parent,std::function<void(const SnippetId&)>){if(!parent){editor.unmount();return Result<void>{};}++mounts;return editor.show_embedded(session,parent,[&](const SnippetId& value){check(value==id,"wrong copied id");copied=session->content();++copies;});};
 options.workspace_can_close=[&]{return editor.can_close();};
 options.windows_message_filter=[&](std::uintptr_t m){return editor.pre_translate(m);};
 HWND updateOwner=nullptr;
 NativeMenu ui(options,[&](MenuCommand command){
  if(command.action==MenuAction::DownloadUpdates){
   check(IsIconic(updateOwner),"minimize before dispatching the update");
   ++updates;
  }
 });
 check(bool(ui.initialize()),"initialize");
 ui.set_update_tag("windows-v4000.1.7");
 check(bool(ui.show_workspace(MenuKind::Snippets)),"open snippets");
 auto root=reinterpret_cast<HWND>(ui.native_handles().window);auto panel=reinterpret_cast<HWND>(editor.native_handle());
 auto bounds=[&](int id){RECT rect{};check(GetWindowRect(GetDlgItem(root,id),&rect),"sidebar item");return rect;};
 auto history=bounds(7101), snippets=bounds(7102), settings=bounds(7103), quit=bounds(windows::WorkspaceQuit);
 check(history.bottom<=snippets.top && snippets.bottom<=settings.top &&
       std::abs((settings.top-snippets.top)-(snippets.top-history.top))<=1,
       "settings must follow snippets with the same spacing");
 check(quit.top>settings.bottom && quit.bottom<=bounds(7111).top,"quit must sit above the footer");
 auto update=GetDlgItem(root,7111);
 check(update&&IsWindowVisible(update),"cached update shown on opening snippets");
 auto caption=[&]{wchar_t label[128]{};GetWindowTextW(update,label,128);return std::wstring(label);};
 check(caption()==L"Обновить до 4000.1.7","Windows tag must display a plain version");
 updateOwner=root;
 SendMessageW(update,BM_CLICK,0,0);
 check(IsIconic(root),"update must minimize the workspace");
 ShowWindow(root,SW_RESTORE);
 check(updates==1,"click must invoke the existing update command once");
 ui.set_update_tag("v4000.2.0");
 check(caption()==L"Обновить до 4000.2.0","replace an already advertised release");
 ui.set_update_tag("");
 check(!IsWindowVisible(update),"hide update when the feed is current");
 SendMessageW(root,WM_COMMAND,MAKEWPARAM(7111,BN_CLICKED),reinterpret_cast<LPARAM>(update));
 check(updates==1,"hidden update must be inert");
 ui.set_update_tag("v" CLIPTIQ_VERSION);
 check(!IsWindowVisible(update),"installed release is not an update");
 check(!GetDlgItem(panel,512),"reload button must be absent");
 check(panel&&IsChild(root,panel)&&GetAncestor(panel,GA_ROOT)==root,"editor must be a child of main window");check(!GetDlgItem(root,7104),"duplicate sidebar editor entry");
 auto body=GetDlgItem(panel,504);check(body&&IsWindowEnabled(body),"editable snippet including disabled items");
 auto outline=GetDlgItem(panel,501);
 auto toggle=GetDlgItem(panel,503);
 auto checkLayout=[&](int width,int height){
  auto dpi=GetDpiForWindow(root);
  SetWindowPos(root,nullptr,0,0,MulDiv(width,dpi,96),MulDiv(height,dpi,96),SWP_NOMOVE|SWP_NOZORDER);
  check(bool(ui.process_events(0)),"resize snippets");
  RedrawWindow(panel,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN);
  auto bounds=[&](int id){RECT rect{};check(GetWindowRect(GetDlgItem(panel,id),&rect),"missing editor control");return rect;};
  check(bounds(501).right<bounds(504).left,"tree and content separated");
  check(bounds(503).bottom<bounds(504).top,"menu toggle above editor");
  check(bounds(513).right<bounds(515).left,"save state and copy separated");
  check(bounds(509).right<=bounds(510).left||bounds(509).bottom<bounds(510).top,"toolbar groups separated");
  check(bool(TreeView_GetCheckState(outline,TreeView_GetRoot(outline)))==session->folders().front().enabled,"folder check state");
  check(!TreeView_GetCheckState(outline,TreeView_GetSelection(outline))&&
        SendMessageW(toggle,BM_GETCHECK,0,0)==BST_UNCHECKED,"disabled snippet check state");
 };
 checkLayout(880,580);checkLayout(1040,680);
 wchar_t initialText[32]{};GetWindowTextW(body,initialText,32);check(std::wstring(initialText)==L"Before","initial snippets loaded from database");
 auto footer=[](HWND window){
  wchar_t text[512]{};
  GetDlgItemTextW(window,513,text,512);
  return std::wstring(text);
 };
 auto waitSaved=[&](NativeSnippetEditor& view,HWND window){
  for(int i=0;i<200 && footer(window).find(L"\u2713")!=0;++i){
   view.process_events();
   std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  check(footer(window).find(L"\u2713")==0,"missing save confirmation");
 };
 SetWindowTextW(body,L"Newest unsaved text");
 check(footer(panel)==L"Saving locally..." || footer(panel)==L"Сохранение…","saving shown while editing");
 SendMessageW(panel,WM_COMMAND,MAKEWPARAM(515,BN_CLICKED),0);
 for(int i=0;i<150&&!copies;++i){ui.process_events(0);editor.process_events();std::this_thread::sleep_for(std::chrono::milliseconds(10));}
 waitSaved(editor,panel);
 check(copies==1&&copied=="Newest unsaved text","copy must wait for current draft to persist");
 SendMessageW(root,WM_COMMAND,MAKEWPARAM(7101,BN_CLICKED),0);check(!IsWindowVisible(panel),"history hides editor");
 check(IsWindowVisible(GetDlgItem(root,7110)),"history list visible");
 ui.set_update_tag("windows-v4000.3.0");
 check(IsWindowVisible(update)&&caption()==L"Обновить до 4000.3.0","live check on history");
 check(bool(ui.show_workspace(MenuKind::Snippets)),"reopen snippets");check(mounts==1&&reinterpret_cast<HWND>(editor.native_handle())==panel,"page switches reuse editor");
 check(session->content()=="Newest unsaved text","switch retains content");
 check(IsWindowVisible(update),"update remains available on page change");
 check(bool(ui.update({})),"refresh menu");
 auto hiddenCopy=GetDlgItem(root,7105);SendMessageW(root,WM_COMMAND,MAKEWPARAM(7105,BN_CLICKED),reinterpret_cast<LPARAM>(hiddenCopy));check(copies==1,"hidden history Copy must be inert");check(reinterpret_cast<HWND>(editor.native_handle())==panel,"model refresh must not rebuild editor");
 {
 auto dpiHost=CreateWindowExW(0,L"STATIC",L"DPI fixture",WS_OVERLAPPEDWINDOW,0,0,1040,680,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
 check(dpiHost!=nullptr,"DPI host");
 {windows::Workspace page(dpiHost,{},[](MenuCommand){},{});auto heading=GetDlgItem(dpiHost,7192);LOGFONTW before{},after{};
 GetObjectW(reinterpret_cast<HFONT>(SendMessageW(heading,WM_GETFONT,0,0)),sizeof(before),&before);
 unsigned nextDpi=before.lfHeight==-MulDiv(18,144,96)?192:144;page.layout(nextDpi);check(GetDlgItem(dpiHost,7192)==heading,"DPI must retain controls");
 GetObjectW(reinterpret_cast<HFONT>(SendMessageW(heading,WM_GETFONT,0,0)),sizeof(after),&after);
 check(after.lfHeight==-MulDiv(18,nextDpi,96),"DPI must update font in place");}
 DestroyWindow(dpiHost);
 }
 {
  NativeSnippetEditor separate;
  auto standalone=std::make_shared<SnippetEditorSession>(store);
  check(bool(standalone->reload()),"standalone reload");
  check(bool(standalone->select(SnippetItemId{SnippetItemKind::Folder,folder})),"select folder");
  check(bool(separate.show(standalone)),"open separate editor");
  auto win=reinterpret_cast<HWND>(separate.native_handle());
  auto field=GetDlgItem(win,504);
  check(!IsWindowVisible(field)&&!GetDlgItem(win,515),"folder view in separate editor");
  auto tree=GetDlgItem(win,501);
  TreeView_SelectItem(tree,TreeView_GetChild(tree,TreeView_GetRoot(tree)));
  check(IsWindowVisible(field)&&IsWindowEnabled(field),"select snippet to edit");
  check(standalone->content()=="Newest unsaved text","standalone reads saved content");
  check(footer(win).find(L"\u2713")==std::wstring::npos,"selection is not a save");
  SendMessageW(win,WM_COMMAND,MAKEWPARAM(508,BN_CLICKED),0);
  check(standalone->snippets().size()==2,"create snippet");
  check(footer(win)==L"Saving locally..." || footer(win)==L"Сохранение…","creation progress");
  waitSaved(separate,win);
  TreeView_EndEditLabelNow(tree,TRUE);
  check(bool(separate.request_close()),"close standalone editor");
 }
 std::cout<<"PASS unified child editor, autosave copy, disabled snippet and page reuse\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
