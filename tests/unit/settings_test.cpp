#include "cliptiq/settings.hpp"
#include "cliptiq/snippets.hpp"
#include "cliptiq/locale.hpp"
#include "sqlite3.h"
#include <iostream>
#include <stdexcept>
using namespace cliptiq;
#define CHECK(x)                                                               \
  do {                                                                         \
    if (!(x))                                                                  \
      throw std::runtime_error(#x);                                            \
  } while (false)
template <class T> T take(Result<T> r) {
  if (!r)
    throw std::runtime_error(r.error().message);
  return std::move(r.value());
}
int main() {
  int failed = 0;
  auto test = [&](const char *n, auto f) {
    try {
      f();
      std::cout << "PASS " << n << '\n';
    } catch (const std::exception &e) {
      ++failed;
      std::cerr << "FAIL " << n << ": " << e.what() << '\n';
    }
  };
  test("desktop_folder_shortcuts_are_retired", [] {
    auto store=take(open_store(":memory:"));auto folder=take(create_folder(store,"Folder"));
    auto key="folder:"+folder;
    auto legacy=default_settings(CapturePlatform::X11);legacy.hotkeys[key]=take(parse_chord("Ctrl+Alt+Q"));CHECK(save_settings(store,legacy));
    for(auto platform:{CapturePlatform::MacOS,CapturePlatform::Windows}) {
      auto settings=take(load_settings(store,platform));CHECK(!settings.hotkeys.count(key));
      Capabilities caps;caps.platform=platform;
      for(const auto& field:settings_fields(legacy,caps))CHECK(field.key!="hotkey:"+key);
    }
    CHECK(take(load_settings(store,CapturePlatform::X11)).hotkeys.count(key));
#if defined(__APPLE__) || defined(_WIN32)
    CHECK(!take(available_hotkeys(store,legacy.hotkeys)).count(key));
#endif
  });
  test("every_setting_has_plain_language_help", [] {
    auto settings=default_settings(CapturePlatform::Windows);
    settings.hotkeys["folder:test"]={};
    for(auto platform:{CapturePlatform::Windows,CapturePlatform::MacOS,CapturePlatform::X11}) {
      Capabilities caps;caps.platform=platform;
      activate_locale("en");
      auto fields=settings_fields(settings,caps);
      activate_locale("ru");
      auto translated=settings_fields(settings,caps);
      activate_locale("en");
      CHECK(fields.size()==translated.size());
      for(std::size_t i=0;i<fields.size();++i)CHECK(fields[i].description!=translated[i].description);
      for(const auto &field:fields) {
        CHECK(!field.description.empty());
        CHECK(field.description!=field.label);
        if(field.group==SettingsGroup::Sounds)CHECK(field.enabled==(platform==CapturePlatform::Windows||platform==CapturePlatform::MacOS));
      }
    }
  });
  test("defaults_audit_and_platform_shortcuts", [] {
    auto s = default_settings(CapturePlatform::Windows);
    CHECK(settings_history(s).max_count == 30 &&
          settings_menu(s).folder_count == 10);
    CHECK(s.values.at("auto_paste") == "1" &&
          s.values.at("confirm_clear") == "1");
    CHECK(format_chord(*s.hotkeys.at("main")) == "Ctrl+Alt+V");
    CHECK(format_chord(
              *default_settings(CapturePlatform::MacOS).hotkeys.at("main")) ==
          "Shift+Super+V");
  });
  test("diagnostics_preference_is_ignored_and_removed_on_save", [] {
    for (auto platform : {CapturePlatform::Windows, CapturePlatform::MacOS,
                          CapturePlatform::X11}) {
      auto store = take(open_store(":memory:"));
      auto settings = default_settings(platform);
      CHECK(!settings.values.count("diagnostics"));
      CHECK(!edit_settings(settings, {{"diagnostics", "1"}}));
      settings.values["history_count"] = "47";
      CHECK(save_settings(store, settings));
      for (auto value : {"0", "1"}) {
        auto sql = std::string("INSERT INTO settings VALUES('t09.diagnostics','") + value + "')";
        CHECK(sqlite3_exec(store.connection(), sql.c_str(), nullptr, nullptr, nullptr) == SQLITE_OK);
        auto loaded = take(load_settings(store, platform));
        CHECK(loaded.values == settings.values);
        Capabilities caps;
        caps.platform = platform;
        for (const auto &field : settings_fields(loaded, caps))
          CHECK(field.key != "diagnostics");
        CHECK(save_settings(store, loaded));
        sqlite3_stmt *query = nullptr;
        CHECK(sqlite3_prepare_v2(store.connection(),
              "SELECT 1 FROM settings WHERE key='t09.diagnostics'", -1, &query, nullptr) == SQLITE_OK);
        CHECK(sqlite3_step(query) == SQLITE_DONE);
        sqlite3_finalize(query);
      }
    }
  });
  test("retired_tray_and_sound_styles_allow_existing_profiles", [] {
    auto store=take(open_store(":memory:"));auto settings=default_settings(CapturePlatform::Windows);
    CHECK(!settings.values.count("tray"));
    CHECK(save_settings(store,settings));
    CHECK(sqlite3_exec(store.connection(),"INSERT INTO settings VALUES('t09.tray','2'),('t09.sound_copy_style','1'),('t09.sound_paste_style','2')",nullptr,nullptr,nullptr)==SQLITE_OK);
    auto loaded=take(load_settings(store,CapturePlatform::Windows));
    CHECK(!loaded.values.count("tray"));
    CHECK(!loaded.values.count("sound_copy_style"));
    CHECK(!loaded.values.count("sound_paste_style"));
    for(auto& field:settings_fields(loaded,{}))CHECK(field.key!="tray");
    CHECK(save_settings(store,loaded));
    sqlite3_stmt* query=nullptr;
    CHECK(sqlite3_prepare_v2(store.connection(),"SELECT 1 FROM settings WHERE key IN ('t09.tray','t09.sound_copy_style','t09.sound_paste_style')",-1,&query,nullptr)==SQLITE_OK);
    CHECK(sqlite3_step(query)==SQLITE_DONE);sqlite3_finalize(query);
  });
  test("shortcut_labels_hide_internal_folder_ids", [] {
    auto store=take(open_store(":memory:"));
    CHECK(sqlite3_exec(store.connection(),"INSERT INTO snippet_folders VALUES('internal-id','Work',0)",nullptr,nullptr,nullptr)==SQLITE_OK);
    auto settings=take(load_settings(store,CapturePlatform::X11));
    Capabilities caps;caps.platform=CapturePlatform::X11;
    auto fields=settings_fields(settings,caps);
    bool folder=false,clear=false,editor=false;
    for(auto& field:fields){
      if(field.key=="hotkey:folder:internal-id"){CHECK(field.label=="Folder: Work");folder=true;}
      if(field.key=="hotkey:clear"){CHECK(field.label=="Clear History");clear=true;}
      if(field.key=="hotkey:editor"){CHECK(field.label=="Edit Snippets");editor=true;}
      if(field.key=="hotkey:main")CHECK(field.label=="Quick menu");
      if(field.key=="hotkey:history")CHECK(field.label=="Quick menu - alternate 1");
      CHECK(field.key!="hotkey:snippets");
    }
    CHECK(folder&&clear&&editor);
  });
  test("second_quick_shortcut_migrates_to_empty_primary", [] {
    auto store=take(open_store(":memory:"));auto settings=default_settings(CapturePlatform::Windows);
    CHECK(!settings.hotkeys.count("snippets"));
    settings.hotkeys["main"].reset();settings.hotkeys["snippets"]=take(parse_chord("Ctrl+B"));
    CHECK(save_settings(store,settings));
    auto loaded=take(load_settings(store,CapturePlatform::Windows));
    CHECK(!loaded.hotkeys.count("snippets"));
    CHECK(loaded.hotkeys.at("main")&&format_chord(*loaded.hotkeys.at("main"))=="Ctrl+B");
    CHECK(save_settings(store,loaded));
    loaded=take(load_settings(store,CapturePlatform::Windows));
    loaded.hotkeys["snippets"]=take(parse_chord("Ctrl+M"));
    CHECK(save_settings(store,loaded));
    auto preserved=take(load_settings(store,CapturePlatform::Windows));
    CHECK(format_chord(*preserved.hotkeys.at("main"))=="Ctrl+B");
    CHECK(!preserved.hotkeys.count("snippets"));
  });
  test("sound_defaults_ranges_and_legacy_profile", [] {
    auto store = take(open_store(":memory:"));
    auto s = default_settings(CapturePlatform::Windows);
    CHECK(s.values.at("sound_copy") == "0");
    CHECK(s.values.at("sound_paste") == "0");
    CHECK(s.values.at("sound_volume") == "25");
    s.values["history_count"] = "47";
    CHECK(save_settings(store, s));
    CHECK(sqlite3_exec(store.connection(),
        "DELETE FROM settings WHERE key IN ('t09.sound_copy','t09.sound_paste','t09.sound_pair','t09.sound_volume')",
        nullptr, nullptr, nullptr) == SQLITE_OK);
    auto old = take(load_settings(store));
    CHECK(old.values.at("history_count") == "47" && old.revision == 1);
    CHECK(old.values.at("sound_volume") == "25");
    for (auto value : {"-1", "101", "25.5", "01", "loud"}) {
      auto invalid = old;
      invalid.values["sound_volume"] = value;
      CHECK(!save_settings(store, invalid));
    }
    CHECK(old.values.at("sound_pair") == "0");
    CHECK(!edit_settings(old, {{"sound_pair", "3"}}));
    old.values["sound_pair"] = "2";
    old.values["sound_volume"] = "100";
    old.values["sound_copy"] = "0";
    CHECK(save_settings(store, old));
    CHECK(take(load_settings(store)).values.at("sound_pair") == "2");
    CHECK(take(load_settings(store)).values.at("sound_copy") == "0");
  });
  test("atomic_roundtrip_and_privacy_projection", [] {
    auto store = take(open_store(":memory:"));
    auto s = default_settings(CapturePlatform::X11);
    s.values["history_count"] = "3";
    s.values["concealed"] = "1";
    s.values["excluded"] = "app.one\napp.two";
    CHECK(save_settings(store, s));
    auto loaded = take(load_settings(store, CapturePlatform::X11));
    CHECK(settings_history(loaded).max_count == 3 &&
          settings_capture(loaded).ignore_concealed &&
          settings_capture(loaded).excluded_apps.size() == 2);
    CHECK(loaded.revision == 1);
    s.values["history_count"] = "4";
    auto stale = save_settings(store, s);
    CHECK(!stale && stale.error().code == ErrorCode::Busy);
    CHECK(settings_history(take(load_settings(store))).max_count == 3);
  });
  test("ranges_rejected_without_partial_write", [] {
    auto store = take(open_store(":memory:"));
    for (auto field :
         {"history_count", "folder_count", "title_characters",
          "tooltip_characters", "preview_width", "preview_height"}) {
      auto s = default_settings(CapturePlatform::X11);
      s.values[field] = "0";
      auto r = save_settings(store, s);
      CHECK(!r && r.error().code == ErrorCode::InvalidArgument);
      CHECK(take(load_settings(store)).revision == 0);
    }
    auto s = default_settings(CapturePlatform::X11);
    s.values["inline_count"] = "101";
    CHECK(!save_settings(store, s));
    s.values["inline_count"] = "0";
    s.values["history_count"] = "1000";
    CHECK(save_settings(store, s));
  });
  test("settings_cannot_unbind_or_duplicate_and_invalid_values", [] {
    auto s = default_settings(CapturePlatform::X11);
    s.hotkeys["settings"].reset();
    CHECK(!validate_settings(s));
    s = default_settings(CapturePlatform::X11);
    s.hotkeys["history"] = s.hotkeys["main"];
    CHECK(!validate_settings(s));
    s = default_settings(CapturePlatform::X11);
    s.values["concealed"] = "yes";
    CHECK(!validate_settings(s));
  });
  test("nine_groups_and_unknown_capability_disabled_reason", [] {
    auto fields = settings_fields(default_settings(CapturePlatform::X11), {});
    bool groups[9]{};
    for (auto &f : fields) {
      groups[unsigned(f.group)] = true;
      if (!f.enabled)
        CHECK(!f.reason.empty());
      if (f.key == "remote_macos" || f.key == "auto_paste")
        CHECK(!f.enabled && !f.reason.empty());
    }
    for (bool g : groups)
      CHECK(g);
  });
  test("corrupt_and_future_settings_not_silently_defaulted", [] {
    auto store = take(open_store(":memory:"));
    CHECK(sqlite3_exec(store.connection(),
                       "INSERT INTO settings VALUES('t09.schema','9')", nullptr,
                       nullptr, nullptr) == SQLITE_OK);
    auto r = load_settings(store);
    CHECK(!r && r.error().code == ErrorCode::Unsupported);
  });
  test("future_schema_save_does_not_overwrite_and_physical_meaning_roundtrip",
       [] {
         auto store = take(open_store(":memory:"));
         auto s = default_settings(CapturePlatform::X11);
         CHECK(sqlite3_exec(store.connection(),
                            "INSERT INTO settings VALUES('t09.schema','9')",
                            nullptr, nullptr, nullptr) == SQLITE_OK);
         auto result = save_settings(store, s);
         CHECK(!result && result.error().code == ErrorCode::Unsupported);
         CHECK(!load_settings(store));
         auto clean = take(open_store(":memory:"));
         s.hotkeys["main"] = take(parse_chord("@55:Ctrl+Alt+V"));
         CHECK(save_settings(clean, s));
         auto loaded = take(load_settings(clean));
         CHECK(loaded.hotkeys.at("main")->meaning == KeyMeaning::Physical &&
               loaded.hotkeys.at("main")->physical_code == 55);
       });
  test("count_prunes_now_types_do_not_erase_old_and_folder_route", [] {
    auto store = take(open_store(":memory:"));
    for (int i = 0; i < 4; ++i) {
      ClipboardSnapshot snap;
      snap.representations = {{0, "x11", "UTF8_STRING", CanonicalKind::Text,
                               Bytes{std::uint8_t('a' + i)}}};
      take(ingest(store, snap, {}, i));
    }
    auto s = default_settings(CapturePlatform::X11);
    s.values["history_count"] = "3";
    s.values["type_text"] = "0";
    CHECK(save_settings(store, s));
    CHECK(take(list_history(store)).size() == 3);
    CHECK(!settings_capture(take(load_settings(store))).enabled_kinds[0]);
    CHECK(sqlite3_exec(
              store.connection(),
              "INSERT INTO snippet_folders VALUES('f','Folder',0);INSERT INTO "
              "snippets VALUES('s','f','Snippet','body',0)",
              nullptr, nullptr, nullptr) == SQLITE_OK);
    auto menu = take(build_folder_menu(store, "f"));
    CHECK(menu.items.size() == 1 && menu.items[0].id == "s");
    CHECK(!build_folder_menu(store, "missing"));
  });
  return failed ? 1 : 0;
}
