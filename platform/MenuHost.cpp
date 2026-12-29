#ifdef CLIPTIQ_OCR_INDEX
#include "Index.hpp"
#endif
#ifdef CLIPTIQ_WITH_OCR
#include "Ocr.hpp"
#endif
#ifdef CLIPTIQ_WITH_UPDATES
#include "Updates.hpp"
#endif
#ifdef CLIPTIQ_WITH_SOUND
#ifdef __APPLE__
#include "macos/Sound.hpp"
#else
#include "windows/Sound.hpp"
#endif
#endif
#include "Application.hpp"
#ifdef CLIPTIQ_WITH_SNIPPET_VAULT
#include "SnippetVaultDialog.hpp"
#include "lan/Secrets.hpp"
#endif
#ifdef CLIPTIQ_WITH_LAN
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif
#include "lan/Service.hpp"
#include "lan/Secrets.hpp"
#include "LanSettings.hpp"
#endif
#include "cliptiq/menu.hpp"
#include "cliptiq/locale.hpp"
#ifdef CLIPTIQ_WITH_LIFECYCLE
#include "cliptiq/lifecycle.hpp"
#endif
#ifdef CLIPTIQ_WITH_MEDIA
#include "Media.hpp"
#endif
#ifdef CLIPTIQ_WITH_SETTINGS
#include "cliptiq/settings.hpp"
#ifdef CLIPTIQ_WITH_EDITOR
#include "cliptiq/editor.hpp"
#endif
#include <filesystem>
#endif
#ifdef CLIPTIQ_WITH_PASTE
#include "cliptiq/paste.hpp"
#endif
#if CLIPTIQ_MENU_MODE == 2
#include "cliptiq/native_menu.hpp"
#endif
#ifdef CLIPTIQ_HOST_TEST_ISOLATION
#ifdef _WIN32
#include "../tests/fixtures/windows/IsolatedClipboard.hpp"
#endif
#endif
#ifdef __APPLE__
#import <AppKit/AppKit.h>
#include "macos/StartupPermissions.hpp"
#endif
#include <chrono>
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <thread>
#ifdef CLIPTIQ_GUI_ENTRY
// clang-format off
#include <windows.h>
#include <shellapi.h>
#include <commctrl.h>
#include "LocaleNative.hpp"
// clang-format on
#endif
using namespace cliptiq;
template <class T> T take(Result<T> r) {
  if (!r)
    throw std::runtime_error(r.error().message);
  return std::move(r.value());
}
void ok(Result<void> r) {
  if (!r)
    throw std::runtime_error(r.error().message);
}
int host(int argc, char **argv) {
  try {
    bool smoke = false, capture = false, demo = false;
#ifdef CLIPTIQ_WITH_LAN
    lan::Service *network=nullptr;
#endif
#ifdef CLIPTIQ_WITH_SOUND
#ifdef __APPLE__
    macos::NativeSound sound;
#else
    windows::NativeSound sound;
#endif
    bool initial_capture_sound = true;
#endif
#ifdef CLIPTIQ_WITH_UPDATES
    NativeUpdates updates;
#endif
#ifdef CLIPTIQ_WITH_LIFECYCLE
    bool background = false, remove_autostart = false;
    std::string requested_locale;
#endif
    std::string path = ":memory:";
    MenuKind kind = MenuKind::Main;
    TrayStyle tray = TrayStyle::Standard;
#ifdef CLIPTIQ_WITH_SETTINGS
    std::string launch_action;
    bool explicit_database = false, auto_override = false,
         tray_override = false;
    bool modifier_override[3]{};
#endif
#ifdef CLIPTIQ_WITH_PASTE
    bool auto_paste = true;
    Shortcut shortcut = Shortcut::Paste;
    ModifierBindings bindings;
#ifdef __APPLE__
    bindings.plain = Super;
#endif
    auto modifier = [](const std::string &v) -> unsigned {
      if (v == "none")
        return 0;
      if (v == "ctrl")
        return Control;
      if (v == "shift")
        return Shift;
      if (v == "alt")
        return Alt;
      if (v == "super")
        return Super;
      throw std::runtime_error("Modifier must be none/ctrl/shift/alt/super");
    };
#endif
    for (int i = 1; i < argc; ++i) {
      std::string arg = argv[i];
      if (arg == "--version") { std::cout << "Cliptiq " CLIPTIQ_VERSION "\n"; return 0; }
      else if (arg == "--smoke")
        smoke = true;
#ifdef CLIPTIQ_WITH_LIFECYCLE
      else if (arg == "--background")
        background = true;
      else if (arg == "--remove-autostart")
        remove_autostart = true;
      else if (arg == "--locale" && i + 1 < argc)
        requested_locale = argv[++i];
      else if (arg == "--about") {
#ifdef CLIPTIQ_GUI_ENTRY
        MessageBoxW(nullptr,
                    L"Cliptiq " CLIPTIQ_VERSION L"\nhttps://github.com/Hydrock/Cliptiq",
                    L"Cliptiq", MB_OK);
#else
        std::cout << "Cliptiq " CLIPTIQ_VERSION "\nhttps://github.com/Hydrock/Cliptiq\n";
#endif
        return 0;
      }
#endif
      else if (arg == "--capture")
        capture = true;
      else if (arg == "--demo")
        demo = true;
#ifdef CLIPTIQ_WITH_PASTE
      else if (arg == "--no-auto-paste") {
        auto_paste = false;
#ifdef CLIPTIQ_WITH_SETTINGS
        auto_override = true;
#endif
      } else if (arg == "--terminal-paste")
        shortcut = Shortcut::TerminalPaste;
      else if ((arg == "--plain-modifier" || arg == "--delete-modifier" ||
                arg == "--paste-delete-modifier") &&
               i + 1 < argc) {
        auto bit = modifier(argv[++i]);
#ifdef CLIPTIQ_WITH_SETTINGS
        modifier_override[arg == "--plain-modifier"    ? 0
                          : arg == "--delete-modifier" ? 1
                                                       : 2] = true;
#endif
        if (arg == "--plain-modifier")
          bindings.plain = bit;
        else if (arg == "--delete-modifier")
          bindings.delete_only = bit;
        else
          bindings.paste_delete = bit;
      }
#endif
      else if (arg == "--no-tray") {
        tray = TrayStyle::Hidden;
#ifdef CLIPTIQ_WITH_SETTINGS
        tray_override = true;
#endif
      } else if (arg == "--history")
        kind = MenuKind::History;
      else if (arg == "--snippets")
        kind = MenuKind::Snippets;
#ifdef CLIPTIQ_WITH_SETTINGS
      else if (arg == "--show-main")
        launch_action = "main";
      else if (arg == "--show-history")
        launch_action = "history";
      else if (arg == "--show-snippets")
        launch_action = "snippets";
      else if (arg == "--show-settings")
        launch_action = "settings";
      else if (arg == "--show-editor")
        launch_action = "editor";
      else if (arg == "--clear-history")
        launch_action = "clear";
      else if (arg == "--show-folder" && i + 1 < argc)
        launch_action = "folder:" + std::string(argv[++i]);
#endif
      else if (arg == "--database" && i + 1 < argc) {
        path = argv[++i];
#ifdef CLIPTIQ_WITH_SETTINGS
        explicit_database = true;
#endif
      } else
        throw std::runtime_error(
            "Usage: cliptiq_menu_host [--database PATH] [--demo] [--capture] "
            "[--history|--snippets] [--no-tray] [--smoke]");
    }
    if (smoke && capture)
      throw std::runtime_error("Smoke never captures ambient clipboard");
#ifdef CLIPTIQ_HOST_TEST_ISOLATION
#ifdef _WIN32
    std::unique_ptr<IsolatedClipboard> isolated;
    if (smoke)
      isolated = std::make_unique<IsolatedClipboard>();
#elif !defined(__APPLE__)
    if (smoke && !getenv("CLIPTIQ_TEST_ISOLATED"))
      throw std::runtime_error("Private display launcher required for smoke");
#endif
#endif
#ifdef CLIPTIQ_WITH_PASTE
    take(selection_action(0, bindings));
#endif
#ifdef CLIPTIQ_WITH_SETTINGS
#ifndef CLIPTIQ_WITH_LIFECYCLE
    if (capture && !explicit_database)
      throw std::runtime_error("Capture requires --database PATH");
#endif
    if (path == ":memory:" && !smoke && !demo) {
      std::filesystem::path folder;
#ifdef _WIN32
      auto base = _wgetenv(L"LOCALAPPDATA");
      if (!base)
        throw std::runtime_error(
            "LOCALAPPDATA unavailable; specify --database PATH");
      folder = std::filesystem::path(base) / L"Cliptiq";
#elif defined(__APPLE__)
      auto base = getenv("HOME");
      if (!base)
        throw std::runtime_error("HOME unavailable; specify --database PATH");
      folder =
          std::filesystem::u8path(base) / "Library/Application Support/Cliptiq";
#else
      auto base = getenv("XDG_DATA_HOME");
      if (base && *base)
        folder = std::filesystem::u8path(base) / "cliptiq";
      else {
        auto home = getenv("HOME");
        if (!home)
          throw std::runtime_error("HOME unavailable; specify --database PATH");
        folder = std::filesystem::u8path(home) / ".local/share/cliptiq";
      }
#endif
      std::filesystem::create_directories(folder);
      path = (folder / "history.sqlite3").u8string();
    }
#endif
#ifdef CLIPTIQ_WITH_LIFECYCLE
    Autostart startup({take(executable_path()), {}, smoke});
    if (remove_autostart) {
      take(startup.set_autostart(false));
      std::cout << startup.status().reason << '\n';
      return 0;
    }
    SessionInstance instance;
    if (!smoke && !demo) {
      std::optional<LaunchAction> route = LaunchAction::Main;
      if (!launch_action.empty()) {
        auto parsed = parse_launch_action(launch_action);
        if (parsed)
          route = parsed.value();
        else if (launch_action == "clear" ||
                 launch_action.rfind("folder:", 0) == 0)
          route.reset();
        else
          throw std::runtime_error(parsed.error().message);
      }
      auto role = take(instance.start(
          {take(lifecycle_directory()), lifecycle_scope()}, route));
      if (role == InstanceRole::Forwarded)
        return 0;
      capture = true;
    }
    bool startup_problem = false;
#endif
    auto store = take(open_store(path));
#ifdef CLIPTIQ_WITH_SNIPPET_VAULT
    const SnippetCredentials snippet_credentials{
      [](const std::string& id){return lan::read_secret("snippet-vault-"+id);},
      [](const std::string& id,const std::string& key){return lan::write_secret("snippet-vault-"+id,key);}
    };
    auto ensure_snippet_access = [&]() -> bool {
      auto vault = snippet_vault(store);
      if(!vault) {
        native::show_vault_error(tr(vault.error().message));
        return false;
      }
      if(vault.value().credential_id.empty() || vault.value().unlocked) return true;
      if(restore_snippet_access(store,snippet_credentials)) return true;
      auto unlocked = prompt_snippet_vault(store,snippet_credentials);
      return unlocked && unlocked.value();
    };
#endif
#ifdef CLIPTIQ_WITH_SETTINGS
    auto preferences = take(load_settings(store));
#ifdef CLIPTIQ_WITH_SOUND
    auto configure_sound = [&]{sound.configure(preferences.values.at("sound_copy")=="1",preferences.values.at("sound_paste")=="1",unsigned(std::stoul(preferences.values.at("sound_volume"))),
        unsigned(std::stoul(preferences.values.at("sound_pair"))));};
    configure_sound();
#endif
#ifdef CLIPTIQ_WITH_LIFECYCLE
    auto language = requested_locale.empty() ? preferences.values.at("locale")
                                             : requested_locale;
    activate_locale(language == "auto" ? system_locale() : language);
#ifdef __APPLE__
    // No capture, hotkeys, LAN or main UI before the required access is ready.
    if(!smoke && !demo){macos::StartupPermissions permissions;if(!permissions.run())return 0;}
#endif
    if (!smoke) {
      auto inspected = startup.inspect();
      startup_problem = preferences.values.at("login") == "1" &&
                        (!inspected || !inspected.value().enabled ||
                         inspected.value().requires_approval);
    }
#endif
#ifdef CLIPTIQ_WITH_UPDATES
    if(!smoke)ok(updates.initialize());
    bool startup_check=true;
    auto update_polled=std::chrono::steady_clock::now()-std::chrono::minutes(1);
#endif
    auto loaded_bindings = settings_modifiers(preferences);
    if (!auto_override)
      auto_paste = preferences.values.at("auto_paste") == "1";
    if (!modifier_override[0])
      bindings.plain = loaded_bindings.plain;
    if (!modifier_override[1])
      bindings.delete_only = loaded_bindings.delete_only;
    if (!modifier_override[2])
      bindings.paste_delete = loaded_bindings.paste_delete;
    if (!tray_override)
      tray = TrayStyle::Standard;
#endif
    if (demo || smoke) {
      for (auto text :
           {std::string("Hello from Cliptiq"), std::string("#f80")}) {
        ClipboardSnapshot s;
        s.representations = {{0, "x11", "UTF8_STRING", CanonicalKind::Text,
                              Bytes(text.begin(), text.end())}};
        take(ingest(store, s, {}, 1));
      }
    }
#ifdef _WIN32
    std::unique_ptr<windows::WindowsCaptureSession> session;
#elif defined(__APPLE__)
    std::unique_ptr<macos::MacCaptureSession> session;
#else
    std::unique_ptr<linux_backend::LinuxCaptureSession> session;
#endif
    auto capture_feedback = [&](auto event) {
      if(!event){std::cerr<<event.error().message<<'\n';return;}
#ifdef __APPLE__
      const auto disposition=event.value().decision.disposition;
#else
      const auto disposition=event.value().disposition;
#endif
#ifdef CLIPTIQ_WITH_LAN
      if(network && disposition==CaptureDisposition::Accept && event.value().entry_id)network->captured(*event.value().entry_id);
#endif
#ifdef CLIPTIQ_WITH_SOUND
      const bool initial=initial_capture_sound;initial_capture_sound=false;
      if(!smoke && !initial && disposition==CaptureDisposition::Accept && event.value().entry_id)sound.play_copy();
#endif
    };
    if (capture) {
      if (path == ":memory:")
        throw std::runtime_error("Capture requires an explicit database path");
#ifdef _WIN32
      session = std::make_unique<windows::WindowsCaptureSession>(path);
#elif defined(__APPLE__)
      session = std::make_unique<macos::MacCaptureSession>(path);
#else
      session = std::make_unique<linux_backend::LinuxCaptureSession>(
          linux_backend::open_backend(), path);
#endif
      auto start = session->start(
#ifdef CLIPTIQ_WITH_SETTINGS
          settings_capture(preferences), settings_history(preferences),
#else
          {}, {},
#endif
          capture_feedback);
      if (!start) {
        std::cerr << start.error().message << '\n';
        session.reset();
      }
    }
    auto rows = take(list_history(store));
    if (smoke && rows.size() != 2)
      return 4;
#if CLIPTIQ_MENU_MODE > 0
    MenuSettings settings;
#ifdef CLIPTIQ_WITH_SETTINGS
    settings = settings_menu(preferences);
#else
    settings.inline_count = 5;
#endif
#ifdef CLIPTIQ_WITH_SNIPPET_VAULT
    const bool snippet_security_available = !smoke && !demo && path != ":memory:";
#endif
    auto model = take(build_menu(store, kind, settings));
#endif
#if CLIPTIQ_MENU_MODE == 2
    bool quit = false, refresh = false;
#ifdef CLIPTIQ_WITH_PASTE
    NativePasteBackend paste;
    if (!smoke)
      std::cout << "Auto-paste: " << paste.capability().reason << '\n';
    std::unique_ptr<ClipboardBackend> writer;
    ClipboardBackend *clipboard = session ? &session->clipboard() : nullptr;
    // Writer-only backend: never start a capture monitor without --capture.
    if (!clipboard && !smoke) {
#ifdef _WIN32
      writer = std::make_unique<windows::WindowsClipboardBackend>();
#elif defined(__APPLE__)
      writer = std::make_unique<macos::MacClipboardBackend>();
#else
      writer = linux_backend::open_backend();
#endif
      clipboard = writer.get();
    }
    std::optional<MenuCommand> pending_selection;
#endif
#ifdef CLIPTIQ_WITH_SETTINGS
    NativeSettings settings_window;
#ifdef CLIPTIQ_WITH_LAN
    std::unique_ptr<lan::Service> network_service;
    NativeLanSettings network_window;
    std::unique_ptr<lan::DiscoveryService> network_discovery;
    std::string last_network_status;
    if(!smoke && clipboard && path!=":memory:") {
      lan::ClipboardHooks hooks;
      hooks.token=[&]()->Result<std::string>{
#ifdef _WIN32
        return "windows:"+std::to_string(GetClipboardSequenceNumber());
#elif defined(__APPLE__)
        auto board=NSPasteboard.generalPasteboard;
        return std::string(board.name.UTF8String)+":"+std::to_string(board.changeCount);
#else
        auto snapshot=clipboard->read_snapshot();if(!snapshot)return snapshot.error();return snapshot.value().sequence_token;
#endif
      };
      hooks.write=[&](const ClipboardSnapshot& value){return clipboard->write_snapshot(value);};
      hooks.compare_write=[&](const ClipboardSnapshot& value,const std::string& expected)->Result<std::string>{
#ifdef _WIN32
        return static_cast<windows::WindowsClipboardBackend*>(clipboard)->write_snapshot_if_unchanged(value,expected);
#elif defined(__APPLE__)
        return static_cast<macos::MacClipboardBackend*>(clipboard)->write_snapshot_if_unchanged(value,expected);
#else
        // Selection/pasteboard APIs without native CAS provide a best-effort check.
        auto current=clipboard->read_snapshot();if(!current)return current.error();
        if(current.value().sequence_token!=expected)return Error{ErrorCode::Busy,"Newer local clipboard kept"};
        return clipboard->write_snapshot(value);
#endif
      };
      network_service=std::make_unique<lan::Service>(store,path,clipboard->capabilities().platform,std::move(hooks));
      network_service->history_policy(settings_history(preferences));
      auto started=network_service->initialize();if(!started)std::cerr<<started.error().message<<'\n';
      network=network_service.get();
      network_discovery=std::make_unique<lan::DiscoveryService>(store,*network_service,clipboard->capabilities().platform);
      auto discovery_started=network_discovery->initialize();if(!discovery_started)std::cerr<<discovery_started.error().message<<'\n';
      DiscoveryUiCallbacks discovery_ui;
      discovery_ui.snapshot=[&]{return network_discovery->snapshot();};
      discovery_ui.remove_peer=[&](std::string id){return network_discovery->remove_peer(id);};
      discovery_ui.peer_options=[&](std::string id,bool enabled,bool send,bool receive){return network_discovery->peer_options(id,enabled,send,receive);};
      discovery_ui.available=[&](bool value){return network_discovery->available(value);};
      discovery_ui.select_interface=[&](std::string id){return network_discovery->select_interface(std::move(id));};
      discovery_ui.search=[&]{return network_discovery->search();};discovery_ui.stop_search=[&]{network_discovery->stop_search();};
      discovery_ui.connect=[&](std::string id){return network_discovery->connect(id);};discovery_ui.accept=[&](std::string id){return network_discovery->accept(id);};
      discovery_ui.enter_code=[&](std::string id,std::string code){return network_discovery->enter_code(id,std::move(code));};
      discovery_ui.cancel=[&](std::string id){network_discovery->cancel(id);};discovery_ui.close_view=[&]{network_discovery->close_view();};
      network_window.discovery(std::move(discovery_ui));
#ifdef __APPLE__
      settings_window.advanced_apply([&]{return network_window.apply();});
#endif
      settings_window.advanced([&](void* parent){
        auto config=network_service->config();if(!config){settings_window.status(config.error().message);return;}
        auto shown=network_window.show(std::move(config.value()),
          [&](lan::Config& draft,std::map<std::string,std::string> keys)->Result<void>{auto saved=network_service->save(draft,std::move(keys));if(!saved)return saved;auto current=network_service->config();if(!current)return current.error();draft=std::move(current.value());auto discovery=network_discovery->initialize();if(!discovery)return discovery;return {};},
          []{return lan::generate_key();},[&](std::string key){return network_service->copy_secret(key);},parent);
        if(!shown)settings_window.status(shown.error().message);
        else {last_network_status=network_service->status();network_window.status(last_network_status);}
      });
    }
#endif
#ifdef CLIPTIQ_WITH_SOUND
    if(!smoke)settings_window.sound_preview([&](bool paste,unsigned volume,unsigned pair){sound.preview(paste,volume,pair);});
#endif
#ifdef CLIPTIQ_WITH_EDITOR
    NativeSnippetEditor editor_window;
    std::shared_ptr<SnippetEditorSession> editor_session;
    std::function<void()> show_editor;
#if defined(_WIN32) || defined(__APPLE__)
    std::function<Result<void>(std::uintptr_t,std::function<void(const std::string&)>)> mount_editor;
#endif
#endif
    std::optional<std::pair<ActionId, InvocationContext>> pending_action;
    NativeHotkeys hotkeys([&](ActionId action, InvocationContext ctx) {
      auto binding = preferences.hotkeys.find(action);
#ifdef CLIPTIQ_WITH_EDITOR
      if (binding != preferences.hotkeys.end() && binding->second &&
          editor_window.record_chord(*binding->second))
        return;
#endif
      if (binding != preferences.hotkeys.end() && binding->second &&
          settings_window.record_chord(*binding->second))
        return;
      pending_action = std::make_pair(std::move(action), std::move(ctx));
    });
    HotkeyRegistry registry(hotkeys);
    auto startup_keys = take(available_hotkeys(store, preferences.hotkeys));
    if (!smoke)
      for (auto &p : startup_keys) {
        auto bound = registry.bind_hotkey(p.first, p.second);
        if (!bound)
          std::cerr << p.first << ": " << bound.error().message << '\n';
      }
    Capabilities capabilities =
        clipboard ? clipboard->capabilities() : Capabilities{};
    capabilities.auto_paste = paste.capability();
    capabilities.hotkeys = hotkeys.capability();
    std::function<void()> show_settings;
#ifdef CLIPTIQ_WITH_UPDATES
    auto check_updates = [&] {
      auto stamp=std::chrono::duration_cast<std::chrono::seconds>(
          std::chrono::system_clock::now().time_since_epoch()).count();
      auto saved=save_update_attempt(store,stamp);
      if(!saved) std::cerr<<saved.error().message<<'\n';
      auto result=updates.check_now();
      if(result || result.error().code==ErrorCode::Busy)
        settings_window.status(tr("Checking for updates…"));
      else
        settings_window.status(tr("Could not check for updates. Try again later."));
    };
    if(!smoke) settings_window.update_check(check_updates);
#endif
    std::string active_folder;
    auto filter_model = [&](MenuModel &m) {
      for (auto it = m.items.begin(); it != m.items.end();) {
#ifndef CLIPTIQ_WITH_EDITOR
        if (it->action == MenuAction::OpenEditor)
          it->enabled = false;
#endif
        if (it->action == MenuAction::ClearHistory &&
            preferences.values.at("show_clear") == "0")
          it = m.items.erase(it);
        else
          ++it;
      }
    };
    filter_model(model);
#endif
    NativeMenuOptions options;
#if defined(_WIN32) && defined(CLIPTIQ_WITH_EDITOR)
    options.windows_message_filter=[&](std::uintptr_t message){return editor_window.pre_translate(message);};
#endif
#if (defined(_WIN32) || defined(__APPLE__)) && defined(CLIPTIQ_WITH_LIFECYCLE)
    options.start_hidden = background && !smoke;
#endif
    options.tray_style = tray;
#ifdef CLIPTIQ_WITH_SETTINGS
    options.preview_width = settings.preview_width;
    options.preview_height = settings.preview_height;
    options.icons = settings.icons;
#endif
#ifdef CLIPTIQ_WITH_PASTE
    if (!smoke)
      options.invocation_provider = [&] {
        return InvocationContext{paste.capture_target()};
      };
#endif
#ifdef CLIPTIQ_WITH_MEDIA
#ifdef _WIN32
    MediaService media(store,CapturePlatform::Windows);
#elif defined(__APPLE__)
    MediaService media(store,CapturePlatform::MacOS);
#else
    MediaService media(store,std::getenv("WAYLAND_DISPLAY")?CapturePlatform::Wayland:CapturePlatform::X11);
#endif
    auto configure_media=[&]{auto result=media.configure(preferences,smoke);if(!result)std::cerr<<result.error().message<<'\n';};
    configure_media();
#ifdef CLIPTIQ_OCR_INDEX
    IndexService search_index_worker(store);
#endif

#ifdef CLIPTIQ_WITH_OCR
    const char* model_path=std::getenv("CLIPTIQ_OCR_MODELS");
    OcrService ocr(store,make_native_ocr(model_path?model_path:(std::filesystem::u8path(take(executable_path())).parent_path()/"tessdata").u8string()),decode_native_image);
    capabilities.ocr={CapabilityStatus::Available,"Optional offline OCR build"};
#endif

    auto decorate_media=[&](MenuModel& menu){if(menu.kind==MenuKind::Main)return;auto status=media.observation_status();if(status.status==CapabilityStatus::Unavailable){MenuItem item;item.label="Screenshots: "+tr(status.reason);item.enabled=false;menu.items.push_back(std::move(item));}};
#endif
#ifdef CLIPTIQ_WITH_LIFECYCLE
    auto decorate_lifecycle = [&](MenuModel &menu) {
      if(menu.kind==MenuKind::Main)return;
      if (startup_problem) {
        MenuItem item;
        item.label = tr(startup.status().reason);
        item.enabled = false;
        menu.items.push_back(std::move(item));
      }
    };
#endif
// Native workspace reuses the existing stable-ID model and controller.
#if (defined(_WIN32) || defined(__APPLE__)) && defined(CLIPTIQ_WITH_LIFECYCLE) && defined(CLIPTIQ_WITH_SETTINGS)
    options.workspace_enabled = !smoke;
#if defined(CLIPTIQ_WITH_SNIPPET_VAULT) && defined(CLIPTIQ_WITH_SETTINGS)
#ifdef __APPLE__
    if (snippet_security_available) {
      settings_window.encryption_status([&]() -> Result<bool> {
        auto vault = snippet_vault(store);
        if (!vault) return vault.error();
        return !vault.value().credential_id.empty();
      });
      settings_window.change_master_password([&] { native::prompt_password_change(store); });
    }
#endif
    if (snippet_security_available) settings_window.snippet_security([&] {
#ifdef CLIPTIQ_WITH_EDITOR
      auto closed = editor_window.request_close();
      if (!closed || !closed.value()) return;
#endif
      auto result = prompt_snippet_vault(store,snippet_credentials);
      if (!result) std::cerr << result.error().message << '\n';
      refresh = true;
    });
#endif
    options.transient_popup = !smoke;
    options.workspace_model = [&]() -> Result<MenuModel> {
      auto workspace_settings=settings;
      workspace_settings.title_characters=100;
      workspace_settings.tooltip_characters=512;
      auto full=build_menu(store,MenuKind::Main,workspace_settings);
      if(!full)return full.error();
      filter_model(full.value());
#ifdef CLIPTIQ_WITH_MEDIA
      decorate_media(full.value());
#endif
      decorate_lifecycle(full.value());
      return std::move(full.value());
    };
    options.workspace_preview = [&](const MenuCommand& command){return workspace_text(store,command);};
#ifdef CLIPTIQ_WITH_MEDIA
    options.workspace_image = [&](std::optional<PreviewRef> ref){return media.workspace_preview(std::move(ref));};
#endif
    auto workspace_status_text = [&] {
      auto policy=settings_capture(preferences);
      if(std::none_of(policy.enabled_kinds.begin(),policy.enabled_kinds.end(),[](bool value){return value;}))
        return std::string(tr("Saving new copies is disabled in type settings"));
      return capabilities.capture.status==CapabilityStatus::Unavailable
        ? tr("Clipboard capture unavailable: ")+capabilities.capture.reason
        : std::string(tr("History is stored only on this computer"));
    };
    options.workspace_status=workspace_status_text();
#ifdef CLIPTIQ_WITH_EDITOR
    options.workspace_snippets=[&](std::uintptr_t parent,std::function<void(const std::string&)> copy)->Result<void>{
      if(!parent){editor_window.unmount();return {};}
      if(!mount_editor)return Error{ErrorCode::Busy,"Snippet editor is not ready"};
      return mount_editor(parent,std::move(copy));
    };
    options.workspace_can_close=[&]{return editor_window.can_close();};
#endif
#endif
    NativeMenu ui(options, [&](MenuCommand command) {
      auto valid = validate_menu_command(store, command);
      if (!valid) {
        refresh = true;
        return;
      }
      if (command.action == MenuAction::Quit) {
#ifdef CLIPTIQ_WITH_EDITOR
        auto closed = editor_window.request_close();
        if (!closed || !closed.value())
          return;
#endif
        quit = true;
      }
#ifdef CLIPTIQ_WITH_SETTINGS
#ifdef CLIPTIQ_WITH_EDITOR
      else if (command.action == MenuAction::OpenEditor) {
        if (show_editor)
          show_editor();
      }
#endif
#ifdef CLIPTIQ_WITH_UPDATES
      else if (command.action == MenuAction::DownloadUpdates && !smoke) {
#if defined(__APPLE__) || defined(_WIN32)
        if (!updates.available_tag().empty()) updates.install_update();
        else
#endif
        {
          auto result = updates.open_download();
          if (!result) std::cerr << result.error().message << '\n';
        }
      }
      else if(command.action==MenuAction::CheckUpdates){
        if(!smoke){
#if !defined(__APPLE__) && !defined(_WIN32)
          if(show_settings)show_settings();
#endif
          check_updates();
        }
      }
#endif
      else if (command.action == MenuAction::OpenSettings) {
        if (show_settings)
          show_settings();
      }
#endif
      else if (command.action == MenuAction::ClearHistory) {
#ifdef CLIPTIQ_WITH_SETTINGS
        if (preferences.values.at("confirm_clear") == "1" &&
            !settings_window.confirm_clear())
          return;
#endif
        auto clear = execute_menu_clear(store, command);
        if (!clear)
          std::cerr << clear.error().message << '\n';
        refresh = true;
      } else {
#ifdef CLIPTIQ_WITH_PASTE
        if (!smoke && (command.action == MenuAction::SelectHistory ||
                       command.action == MenuAction::SelectSnippet))
          pending_selection = std::move(command);
#else
        std::cout << "Selected " << command.id << '\n';
#endif
      }
    }
#ifdef CLIPTIQ_WITH_MEDIA
    ,[&](const PreviewRef&r){return media.preview(r);}
#endif
    );
    ok(ui.initialize());
#if (defined(__APPLE__) || defined(_WIN32)) && defined(CLIPTIQ_WITH_UPDATES)
    if (!smoke) ui.set_update_tag(updates.available_tag());
#ifdef CLIPTIQ_GUI_ENTRY
    updates.quit_for_update = [&] { quit = true; };
#endif
#ifdef CLIPTIQ_WITH_EDITOR
    updates.can_restart = [&] {
      auto closed = editor_window.request_close();
      return closed && closed.value();
    };
#endif
#endif
#ifdef CLIPTIQ_WITH_SNIPPET_VAULT
    if (snippet_security_available) ensure_snippet_access();
#endif
    for (auto &i : model.items)
      if (
#ifndef CLIPTIQ_WITH_EDITOR
          i.action == MenuAction::OpenEditor ||
#endif
#ifndef CLIPTIQ_WITH_SETTINGS
          i.action == MenuAction::OpenSettings ||
#endif
#ifndef CLIPTIQ_WITH_UPDATES
          i.action==MenuAction::CheckUpdates || i.action==MenuAction::DownloadUpdates ||
#endif
          false)
        i.enabled = false;
#ifdef CLIPTIQ_WITH_MEDIA
    decorate_media(model);
#endif
#ifdef CLIPTIQ_WITH_LIFECYCLE
    decorate_lifecycle(model);
#endif
    ok(ui.update(model));
#ifdef CLIPTIQ_WITH_SETTINGS
    auto rebuild = [&]() -> Result<void> {
      auto next = active_folder.empty()
                      ? build_menu(store, kind, settings)
                      : build_folder_menu(store, active_folder, settings);
      if (!next && !active_folder.empty() &&
          next.error().code == ErrorCode::NotFound) {
        active_folder.clear();
        kind = MenuKind::Snippets;
        next = build_menu(store, kind, settings);
      }
      if (!next)
        return next.error();
      model = std::move(next.value());
      filter_model(model);
#ifdef CLIPTIQ_WITH_MEDIA
      decorate_media(model);
#endif
#ifdef CLIPTIQ_WITH_LIFECYCLE
      decorate_lifecycle(model);
#endif
      return ui.update(model);
    };
    auto restart_capture = [&] {
#ifdef CLIPTIQ_WITH_LAN
      if(network_service)network_service->history_policy(settings_history(preferences));
#endif
      if (!session)
        return;
      auto result =
          session->start(settings_capture(preferences),
                         settings_history(preferences), capture_feedback);
      if (!result)
        std::cerr << result.error().message << '\n';
    };
    show_settings = [&] {
      auto latest = load_settings(store);
      if (!latest) {
        std::cerr << latest.error().message << '\n';
        return;
      }
      auto opened = settings_window.show(
          std::move(latest.value()), capabilities,
          [&](Settings draft) -> Result<void> {
#ifdef CLIPTIQ_WITH_LIFECYCLE
            bool login_changed =
                draft.values.at("login") != preferences.values.at("login");
            if (smoke && login_changed)
              return Error{ErrorCode::Unsupported,
                           "Smoke never changes autostart"};
#endif
            if (session)
              session->stop();
#ifdef CLIPTIQ_WITH_MEDIA
            media.stop();
            auto media_applied=media.configure(draft,smoke);
            if(!media_applied){
              configure_media();
              restart_capture();
              return media_applied;
            }
#endif
#ifdef CLIPTIQ_WITH_LIFECYCLE
            auto applied =
                startup.apply(draft.values.at("login") == "1",
                              preferences.values.at("login") == "1", [&] {
                                return apply_settings(store, registry, draft);
                              });
            if (login_changed)
              startup_problem = !applied || startup.status().requires_approval;
#else
            auto applied = apply_settings(store, registry, draft);
#endif
            if (!applied) {
              restart_capture();
#ifdef CLIPTIQ_WITH_MEDIA
              configure_media();
#endif
              return applied;
            }
            preferences = take(load_settings(store));
#ifdef CLIPTIQ_WITH_SOUND
            configure_sound();
#endif
#ifdef CLIPTIQ_WITH_UPDATES
            if(!smoke)updates.preferences(preferences.values.at("updates_auto")=="1",std::stoll(preferences.values.at("updates_interval")));
#endif
#ifdef CLIPTIQ_WITH_MEDIA
            configure_media();
#endif
            settings = settings_menu(preferences);
            auto_paste = preferences.values.at("auto_paste") == "1";
            bindings = settings_modifiers(preferences);
            options.tray_style = tray;
            options.preview_width = settings.preview_width;
            options.preview_height = settings.preview_height;
            options.icons = settings.icons;
#if (defined(_WIN32) || defined(__APPLE__)) && defined(CLIPTIQ_WITH_LIFECYCLE)
            options.workspace_status=workspace_status_text();
#endif
            auto result = ui.set_options(options);
            if (!result)
              std::cerr << result.error().message << '\n';
            restart_capture();
            ok(tick_cleanup(
                store,
                {preferences.values.at("periodic") == "1"
                     ? std::int64_t(std::stoll(preferences.values.at(
                                        "cleanup_seconds")) *
                                    1000)
                     : 0},
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::system_clock::now().time_since_epoch())
                    .count()));
            refresh = true;
            return {};
          },
          [&](const HotkeyMap &keys) {
            auto available = available_hotkeys(store, keys);
            if (!available)
              return Result<void>{available.error()};
            return hotkeys.configure_portal(available.value());
          });
      if (!opened)
        std::cerr << opened.error().message << '\n';
#ifdef CLIPTIQ_WITH_MEDIA
      else settings_window.status(tr(media.observation_status().reason));
#endif
#ifdef CLIPTIQ_WITH_LIFECYCLE
      if (opened && startup_problem)
        settings_window.status(tr(startup.status().reason));
#endif
    };
#ifdef CLIPTIQ_WITH_EDITOR
    auto ensure_editor = [&]() -> Result<void> {
#ifdef CLIPTIQ_WITH_SNIPPET_VAULT
      if (!ensure_snippet_access())
        return Error{ErrorCode::ReadOnly,tr("Unlock encrypted snippets with the master password")};
#endif
      if (!editor_session) {
        SnippetEditorCallbacks callbacks;
        // Text autosave completion only invalidates the menu. Folder routing
        // is reconciled by the existing periodic host pass, not per keystroke.
        callbacks.changed = [&] { refresh = true; };
#if !defined(_WIN32) && !defined(__APPLE__)
        callbacks.bind_folder =
            [&](const FolderId &id,
                std::optional<KeyChord> chord) -> Result<void> {
          auto latest = load_settings(store);
          if (!latest)
            return latest.error();
          latest.value().hotkeys["folder:" + id] = std::move(chord);
          auto applied = apply_settings(store, registry, latest.value());
          if (!applied)
            return applied;
          preferences = take(load_settings(store));
          refresh = true;
          return {};
        };
        callbacks.folder_chord =
            [&](const FolderId &id) -> std::optional<KeyChord> {
          auto latest = load_settings(store);
          if (!latest)
            return {};
          auto found = latest.value().hotkeys.find("folder:" + id);
          return found == latest.value().hotkeys.end()
                     ? std::optional<KeyChord>{}
                     : found->second;
        };
        callbacks.binding_status = [&](const FolderId &id) {
          auto catalog = settings_folders(store);
          if (!catalog || !catalog.value().count(id) || !catalog.value().at(id))
            return std::string("Folder disabled: shortcut preference retained "
                               "without registration.");
          auto action = "folder:" + id;
          auto portal = hotkeys.portal_statuses();
          if (portal.count(action))
            return portal.at(action).registered ? portal.at(action).trigger
                                                : portal.at(action).reason;
          if (registry.registered(action))
            return std::string("Folder shortcut registered.");
          return std::string("Shortcut not registered: ") +
                 hotkeys.capability().reason +
                 "; use Settings to inspect/authorize.";
        };
#endif
        editor_session =
            std::make_shared<SnippetEditorSession>(store, std::move(callbacks));
        auto loaded = editor_session->reload();
        if (!loaded) {
          std::cerr << loaded.error().message << '\n';
          editor_session.reset();
          return loaded;
        }
      }
      return {}; // Keep undo/redo when reopening the unchanged editor session.
    };
#if defined(_WIN32) || defined(__APPLE__)
    mount_editor=[&](std::uintptr_t parent,std::function<void(const std::string&)> copy)->Result<void>{
      auto ready=ensure_editor();if(!ready)return ready;
      return editor_window.show_embedded(editor_session,parent,std::move(copy));
    };
#endif
    show_editor = [&] {
#if defined(_WIN32) || defined(__APPLE__)
      auto opened=ui.show_workspace(MenuKind::Snippets);
#else
      auto ready=ensure_editor();if(!ready){std::cerr<<ready.error().message<<'\n';return;}
      auto opened = editor_window.show(editor_session);
#endif
      if (!opened)
        std::cerr << opened.error().message << '\n';
    };
#endif
    if (smoke) {
      show_settings();
#ifdef CLIPTIQ_WITH_EDITOR
      show_editor();
#endif
    } else if (!launch_action.empty())
      pending_action = std::make_pair(launch_action, InvocationContext{});
    auto cleanup_checked = std::chrono::steady_clock::now();
    std::string portal_status;
#endif
    auto last = take(data_revision(store));
    auto checked = std::chrono::steady_clock::now();
    unsigned iterations = 0;
#ifdef CLIPTIQ_WITH_LIFECYCLE
    auto ipc_checked = std::chrono::steady_clock::now();
#endif
#if defined(CLIPTIQ_GUI_ENTRY) && defined(CLIPTIQ_WITH_UPDATES)
    auto installed_notes = background && !smoke && !demo ? updates.take_installed_notes() : std::wstring{};
    // Let the updater finish its three-second restart check before presenting notes.
    const auto notes_ready = std::chrono::steady_clock::now() + std::chrono::seconds(3);
#endif
    while (!quit) {
#ifdef __APPLE__
      @autoreleasepool {
#endif
#ifdef CLIPTIQ_WITH_LIFECYCLE
      if (!smoke && !demo &&
          std::chrono::steady_clock::now() - ipc_checked >=
              std::chrono::milliseconds(100)) {
        auto events = instance.receive();
        if (!events)
          std::cerr << events.error().message << '\n';
        else
          for (auto action : events.value()) {
            if (action == LaunchAction::Settings)
              show_settings();
#ifdef CLIPTIQ_WITH_EDITOR
            else if (action == LaunchAction::Editor)
              show_editor();
#endif
            else {
              active_folder.clear();
              kind = MenuKind::Main;
              ok(rebuild());
#if defined(_WIN32) || defined(__APPLE__)
              if(action==LaunchAction::Main)ok(ui.show_workspace());else
#endif
              ok(ui.show());
            }
          }
        ipc_checked = std::chrono::steady_clock::now();
      }
#endif
#ifdef CLIPTIQ_WITH_SETTINGS
#ifdef CLIPTIQ_WITH_EDITOR
      ok(editor_window.process_events());
#endif
      ok(settings_window.process_events());
#ifdef CLIPTIQ_WITH_LAN
      bool network_changed=network_discovery && network_discovery->poll();
      if(network_service){
        if(network_service->poll()){refresh=true;network_changed=true;}
        auto status=network_service->status();if(status!=last_network_status){last_network_status=status;network_window.status(std::move(status));network_changed=true;}
      }
      ok(network_window.process_events(network_changed));
#endif
#endif
#ifdef _WIN32
      // Messages (clipboard, hotkeys, tray, worker completions) wake this wait
      // immediately. A 100 ms ceiling retains the existing IPC deadline.
      ok(ui.process_events(smoke ? 1 : 100));
#else
      ok(ui.process_events(smoke ? 1 : 5));
#endif
#ifdef CLIPTIQ_WITH_SETTINGS
      auto dispatched = hotkeys.dispatch();
      if (!dispatched)
        std::cerr << dispatched.error().message << '\n';
      std::string next_status;
      for (auto &p : hotkeys.portal_statuses())
        next_status +=
            p.first + ": " +
            (p.second.registered ? p.second.trigger : p.second.reason) + "; ";
      if (next_status != portal_status) {
        portal_status = next_status;
        settings_window.status(portal_status);
      }
      if (pending_action) {
        auto action = std::move(*pending_action);
        pending_action.reset();
#ifdef CLIPTIQ_WITH_EDITOR
        if (action.first == "editor") {
          show_editor();
        } else
#endif
            if (action.first == "settings" || action.first == "editor") {
          show_settings();
          if (action.first == "editor")
            settings_window.status("Snippet editor unavailable until T10");
        } else if (action.first == "clear") {
          if (preferences.values.at("confirm_clear") != "1" ||
              settings_window.confirm_clear()) {
            auto cleared =
                execute_menu_clear(store, {MenuAction::ClearHistory, "",
                                           take(data_revision(store))});
            if (!cleared)
              std::cerr << cleared.error().message << '\n';
            refresh = true;
          }
        } else {
          if (action.first.rfind("folder:", 0) == 0) {
            auto catalog = take(settings_folders(store));
            auto id = action.first.substr(7);
            if (catalog.count(id) && catalog.at(id)) {
              active_folder = id;
              kind = MenuKind::Snippets;
            } else {
              registry.reconcile_folders(catalog);
              continue;
            }
          } else {
            active_folder.clear();
            kind = MenuKind::Main;
          }
          if (action.second.target.empty())
            action.second.target = paste.capture_target();
          ok(rebuild());
#if (defined(_WIN32) || defined(__APPLE__)) && defined(CLIPTIQ_WITH_LIFECYCLE)
          if(action.first=="main" && !action.second.keyboard)ok(ui.show_workspace());else
#endif
          ok(ui.show(action.second));
          // A folder-specific shortcut is a one-shot projection. The tray must
          // return to the common menu after it closes on every native backend.
          if(!active_folder.empty()){
            active_folder.clear();kind=MenuKind::Main;refresh=true;
          }
        }
      }
      auto cleanup_now = std::chrono::steady_clock::now();
      if (cleanup_now - cleanup_checked > std::chrono::seconds(1)) {
        auto synced = synchronize_folder_hotkeys(store, registry);
        if (!synced)
          std::cerr << synced.error().message << '\n';
        if (preferences.values.at("periodic") == "1")
          ok(tick_cleanup(
              store,
              {std::int64_t(
                  std::stoll(preferences.values.at("cleanup_seconds")) * 1000)},
              std::chrono::duration_cast<std::chrono::milliseconds>(
                  std::chrono::system_clock::now().time_since_epoch())
                  .count()));
        cleanup_checked = cleanup_now;
      }
#endif
#ifdef CLIPTIQ_WITH_PASTE
      if (pending_selection && clipboard) {
        SelectionIntent intent;
        intent.command = std::move(*pending_selection);
        pending_selection.reset();
#ifdef CLIPTIQ_WITH_SNIPPET_VAULT
        if (intent.command.action == MenuAction::SelectSnippet && !ensure_snippet_access())
          continue;
#endif
        auto action =
            selection_action(intent.command.invocation.modifiers, bindings);
        if (!action)
          std::cerr << action.error().message << '\n';
        else {
          intent.action = intent.command.invocation.delete_only?SelectionAction::DeleteOnly:action.value();
          intent.auto_paste = auto_paste && !intent.command.invocation.copy_only;
          intent.shortcut = shortcut;
          intent.now_ms =
              std::chrono::duration_cast<std::chrono::milliseconds>(
                  std::chrono::system_clock::now().time_since_epoch())
                  .count();
          auto result = execute_selection(store, intent, *clipboard, paste);
#ifdef CLIPTIQ_WITH_SOUND
          if(!smoke && result && !result.value().sequence_token.empty()){
            if(result.value().status==SelectionStatus::Dispatched)sound.play_paste();
            else if(result.value().status==SelectionStatus::Copied || result.value().status==SelectionStatus::NeedsManualPaste)sound.play_copy();
          }
#endif
#ifdef __APPLE__
          if(!smoke && result)paste.explain_paste_permission(intent,result.value());
#endif
#if defined(_WIN32) || defined(__APPLE__)
          if(!result)ui.workspace_status(result.error().message);
          else if(result.value().history_deleted)ui.workspace_status(tr("Entry deleted from history"));
          else if(result.value().status==SelectionStatus::Copied || result.value().status==SelectionStatus::Dispatched)ui.workspace_status(tr("Copied to clipboard"));
          else ui.workspace_status(result.value().reason);
#endif
          if (!result)
            std::cerr << result.error().message << '\n';
          else {
            std::cout << "Selection status="
                      << static_cast<unsigned>(result.value().status) << " "
                      << result.value().reason << '\n';
            if (result.value().history_error)
              std::cerr << result.value().history_error->message << '\n';
          }
        }
        refresh = true;
      }
#ifndef _WIN32
#ifndef __APPLE__
      if (writer)
        ok(static_cast<linux_backend::LinuxClipboardBackend *>(writer.get())
               ->dispatch(0));
#endif
#endif
#endif
#ifndef _WIN32
#ifndef __APPLE__
      if (session)
        ok(session->dispatch(0));
#endif
#endif
      auto now = std::chrono::steady_clock::now();
#ifdef CLIPTIQ_WITH_UPDATES
#ifdef CLIPTIQ_GUI_ENTRY
      if (!installed_notes.empty() && now >= notes_ready) {
        auto title = lw(L"What’s new in Cliptiq");
        TASKDIALOGCONFIG dialog{};
        dialog.cbSize = sizeof(dialog);
        dialog.pszWindowTitle = L"Cliptiq " CLIPTIQ_VERSION;
        dialog.pszMainInstruction = title;
        dialog.pszContent = installed_notes.c_str();
        dialog.dwCommonButtons = TDCBF_OK_BUTTON;
        dialog.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION;
        dialog.cxWidth = 300;
        if (FAILED(TaskDialogIndirect(&dialog, nullptr, nullptr, nullptr)))
          MessageBoxW(nullptr, installed_notes.c_str(), title, MB_OK | MB_ICONINFORMATION);
        installed_notes.clear();
      }
#endif
      if (!smoke && updates.poll()) {
#if defined(__APPLE__) || defined(_WIN32)
        ui.set_update_tag(updates.available_tag());
        settings_window.status(tr(!updates.last_check_succeeded()
            ? "Could not check for updates. Try again later."
            : updates.available_tag().empty() ? "Cliptiq is up to date."
                                              : "A new version of Cliptiq is available"));
        updates.present_result();
#else
        settings_window.status(updates.status());
#endif
        refresh = true;
      }
      if(!smoke&&now-update_polled>=std::chrono::minutes(1)){
        update_polled=now;
        auto stamp=std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        auto last_check=last_update_attempt(store);
        auto provider_check=updates.last_check();
        if(last_check&&provider_check>last_check.value()){ok(save_update_attempt(store,provider_check));last_check=provider_check;refresh=true;}
        if(last_check&&!updates.manages_schedule()&&updates.automatic_available()&&update_due(preferences.values.at("updates_auto")=="1",std::stoll(preferences.values.at("updates_interval")),last_check.value(),stamp,startup_check)){
          ok(save_update_attempt(store,stamp));auto result=updates.check_now(true);if(!result)std::cerr<<result.error().message<<'\n';
        }
        startup_check=false;
      }
#endif
#ifdef CLIPTIQ_WITH_MEDIA
#ifdef CLIPTIQ_WITH_OCR
      auto ocr_policy=settings_capture(preferences);ocr_policy.request_ocr=!smoke;
      auto ocr_result=ocr.poll(ocr_policy,capabilities);
      if(!ocr_result)std::cerr<<ocr_result.error().message<<'\n';
#endif
#ifdef CLIPTIQ_OCR_INDEX
      if(!smoke){auto indexed=search_index_worker.poll();if(!indexed)std::cerr<<indexed.error().message<<'\n';}
#endif
      auto media_result=media.poll();
      if(!media_result){std::cerr<<media_result.error().message<<'\n';settings_window.status(tr(media.observation_status().reason));refresh=true;}
      else if(media_result.value())refresh=true;
#endif
      if (refresh || now - checked > std::chrono::milliseconds(250)) {
        auto revision = take(data_revision(store));
        if (refresh || last != revision) {
#ifdef CLIPTIQ_WITH_SETTINGS
          ok(rebuild());
#else
          model = take(build_menu(store, kind, settings));
          for (auto &i : model.items)
            if (i.action == MenuAction::OpenEditor ||
                i.action == MenuAction::OpenSettings)
              i.enabled = false;
          ok(ui.update(model));
#endif
          last = revision;
          refresh = false;
        }
        checked = now;
      }
      if (smoke && ++iterations >= 3)
        break;
#ifdef __APPLE__
      }
#endif
    }
#else
    (void)kind;
    (void)tray;
#endif
#ifdef CLIPTIQ_WITH_LAN
    if(network_discovery)network_discovery->stop();
    network=nullptr;if(network_service)network_service->stop();
#endif
    if (session)
      session->stop();
#ifdef CLIPTIQ_WITH_MEDIA
    media.stop();
#endif
#ifdef CLIPTIQ_WITH_SETTINGS
    if (!smoke && preferences.values.at("clear_quit") == "1")
      ok(erase_history(store));
#endif
    if (smoke)
      std::cout << "PASS menu_host_smoke\n";
    return 0;
  } catch (const std::exception &e) {
#ifdef CLIPTIQ_GUI_ENTRY
    MessageBoxA(nullptr, e.what(), "Cliptiq", MB_OK | MB_ICONERROR);
#endif
    std::cerr << e.what() << '\n';
    return 1;
  }
}
#ifdef CLIPTIQ_GUI_ENTRY
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
  int count = 0;
  auto raw = CommandLineToArgvW(GetCommandLineW(), &count);
  if (!raw)
    return 1;
  std::vector<std::string> args;
  for (int n = 0; n < count; ++n) {
    int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, raw[n], -1,
                                   nullptr, 0, nullptr, nullptr);
    if (!size) {
      LocalFree(raw);
      return 1;
    }
    std::string value(size, '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, raw[n], -1, value.data(),
                        size, nullptr, nullptr);
    value.pop_back();
    args.push_back(std::move(value));
  }
  LocalFree(raw);
  std::vector<char *> pointers;
  for (auto &arg : args)
    pointers.push_back(arg.data());
  return NativeUpdates::finish_update(host(count, pointers.data()));
}
#else
int main(int argc, char **argv) {
#ifdef __APPLE__
  @autoreleasepool {
    return host(argc, argv);
  }
#else
  return host(argc, argv);
#endif
}
#endif
