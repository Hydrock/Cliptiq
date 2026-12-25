#include "cliptiq/settings.hpp"
#include "../LocaleNative.hpp"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
// clang-format off
#include <windows.h>
#include <commctrl.h>
#include "ApplicationIcon.hpp"
#include <algorithm>
// clang-format on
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
std::string text(HWND w) {
  int n = GetWindowTextLengthW(w);
  std::wstring raw(n + 1, 0);
  GetWindowTextW(w, raw.data(), n + 1);
  int count = WideCharToMultiByte(CP_UTF8, 0, raw.data(), n, nullptr, 0,
                                  nullptr, nullptr);
  std::string out(count, 0);
  if (count)
    WideCharToMultiByte(CP_UTF8, 0, raw.data(), n, out.data(), count, nullptr,
                        nullptr);
  return out;
}
constexpr COLORREF shell = RGB(250,250,250), group = RGB(248,248,248),
    line = RGB(229,229,229), ink = RGB(23,23,23), secondary = RGB(85,85,85),
    accent = RGB(72,93,221), paper = RGB(255,255,255);

int scale(HWND w, int n) {
  auto dpi = GetDpiForWindow(w);
  return MulDiv(n, dpi ? dpi : 96, 96);
}

void box(HDC dc, RECT r, COLORREF fill, COLORREF edge, int radius = 0) {
  auto brush = SelectObject(dc, GetStockObject(DC_BRUSH));
  auto pen = SelectObject(dc, GetStockObject(DC_PEN));
  SetDCBrushColor(dc, fill);
  SetDCPenColor(dc, edge);
  RoundRect(dc, r.left, r.top, r.right, r.bottom, radius*2, radius*2);
  SelectObject(dc, pen);
  SelectObject(dc, brush);
}

void draw(HDC dc, HFONT font, COLORREF color, RECT r, const wchar_t *str) {
  auto old = SelectObject(dc, font);
  SetBkMode(dc, TRANSPARENT);
  SetTextColor(dc, color);
  DrawTextW(dc, str, -1, &r, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
  SelectObject(dc, old);
}

// Keep the native button's keyboard, accessibility and BM_GETCHECK semantics.
LRESULT CALLBACK paint_button(HWND w, UINT msg, WPARAM wp, LPARAM lp,
                              UINT_PTR, DWORD_PTR toggle) {
  if (msg != WM_PAINT && msg != WM_PRINTCLIENT) {
    auto result=DefSubclassProc(w,msg,wp,lp);
    if (msg==BM_SETCHECK || msg==BM_SETSTATE || msg==WM_SETFOCUS ||
        msg==WM_KILLFOCUS || msg==WM_ENABLE)
      InvalidateRect(w,nullptr,FALSE);
    return result;
  }
  PAINTSTRUCT ps{};
  auto dc = msg == WM_PAINT ? BeginPaint(w, &ps) : reinterpret_cast<HDC>(wp);
  auto px = [w](int n){ return scale(w,n); };
  RECT r{};
  GetClientRect(w,&r);
  bool enabled = IsWindowEnabled(w);
  bool focus = GetFocus() == w;
  bool down = SendMessageW(w,BM_GETSTATE,0,0) & BST_PUSHED;
  if (toggle) {
    box(dc,r,group,group);
    int x = r.right-px(28), y = (r.bottom-px(16))/2;
    bool on = SendMessageW(w,BM_GETCHECK,0,0) == BST_CHECKED;
    COLORREF fill = !enabled ? line : on ? accent : RGB(218,218,218);
    box(dc,{x,y,x+px(24),y+px(16)},fill,enabled && on ? accent : RGB(185,185,185),px(4));
    x += px(on ? 10 : 2);
    box(dc,{x,y+px(2),x+px(12),y+px(14)},down ? line : paper,paper,px(2));
    if (focus) DrawFocusRect(dc,&r);
  } else {
    box(dc,r,paper,paper);
    box(dc,r,down ? line : paper,focus ? accent : RGB(210,210,210),px(5));
    wchar_t title[256]{};
    GetWindowTextW(w,title,256);
    auto old=SelectObject(dc,reinterpret_cast<HFONT>(SendMessageW(w,WM_GETFONT,0,0)));
    SetBkMode(dc,TRANSPARENT);
    SetTextColor(dc,enabled ? ink : secondary);
    DrawTextW(dc,title,-1,&r,DT_SINGLELINE|DT_CENTER|DT_VCENTER|DT_END_ELLIPSIS);
    SelectObject(dc,old);
  }
  if (msg == WM_PAINT) EndPaint(w,&ps);
  return 0;
}
// Only paint the closed face. Windows still owns the popup and selection.
LRESULT CALLBACK paint_choice(HWND w, UINT msg, WPARAM wp, LPARAM lp,
                              UINT_PTR, DWORD_PTR) {
  if (msg != WM_PAINT && msg != WM_PRINTCLIENT) {
    auto result=DefSubclassProc(w,msg,wp,lp);
    if (msg==WM_SETFOCUS || msg==WM_KILLFOCUS || msg==WM_ENABLE ||
        msg==CB_SETCURSEL || msg==WM_KEYDOWN || msg==WM_COMMAND)
      InvalidateRect(w,nullptr,FALSE);
    return result;
  }
  PAINTSTRUCT ps{};
  auto dc=msg==WM_PAINT ? BeginPaint(w,&ps) : reinterpret_cast<HDC>(wp);
  RECT r{};
  GetClientRect(w,&r);
  box(dc,r,group,group);
  if (GetFocus()==w) box(dc,r,paper,accent,scale(w,4));
  int x=r.right-scale(w,10), y=r.bottom/2, d=scale(w,4);
  POINT points[]={{x-d,y-d/2},{x,y+d/2},{x+d,y-d/2}};
  auto old=SelectObject(dc,GetStockObject(DC_PEN));
  SetDCPenColor(dc,secondary);
  Polyline(dc,points,3);
  SelectObject(dc,old);
  auto value=wide(text(w));
  r.right-=scale(w,24);
  r.left+=scale(w,4);
  auto font=reinterpret_cast<HFONT>(SendMessageW(w,WM_GETFONT,0,0));
  auto previous=SelectObject(dc,font);
  SetBkMode(dc,TRANSPARENT);
  SetTextColor(dc,IsWindowEnabled(w) ? ink : secondary);
  DrawTextW(dc,value.c_str(),-1,&r,DT_SINGLELINE|DT_RIGHT|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
  SelectObject(dc,previous);
  if (msg==WM_PAINT) EndPaint(w,&ps);
  return 0;
}
using Choices = std::vector<std::pair<std::string, std::wstring>>;
Choices choices(const std::string &key) {
  if (active_locale() != "ru") {
    if (key == "sort") return {{"0",L"Copy time"},{"1",L"Last used"}};
    if (key == "unknown_source") return {{"0",L"Reject if exclusions exist"},{"1",L"Allow"},{"2",L"Reject"}};
    if (key.find("modifier") != std::string::npos)
      return {{"0",L"None"},{"1",L"Ctrl"},{"2",L"Shift"},{"4",L"Alt"},{"8",L"Win"}};
    if (key == "cleanup_seconds")
      return {{"300",L"5 minutes"},{"1800",L"30 minutes"},{"3600",L"1 hour"},{"14400",L"4 hours"},
              {"28800",L"8 hours"},{"86400",L"1 day"},{"259200",L"3 days"},{"604800",L"1 week"}};
    if (key == "updates_interval") return {{"86400",L"Daily"},{"604800",L"Weekly"},{"2592000",L"Every 30 days"}};
    if (key == "locale") return {{"auto",L"System default"},{"ru",L"Русский"},{"en",L"English"}};
  }
  if (key == "sort") return {{"0", L"\u041f\u043e \u0432\u0440\u0435\u043c\u0435\u043d\u0438 \u043a\u043e\u043f\u0438\u0440\u043e\u0432\u0430\u043d\u0438\u044f"}, {"1", L"\u041f\u043e \u0438\u0441\u043f\u043e\u043b\u044c\u0437\u043e\u0432\u0430\u043d\u0438\u044e"}};
  if (key == "unknown_source") return {{"0", L"\u041e\u0442\u043a\u043b\u043e\u043d\u044f\u0442\u044c \u043f\u0440\u0438 \u0438\u0441\u043a\u043b\u044e\u0447\u0435\u043d\u0438\u044f\u0445"}, {"1", L"\u0420\u0430\u0437\u0440\u0435\u0448\u0430\u0442\u044c"}, {"2", L"\u041e\u0442\u043a\u043b\u043e\u043d\u044f\u0442\u044c"}};
  if (key.find("modifier") != std::string::npos) return {{"0", L"\u041d\u0435 \u0438\u0441\u043f\u043e\u043b\u044c\u0437\u043e\u0432\u0430\u0442\u044c"}, {"1", L"Ctrl"}, {"2", L"Shift"}, {"4", L"Alt"}, {"8", L"Win"}};
  if (key == "cleanup_seconds") return {{"300", L"5 \u043c\u0438\u043d\u0443\u0442"}, {"1800", L"30 \u043c\u0438\u043d\u0443\u0442"}, {"3600", L"1 \u0447\u0430\u0441"}, {"14400", L"4 \u0447\u0430\u0441\u0430"}, {"28800", L"8 \u0447\u0430\u0441\u043e\u0432"}, {"86400", L"1 \u0434\u0435\u043d\u044c"}, {"259200", L"3 \u0434\u043d\u044f"}, {"604800", L"1 \u043d\u0435\u0434\u0435\u043b\u044f"}};
  if (key == "updates_interval") return {{"86400", L"\u041a\u0430\u0436\u0434\u044b\u0439 \u0434\u0435\u043d\u044c"}, {"604800", L"\u041a\u0430\u0436\u0434\u0443\u044e \u043d\u0435\u0434\u0435\u043b\u044e"}, {"2592000", L"\u041a\u0430\u0436\u0434\u044b\u0435 30 \u0434\u043d\u0435\u0439"}};
  if (key == "locale") return {{"auto", L"\u041a\u0430\u043a \u0432 \u0441\u0438\u0441\u0442\u0435\u043c\u0435"}, {"ru", L"\u0420\u0443\u0441\u0441\u043a\u0438\u0439"}, {"en", L"English"}};
  return {};
}
} // namespace
struct NativeSettings::State : std::enable_shared_from_this<State> {
  DWORD owner = GetCurrentThreadId();
  HWND window = nullptr, navigation = nullptr, message = nullptr;
  Settings settings;
  std::function<void(void*)> advanced;
  std::function<void()> snippet_security;
  HFONT font = nullptr, help_font = nullptr;
  HFONT heading = nullptr, symbols = nullptr;
  RECT panel{};
  int footer = 0;
  std::vector<std::wstring> titles;
  std::wstring icons;
  void paint(HDC dc) {
    auto px = [&](int n){return scale(window,n);};
    RECT r{};
    GetClientRect(window,&r);
    box(dc,r,shell,shell);
    box(dc,panel,paper,RGB(220,220,220),px(8));
    for (int y : {int(panel.top)+px(56),footer})
      box(dc,{panel.left+1,y,panel.right-1,y+1},line,line);
    auto i = SendMessageW(navigation,LB_GETCURSEL,0,0);
    if (i >= 0 && size_t(i) < titles.size())
      draw(dc,heading,ink,{panel.left+px(16),panel.top,panel.right-px(16),panel.top+px(56)},titles[i].c_str());
    draw(dc,heading,ink,{px(16),panel.top,panel.left, panel.top+px(56)},L"Cliptiq");
    auto version = L"v"+wide(CLIPTIQ_APP_VERSION);
    draw(dc,help_font,secondary,{px(16),footer,panel.left,panel.bottom},version.c_str());
  }
  void draw_item(const DRAWITEMSTRUCT &d) {
    if (d.itemID >= titles.size()) return;
    auto px = [&](int n){return scale(window,n);};
    auto r = d.rcItem;
    bool selected = d.itemState & ODS_SELECTED;
    box(d.hDC,r,shell,shell);
    InflateRect(&r,0,-px(1));
    if (selected) box(d.hDC,r,RGB(231,231,231),RGB(231,231,231),px(5));
    if (d.itemState & ODS_FOCUS) DrawFocusRect(d.hDC,&r);
    r.left += px(8);
    wchar_t glyph[]{icons[d.itemID],0};
    draw(d.hDC,symbols,selected ? accent : secondary,r,glyph);
    r.left += px(24);
    draw(d.hDC,font,selected ? ink : secondary,r,titles[d.itemID].c_str());
  }
  std::function<void(bool, int)> preview;
  HWND preview_copy = nullptr, preview_paste = nullptr;
  void test_sound(bool paste) {
    for (const auto &c : controls) if (c.key == "sound_volume") {
      auto draft = edit_settings(settings, {{"sound_volume", text(c.window)}});
      if (!draft) { set_message(wide(draft.error().message)); return; }
      if (preview) preview(paste, std::stoi(draft.value().values.at("sound_volume")));
    }
  }
  std::function<Result<void>(Settings)> apply;
  std::function<Result<void>(const HotkeyMap &)> authorize;
  struct Control {
    std::string key;
    HWND window;
    bool boolean;
    Choices options;
  };
  std::vector<Control> controls;
  struct Page {
    HWND window = nullptr;
    int height = 0, offset = 0;
    State *state = nullptr;
    struct Placement { HWND child; RECT rect; };
    std::vector<Placement> placements;
    struct Row {
      HWND label, control, help, reason;
      int control_height;
      bool combo, toggle, start;
      bool edit() const { return !toggle && !combo && control_height<=30; }
      wchar_t glyph;
      bool numeric;
      int top = 0, bottom = 0;
    };
    void paint(HDC dc) {
      auto px = [&](int n){ return scale(window,n); };
      RECT r{};
      GetClientRect(window,&r);
      FillRect(dc,&r,GetSysColorBrush(COLOR_WINDOW));
      for (size_t i=0; i<rows.size(); ++i) {
        auto &row=rows[i];
        int y=row.top-offset;
        if (row.start) {
          size_t last=i;
          while (last+1<rows.size() && !rows[last+1].start) ++last;
          box(dc,{px(16),y,r.right-px(16),rows[last].bottom-offset},group,group,px(8));
        } else {
          box(dc,{px(16),y,r.right-px(16),y+1},line,line);
        }
        if (row.edit()) {
          RECT field{};
          GetWindowRect(row.control,&field);
          MapWindowPoints(nullptr,window,reinterpret_cast<POINT*>(&field),2);
          InflateRect(&field,px(8),px(5));
          box(dc,field,paper,GetFocus()==row.control ? accent : line,px(5));
        }
        wchar_t glyph[]{row.glyph,0};
        RECT label{};
        GetWindowRect(row.label,&label);
        MapWindowPoints(nullptr,window,reinterpret_cast<POINT*>(&label),2);
        draw(dc,state->symbols,RGB(115,115,115),
             {px(32),label.top,px(56),label.top+px(18)},glyph);
      }
    }
    std::vector<Row> rows;
    int rows_bottom = 0;
    void arrange() {
      RECT area{}; GetClientRect(window, &area);
      auto dpi=GetDpiForWindow(window);if(!dpi)dpi=96;
      auto px=[&](int n){return MulDiv(n,dpi,96);};
      auto dc=GetDC(window);
      auto measure=[&](HWND child,int width){
        std::wstring value(GetWindowTextLengthW(child)+1,L'\0');
        int length=GetWindowTextW(child,value.data(),int(value.size()));
        auto previous=SelectObject(dc,reinterpret_cast<HFONT>(SendMessageW(child,WM_GETFONT,0,0)));
        RECT text{0,0,std::max(1,width),0};
        DrawTextW(dc,value.c_str(),length,&text,DT_CALCRECT|DT_WORDBREAK|DT_NOPREFIX);
        SelectObject(dc,previous);return int(text.bottom);
      };
      int left=px(60),right=int(area.right)-px(32);
      int y=px(12);
      for(auto &row:rows){
        if (row.start && y>px(12)) y+=px(24);
        row.top=y;
        int width=row.toggle ? px(32) : std::min(px(row.combo ? 218 : 190),(right-left)*2/5);
        if (row.edit() && row.numeric) width=px(88);
        if (row.control_height>30) width=(right-left)/2;
        int label_width=std::max(1,right-width-px(16)-left);
        int title=std::max(px(18),measure(row.label,label_width));
        int help=row.help ? measure(row.help,label_width) : 0;
        int reason=row.reason ? measure(row.reason,label_width) : 0;
        int block=title+(help ? help+px(2) : 0)+(reason ? reason+px(3) : 0);
        int h=std::max({px(help || reason ? 60 : 44),block+px(20),px(row.control_height+12)});
        int top=y-offset+(h-block)/2;
        MoveWindow(row.label,left,top,label_width,title,TRUE);
        top+=title;
        if (row.help) {
          MoveWindow(row.help,left,top+px(2),label_width,help,TRUE);
          top+=help+px(2);
        }
        if (row.reason) MoveWindow(row.reason,left,top+px(3),label_width,reason,TRUE);
        int field_height=px(row.control_height);
        if (row.edit()) {
          width-=px(16);
          field_height=px(18);
        }
        if(row.combo){
          RECT field{};
          GetWindowRect(row.control,&field);
          field_height=field.bottom-field.top;
        }
        MoveWindow(row.control,right-width-(row.edit() ? px(8) : 0),y-offset+(h-field_height)/2,width,
                   row.combo ? px(300) : field_height,TRUE);
        y+=h;
        row.bottom=y;
      }
      for(auto &v:placements){
        int x=MulDiv(v.rect.left,area.right,868),r=MulDiv(v.rect.right,area.right,868);
        MoveWindow(v.child,x,y+px(v.rect.top-rows_bottom)-offset,r-x,px(v.rect.bottom-v.rect.top),TRUE);
      }
      ReleaseDC(window,dc);
      int extra=12;for(auto &v:placements)extra=std::max(extra,int(v.rect.bottom)-rows_bottom+12);
      height=y+px(extra);
      RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN);
    }
    void scroll(int position) {
      RECT area{};
      GetClientRect(window, &area);
      int next =
          std::clamp(position, 0, std::max(0, height - int(area.bottom)));
      if (next != offset) {
        int delta=offset-next;
        offset=next;
        for (auto child=GetWindow(window,GW_CHILD); child; child=GetWindow(child,GW_HWNDNEXT)) {
          RECT r{};
          GetWindowRect(child,&r);
          MapWindowPoints(nullptr,window,reinterpret_cast<POINT*>(&r),2);
          SetWindowPos(child,nullptr,r.left,r.top+delta,0,0,
                       SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOREDRAW);
        }
        RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
      }
      SCROLLINFO info{sizeof(info), SIF_RANGE | SIF_PAGE | SIF_POS};
      info.nMin = 0;
      info.nMax = std::max(0, height - 1);
      info.nPage = unsigned(area.bottom);
      info.nPos = offset;
      SetScrollInfo(window, SB_VERT, &info, TRUE);
    }
    static LRESULT CALLBACK proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
      auto p = reinterpret_cast<Page *>(GetWindowLongPtrW(w, GWLP_USERDATA));
      if (msg == WM_NCCREATE) {
        p = static_cast<Page *>(
            reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
        p->window = w;
        SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(p));
      }
      if (p) {
        if (msg == WM_PAINT) {
          PAINTSTRUCT ps{};
          p->paint(BeginPaint(w,&ps));
          EndPaint(w,&ps);
          return 0;
        }
        if (msg == WM_CTLCOLORSTATIC || msg == WM_CTLCOLOREDIT) {
          auto dc = reinterpret_cast<HDC>(wp);
          auto child = reinterpret_cast<HWND>(lp);
          auto bg = GetPropW(child,L"Cliptiq.Row") ? group : paper;
          SetBkColor(dc,bg);
          SetDCBrushColor(dc,bg);
          SetTextColor(dc,GetPropW(child,L"Cliptiq.Help") || !IsWindowEnabled(child) ? secondary : ink);
          return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
        }
        if (msg == WM_COMMAND && HIWORD(wp)==BN_CLICKED && LOWORD(wp) == 302) { if(p->state->advanced) p->state->advanced(w); return 0; }
        if (msg == WM_COMMAND && HIWORD(wp)==BN_CLICKED && LOWORD(wp) == 101 && p->state->snippet_security) {
          p->state->snippet_security();
          return 0;
        }
        if (msg == WM_COMMAND && HIWORD(wp)==BN_CLICKED && (LOWORD(wp) == 300 || LOWORD(wp) == 301)) { p->state->test_sound(LOWORD(wp) == 301); return 0; }
        if (msg == WM_SIZE) {
          if(auto child=GetDlgItem(w,303)){RECT r{};GetClientRect(w,&r);MoveWindow(child,0,0,r.right,r.bottom,TRUE);ShowScrollBar(w,SB_VERT,FALSE);return 0;}
          p->arrange();
          p->scroll(p->offset);
          return 0;
        }
        if (msg == WM_VSCROLL) {
          SCROLLINFO info{sizeof(info), SIF_ALL};
          GetScrollInfo(w, SB_VERT, &info);
          int position = p->offset;
          switch (LOWORD(wp)) {
          case SB_TOP:
            position = 0;
            break;
          case SB_BOTTOM:
            position = p->height;
            break;
          case SB_LINEUP:
            position -= 30;
            break;
          case SB_LINEDOWN:
            position += 30;
            break;
          case SB_PAGEUP:
            position -= int(info.nPage);
            break;
          case SB_PAGEDOWN:
            position += int(info.nPage);
            break;
          case SB_THUMBTRACK:
            position = info.nTrackPos;
            break;
          }
          p->scroll(position);
          return 0;
        }
        if (msg == WM_MOUSEWHEEL) {
          p->scroll(p->offset - GET_WHEEL_DELTA_WPARAM(wp) * 90 / WHEEL_DELTA);
          return 0;
        }
        if (msg == WM_COMMAND && (HIWORD(wp)==EN_KILLFOCUS || HIWORD(wp)==EN_SETFOCUS))
          InvalidateRect(w,nullptr,FALSE);
        if (msg == WM_COMMAND && (HIWORD(wp)==CBN_SELCHANGE || HIWORD(wp)==CBN_CLOSEUP) && lp)
          InvalidateRect(reinterpret_cast<HWND>(lp),nullptr,FALSE);
        if (msg == WM_COMMAND && lp && (HIWORD(wp)==EN_SETFOCUS ||
            HIWORD(wp)==CBN_SETFOCUS || HIWORD(wp)==BN_SETFOCUS)) {
          RECT child{}, area{};
          GetWindowRect(reinterpret_cast<HWND>(lp), &child);
          MapWindowPoints(nullptr, w, reinterpret_cast<POINT *>(&child), 2);
          GetClientRect(w, &area);
          if (child.top < 0)
            p->scroll(p->offset + child.top);
          else if (child.bottom > area.bottom)
            p->scroll(p->offset + child.bottom - area.bottom);
        }
      }
      return DefWindowProcW(w, msg, wp, lp);
    }
  } pages[11];
  HWND apply_button = nullptr;
  void set_message(const std::wstring& value) {
    SetWindowTextW(message,value.c_str());
    layout();
  }
  void layout() {
    RECT area{};
    GetClientRect(window, &area);
    int width = std::max(320, int(area.right)),
        height = std::max(200, int(area.bottom));
    auto dpi=GetDpiForWindow(window);if(!dpi)dpi=96;
    auto px=[&](int n){return MulDiv(n,dpi,96);};
    if (!navigation) return;
    panel={px(200),px(8),width-px(10),height-px(10)};
    const int margin=px(16),gap=px(16);
    auto dc=GetDC(window);auto previous=SelectObject(dc,font?font:GetStockObject(DEFAULT_GUI_FONT));
    RECT button_text{0,0,0,0};
    auto caption=std::wstring(lw(L"Apply"));
    DrawTextW(dc,caption.c_str(),int(caption.size()),&button_text,DT_CALCRECT|DT_SINGLELINE|DT_NOPREFIX);
    int button_width=std::max(px(120),int(button_text.right)+px(32));
    int button_height=std::max(px(30),int(button_text.bottom)+px(10));
    RECT message_text{0,0,std::max(1,int(panel.right-panel.left)-2*margin-gap-button_width),0};
    if(message){
      std::wstring value(GetWindowTextLengthW(message)+1,L'\0');
      int length=GetWindowTextW(message,value.data(),int(value.size()));
      DrawTextW(dc,value.c_str(),length,&message_text,DT_CALCRECT|DT_WORDBREAK|DT_NOPREFIX);
    }
    SelectObject(dc,previous);ReleaseDC(window,dc);
    int footer_height=std::max(button_height,int(message_text.bottom))+2*margin;
    footer=panel.bottom-footer_height;
    int top=panel.top+px(57);
    MoveWindow(navigation,px(8),top,px(184),std::max(px(34),footer-top),TRUE);
    for (auto &p : pages)
      if (p.window)
        MoveWindow(p.window,panel.left+1,top,panel.right-panel.left-2,
                   std::max(1,footer-top),TRUE);
    if (message)
      MoveWindow(message,panel.left+margin,footer+(footer_height-message_text.bottom)/2,
                 message_text.right,std::max(1,int(message_text.bottom)),TRUE);
    if (apply_button)
      MoveWindow(apply_button,panel.right-margin-button_width,footer+(footer_height-button_height)/2,
                 button_width,button_height,TRUE);
    // Repaint embedded pages after the entire resize, not midway through child moves.
    RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN);
  }
  ~State() {
    if (window)
      DestroyWindow(window);
    if (font) DeleteObject(font);
    if (help_font) DeleteObject(help_font);
    if (heading) DeleteObject(heading);
    if (symbols) DeleteObject(symbols);
  }
  static LRESULT CALLBACK recorder(HWND w, UINT msg, WPARAM key, LPARAM lp,
                                   UINT_PTR, DWORD_PTR) {
    if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) {
      unsigned mods =
          ((GetKeyState(VK_CONTROL) & 0x8000) ? 1u : 0u) |
          ((GetKeyState(VK_SHIFT) & 0x8000) ? 2u : 0u) |
          ((GetKeyState(VK_MENU) & 0x8000) ? 4u : 0u) |
          (((GetKeyState(VK_LWIN) | GetKeyState(VK_RWIN)) & 0x8000) ? 8u : 0u);
      if (!mods && key == VK_BACK) {
        SetWindowTextW(w, L"");
        return 0;
      }
      if (mods) {
        std::string name;
        if ((key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9'))
          name = char(key);
        else if (key >= VK_F1 && key <= VK_F11)
          name = "F" + std::to_string(key - VK_F1 + 1);
        if (!name.empty()) {
          auto value = format_chord({mods, name});
          if (parse_chord(value)) {
            SetWindowTextW(w, wide(value).c_str());
            return 0;
          }
        }
      }
    }
    if (msg == WM_SYSCHAR ||
        (msg == WM_CHAR && (GetKeyState(VK_CONTROL) & 0x8000)))
      return 0;
    return DefSubclassProc(w, msg, key, lp);
  }
  void save() {
    auto keep = shared_from_this();
    std::map<std::string, std::string> values;
    for (auto &c : controls)
      values[c.key] =
          c.boolean
              ? (SendMessageW(c.window, BM_GETCHECK, 0, 0) == BST_CHECKED ? "1"
                                                                          : "0")
              : (!c.options.empty() ? c.options.at(std::size_t(SendMessageW(c.window, CB_GETCURSEL, 0, 0))).first : text(c.window));
    auto draft = edit_settings(settings, values);
    if (!draft) {
      set_message(wide(draft.error().message));
      return;
    }
    auto result = apply(draft.value());
    if (!result) {
      set_message(wide(result.error().message));
      return;
    }
    settings = std::move(draft.value());
    ++settings.revision;
    set_message(lw(L"Saved. Unsupported functions remain disabled."));
  }
  void page() {
    int selected = int(SendMessageW(navigation,LB_GETCURSEL,0,0));
    InvalidateRect(window,nullptr,FALSE);
    for (int p = 0; p < int(std::size(pages)); ++p)
      if (pages[p].window) ShowWindow(pages[p].window, p == selected ? SW_SHOW : SW_HIDE);
  }
  static LRESULT CALLBACK proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    auto s = reinterpret_cast<State *>(GetWindowLongPtrW(w, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
      s = static_cast<State *>(
          reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
      SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s));
    }
    if (s) {
      if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        s->paint(BeginPaint(w,&ps));
        EndPaint(w,&ps);
        return 0;
      }
      if (msg == WM_CTLCOLORLISTBOX && reinterpret_cast<HWND>(lp)==s->navigation) {
        auto dc=reinterpret_cast<HDC>(wp);
        SetDCBrushColor(dc,shell);
        SetBkColor(dc,shell);
        return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
      }
      if (msg == WM_CTLCOLORSTATIC) {
        auto dc=reinterpret_cast<HDC>(wp);
        SetBkColor(dc,paper);
        SetTextColor(dc,secondary);
        return reinterpret_cast<LRESULT>(GetStockObject(WHITE_BRUSH));
      }
      if (msg == WM_DRAWITEM && wp == 200) {
        s->draw_item(*reinterpret_cast<DRAWITEMSTRUCT*>(lp));
        return TRUE;
      }
      if (msg == WM_GETMINMAXINFO) {
        auto limits = reinterpret_cast<MINMAXINFO *>(lp);
        limits->ptMinTrackSize = {scale(w,800), scale(w,540)}; return 0;
      }
      if (msg == WM_SIZE && wp != SIZE_MINIMIZED) {
        s->layout();
        return 0;
      }
      if (msg == WM_COMMAND && LOWORD(wp) == 100) {
        s->save();
        return 0;
      }
      if (msg == WM_COMMAND && LOWORD(wp)==200 && HIWORD(wp)==LBN_SELCHANGE) {
        s->page();
        return 0;
      }
      if (msg == WM_CLOSE) {
        // show() already reloads the committed snapshot on each opening.
        // Keeping a hidden tree of controls serves no draft-preservation role.
        DestroyWindow(w);
        s->window = s->navigation = s->message = s->apply_button = nullptr;
        s->controls.clear();
        s->preview_copy = s->preview_paste = nullptr;
        for (auto &page : s->pages)
          page = {};
        return 0;
      }
    }
    return DefWindowProcW(w, msg, wp, lp);
  }
};
NativeSettings::NativeSettings() : state_(std::make_shared<State>()) {}
NativeSettings::~NativeSettings() = default;
Result<void>
NativeSettings::show(Settings settings, const Capabilities &caps,
                     std::function<Result<void>(Settings)> callback,
                     std::function<Result<void>(const HotkeyMap &)> authorize) {
  auto s = state_;
  if (GetCurrentThreadId() != s->owner)
    return Error{ErrorCode::InvalidArgument, "Settings require owner thread"};
  auto valid = validate_settings(settings);
  if (!valid)
    return valid;
  if (s->window) {
    DestroyWindow(s->window);
    s->window = nullptr;
  }
  s->controls.clear();
  s->navigation=s->message=s->apply_button=nullptr;
  s->titles.clear();
  s->icons.clear();
  for (auto &v : s->pages)
    v = {};
  s->settings = std::move(settings);
  s->apply = std::move(callback);
  s->authorize = std::move(authorize);
  INITCOMMONCONTROLSEX init{sizeof(init), ICC_TAB_CLASSES};
  InitCommonControlsEx(&init);
  WNDCLASSW wc{};
  wc.lpfnWndProc = State::proc;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = L"Cliptiq.Settings.v1";
  wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
  wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
  RegisterClassW(&wc);
  WNDCLASSW page_class = wc;
  page_class.lpfnWndProc = State::Page::proc;
  page_class.lpszClassName = L"Cliptiq.Settings.Page.v1";
  RegisterClassW(&page_class);
  RECT work{};
  SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
  auto initial=[&](int size,int available) {
    int scaled=MulDiv(size,GetDpiForSystem(),96);
    return available>0 ? std::min(scaled,available) : scaled;
  };
  s->window =
      CreateWindowExW(0, wc.lpszClassName, lw(L"Cliptiq Settings"),
                      WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT,
                      initial(984,work.right-work.left),initial(792,work.bottom-work.top), nullptr, nullptr, wc.hInstance, s.get());
  if (!s->window)
    return Error{ErrorCode::Io, "Cannot create settings window"};
  windows::set_application_icons(s->window);
  s->navigation = CreateWindowExW(
      0,L"LISTBOX",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|WS_VSCROLL|LBS_NOTIFY|
      LBS_OWNERDRAWFIXED|LBS_HASSTRINGS|LBS_NOINTEGRALHEIGHT,0,0,1,1,
      s->window,reinterpret_cast<HMENU>(200),wc.hInstance,nullptr);
  if (!s->navigation) return Error{ErrorCode::Io,"Cannot create settings navigation"};
  const bool ru = active_locale()=="ru";
  const wchar_t *names[] = {
    ru ? L"Общие" : L"General", ru ? L"Меню" : L"Menu", ru ? L"Форматы" : L"Formats",
    ru ? L"Исключения" : L"Exclusions", ru ? L"Клавиши" : L"Shortcuts",
    ru ? L"Обновления" : L"Updates", ru ? L"Ещё" : L"More",
    ru ? L"О программе" : L"About", ru ? L"Звуки" : L"Sounds", lw(L"Network")};
  constexpr wchar_t glyphs[]=L"\uE713\uE700\uE8A5\uE711\uE765\uE895\uE712\uE946\uE767\uE968";
  const int security_page = s->advanced ? 10 : 9;
  const int page_count = security_page + int(bool(s->snippet_security));
  int rows[11]{};
  for (int p = 0; p < page_count; ++p) {
    s->titles.emplace_back(p == security_page ? lw(L"Security") : names[p]);
    s->icons.push_back(p == security_page ? L'\uE72E' : glyphs[p]);
    SendMessageW(s->navigation,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(s->titles.back().c_str()));
    s->pages[p].state = s.get();
    s->pages[p].window =
        CreateWindowExW(WS_EX_CONTROLPARENT, page_class.lpszClassName, L"",
                        WS_CHILD | WS_VSCROLL | WS_CLIPCHILDREN, 16, 38, 868,
                        650, s->window, nullptr, wc.hInstance, &s->pages[p]);
    if (!s->pages[p].window)
      return Error{ErrorCode::Io, "Cannot create settings page"};
  }
  unsigned id = 1000;
  auto make_font=[&](HFONT &face,int size,int weight,const wchar_t *family){
    if(face) DeleteObject(face);
    face=CreateFontW(-scale(s->window,size),0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
                     OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,family);
  };
  make_font(s->font,13,FW_NORMAL,L"Segoe UI");
  make_font(s->help_font,12,FW_NORMAL,L"Segoe UI");
  make_font(s->heading,18,FW_SEMIBOLD,L"Segoe UI");
  make_font(s->symbols,15,FW_NORMAL,L"Segoe MDL2 Assets");
  auto font = s->font;
  SendMessageW(s->navigation,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);
  SendMessageW(s->navigation,LB_SETITEMHEIGHT,0,scale(s->window,34));
  SendMessageW(s->navigation,LB_SETCURSEL,0,0);
  for (auto &f : settings_fields(s->settings, caps)) {
    unsigned p = unsigned(f.group);
    int y = 6 + rows[p];
    auto options = choices(f.key);
    if (!options.empty() && std::none_of(options.begin(), options.end(), [&](const auto &o) { return o.first == f.value; })) options.push_back({f.value, wide(f.value)});
    bool boolean = f.boolean && options.empty();
    auto caption = wide(f.label);
    if (ru && f.key == "sort") caption = L"\u041f\u043e\u0440\u044f\u0434\u043e\u043a \u0438\u0441\u0442\u043e\u0440\u0438\u0438";
    if (ru && f.key == "unknown_source") caption = L"\u041d\u0435\u0438\u0437\u0432\u0435\u0441\u0442\u043d\u043e\u0435 \u043f\u0440\u0438\u043b\u043e\u0436\u0435\u043d\u0438\u0435";
    if (ru && f.key == "locale") caption = L"\u042f\u0437\u044b\u043a \u0438\u043d\u0442\u0435\u0440\u0444\u0435\u0439\u0441\u0430";
    if (ru && f.key == "plain_modifier") caption = L"\u0412\u0441\u0442\u0430\u0432\u0438\u0442\u044c \u0431\u0435\u0437 \u0444\u043e\u0440\u043c\u0430\u0442\u0430";
    if (ru && f.key == "sound_copy") caption = L"\u0417\u0432\u0443\u043a \u043f\u0440\u0438 \u043a\u043e\u043f\u0438\u0440\u043e\u0432\u0430\u043d\u0438\u0438";
    if (ru && f.key == "sound_paste") caption = L"\u0417\u0432\u0443\u043a \u043f\u0440\u0438 \u0432\u0441\u0442\u0430\u0432\u043a\u0435";
    if (ru && f.key == "sound_volume") caption = L"\u0413\u0440\u043e\u043c\u043a\u043e\u0441\u0442\u044c, % (0-100)";
    // Actual text wrapping and field placement are measured in Page::arrange.
    constexpr int label_height = 30;
    auto label = CreateWindowExW(0, L"STATIC", caption.c_str(), WS_CHILD,
                                 24, y, 440, label_height, s->pages[p].window,
                                 nullptr, wc.hInstance, nullptr);
    bool multi = f.key == "excluded";
    auto control = CreateWindowExW(
        multi ? WS_EX_CLIENTEDGE : 0, boolean ? L"BUTTON" : (!options.empty() ? L"COMBOBOX" : L"EDIT"),
        boolean ? L"" : wide(f.value).c_str(),
        WS_CHILD | WS_TABSTOP | (boolean ? BS_AUTOCHECKBOX | BS_NOTIFY : (!options.empty() ? CBS_DROPDOWNLIST | WS_VSCROLL : ES_AUTOHSCROLL)) |
            (multi ? (ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL) : 0),
        470, y, 390, multi ? 90 : (!options.empty() ? 300 : 30), s->pages[p].window,
        reinterpret_cast<HMENU>(std::uintptr_t(id++)), wc.hInstance, nullptr);
    SendMessageW(label, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    if (!options.empty()) {
      for (std::size_t i = 0; i < options.size(); ++i) {
        SendMessageW(control, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(options[i].second.c_str()));
        if (options[i].first == f.value) SendMessageW(control, CB_SETCURSEL, i, 0);
      }
    } else if (boolean)
      SendMessageW(control, BM_SETCHECK,
                   f.value == "1" ? BST_CHECKED : BST_UNCHECKED, 0);
    else
      SendMessageW(control, EM_SETLIMITTEXT, 65536, 0);
    ShowWindow(label, SW_SHOW);
    ShowWindow(control, SW_SHOW);
    EnableWindow(control, f.enabled);
    if (f.shortcut)
      SetWindowSubclass(control, State::recorder, 1, 0);
    s->controls.push_back({f.key, control, boolean, options});
    rows[p] += std::max(label_height, multi ? 90 : 30) + 14;
    auto help=CreateWindowExW(0,L"STATIC",wide(f.description).c_str(),WS_CHILD|WS_VISIBLE|SS_NOPREFIX,
      24,6+rows[p],820,40,s->pages[p].window,nullptr,wc.hInstance,nullptr);
    SetPropW(help,L"Cliptiq.Help",reinterpret_cast<HANDLE>(1));
    SendMessageW(help,WM_SETFONT,reinterpret_cast<WPARAM>(s->help_font),TRUE);
    HWND reason_control=nullptr;
    rows[p]+=48;
    if (!f.reason.empty()) {
      auto reason = CreateWindowExW(
          0, L"STATIC", wide(f.reason).c_str(), WS_CHILD, 24, 6 + rows[p], 820,
          40, s->pages[p].window, nullptr, wc.hInstance, nullptr);
      SendMessageW(reason, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);

      reason_control=reason;
      ShowWindow(reason, SW_SHOW);
      rows[p] += 42;
    }
    for(auto child:{label,help,reason_control})
      if(child) SetPropW(child,L"Cliptiq.Row",reinterpret_cast<HANDLE>(1));
    if(!options.empty()) SetWindowSubclass(control,paint_choice,2,0);
    if(boolean) SetWindowSubclass(control,paint_button,2,1);
    bool start=s->pages[p].rows.empty() || f.key=="confirm_clear" || f.key=="login" ||
      f.key=="numbered" || f.key=="tooltips" || f.key=="image_previews" ||
      f.key=="excluded" || f.key=="screenshots" || f.key=="diagnostics";
    wchar_t glyph=f.shortcut ? L'\uE765' : f.key=="locale" ? L'\uE774' :
      f.key=="history_count" ? L'\uE81C' : f.key=="sort" ? L'\uE8CB' :
      f.key=="cleanup_seconds" ? L'\uE823' : f.key=="login" ? L'\uE7E8' :
      f.key=="auto_paste" ? L'\uE77F' : f.key=="duplicates" ? L'\uE8C8' :
      f.key=="replace_duplicates" ? L'\uE8AB' : f.key=="periodic" ? L'\uE895' :
      f.key=="clear_quit" ? L'\uE74D' : f.key=="confirm_clear" ? L'\uE7BA' : glyphs[p];
    s->pages[p].rows.push_back({label,control,help,reason_control,multi?90:26,
                                !options.empty(),boolean,start,glyph,!f.shortcut && f.key!="screenshot_directory" && f.key!="support"});
  }
  for (int p = 0; p < page_count; ++p) {
    s->pages[p].height = rows[p] + 12;
    s->pages[p].rows_bottom=rows[p];
  }
  if(s->advanced) s->advanced(s->pages[9].window);
  auto version=std::wstring(L"Cliptiq ")+wide(CLIPTIQ_APP_VERSION);
  auto about=CreateWindowExW(0,L"STATIC",version.c_str(),WS_CHILD|WS_VISIBLE,
    24,rows[7]+12,800,30,s->pages[7].window,nullptr,wc.hInstance,nullptr);
  SendMessageW(about,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);
  s->pages[7].height=rows[7]+54;
  auto make_preview = [&](const wchar_t *title, int id, int x) {
    auto button = CreateWindowExW(0, L"BUTTON", title, WS_CHILD | WS_VISIBLE | WS_TABSTOP,
      x, rows[8] + 20, 280, 36, s->pages[8].window, reinterpret_cast<HMENU>(std::uintptr_t(id)), wc.hInstance, nullptr);
    SendMessageW(button, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    EnableWindow(button, bool(s->preview)); return button;
  };
  s->preview_copy = make_preview(ru ? L"Звук копирования" : L"Preview copy sound", 300, 24);
  s->preview_paste = make_preview(ru ? L"Звук вставки" : L"Preview paste sound", 301, 320);
  s->pages[8].height = rows[8] + 90;
  s->message =
      CreateWindowExW(0, L"STATIC",
                      ru ? L"Нажмите сочетание в поле клавиш. Backspace снимает назначение. При конфликте сохранятся прежние настройки."
                         : L"Shortcut fields record chords. Backspace clears optional bindings. Conflicts retain old settings.",
                      WS_CHILD | WS_VISIBLE, 16, 706, 730, 40, s->window,
                      nullptr, wc.hInstance, nullptr);
  auto apply = s->apply_button = CreateWindowExW(
      0, L"BUTTON", lw(L"Apply"),
      WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, 780, 710, 100, 30,
      s->window, reinterpret_cast<HMENU>(100), wc.hInstance, nullptr);
  SetWindowSubclass(apply,paint_button,2,0);
  SendMessageW(apply, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
  if (s->snippet_security) {
    auto security = CreateWindowExW(
      0, L"BUTTON", lw(L"Snippet encryption"), WS_CHILD | WS_VISIBLE | WS_TABSTOP,
      24, 6, 260, 36, s->pages[security_page].window, reinterpret_cast<HMENU>(101), wc.hInstance, nullptr);
    SendMessageW(security, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
  }
  SendMessageW(s->message, WM_SETFONT, reinterpret_cast<WPARAM>(s->help_font), TRUE);
  for (auto &p : s->pages) {
    if (!p.window) continue;
    for (auto child = GetWindow(p.window, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
      if(GetDlgCtrlID(child)==303)continue;
      bool field=false;for(auto &row:p.rows)if(child==row.label||child==row.control||child==row.help||child==row.reason)field=true;
      if(field)continue;
      RECT r{}; GetWindowRect(child, &r); MapWindowPoints(nullptr, p.window, reinterpret_cast<POINT *>(&r), 2);
      wchar_t kind[32]{}; GetClassNameW(child, kind, 32);
      if (std::wstring(kind) == L"ComboBox") r.bottom = r.top + 300;
      if (lstrcmpiW(kind,L"Button")==0) SetWindowSubclass(child,paint_button,2,0);
      p.placements.push_back({child, r});
    }
    auto dc = GetDC(p.window); p.height = MulDiv(p.height, GetDeviceCaps(dc, LOGPIXELSY), 96); ReleaseDC(p.window, dc);
  }
  s->layout();
  s->page();
  ShowWindow(s->window, SW_SHOW);
  return {};
}
Result<void> NativeSettings::process_events() {
  auto s = state_;
  if (GetCurrentThreadId() != s->owner)
    return Error{ErrorCode::InvalidArgument, "Settings require owner thread"};
  MSG msg{};
  for (int n = 0;
       n < 64 && s->window && PeekMessageW(&msg, s->window, 0, 0, PM_REMOVE);
       ++n) {
    if (!IsDialogMessageW(s->window, &msg)) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
  }
  return {};
}
std::uintptr_t NativeSettings::native_handle() const {
  return reinterpret_cast<std::uintptr_t>(state_->window);
}
bool NativeSettings::confirm_clear() const {
  return MessageBoxW(state_->window,
                     L"Clear Cliptiq history? Snippets and current system "
                     L"clipboard remain.",
                     L"Cliptiq", MB_OKCANCEL | MB_ICONQUESTION) == IDOK;
}
void NativeSettings::advanced(std::function<void(void*)> cb) { state_->advanced=std::move(cb); }
void NativeSettings::snippet_security(std::function<void()> cb) { state_->snippet_security=std::move(cb); }
void NativeSettings::sound_preview(std::function<void(bool, int)> callback) {
  state_->preview = std::move(callback);
  if (state_->preview_copy) EnableWindow(state_->preview_copy, bool(state_->preview));
  if (state_->preview_paste) EnableWindow(state_->preview_paste, bool(state_->preview));
}
void NativeSettings::status(const std::string &value) {
  if (state_->message)
    state_->set_message(wide(value));
}
bool NativeSettings::record_chord(const KeyChord &chord) {
  auto focus = GetFocus();
  for (auto &c : state_->controls)
    if (c.window == focus && c.key.rfind("hotkey:", 0) == 0) {
      SetWindowTextW(focus, wide(format_chord(chord)).c_str());
      return true;
    }
  return false;
}
} // namespace cliptiq
