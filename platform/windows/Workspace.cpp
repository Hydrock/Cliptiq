#include "Workspace.hpp"
#include "DesktopStyle.hpp"
#include <algorithm>
#include <string>
#include <stdexcept>
namespace cliptiq::windows {
using namespace style;
namespace {
constexpr int History=7101,Snippets=7102,Settings=7103,Copy=7105,Erase=7106,Clear=7107,Filter=7109,List=7110,Update=7111;
LRESULT CALLBACK panel_proc(HWND w,UINT m,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR){
 if(m==WM_SIZE){if(auto child=GetWindow(w,GW_CHILD)){RECT r{};GetClientRect(w,&r);MoveWindow(child,0,0,r.right,r.bottom,TRUE);}}
 if(m==WM_NCDESTROY)RemoveWindowSubclass(w,panel_proc,id);
 return DefSubclassProc(w,m,wp,lp);
}
LRESULT CALLBACK preview_proc(HWND window,UINT message,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR){
 // Retain native focus, selection, scrolling and copying. The read-only EDIT
 // creates its caret during default focus handling; hide that caret once.
 auto result=DefSubclassProc(window,message,wp,lp);
 if(message==WM_SETFOCUS)HideCaret(window);
 if((message==WM_SETTEXT||message==WM_SIZE)&&!GetPropW(window,L"Cliptiq.Measuring")){
  SetPropW(window,L"Cliptiq.Measuring",reinterpret_cast<HANDLE>(1));
  RECT area{};SendMessageW(window,EM_GETRECT,0,reinterpret_cast<LPARAM>(&area));
  auto dc=GetDC(window);
  auto old=SelectObject(dc,reinterpret_cast<HFONT>(SendMessageW(window,WM_GETFONT,0,0)));
  TEXTMETRICW metrics{};GetTextMetricsW(dc,&metrics);
  SelectObject(dc,old);ReleaseDC(window,dc);
  auto lines=SendMessageW(window,EM_GETLINECOUNT,0,0);
  ShowScrollBar(window,SB_VERT,lines*metrics.tmHeight>area.bottom-area.top);
  RemovePropW(window,L"Cliptiq.Measuring");
 }
 if(message==WM_NCDESTROY)RemoveWindowSubclass(window,preview_proc,id);
 return result;
}
std::wstring wide(const std::string& s){int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),int(s.size()),nullptr,0);std::wstring r(n,L'\0');MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),int(s.size()),r.data(),n);return r;}
std::wstring lower(std::wstring s){int n=LCMapStringEx(LOCALE_NAME_INVARIANT,LCMAP_LOWERCASE,s.data(),int(s.size()),nullptr,0,nullptr,nullptr,0);if(n>0){std::wstring r(n,L'\0');LCMapStringEx(LOCALE_NAME_INVARIANT,LCMAP_LOWERCASE,s.data(),int(s.size()),r.data(),n,nullptr,nullptr,0);return r;}return s;}
std::wstring multiline(const std::string& text){auto source=wide(text);std::wstring out;for(auto c:source){if(c==L'\n'&&(out.empty()||out.back()!=L'\r'))out+=L'\r';out+=c;}return out;}
bool high_contrast(){HIGHCONTRASTW value{sizeof(value)};return SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(value),&value,0)&&(value.dwFlags&HCF_HIGHCONTRASTON);}
void fill(HDC dc,RECT rect,COLORREF color){SetDCBrushColor(dc,color);FillRect(dc,&rect,reinterpret_cast<HBRUSH>(GetStockObject(DC_BRUSH)));}
const wchar_t* type(CanonicalKind k){switch(k){case CanonicalKind::Image:return L"Изображение";case CanonicalKind::Files:return L"Файлы";case CanonicalKind::Url:return L"Ссылка";case CanonicalKind::Rtf:return L"RTF";case CanonicalKind::Html:return L"HTML";case CanonicalKind::Pdf:return L"PDF";default:return L"Текст";}}
}
int Workspace::px(int v)const{return MulDiv(v,dpi_,96);}
HWND Workspace::control(const wchar_t* cls,const wchar_t* text,DWORD style,int id,DWORD ex){
 auto w=CreateWindowExW(ex,cls,text,WS_CHILD|WS_VISIBLE|style,0,0,1,1,owner_,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);
 if(!w)throw std::runtime_error("Cannot create workspace control");
 SendMessageW(w,WM_SETFONT,reinterpret_cast<WPARAM>(font_),TRUE);children_.push_back(w);return w;
}
Workspace::Workspace(HWND owner,const NativeMenuOptions& options,std::function<void(MenuCommand)> action,MenuPreviewProvider provider)
 :owner_(owner),action_(std::move(action)),options_(options),provider_(std::move(provider)),dpi_(GetDpiForWindow(owner)){
 if(!dpi_)dpi_=96;
 high_contrast_=high_contrast();
 fonts();
 auto brand=control(L"STATIC",L"Cliptiq",SS_CENTERIMAGE|SS_ENDELLIPSIS,7190);SendMessageW(brand,WM_SETFONT,reinterpret_cast<WPARAM>(title_font_),TRUE);

 history_=control(L"BUTTON",L"История",BS_OWNERDRAW|WS_TABSTOP,History);
 snippets_=control(L"BUTTON",L"Сниппеты",BS_OWNERDRAW|WS_TABSTOP,Snippets);
 settings_=control(L"BUTTON",L"Настройки",BS_OWNERDRAW|WS_TABSTOP,Settings);

 quit_=control(L"BUTTON",L"Выйти из Cliptiq",BS_OWNERDRAW|WS_TABSTOP,WorkspaceQuit);
 update_=control(L"BUTTON",L"",BS_OWNERDRAW|WS_TABSTOP,Update);
 ShowWindow(update_,SW_HIDE);
 heading_=control(L"STATIC",L"История буфера",SS_CENTERIMAGE|SS_ENDELLIPSIS,7192);SendMessageW(heading_,WM_SETFONT,reinterpret_cast<WPARAM>(title_font_),TRUE);
 summary_=control(L"STATIC",L"",SS_CENTERIMAGE|SS_RIGHT,7193);
 filter_=control(L"EDIT",L"",WS_TABSTOP|ES_AUTOHSCROLL,Filter);
 SendMessageW(filter_,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(L"Поиск по истории"));SendMessageW(filter_,EM_SETLIMITTEXT,256,0);
 INITCOMMONCONTROLSEX init{sizeof(init),ICC_LISTVIEW_CLASSES};InitCommonControlsEx(&init);
 list_=control(WC_LISTVIEWW,L"",WS_TABSTOP|LVS_REPORT|LVS_OWNERDATA|LVS_SINGLESEL|LVS_SHOWSELALWAYS|LVS_NOSORTHEADER|LVS_NOCOLUMNHEADER,List);
 ListView_SetExtendedListViewStyle(list_,LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER|LVS_EX_LABELTIP);
 row_images_=ImageList_Create(1,px(60),ILC_COLOR32,1,1);ListView_SetImageList(list_,row_images_,LVSIL_SMALL);
 LVCOLUMNW col{};col.mask=LVCF_TEXT|LVCF_WIDTH;col.pszText=const_cast<wchar_t*>(L"Содержимое");col.cx=px(300);ListView_InsertColumn(list_,0,&col);col.pszText=const_cast<wchar_t*>(L"Тип / папка");col.cx=px(110);ListView_InsertColumn(list_,1,&col);col.pszText=const_cast<wchar_t*>(L"Источник");col.cx=px(100);ListView_InsertColumn(list_,2,&col);
 preview_heading_=control(L"STATIC",L"Предпросмотр",SS_CENTERIMAGE|SS_ENDELLIPSIS,7194);
 preview_=control(L"EDIT",L"Выберите запись слева.",ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL|WS_VSCROLL|WS_TABSTOP,7195);
 if(!SetWindowSubclass(preview_,preview_proc,1,0))throw std::runtime_error("Cannot configure workspace preview");
 image_=control(L"STATIC",L"",SS_OWNERDRAW,7196);ShowWindow(image_,SW_HIDE);
 copy_=control(L"BUTTON",L"Копировать",WS_TABSTOP|BS_OWNERDRAW,Copy);
 erase_=control(L"BUTTON",L"Удалить…",WS_TABSTOP|BS_OWNERDRAW,Erase);
 clear_=control(L"BUTTON",L"Очистить историю…",WS_TABSTOP|BS_OWNERDRAW,Clear);
 snippet_panel_=control(L"STATIC",L"",WS_CLIPCHILDREN,7198,WS_EX_CONTROLPARENT);
 SetWindowSubclass(snippet_panel_,panel_proc,1,0);ShowWindow(snippet_panel_,SW_HIDE);
 status_=control(L"STATIC",wide(options.workspace_status).c_str(),SS_OWNERDRAW,7197);
 SendMessageW(preview_heading_,WM_SETFONT,reinterpret_cast<WPARAM>(bold_font_),TRUE);
 for(auto child:{summary_,status_})SendMessageW(child,WM_SETFONT,reinterpret_cast<WPARAM>(small_font_),TRUE);
 layout(dpi_);
}
Workspace::~Workspace(){
 if(editor_mounted_&&options_.workspace_snippets)options_.workspace_snippets(0,{});
 if(options_.workspace_image)options_.workspace_image(std::nullopt);
 for(auto w:children_)if(IsWindow(w))DestroyWindow(w);
 if(bitmap_)DeleteObject(bitmap_);if(row_images_)ImageList_Destroy(row_images_);
 for(auto face:{font_,title_font_,bold_font_,small_font_,icons_})if(face)DeleteObject(face);
}
void Workspace::fonts(){
 auto make=[&](int size,int weight,const wchar_t* family=L"Segoe UI"){
  return CreateFontW(-px(size),0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,family);
 };
 auto old={font_,title_font_,bold_font_,small_font_,icons_};
 font_=make(13,FW_NORMAL);
 title_font_=make(18,FW_SEMIBOLD);
 bold_font_=make(13,FW_SEMIBOLD);
 small_font_=make(12,FW_NORMAL);
 icons_=make(16,FW_NORMAL,L"Segoe MDL2 Assets");
 for(auto child:children_){
  auto face=child==heading_||child==GetDlgItem(owner_,7190)?title_font_:
            child==preview_heading_?bold_font_:child==summary_||child==status_?small_font_:font_;
  SendMessageW(child,WM_SETFONT,reinterpret_cast<WPARAM>(face),TRUE);
 }
 for(auto face:old)if(face)DeleteObject(face);
}
void Workspace::layout(unsigned dpi){
 if(dpi && dpi!=dpi_){
  dpi_=dpi;
  fonts();
  ImageList_SetIconSize(row_images_,1,px(60));
  ListView_SetImageList(list_,row_images_,LVSIL_SMALL);
 }
 RECT r{};GetClientRect(owner_,&r);
 auto place=[](HWND c,int x,int y,int w,int h){
  MoveWindow(c,x,y,std::max(1,w),std::max(1,h),TRUE);
 };
 panel_={px(200),px(8),r.right-px(10),r.bottom-px(10)};
 const int left=panel_.left+px(16),right=panel_.right-px(16);
 const int split=left+(right-left-px(16))*53/100;
 const int top=panel_.top+px(56);
 footer_=panel_.bottom-px(58);
 place(GetDlgItem(owner_,7190),px(16),panel_.top,px(160),px(56));
 place(history_,px(8),top+px(8),px(184),px(36));
 place(snippets_,px(8),top+px(46),px(184),px(36));
 place(settings_,px(8),top+px(84),px(184),px(36));
 place(quit_,px(8),footer_-px(46),px(184),px(36));
 place(update_,px(12),footer_+px(12),px(176),px(34));
 place(heading_,left,panel_.top+1,right-left-px(156),px(56)-1);
 place(summary_,right-px(154),panel_.top+1,px(154),px(56)-1);
 place(snippet_panel_,left,top+px(16),right-left,footer_-top-px(32));
 search_={left,top+px(16),split,top+px(50)};
 entries_={left,search_.bottom+px(12),split,footer_-px(16)};
 detail_={split+px(16),entries_.top,right,entries_.bottom};
 place(filter_,left+px(34),search_.top+px(9),split-left-px(98),px(18));
 place(list_,left+px(4),entries_.top+px(4),split-left-px(8),entries_.bottom-entries_.top-px(8));
 place(preview_heading_,detail_.left,search_.top,right-detail_.left,px(34));
 for(auto child:{preview_,image_})
  place(child,detail_.left+px(14),detail_.top+px(14),right-detail_.left-px(28),detail_.bottom-detail_.top-px(28));
 place(clear_,right-px(400),footer_+px(13),px(150),px(32));
 place(status_,left,footer_+px(4),right-left-px(412),px(50));
 place(erase_,right-px(232),footer_+px(15),px(96),px(28));
 place(copy_,right-px(126),footer_+px(13),px(126),px(32));
 fit_column();
 InvalidateRect(owner_,nullptr,TRUE);
}
const WorkspaceRow* Workspace::selection()const{int n=ListView_GetNextItem(list_,-1,LVNI_SELECTED);return n>=0&&size_t(n)<visible_.size()?&rows_[visible_[n]]:nullptr;}
Result<void> Workspace::select_page(MenuKind page){
 if(page!=MenuKind::History&&page!=MenuKind::Snippets)return Error{ErrorCode::InvalidArgument,"Invalid workspace page"};
 if(page==MenuKind::Snippets && options_.workspace_snippets && !editor_mounted_){
  auto mounted=options_.workspace_snippets(reinterpret_cast<std::uintptr_t>(snippet_panel_),[this](const std::string& id){
   auto latest=options_.workspace_model?options_.workspace_model():Result<MenuModel>(model_);
   if(!latest){status(latest.error().message);return;}
   MenuCommand command{MenuAction::SelectSnippet,id,latest.value().revision};command.invocation.copy_only=true;action_(std::move(command));
  });
  if(!mounted){status(mounted.error().message);return mounted;}
  editor_mounted_=true;
 }
 page_=page;
 bool editing=page_==MenuKind::Snippets&&editor_mounted_;
 for(auto w:{summary_,filter_,list_,preview_heading_,preview_,image_,copy_,erase_,clear_})ShowWindow(w,editing?SW_HIDE:SW_SHOW);
 ShowWindow(snippet_panel_,editing?SW_SHOW:SW_HIDE);
 if(editing){SetWindowTextW(heading_,L"Сниппеты");if(options_.workspace_image)options_.workspace_image(std::nullopt);if(bitmap_){DeleteObject(bitmap_);bitmap_=nullptr;}if(auto child=GetWindow(snippet_panel_,GW_CHILD))SetFocus(GetDlgItem(child,501));}
 else filter(true);
 InvalidateRect(history_,nullptr,TRUE);InvalidateRect(snippets_,nullptr,TRUE);InvalidateRect(owner_,nullptr,TRUE);return {};
}
void Workspace::update(MenuModel m){model_=std::move(m);if(page_!=MenuKind::Snippets||!editor_mounted_)filter(true);}
void Workspace::fit_column(){
 RECT area{};GetClientRect(list_,&area);
 ListView_SetColumnWidth(list_,1,0);ListView_SetColumnWidth(list_,2,0);
 ListView_SetColumnWidth(list_,0,std::max(1,int(area.right)));
}
void Workspace::filter(bool rebuild){
 auto old=selection();std::string id=old?old->item.id:"";
 changing_=true;
 if(rebuild){
  rows_=workspace_rows(model_,page_);text_.clear();text_.reserve(rows_.size());
  for(const auto& row:rows_){
   RowText text;text.title=wide(row.item.label);
   text.metadata=(page_==MenuKind::Snippets?wide(row.group):std::wstring(type(row.item.kind)))+L" · "+(row.item.source_device.empty()?std::wstring(L"Это устройство"):wide(row.item.source_device));
   text.accessible=text.title+L" — "+text.metadata;text_.push_back(std::move(text));
  }
 }
 visible_.clear();SendMessageW(list_,WM_SETREDRAW,FALSE,0);ListView_SetItemCountEx(list_,0,0);
 wchar_t buffer[257]{};GetWindowTextW(filter_,buffer,257);auto query=lower(buffer);int selected_index=-1;
 for(size_t i=0;i<rows_.size();++i){const auto& row=rows_[i];
  // Keep only short display strings cached. Tooltips may contain 64 KiB of
  // payload; materialize their search text only while a nonempty filter runs.
  if(!query.empty()&&lower(wide(row.item.label+" "+row.item.tooltip+" "+row.group+" "+row.item.source_device)).find(query)==std::wstring::npos)continue;
  if(row.item.id==id)selected_index=int(visible_.size());visible_.push_back(i);
 }
 ListView_SetItemCountEx(list_,int(visible_.size()),LVSICF_NOINVALIDATEALL);
 if(selected_index<0&&!visible_.empty())selected_index=0;if(selected_index>=0)ListView_SetItemState(list_,selected_index,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
 fit_column();SendMessageW(list_,WM_SETREDRAW,TRUE,0);InvalidateRect(list_,nullptr,TRUE);changing_=false;
 auto count=std::to_wstring(visible_.size())+L" из "+std::to_wstring(rows_.size())+L" записей";SetWindowTextW(summary_,count.c_str());
 SetWindowTextW(heading_,page_==MenuKind::Snippets?L"Текстовые заготовки":L"История буфера");
 EnableWindow(clear_,page_==MenuKind::History&&!rows_.empty());InvalidateRect(history_,nullptr,TRUE);InvalidateRect(snippets_,nullptr,TRUE);selected();
}
void Workspace::selected(){
 if(changing_)return;const auto* row=selection();EnableWindow(copy_,row!=nullptr);EnableWindow(erase_,row&&page_==MenuKind::History);
 if(bitmap_){DeleteObject(bitmap_);bitmap_=nullptr;}ShowWindow(image_,SW_HIDE);ShowWindow(preview_,SW_SHOW);
 if(options_.workspace_image&&(!row||!row->item.preview))options_.workspace_image(std::nullopt);
 if(!row){SetWindowTextW(preview_,rows_.empty()?(page_==MenuKind::History?L"История пока пуста.\r\n\r\nСкопируйте текст, ссылку или изображение — запись появится здесь, если её тип разрешён в настройках.":L"Здесь будут ваши текстовые заготовки.\r\n\r\nОткройте редактор сниппетов, чтобы создать папку и первую заготовку."):L"По этому фильтру ничего не найдено.");return;}
 MenuCommand command{row->item.action,row->item.id,model_.revision};
 auto text=options_.workspace_preview?options_.workspace_preview(command):Result<std::string>(row->item.tooltip);
 SetWindowTextW(preview_,text?multiline(text.value().empty()?"У записи нет текстового представления. Кнопка копирования сохраняет доступные форматы.":text.value()).c_str():wide(text.error().message).c_str());
 if(row->item.preview&&(options_.workspace_image||provider_)){auto image=options_.workspace_image?options_.workspace_image(row->item.preview):provider_(*row->item.preview);if(image&&image->width&&image->height&&image->width<=512&&image->height<=512&&image->rgba.size()==size_t(image->width)*image->height*4){
  BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=image->width;info.bmiHeader.biHeight=-LONG(image->height);info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;void* pixels=nullptr;
  bitmap_=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&pixels,nullptr,0);if(bitmap_){auto out=static_cast<unsigned char*>(pixels);for(size_t i=0;i<image->rgba.size();i+=4){unsigned a=image->rgba[i+3];out[i]=(image->rgba[i+2]*a+255*(255-a))/255;out[i+1]=(image->rgba[i+1]*a+255*(255-a))/255;out[i+2]=(image->rgba[i]*a+255*(255-a))/255;out[i+3]=255;}ShowWindow(preview_,SW_HIDE);ShowWindow(image_,SW_SHOW);InvalidateRect(image_,nullptr,TRUE);}
 }}
}
void Workspace::set_update_version(const std::string& version){
 if(version.empty()){
  if(GetFocus()==update_)SetFocus(settings_);
  ShowWindow(update_,SW_HIDE);
  SetWindowTextW(update_,L"");
 }else{
  auto caption=L"Обновить до "+wide(version);
  SetWindowTextW(update_,caption.c_str());
  ShowWindow(update_,SW_SHOWNA);
  InvalidateRect(update_,nullptr,FALSE);
 }
 RECT footer{0,footer_,panel_.left,panel_.bottom};
 InvalidateRect(owner_,&footer,FALSE);
}
void Workspace::status(const std::string& s){SetWindowTextW(status_,wide(s).c_str());InvalidateRect(status_,nullptr,FALSE);}
void Workspace::execute(bool erase){
 if(page_==MenuKind::Snippets&&editor_mounted_)return;
 auto row=selection();if(!row||(erase&&page_!=MenuKind::History))return;
 if(erase&&MessageBoxW(owner_,L"Удалить эту запись из истории?",L"Cliptiq",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)!=IDYES)return;
 MenuCommand c{row->item.action,row->item.id,model_.revision};c.invocation.copy_only=true;c.invocation.delete_only=erase;action_(std::move(c));
}
bool Workspace::key(MSG& m){
 if(page_==MenuKind::Snippets&&editor_mounted_)return false;
 if(m.message!=WM_KEYDOWN)return false;
 if((GetKeyState(VK_CONTROL)&0x8000)&&m.wParam=='F'){SetFocus(filter_);return true;}
 if(m.hwnd==list_&&m.wParam==VK_RETURN){execute(false);return true;}
 if(m.hwnd==list_&&m.wParam==VK_DELETE){execute(true);return true;}
 if(m.hwnd==list_&&(GetKeyState(VK_CONTROL)&0x8000)&&m.wParam=='C'){execute(false);return true;}
 return false;
}
bool Workspace::message(UINT msg,WPARAM wp,LPARAM lp,LRESULT& result){
 if(msg==WM_SETTINGCHANGE||msg==WM_THEMECHANGED){high_contrast_=high_contrast();InvalidateRect(owner_,nullptr,TRUE);for(auto child:children_)InvalidateRect(child,nullptr,TRUE);}
 if(msg==WM_COMMAND){int id=LOWORD(wp);if(id==Filter&&(HIWORD(wp)==EN_SETFOCUS||HIWORD(wp)==EN_KILLFOCUS))InvalidateRect(owner_,&search_,FALSE);
  if(id==Filter&&HIWORD(wp)==EN_CHANGE){filter();result=0;return true;}
  if(HIWORD(wp)!=BN_CLICKED)return false;
  if(id==History||id==Snippets){select_page(id==History?MenuKind::History:MenuKind::Snippets);}
  else if(id==Update){
   if(reinterpret_cast<HWND>(lp)==update_ && IsWindowVisible(update_) && !IsIconic(owner_)){
    ShowWindow(owner_,SW_MINIMIZE);
    action_({MenuAction::DownloadUpdates,"",model_.revision});
   }
  }
  else if(id==Copy)execute(false);else if(id==Erase)execute(true);
  else if(id==Settings||id==Clear||id==WorkspaceQuit){auto action=id==Settings?MenuAction::OpenSettings:id==Clear?MenuAction::ClearHistory:MenuAction::Quit;action_({action,"",model_.revision});}
  else return false;result=0;return true;
 }
 if(msg==WM_NOTIFY&&reinterpret_cast<NMHDR*>(lp)->hwndFrom==list_){
  auto h=reinterpret_cast<NMHDR*>(lp);
  if(h->code==LVN_ODFINDITEMW){
   const auto find=reinterpret_cast<NMLVFINDITEMW*>(lp);result=-1;
   if((find->lvfi.flags&LVFI_STRING)&&find->lvfi.psz&&!visible_.empty()){
    const auto length=wcslen(find->lvfi.psz);const size_t start=std::min(size_t(std::max(0,find->iStart)),visible_.size());
    const size_t count=(find->lvfi.flags&LVFI_WRAP)?visible_.size():visible_.size()-start;
    for(size_t offset=0;offset<count;++offset){
     const size_t index=(start+offset)%visible_.size();const auto& title=text_[visible_[index]].title;
     if(title.size()<length||(!(find->lvfi.flags&LVFI_PARTIAL)&&title.size()!=length))continue;
     if(CompareStringOrdinal(title.c_str(),int(length),find->lvfi.psz,int(length),TRUE)==CSTR_EQUAL){result=LRESULT(index);break;}
    }
   }
   return true;
  }
  if(h->code==LVN_GETEMPTYMARKUP){
   auto empty=reinterpret_cast<NMLVEMPTYMARKUP*>(lp);
   empty->dwFlags=EMF_CENTERED;
   wcscpy_s(empty->szMarkup,rows_.empty()?L"Пока нет записей":L"Ничего не найдено");
   result=TRUE;return true;
  }
  if(h->code==LVN_GETDISPINFOW){
   auto info=reinterpret_cast<NMLVDISPINFOW*>(lp);auto index=size_t(info->item.iItem);
   if((info->item.mask&LVIF_TEXT)&&index<visible_.size()){
    const auto& text=text_[visible_[index]];
    info->item.pszText=const_cast<wchar_t*>(info->item.iSubItem==0?text.accessible.c_str():info->item.iSubItem==1?text.metadata.c_str():L"");
   }
   result=0;return true;
  }
  if(h->code==NM_CUSTOMDRAW){
   auto d=reinterpret_cast<NMLVCUSTOMDRAW*>(lp);
   if(high_contrast_){result=CDRF_DODEFAULT;return true;}
   if(d->nmcd.dwDrawStage==CDDS_PREPAINT){result=CDRF_NOTIFYITEMDRAW;return true;}
   if(d->nmcd.dwDrawStage==CDDS_ITEMPREPAINT){
    auto index=size_t(d->nmcd.dwItemSpec);
    if(index>=visible_.size()){result=CDRF_DODEFAULT;return true;}
    const auto& text=text_[visible_[index]];RECT r{};ListView_GetItemRect(list_,int(index),&r,LVIR_BOUNDS);
    const auto state=ListView_GetItemState(list_,int(index),LVIS_SELECTED|LVIS_FOCUSED);bool selected=(state&LVIS_SELECTED)!=0;
    auto dc=d->nmcd.hdc;
    int saved=SaveDC(dc);
    fill(dc,r,paper);
    InflateRect(&r,0,-px(1));
    if(selected)box(dc,r,RGB(231,231,231),RGB(231,231,231),px(6));
    else fill(dc,{r.left+px(40),r.bottom-1,r.right-px(12),r.bottom},line);
    auto kind=rows_[visible_[index]].item.kind;
    auto glyph=kind==CanonicalKind::Image?L"\uEB9F":kind==CanonicalKind::Url?L"\uE71B":
               kind==CanonicalKind::Files?L"\uE8B7":L"\uE8A5";
    draw(dc,icons_,selected?accent:secondary,{r.left+px(12),r.top+px(9),r.left+px(38),r.top+px(30)},glyph);
    draw(dc,font_,ink,{r.left+px(40),r.top+px(8),r.right-px(12),r.top+px(30)},text.title.c_str());
    draw(dc,small_font_,secondary,{r.left+px(40),r.top+px(30),r.right-px(12),r.bottom-px(7)},text.metadata.c_str());
    if((state&LVIS_FOCUSED)&&GetFocus()==list_){RECT focus=r;InflateRect(&focus,-2,-2);DrawFocusRect(d->nmcd.hdc,&focus);}
    RestoreDC(d->nmcd.hdc,saved);result=CDRF_SKIPDEFAULT;return true;
   }
   result=CDRF_DODEFAULT;return true;
  }
  if(h->code==LVN_ITEMCHANGED){auto change=reinterpret_cast<NMLISTVIEW*>(lp);if((change->uChanged&LVIF_STATE)&&((change->uOldState^change->uNewState)&LVIS_SELECTED)&&((change->uNewState&LVIS_SELECTED)||ListView_GetSelectedCount(list_)==0))selected();}
  else if(h->code==NM_DBLCLK)execute(false);result=0;return true;
 }
 if(msg==WM_DRAWITEM){auto d=reinterpret_cast<DRAWITEMSTRUCT*>(lp);
  if(d->CtlID==7197){
   auto dc=d->hDC;int saved=SaveDC(dc);
   auto area=d->rcItem;
   fill(dc,area,high_contrast_?GetSysColor(COLOR_WINDOW):paper);
   SelectObject(dc,small_font_);SetBkMode(dc,TRANSPARENT);
   SetTextColor(dc,high_contrast_?GetSysColor(COLOR_WINDOWTEXT):secondary);
   std::wstring text(GetWindowTextLengthW(status_)+1,0);
   GetWindowTextW(status_,text.data(),int(text.size()));
   auto measure=area;
   DrawTextW(dc,text.c_str(),-1,&measure,DT_WORDBREAK|DT_NOPREFIX|DT_CALCRECT);
   area.top+=std::max(0L,(area.bottom-measure.bottom)/2);
   DrawTextW(dc,text.c_str(),-1,&area,DT_WORDBREAK|DT_NOPREFIX|DT_END_ELLIPSIS);
   RestoreDC(dc,saved);result=TRUE;return true;
  }
  if(d->CtlID==7196){
   FillRect(d->hDC,&d->rcItem,reinterpret_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
   BITMAP b{};if(bitmap_&&GetObjectW(bitmap_,sizeof(b),&b)){
    int cw=d->rcItem.right-d->rcItem.left,ch=d->rcItem.bottom-d->rcItem.top;
    double scale=std::min(double(cw)/b.bmWidth,double(ch)/b.bmHeight);
    int w=std::max(1,int(b.bmWidth*scale)),h=std::max(1,int(b.bmHeight*scale));
    auto source=CreateCompatibleDC(d->hDC);auto old=SelectObject(source,bitmap_);
    int saved=SaveDC(d->hDC);SetStretchBltMode(d->hDC,HALFTONE);SetBrushOrgEx(d->hDC,0,0,nullptr);
    StretchBlt(d->hDC,d->rcItem.left+(cw-w)/2,d->rcItem.top+(ch-h)/2,w,h,source,0,0,b.bmWidth,b.bmHeight,SRCCOPY);
    RestoreDC(d->hDC,saved);SelectObject(source,old);DeleteDC(source);
   }result=TRUE;return true;
  }
  if(d->CtlType!=ODT_BUTTON)return false;
  button(*d);
  result=TRUE;return true;
 }
 if(msg==WM_CTLCOLORSTATIC||msg==WM_CTLCOLOREDIT){
  auto dc=reinterpret_cast<HDC>(wp);
  auto child=reinterpret_cast<HWND>(lp);
  auto bg=high_contrast_?GetSysColor(COLOR_WINDOW):GetDlgCtrlID(child)==7190?shell:paper;
  SetTextColor(dc,high_contrast_?GetSysColor(COLOR_WINDOWTEXT):child==status_||child==summary_?secondary:ink);
  SetBkColor(dc,bg);SetDCBrushColor(dc,bg);
  result=reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));return true;
 }
 if(msg==WM_PAINT){
  PAINTSTRUCT ps{};auto dc=BeginPaint(owner_,&ps);
  paint(dc);EndPaint(owner_,&ps);result=0;return true;
 }
 if(msg==WM_PRINTCLIENT){paint(reinterpret_cast<HDC>(wp));result=0;return true;}
 return false;
}

void Workspace::paint(HDC dc){
 RECT r{};GetClientRect(owner_,&r);
 const auto bg=high_contrast_?GetSysColor(COLOR_WINDOW):paper;
 const auto border=high_contrast_?GetSysColor(COLOR_WINDOWTEXT):RGB(220,220,220);
 const auto muted=high_contrast_?border:secondary;
 fill(dc,r,high_contrast_?bg:shell);
 box(dc,panel_,bg,border,px(8));
 for(int y:{int(panel_.top)+px(56),footer_})
  fill(dc,{panel_.left+1,y,panel_.right-1,y+1},high_contrast_?border:line);
 if(!(GetWindowLongPtrW(update_,GWL_STYLE)&WS_VISIBLE)){
  auto version=L"v"+wide(CLIPTIQ_VERSION);
  draw(dc,small_font_,muted,{px(16),footer_,panel_.left,panel_.bottom},version.c_str());
 }
 if(page_==MenuKind::Snippets&&editor_mounted_)return;
 box(dc,entries_,bg,high_contrast_?border:line,px(8));
 box(dc,detail_,bg,high_contrast_?border:line,px(8));
 box(dc,search_,bg,GetFocus()==filter_&&!high_contrast_?accent:border,px(6));
 auto label=search_;label.left+=px(10);
 draw(dc,icons_,muted,label,L"\uE721");
 label.left=label.right-px(52);
 draw(dc,small_font_,muted,label,L"Ctrl+F");
}

void Workspace::button(const DRAWITEMSTRUCT& d){
 auto dc=d.hDC;
 int saved=SaveDC(dc);
 const bool nav=d.hwndItem==history_||d.hwndItem==snippets_||d.hwndItem==settings_||d.hwndItem==quit_;
 const bool active=(d.hwndItem==history_&&page_==MenuKind::History)||
                   (d.hwndItem==snippets_&&page_==MenuKind::Snippets);
 const bool pressed=d.itemState&ODS_SELECTED, disabled=d.itemState&ODS_DISABLED;
 const bool update=d.hwndItem==update_;
 const auto bg=high_contrast_?GetSysColor(COLOR_WINDOW):(nav||update)?shell:paper;
 const auto fg=high_contrast_?GetSysColor(disabled?COLOR_GRAYTEXT:active||pressed||update?COLOR_HIGHLIGHTTEXT:COLOR_WINDOWTEXT):
               disabled?RGB(142,142,142):update?paper:active||d.hwndItem==copy_?ink:secondary;
 RECT r=d.rcItem;
 fill(dc,r,bg);
 if(high_contrast_){
  if(active||pressed||update)fill(dc,r,GetSysColor(COLOR_HIGHLIGHT));
  else if(!nav)FrameRect(dc,&r,GetSysColorBrush(COLOR_WINDOWTEXT));
 }else if(update){
  auto color=pressed?RGB(52,70,184):accent;
  box(dc,r,color,color,px(6));
 }else if(pressed||active){
  box(dc,r,RGB(231,231,231),RGB(231,231,231),px(6));
 }else if(d.hwndItem==copy_){
  box(dc,r,line,line,px(5));r.bottom-=px(1);
  box(dc,r,disabled?group:paper,RGB(220,220,220),px(5));
 }
 wchar_t label[128]{};GetWindowTextW(d.hwndItem,label,128);
 if(nav){
  auto icon=d.hwndItem==history_?L"\uE81C":d.hwndItem==snippets_?L"\uE8A5":
            d.hwndItem==settings_?L"\uE713":L"\uE7E8";
  r.left+=px(10);
  draw(dc,icons_,!high_contrast_&&active?accent:fg,r,icon);
  r.left+=px(26);
  draw(dc,font_,fg,r,label);
 }else{
  SetBkMode(dc,TRANSPARENT);SetTextColor(dc,fg);
  SelectObject(dc,update||d.hwndItem==copy_?bold_font_:font_);
  DrawTextW(dc,label,-1,&r,DT_SINGLELINE|DT_CENTER|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
 }
 if((d.itemState&ODS_FOCUS)&&!(d.itemState&ODS_NOFOCUSRECT)){
  r=d.rcItem;InflateRect(&r,-3,-3);DrawFocusRect(dc,&r);
 }
 RestoreDC(dc,saved);
}
}
