#pragma once
#include <windows.h>
#include <commctrl.h>

namespace cliptiq::windows::style {
constexpr COLORREF shell = RGB(250,250,250), group = RGB(248,248,248),
    line = RGB(229,229,229), ink = RGB(23,23,23), secondary = RGB(63,63,63),
    icon_ink = RGB(36,36,36), disabled_ink = RGB(108,108,108),
    accent = RGB(48,70,187), paper = RGB(255,255,255);

inline int scale(HWND w, int n) {
  auto dpi = GetDpiForWindow(w);
  return MulDiv(n, dpi ? dpi : 96, 96);
}

inline void box(HDC dc, RECT r, COLORREF fill, COLORREF edge, int radius = 0) {
  auto brush = SelectObject(dc, GetStockObject(DC_BRUSH));
  auto pen = SelectObject(dc, GetStockObject(DC_PEN));
  SetDCBrushColor(dc, fill);
  SetDCPenColor(dc, edge);
  RoundRect(dc, r.left, r.top, r.right, r.bottom, radius*2, radius*2);
  SelectObject(dc, pen);
  SelectObject(dc, brush);
}

inline void draw(HDC dc, HFONT font, COLORREF color, RECT r, const wchar_t *str) {
  auto old = SelectObject(dc, font);
  SetBkMode(dc, TRANSPARENT);
  SetTextColor(dc, color);
  DrawTextW(dc, str, -1, &r, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
  SelectObject(dc, old);
}

// Keep the native button's keyboard, accessibility and BM_GETCHECK semantics.
inline LRESULT CALLBACK paint_button(HWND w, UINT msg, WPARAM wp, LPARAM lp,
                              UINT_PTR, DWORD_PTR toggle) {
  if (msg != WM_PAINT && msg != WM_PRINTCLIENT) {
    auto result=DefSubclassProc(w,msg,wp,lp);
    if (msg==BM_SETCHECK || msg==BM_SETSTATE || msg==WM_SETFOCUS ||
        msg==WM_KILLFOCUS || msg==WM_ENABLE)
      InvalidateRect(w,nullptr,FALSE);
    return result;
  }
  HIGHCONTRASTW hc{sizeof(hc)};
  if(SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(hc),&hc,0) && (hc.dwFlags&HCF_HIGHCONTRASTON))
    return DefSubclassProc(w,msg,wp,lp);
  PAINTSTRUCT ps{};
  auto dc = msg == WM_PAINT ? BeginPaint(w, &ps) : reinterpret_cast<HDC>(wp);
  auto px = [w](int n){ return scale(w,n); };
  RECT r{};
  GetClientRect(w,&r);
  bool enabled = IsWindowEnabled(w);
  bool focus = GetFocus() == w;
  bool down = SendMessageW(w,BM_GETSTATE,0,0) & BST_PUSHED;
  if (toggle) {
    // The editor includes its label in the checkbox for accessibility.
    box(dc,r,group,group);
    int x = r.right-px(28), y = (r.bottom-px(16))/2;
    bool on = SendMessageW(w,BM_GETCHECK,0,0) == BST_CHECKED;
    COLORREF fill = !enabled ? line : on ? accent : RGB(218,218,218);
    box(dc,{x,y,x+px(24),y+px(16)},fill,enabled && on ? accent : RGB(185,185,185),px(4));
    x += px(on ? 10 : 2);
    box(dc,{x,y+px(2),x+px(12),y+px(14)},down ? line : paper,paper,px(2));
    if (toggle == 2) {
      wchar_t label[128]{};
      GetWindowTextW(w,label,128);
      RECT bounds=r;
      bounds.right-=px(36);
      draw(dc,reinterpret_cast<HFONT>(SendMessageW(w,WM_GETFONT,0,0)),enabled?ink:disabled_ink,bounds,label);
    }
    if (focus) DrawFocusRect(dc,&r);
  } else {
    box(dc,r,paper,paper);
    box(dc,r,down ? line : paper,focus ? accent : RGB(210,210,210),px(5));
    wchar_t title[256]{};
    GetWindowTextW(w,title,256);
    auto old=SelectObject(dc,reinterpret_cast<HFONT>(SendMessageW(w,WM_GETFONT,0,0)));
    SetBkMode(dc,TRANSPARENT);
    SetTextColor(dc,enabled ? ink : disabled_ink);
    DrawTextW(dc,title,-1,&r,DT_SINGLELINE|DT_CENTER|DT_VCENTER|DT_END_ELLIPSIS);
    SelectObject(dc,old);
  }
  if (msg == WM_PAINT) EndPaint(w,&ps);
  return 0;
}
} // namespace cliptiq::windows::style
