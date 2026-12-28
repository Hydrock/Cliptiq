#include "../LocaleNative.hpp"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
// clang-format off
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
// clang-format on
#include "cliptiq/native_menu.hpp"
#include "Workspace.hpp"
#include "cliptiq/update.hpp"
#include "ApplicationIcon.hpp"
#include <algorithm>
#include <map>
#include <stdexcept>
#include <thread>
#ifdef CLIPTIQ_TEST_POPUP_BOUNDARY
extern "C" UINT cliptiq_test_track_popup(HMENU, UINT, int, int, HWND,
                                         LPTPMPARAMS);
#define TrackPopupMenuEx cliptiq_test_track_popup
#endif
namespace cliptiq {
namespace {
std::wstring wide(const std::string &s) {
  int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(),
                              int(s.size()), nullptr, 0);
  if (!n && !s.empty())
    return L"[Invalid text]";
  std::wstring out(n, 0);
  if (n)
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), int(s.size()),
                        out.data(), n);
  return out;
}
std::wstring caption(const MenuItem &i) {
  std::string label;
  for (char c : (i.label + (i.source_device.empty()?"":"  ["+i.source_device+"]"))) {
    label += c;
    if (c == '&')
      label += '&';
  }
  std::string prefix;
  if (i.number)
    prefix = std::to_string(*i.number) + ". ";
  return wide(prefix + label + (i.shortcut.empty() ? "" : "\t" + i.shortcut));
}
HBITMAP bitmap(const MenuImage &i) {
  BITMAPINFO bi{};
  bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bi.bmiHeader.biWidth = i.width;
  bi.bmiHeader.biHeight = -LONG(i.height);
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  bi.bmiHeader.biCompression = BI_RGB;
  void *p = nullptr;
  auto b = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &p, nullptr, 0);
  if (!b)
    return nullptr;
  auto out = static_cast<unsigned char *>(p);
  for (size_t j = 0; j < i.rgba.size(); j += 4) {
    unsigned a = i.rgba[j + 3];
    out[j] = i.rgba[j + 2] * a / 255;
    out[j + 1] = i.rgba[j + 1] * a / 255;
    out[j + 2] = i.rgba[j] * a / 255;
    out[j + 3] = a;
  }
  return b;
}
} // namespace
struct NativeMenu::State : std::enable_shared_from_this<State> {
  NativeMenuOptions options;
  std::function<void(MenuCommand)> callback;
  MenuPreviewProvider provider;
  std::thread::id owner = std::this_thread::get_id();
  HWND window = nullptr, tip = nullptr, popup_window = nullptr;
  HMENU menu = nullptr;
  HICON icon = nullptr;
  std::string update_version;
  HFONT font = nullptr;
  unsigned dpi = 96;
  std::vector<HBITMAP> bitmaps;
  MenuModel model;
  InvocationContext invocation;
  std::map<UINT, MenuItem> commands;
  UINT next_id = 100, taskbar_created = 0, pending = 0;
  bool closing = false;
  NativeMenuStatus status;
  std::wstring tooltip;
  std::unique_ptr<windows::Workspace> workspace;
  static constexpr UINT_PTR idle_wake_timer=0x434c4950;
  void dispatch(MSG& message) {
    if(options.windows_message_filter &&
       options.windows_message_filter(reinterpret_cast<std::uintptr_t>(&message)))return;
    bool own=message.hwnd==window || IsChild(window,message.hwnd);
    if(workspace && own && workspace->key(message))return;
    if(!workspace && own && message.message==WM_KEYDOWN){
      auto button=GetDlgItem(window,1);
      if(message.wParam==VK_TAB){SetFocus(button);return;}
      if((message.wParam==VK_RETURN||message.wParam==VK_SPACE)&&GetFocus()==button){SendMessageW(button,BM_CLICK,0,0);return;}
    }
    // A blocking wait may receive input for another Cliptiq settings/editor
    // window. Use that window's dialog manager, not the main workspace's.
    auto dialog=message.hwnd?GetAncestor(message.hwnd,GA_ROOT):window;
    if(!dialog || !IsDialogMessageW(dialog,&message)){
      TranslateMessage(&message);DispatchMessageW(&message);
    }
  }
  void open_workspace() {
    if (!options.workspace_enabled) return;
    if (!workspace) {
      workspace = std::make_unique<windows::Workspace>(window, options,
        [this](MenuCommand command) { if(callback)callback(std::move(command)); }, provider);
      workspace->set_update_version(update_version);
      if (options.workspace_model) {
        auto full = options.workspace_model();
        if(full) workspace->update(std::move(full.value()));
        else workspace->status(full.error().message);
      } else workspace->update(model);
    }
    workspace->layout(dpi);
  }
  State(NativeMenuOptions o, std::function<void(MenuCommand)> c,
        MenuPreviewProvider p)
      : options(o), callback(std::move(c)), provider(std::move(p)) {}
  ~State() {
    closing = true;
    remove_icon();
    if(popup_window)DestroyWindow(popup_window);
    if (window)
      DestroyWindow(window);
    if (font)
      DeleteObject(font);
    if (menu)
      DestroyMenu(menu);
    for (auto b : bitmaps)
      DeleteObject(b);
  }
  bool thread() const { return owner == std::this_thread::get_id(); }
  void invoke(UINT id) {
    auto keep = shared_from_this();
    auto it = commands.find(id);
    if (it == commands.end() || !it->second.enabled ||
        it->second.action == MenuAction::None || it->second.separator)
      return;
    auto cb = callback;
    MenuCommand c{it->second.action, it->second.id, model.revision};
    c.invocation = invocation;
    c.invocation.modifiers =
        ((GetKeyState(VK_CONTROL) & 0x8000) ? 1u : 0u) |
        ((GetKeyState(VK_SHIFT) & 0x8000) ? 2u : 0u) |
        ((GetKeyState(VK_MENU) & 0x8000) ? 4u : 0u) |
        (((GetKeyState(VK_LWIN) | GetKeyState(VK_RWIN)) & 0x8000) ? 8u : 0u);
    if (cb)
      cb(std::move(c));
  }
  HMENU build(const std::vector<MenuItem> &items) {
    auto result = CreatePopupMenu();
    if (!result)
      throw std::bad_alloc();
    for (const auto &i : items) {
      MENUITEMINFOW info{};
      info.cbSize = sizeof(info);
      info.fMask = MIIM_FTYPE | MIIM_STATE | MIIM_ID;
      info.wID = next_id++;
      info.fType = i.separator ? MFT_SEPARATOR : MFT_STRING;
      info.fState = i.enabled ? MFS_ENABLED : MFS_DISABLED;
      auto label = caption(i);
      if (!i.separator) {
        info.fMask |= MIIM_STRING;
        info.dwTypeData = label.data();
        if (!i.children.empty()) {
          info.fMask |= MIIM_SUBMENU;
          info.hSubMenu = build(i.children);
        } else
          commands[info.wID] = i;
        auto image = menu_preview(i, options, provider);
        if (image) {
          auto b = bitmap(scale_menu_image(*image, std::clamp(dpi, 48u, 384u)));
          if (b) {
            bitmaps.push_back(b);
            info.fMask |= MIIM_BITMAP;
            info.hbmpItem = b;
          }
        }
      }
      if (!InsertMenuItemW(result, UINT(-1), TRUE, &info)) {
        DestroyMenu(result);
        throw std::runtime_error("InsertMenuItem failed");
      }
    }
    return result;
  }
  void release_popup() {
    if (menu)
      DestroyMenu(menu);
    menu = nullptr;
    for (auto b : bitmaps)
      DeleteObject(b);
    bitmaps.clear();
    commands.clear();
  }
  Result<void> rebuild() {
    EndMenu();
    release_popup();
    try {
      menu = build(model.items);
    } catch (...) {
      return Error{ErrorCode::Io, "Cannot build native menu"};
    }
    return {};
  }
  void layout() {
    if(workspace){workspace->layout(dpi);return;}
    auto dpi = this->dpi;
    auto button = GetDlgItem(window, 1);
    if (!button)
      return;
    MoveWindow(button, MulDiv(16, dpi, 96), MulDiv(16, dpi, 96),
               MulDiv(240, dpi, 96), MulDiv(42, dpi, 96), TRUE);
    NONCLIENTMETRICSW metrics{sizeof(metrics)};
    if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics),
                                   &metrics, 0, dpi)) {
      auto next = CreateFontIndirectW(&metrics.lfMessageFont);
      if (next) {
        SendMessageW(button, WM_SETFONT, reinterpret_cast<WPARAM>(next), TRUE);
        if (font)
          DeleteObject(font);
        font = next;
      }
    }
  }
  void remove_icon() {
    if (window) {
      NOTIFYICONDATAW n{};
      n.cbSize = sizeof(n);
      n.hWnd = window;
      n.uID = 1;
      Shell_NotifyIconW(NIM_DELETE, &n);
    }
    if (icon) {
      DestroyIcon(icon);
      icon = nullptr;
    }
    status.tray_available = false;
  }
  void tray() {
    remove_icon();
    if (options.tray_style == TrayStyle::Hidden) {
      open_workspace();
      ShowWindow(window, SW_SHOWNOACTIVATE);
      status.launcher_visible = true;
      status.tray_reason = "Tray hidden; launcher visible";
      return;
    }
    update_tray_icon(false);
  }
  void update_tray_icon(bool modify) {
    DWORD light = 0, bytes = sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER,
                 L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &bytes);
    auto pixels = paperclip_icon(unsigned(GetSystemMetricsForDpi(SM_CXSMICON, dpi)),
                                 !update_version.empty(), light == 0);
    auto b = bitmap(pixels);
    Bytes mask_bits(((pixels.width+15)/16)*2*pixels.height,0);
    auto mask = CreateBitmap(pixels.width,pixels.height,1,1,mask_bits.data());
    ICONINFO info{};
    info.fIcon = TRUE;
    info.hbmColor = b;
    info.hbmMask = mask;
    auto next = CreateIconIndirect(&info);
    DeleteObject(b);
    DeleteObject(mask);
    NOTIFYICONDATAW n{};
    n.cbSize = sizeof(n);
    n.hWnd = window;
    n.uID = 1;
    if (modify) {
      if (!next) return;
      n.uFlags = NIF_ICON;
      n.hIcon = next;
      if (Shell_NotifyIconW(NIM_MODIFY, &n)) {
        DestroyIcon(icon);
        icon = next;
      } else {
        DestroyIcon(next);
      }
      return;
    }
    icon = next;
    n.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    n.uCallbackMessage = WM_APP + 1;
    n.hIcon = icon;
    wcscpy_s(n.szTip, L"Cliptiq");
    status.tray_available = Shell_NotifyIconW(NIM_ADD, &n) != FALSE;
    if (status.tray_available) {
      n.uVersion = NOTIFYICON_VERSION_4;
      Shell_NotifyIconW(NIM_SETVERSION, &n);
    }
    if (!status.tray_available) {
      open_workspace();
      ShowWindow(window, SW_SHOWNOACTIVATE);
      status.launcher_visible = true;
    }
    status.tray_reason = status.tray_available
                             ? "Shell_NotifyIcon registered"
                             : "Explorer tray unavailable; launcher visible";
  }
  static LRESULT CALLBACK popup_procedure(HWND w,UINT message,WPARAM wp,LPARAM lp){
    auto s=reinterpret_cast<State*>(GetWindowLongPtrW(w,GWLP_USERDATA));
    if(message==WM_NCCREATE){
      s=static_cast<State*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
      SetWindowLongPtrW(w,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(s));
    }
    if(s && (message==WM_MENUCHAR || message==WM_MENUSELECT || message==WM_MENUCOMMAND))
      return SendMessageW(s->window,message,wp,lp);
    return DefWindowProcW(w,message,wp,lp);
  }
  bool ensure_popup_owner() {
    if(!popup_window){
      WNDCLASSW type{};type.lpfnWndProc=popup_procedure;type.hInstance=GetModuleHandleW(nullptr);type.lpszClassName=L"Cliptiq.PopupOwner";
      RegisterClassW(&type);
      // Independent, undecorated zero-size window: never activate the workspace.
      popup_window=CreateWindowExW(WS_EX_TOOLWINDOW,type.lpszClassName,L"",WS_POPUP,
        0,0,0,0,nullptr,nullptr,type.hInstance,this);
      if(!popup_window)return false;
    }
    return true;
  }
  void tray_context_menu() {
    auto keep=shared_from_this();
    if(!ensure_popup_owner())return;
    auto context=CreatePopupMenu();
    if(!context)return;
    AppendMenuW(context,MF_STRING,1,lw(L"Open Cliptiq"));
    AppendMenuW(context,MF_STRING,2,lw(L"Settings"));
    AppendMenuW(context,MF_STRING,4,lw(L"Check for Updates…"));
    if(!update_version.empty()) AppendMenuW(context,MF_STRING,5,lw(L"Update"));
    AppendMenuW(context,MF_STRING,3,lw(L"Quit"));
    POINT point{};GetCursorPos(&point);
    auto previous=GetForegroundWindow();
    ShowWindow(popup_window,SW_SHOWNOACTIVATE);
    SetForegroundWindow(popup_window);
    auto id=TrackPopupMenuEx(context,TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTBUTTON,
      point.x,point.y,popup_window,nullptr);
    bool restore=GetForegroundWindow()==popup_window;
    ShowWindow(popup_window,SW_HIDE);
    if(restore && previous && IsWindow(previous))SetForegroundWindow(previous);
    PostMessageW(popup_window,WM_NULL,0,0);
    DestroyMenu(context);
    if(id==1){open_workspace();ShowWindow(window,SW_SHOWNORMAL);SetForegroundWindow(window);status.launcher_visible=true;}
    else if(id>=2 && id<=5 && callback){
      auto cb=callback;
      cb({id==2?MenuAction::OpenSettings:id==4?MenuAction::CheckUpdates:
          id==5?MenuAction::DownloadUpdates:MenuAction::Quit,"",model.revision});
    }
  }
  void popup(const InvocationContext &ctx = {}) {
    invocation = ctx;
    if (invocation.target.empty() && options.invocation_provider)
      invocation = options.invocation_provider();
    struct Reset {
      State *s;
      ~Reset() { s->invocation = {}; }
    } reset{this};
    auto keep = shared_from_this();
    if(options.transient_popup && !rebuild())return;
    if (!menu)
      return;
    struct Release {
      State* s;
      ~Release(){if(s->options.transient_popup)s->release_popup();}
    } release{this};
    if(!ensure_popup_owner())return;
    auto previous=GetForegroundWindow();
    POINT p{};
    GetCursorPos(&p);
    if (ctx.x && ctx.y)
      p = {*ctx.x, *ctx.y};
    ShowWindow(popup_window,SW_SHOWNOACTIVATE);
    SetForegroundWindow(popup_window);
    pending = 0;
    auto id = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_LEFTALIGN | TPM_TOPALIGN, p.x, p.y,
                               popup_window, nullptr);
    if (tip)
      SendMessageW(tip, TTM_TRACKACTIVATE, FALSE, 0);
    // Restore only while this popup still owns foreground. A click into another
    // app must not pull focus back to the original target.
    bool restore=GetForegroundWindow()==popup_window;
    ShowWindow(popup_window,SW_HIDE);
    if(restore && previous && IsWindow(previous))SetForegroundWindow(previous);
    PostMessageW(popup_window, WM_NULL, 0, 0);
    if (pending)
      id = pending;
    if (id)
      invoke(id);
  }
  static LRESULT CALLBACK procedure(HWND w, UINT message, WPARAM wp,
                                    LPARAM lp) {
    auto raw = reinterpret_cast<State *>(GetWindowLongPtrW(w, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
      raw = static_cast<State *>(
          reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
      SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(raw));
      raw->window = w;
    }
    if (!raw)
      return DefWindowProcW(w, message, wp, lp);
    try {
      auto s = raw->shared_from_this();
      if(s->workspace){LRESULT result=0;if(s->workspace->message(message,wp,lp,result))return result;}
      if (message == s->taskbar_created && s->taskbar_created) {
        s->tray();
        return 0;
      }
      switch (message) {
      case WM_TIMER:
        if(wp==idle_wake_timer)return 0;
        break;
      case WM_CREATE: {
        if(s->options.workspace_enabled)return 0;
        CreateWindowW(L"BUTTON", lw(L"Clipboard History"),
                      WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 16,
                      16, 240, 42, w, reinterpret_cast<HMENU>(1),
                      GetModuleHandleW(nullptr), nullptr);
        return 0;
      }
      case WM_SETFOCUS:
        if(s->workspace)return 0;
        SetFocus(GetDlgItem(w, 1));
        return 0;
      case WM_SIZE:
        if(wp!=SIZE_MINIMIZED)s->layout();
        return 0;
      case WM_GETMINMAXINFO:
        if(s->options.workspace_enabled){auto limit=reinterpret_cast<MINMAXINFO*>(lp);limit->ptMinTrackSize={MulDiv(880,s->dpi,96),MulDiv(580,s->dpi,96)};return 0;}
        break;
      case WM_CLOSE: {
        if(s->options.workspace_enabled && s->status.tray_available){
          if(s->options.workspace_can_close){auto close=s->options.workspace_can_close();if(!close||!close.value())return 0;}
          ShowWindow(w,SW_HIDE);s->workspace.reset();s->status.launcher_visible=false;return 0;
        }
        if (!s->closing && s->callback) {
          auto cb = s->callback;
          cb({MenuAction::Quit, "", s->model.revision});
        }
        return 0;
      }
      case WM_DESTROY:
        s->window = nullptr;
        return 0;
      case WM_COMMAND:
        if (s->options.workspace_enabled && LOWORD(wp) == windows::WorkspaceQuit) {
          if(s->callback) s->callback({MenuAction::Quit,"",s->model.revision});
        } else if (LOWORD(wp) == 1)
          s->popup();
        else
          s->invoke(LOWORD(wp));
        return 0;
      case WM_MENUCOMMAND: {
        MENUITEMINFOW info{sizeof(info)};
        info.fMask = MIIM_ID;
        if (GetMenuItemInfoW(reinterpret_cast<HMENU>(lp), UINT(wp), TRUE,
                             &info))
          s->invoke(info.wID);
        return 0;
      }
      case WM_MENUCHAR: {
        char digit = char(LOWORD(wp));
        for (const auto &entry : s->commands)
          if (entry.second.enabled &&
              entry.second.shortcut == std::string(1, digit)) {
            s->pending = entry.first;
            EndMenu();
            return MAKELRESULT(0, MNC_CLOSE);
          }
        break;
      }
      case WM_APP + 1:
        if(LOWORD(lp)==WM_CONTEXTMENU){s->tray_context_menu();return 0;}
        if(s->options.workspace_enabled && (LOWORD(lp)==NIN_SELECT||LOWORD(lp)==NIN_KEYSELECT)){
          s->open_workspace();ShowWindow(w,SW_SHOWNORMAL);SetForegroundWindow(w);s->status.launcher_visible=true;return 0;
        }
        if (LOWORD(lp) == NIN_SELECT || LOWORD(lp) == NIN_KEYSELECT)
          s->popup();
        return 0;
      case WM_DPICHANGED: {
        const bool restore_workspace=bool(s->workspace);
        auto new_dpi = unsigned(HIWORD(wp));
        if (new_dpi >= 48)
          s->dpi = new_dpi;
        auto rect = reinterpret_cast<RECT *>(lp);
        SetWindowPos(w, nullptr, rect->left, rect->top,
                     rect->right - rect->left, rect->bottom - rect->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        s->layout();
        if (s->status.tray_available) s->update_tray_icon(true);
        if(restore_workspace)s->open_workspace();
        if(s->options.transient_popup)s->release_popup();else s->rebuild();
        return 0;
      }
      case WM_THEMECHANGED:
      case WM_SETTINGCHANGE:
        s->layout();
        if(s->options.transient_popup)s->release_popup();else s->rebuild();
        s->tray();
        return 0;
      case WM_MENUSELECT: {
        auto found = s->commands.find(LOWORD(wp));
        if (found != s->commands.end() && !found->second.tooltip.empty()) {
          s->tooltip = wide(found->second.tooltip);
          TOOLINFOW info{sizeof(info)};
          info.hwnd = w;
          info.uId = 1;
          info.lpszText = s->tooltip.data();
          SendMessageW(s->tip, TTM_UPDATETIPTEXTW, 0,
                       reinterpret_cast<LPARAM>(&info));
          POINT p;
          GetCursorPos(&p);
          SendMessageW(s->tip, TTM_TRACKPOSITION, 0,
                       MAKELPARAM(p.x + 12, p.y + 16));
          SendMessageW(s->tip, TTM_TRACKACTIVATE, TRUE,
                       reinterpret_cast<LPARAM>(&info));
        } else
          SendMessageW(s->tip, TTM_TRACKACTIVATE, FALSE, 0);
        return 0;
      }
      }
    } catch (...) {
      return 0;
    }
    return DefWindowProcW(w, message, wp, lp);
  }
};
NativeMenu::NativeMenu(NativeMenuOptions o, std::function<void(MenuCommand)> c,
                       MenuPreviewProvider p)
    : state_(std::make_shared<State>(o, std::move(c), std::move(p))) {}
NativeMenu::~NativeMenu() = default;
Result<void> NativeMenu::initialize() {
  auto s = state_;
  if (!s->thread() || s->window)
    return Error{ErrorCode::InvalidArgument, "Invalid Win32 menu initialize"};
  SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  WNDCLASSW type{};
  type.lpfnWndProc = State::procedure;
  type.hInstance = GetModuleHandleW(nullptr);
  type.lpszClassName = L"Cliptiq.NativeMenu";
  type.hCursor = LoadCursor(nullptr, IDC_ARROW);
  type.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
  if (!RegisterClassW(&type) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
    return Error{ErrorCode::Io, "Cannot register menu window"};
  s->window = CreateWindowExW(0, type.lpszClassName, L"Cliptiq",
                              WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | (s->options.start_hidden ? 0 : WS_VISIBLE), CW_USEDEFAULT,
                              CW_USEDEFAULT, 300, 150, nullptr, nullptr,
                              type.hInstance, s.get());
  if (!s->window)
    return Error{ErrorCode::ReadOnly, "Cannot create native launcher window"};
  windows::set_application_icons(s->window);
  s->dpi = GetDpiForWindow(s->window);
  if (!s->dpi)
    s->dpi = 96;
  RECT client{0, 0, MulDiv(s->options.workspace_enabled?1040:300, s->dpi, 96), MulDiv(s->options.workspace_enabled?680:110, s->dpi, 96)};
  AdjustWindowRectExForDpi(&client, WS_OVERLAPPEDWINDOW, FALSE, 0, s->dpi);
  SetWindowPos(s->window, nullptr, 0, 0, client.right - client.left,
               client.bottom - client.top,
               SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
  s->layout();
  if (!s->options.start_hidden)
    SetFocus(GetDlgItem(s->window, 1));
  s->status.launcher_visible = !s->options.start_hidden;
  s->taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
  s->tip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
                           WS_POPUP | TTS_ALWAYSTIP, CW_USEDEFAULT,
                           CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                           s->window, nullptr, type.hInstance, nullptr);
  if (s->tip) {
    TOOLINFOW info{sizeof(info)};
    info.uFlags = TTF_TRACK | TTF_ABSOLUTE;
    info.hwnd = s->window;
    info.uId = 1;
    info.lpszText = const_cast<wchar_t *>(L"");
    SendMessageW(s->tip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&info));
    SendMessageW(s->tip, TTM_SETMAXTIPWIDTH, 0, 400);
  }
  s->tray();
  auto result=update({});
  if(result && s->options.workspace_enabled && !s->options.start_hidden)s->open_workspace();
  return result;
}
Result<void> NativeMenu::update(MenuModel m) {
  auto valid = validate_menu_model(m);
  if (!valid)
    return valid;
  auto s = state_;
  if (!s->thread() || !s->window)
    return Error{ErrorCode::InvalidArgument, "Win32 menu not initialized"};
  s->model = std::move(m);
  Result<void> result;
  if(s->options.transient_popup)s->release_popup();else result=s->rebuild();
  if(result && s->workspace){
    auto full=s->options.workspace_model?s->options.workspace_model():Result<MenuModel>(s->model);
    if(full)s->workspace->update(std::move(full.value()));else s->workspace->status(full.error().message);
  }
  return result;
}
Result<void> NativeMenu::show(const InvocationContext &c) {
  auto s = state_;
  if (!s->thread() || !s->window)
    return Error{ErrorCode::InvalidArgument, "Win32 menu not initialized"};
  s->popup(c);
  return {};
}
Result<void> NativeMenu::set_options(NativeMenuOptions options) {
  auto s = state_;
  if (!s->thread() || !s->window || unsigned(options.tray_style) > 2 ||
      !options.preview_width || !options.preview_height ||
      options.preview_width > 512 || options.preview_height > 512)
    return Error{ErrorCode::InvalidArgument, "Invalid live menu options"};
  s->options = std::move(options);
  if(s->workspace)s->workspace->status(s->options.workspace_status);
  auto result = update(s->model);
  if (!result)
    return result;
  return set_tray_style(s->options.tray_style);
}
void NativeMenu::set_update_tag(const std::string& tag) {
  auto s = state_;
  // GitHub releases use either windows-vX.Y.Z or vX.Y.Z.
  auto version = tag.rfind("windows-v", 0) == 0 ? tag.substr(8) : tag;
  if (!newer_release_tag(version, CLIPTIQ_VERSION)) version.clear();
  if (!version.empty() && version.front() == 'v') version.erase(0, 1);
  if (s->update_version == version) return;
  const bool icon_changed = s->update_version.empty() != version.empty();
  s->update_version = version;
  if (s->workspace) s->workspace->set_update_version(version);
  if (icon_changed && s->status.tray_available) s->update_tray_icon(true);
}
Result<void> NativeMenu::set_tray_style(TrayStyle t) {
  auto s = state_;
  if (!s->thread() || static_cast<unsigned>(t) > 2)
    return Error{ErrorCode::InvalidArgument, "Invalid tray style"};
  s->options.tray_style = t;
  s->tray();
  return {};
}
Result<void> NativeMenu::process_events(unsigned wait) {
  auto s = state_;
  if (!s->thread())
    return Error{ErrorCode::InvalidArgument,
                 "Win32 menu requires owner thread"};
  MSG message;
  bool dispatched = false;
  for (unsigned i = 0;
       i < 64 && PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE); ++i) {
    dispatched = true;
    s->dispatch(message);
  }
  if(wait && !dispatched){
    // MsgWait can repeatedly wake for nonqueued UI Automation/COM calls
    // without a removable message. GetMessage services those calls while
    // staying blocked; a private timer retains the controller's 100 ms bound.
    auto timer=SetTimer(s->window,State::idle_wake_timer,std::min(wait,100u),nullptr);
    if(!timer)return Error{ErrorCode::Io,"Cannot arm menu idle deadline"};
    MSG next{};
    auto received=GetMessageW(&next,nullptr,0,0);
    KillTimer(s->window,timer);
    if(received<0)return Error{ErrorCode::Io,"Cannot receive menu message"};
    if(received==0){if(s->callback)s->callback({MenuAction::Quit,"",s->model.revision});}
    else if(next.hwnd!=s->window || next.message!=WM_TIMER || next.wParam!=timer)
      s->dispatch(next);
  }
  return {};
}
NativeMenuStatus NativeMenu::status() const { return state_->status; }
Result<void> NativeMenu::show_workspace(std::optional<MenuKind> page){
  auto s=state_;if(!s->thread()||!s->window)return Error{ErrorCode::InvalidArgument,"Workspace requires GUI owner"};
  s->open_workspace();if(page&&s->workspace){auto selected=s->workspace->select_page(*page);if(!selected)return selected;}ShowWindow(s->window,SW_SHOWNORMAL);SetForegroundWindow(s->window);s->status.launcher_visible=true;return {};
}
void NativeMenu::workspace_status(const std::string& value){if(state_->workspace)state_->workspace->status(value);}
NativeMenuHandles NativeMenu::native_handles() const {
  return {reinterpret_cast<uintptr_t>(state_->window),
          reinterpret_cast<uintptr_t>(state_->menu)};
}
} // namespace cliptiq
