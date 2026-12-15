#pragma once
#include "menu.hpp"
#include <memory>
namespace cliptiq {
struct MenuImage {
  unsigned width = 0, height = 0;
  Bytes rgba;
};
using MenuPreviewProvider =
    std::function<std::optional<MenuImage>(const PreviewRef &)>;
struct NativeMenuOptions {
  TrayStyle tray_style = TrayStyle::Standard;
  unsigned preview_width = 100, preview_height = 32;
  bool icons = true;
  // Windows background startup: retain the launcher as an IPC/tray owner,
  // but show it as a recovery route if the tray is unavailable/disabled.
  bool start_hidden = false;
  bool workspace_enabled = false;
  // Windows: allocate native menu handles/bitmaps only while tracking a popup.
  bool transient_popup = false;
  std::function<Result<MenuModel>()> workspace_model;
  std::function<Result<std::string>(const MenuCommand &)> workspace_preview;
  std::function<std::optional<MenuImage>(std::optional<PreviewRef>)> workspace_image;
  std::string workspace_status;
  // Parent is the lazily allocated native page container; zero detaches it.
  std::function<Result<void>(std::uintptr_t, std::function<void(const std::string &)>)> workspace_snippets;
  std::function<Result<bool>()> workspace_can_close;
#ifdef _WIN32
  // Owner-thread pretranslation shared by bounded and blocking message pumps.
  std::function<bool(std::uintptr_t)> windows_message_filter;
#endif
  // Called on the GUI thread before a native popup takes focus. Empty means
  // copy/manual paste only. External DBusMenu events cannot invent a target.
  std::function<InvocationContext()> invocation_provider;
};
struct NativeMenuStatus {
  bool launcher_visible = false, tray_available = false;
  std::string tray_reason;
};
struct NativeMenuHandles {
  std::uintptr_t window = 0, menu = 0;
#ifdef __APPLE__
  std::uintptr_t tray_button = 0;
#endif
}; // Borrowed owner-thread handles, invalidated by update/destruction.
class NativeMenu {
  struct State;
  std::shared_ptr<State> state_;

public:
  NativeMenu(NativeMenuOptions, std::function<void(MenuCommand)>,
             MenuPreviewProvider = {});
  ~NativeMenu();
  NativeMenu(const NativeMenu &) = delete;
  Result<void> initialize();
  Result<void> update(MenuModel);
  Result<void> show(const InvocationContext & = {});
#if defined(__APPLE__) || defined(_WIN32)
  void set_update_tag(const std::string&);
#endif
  Result<void> set_tray_style(TrayStyle);
  Result<void> set_options(NativeMenuOptions);
  Result<void> process_events(unsigned wait_ms = 0);
  NativeMenuStatus status() const;
  NativeMenuHandles native_handles() const;
#if defined(_WIN32) || defined(__APPLE__)
  Result<void> show_workspace(std::optional<MenuKind> page = {});
  void workspace_status(const std::string &);
#endif
};
MenuImage scale_menu_image(const MenuImage &, unsigned dpi);
MenuImage tray_icon(unsigned size=32, bool update_available=false);
MenuImage paperclip_icon(unsigned size, bool update_available, bool dark_background=false);
std::optional<MenuImage> menu_preview(const MenuItem &,
                                      const NativeMenuOptions &,
                                      const MenuPreviewProvider &);
} // namespace cliptiq
