#include "cliptiq/editor.hpp"
#include "cliptiq/index.hpp"
#include "cliptiq/paste.hpp"
#include "cliptiq/snippet_sync.hpp"
#include "cliptiq/snippet_vault.hpp"
#include "cliptiq/snippets.hpp"
#include "lan/Secrets.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <thread>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include "cliptiq/settings.hpp"
#include "SnippetVaultDialog.hpp"
#endif

using namespace cliptiq;
namespace fs = std::filesystem;
constexpr auto edited = "new secret kept only in fixture 54116";

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)

template<class T> T take(Result<T> result) {
    if (!result) throw std::runtime_error(result.error().message);
    return std::move(result.value());
}
void take(Result<void> result) {
    if (!result) throw std::runtime_error(result.error().message);
}

struct TemporaryProfile {
    fs::path root = fs::temp_directory_path() / ("cliptiq-vault-test-" + take(lan::generate_key()));
    TemporaryProfile() {
        fs::create_directories(root / "source");
        fs::create_directories(root / "destination");
    }
    ~TemporaryProfile() { std::error_code ignored; fs::remove_all(root, ignored); }
};

struct CredentialFixture {
    std::map<std::string, std::string> keys;
    SnippetCredentials callbacks() {
        return {
            [this](const std::string& id) -> Result<std::string> {
                auto it = keys.find(id);
                if (it == keys.end()) return Error{ErrorCode::NotFound, "Missing local credential"};
                return it->second;
            },
            [this](const std::string& id, const std::string& key) -> Result<void> {
                keys[id] = key;
                return {};
            }
        };
    }
};

struct ClipboardFixture : ClipboardBackend {
    std::optional<ClipboardSnapshot> written;
    Capabilities capabilities() const override {
        Capabilities result;
        result.platform = CapturePlatform::X11;
        return result;
    }
    Result<ClipboardSnapshot> read_snapshot() override { return ClipboardSnapshot{}; }
    Result<std::string> write_snapshot(const ClipboardSnapshot& snapshot) override {
        written = snapshot;
        return std::string("sequence");
    }
    Result<void> start(CaptureCallback) override { return {}; }
    void stop() override {}
};

struct PasteFixture : PasteBackend {
    unsigned calls = 0;
    Result<void> dispatch(const TargetToken& target, Shortcut) override {
        CHECK(target == "destination");
        ++calls;
        return {};
    }
};

bool file_contains(const fs::path& path, const std::string& text) {
    std::ifstream file(path, std::ios::binary);
    std::string data((std::istreambuf_iterator<char>(file)), {});
    return data.find(text) != std::string::npos;
}

#ifdef _WIN32
void check_security_tab() {
    NativeSettings settings;
    bool opened = false;
    settings.snippet_security([&] { opened = true; });
    Capabilities caps;
    caps.platform = CapturePlatform::Windows;
    take(settings.show(default_settings(caps.platform), caps, [](Settings) { return Result<void>{}; }));
    auto window = reinterpret_cast<HWND>(settings.native_handle());
    auto navigation = GetDlgItem(window, 200);
    CHECK(navigation && SendMessageW(navigation, LB_GETCOUNT, 0, 0) == 10);
    wchar_t title[48]{};
    CHECK(SendMessageW(navigation, LB_GETTEXTLEN, 9, 0) == 8);
    CHECK(SendMessageW(navigation, LB_GETTEXT, 9, reinterpret_cast<LPARAM>(title)) == 8);
    CHECK(std::wstring_view(title) == L"Security");
    CHECK(SendMessageW(navigation, LB_SETCURSEL, 9, 0) == 9);
    SendMessageW(window, WM_COMMAND, MAKEWPARAM(200, LBN_SELCHANGE), reinterpret_cast<LPARAM>(navigation));
    HWND button = nullptr;
    for (auto page = GetWindow(window, GW_CHILD); page; page = GetWindow(page, GW_HWNDNEXT)) {
        auto candidate = GetDlgItem(page, 101);
        if (candidate && IsWindowVisible(candidate)) button = candidate;
    }
    CHECK(button);
    SendMessageW(GetParent(button), WM_COMMAND, MAKEWPARAM(101, BN_CLICKED), reinterpret_cast<LPARAM>(button));
    CHECK(opened);
}

SnippetCredentials windows_credentials() {
    return {
        [](const std::string& id) { return lan::read_secret("snippet-vault-" + id); },
        [](const std::string& id, const std::string& key) { return lan::write_secret("snippet-vault-" + id, key); }
    };
}

bool visibility_checked = false;
void CALLBACK enter_test_password(HWND, UINT, UINT_PTR timer, DWORD) {
    auto dialog = GetActiveWindow();
    if (!dialog) return;
    std::vector<HWND> fields;
    HWND remember = nullptr, show = nullptr;
    for (auto child = GetWindow(dialog, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        wchar_t type[32]{};
        GetClassNameW(child, type, 32);
        auto style = GetWindowLongPtrW(child, GWL_STYLE);
        if (wcscmp(type, L"Edit") == 0 && (style & ES_PASSWORD)) fields.push_back(child);
        if (wcscmp(type, L"Button") == 0 && (style & BS_TYPEMASK) == BS_AUTOCHECKBOX) {
            wchar_t label[64]{};
            GetWindowTextW(child, label, 64);
            if (std::wstring_view(label) == L"Remember on this computer") remember = child;
            if (std::wstring_view(label) == L"Show password") show = child;
        }
    }
    auto submit = GetDlgItem(dialog, IDOK);
    if (fields.empty() || !remember || !show || !submit) return;
    KillTimer(nullptr, timer);
    visibility_checked = true;
    auto check_mask = [&](bool masked) {
        for (auto field : fields)
            visibility_checked &= (SendMessageW(field, EM_GETPASSWORDCHAR, 0, 0) != 0) == masked;
    };
    for (auto field : fields) SetWindowTextW(field, L"x");
    check_mask(true);
    SendMessageW(show, BM_CLICK, 0, 0);
    check_mask(false);
    SendMessageW(show, BM_CLICK, 0, 0);
    check_mask(true);
    SendMessageW(remember, BM_SETCHECK, BST_CHECKED, 0);
    PostMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), reinterpret_cast<LPARAM>(submit));
}

void check_fresh_process(const fs::path& directory) {
    std::wstring exe(32768, L'\0');
    auto length = GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size()));
    CHECK(length && length < exe.size());
    exe.resize(length);
    auto command = L"\"" + exe + L"\" --restore-native";
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION child{};
    CHECK(CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr,
                         directory.c_str(), &startup, &child));
    CloseHandle(child.hThread);
    auto wait = WaitForSingleObject(child.hProcess, 15000);
    DWORD result = 1;
    GetExitCodeProcess(child.hProcess, &result);
    if (wait == WAIT_TIMEOUT) TerminateProcess(child.hProcess, 1);
    CloseHandle(child.hProcess);
    CHECK(wait == WAIT_OBJECT_0 && result == 0);
}
#endif

int main(int argc, char** argv) try {
#ifdef _WIN32
    if (argc == 2 && std::string_view(argv[1]) == "--restore-native") {
        auto reopened = take(open_store("history.sqlite3"));
        take(restore_snippet_access(reopened, windows_credentials()));
        auto headers = take(list_snippet_headers(reopened));
        CHECK(headers.size() == 1 && take(get_snippet(reopened, headers.front().id)).content == edited);
        return 0;
    }
#endif
    TemporaryProfile profile;
    auto source = profile.root / "source/history.sqlite3";
    auto destination = profile.root / "destination/history.sqlite3";
    const std::string password = "x";
    const std::string original = "old secret kept only in fixture 89042";
    SnippetId id;
    FolderId folder;
    CredentialFixture source_keys, destination_keys;
    {
        auto store = take(open_store(source.u8string()));
        folder = take(create_folder(store, "Secrets"));
        Snippet snippet;
        snippet.folder_id = folder;
        snippet.title = "Portable";
        snippet.content = original;
        id = take(save_snippet(store, snippet));
        take(lan::initialize_snippet_sync(store, "source"));
        CHECK(take(lan::next_snippet_sync(store, 0)));
        auto index = take(prepare_index_namespace(store));
        auto indexed = rebuild_index(store, index, take(data_revision(store)));
        if (indexed) CHECK(!take(search_index(store, index, "89042")).empty());
        else CHECK(indexed.error().code == ErrorCode::Unsupported);
        take(protect_snippets(store, password));
        CHECK(take(get_snippet(store, id)).content == original);
        take(remember_snippet_access(store, source_keys.callbacks()));
        CHECK(!take(lan::next_snippet_sync(store, 0)));
        CHECK(!file_contains(source, original));
        CHECK(!file_contains(source.u8string() + "-wal", original));
        if (indexed) {
            CHECK(!fs::exists(fs::u8path(index)));
            take(rebuild_index(store, index, take(data_revision(store))));
            CHECK(take(search_index(store, index, "89042")).empty());
        }
        SnippetEditorSession editor(store);
        take(editor.reload());
        take(editor.select(SnippetItemId{SnippetItemKind::Snippet, id}));
        take(editor.background_saves());
        take(editor.queue_content(edited));
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (editor.saving() && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            take(editor.poll_saves());
        }
        CHECK(!editor.saving() && take(get_snippet(store, id)).content == edited);
    }
    CHECK(!file_contains(source, original));
    CHECK(!file_contains(source, edited));
    fs::copy_file(source, destination);
    {
        auto moved = take(open_store(destination.u8string()));
        CHECK(!restore_snippet_access(moved, destination_keys.callbacks()));
        CHECK(!get_snippet(moved, id));
        SelectionIntent intent;
        intent.command = {MenuAction::SelectSnippet, id, take(data_revision(moved)), {"destination"}};
        ClipboardFixture clipboard;
        PasteFixture paste;
        CHECK(!execute_selection(moved, intent, clipboard, paste));
        CHECK(!clipboard.written && paste.calls == 0);
        CHECK(!unlock_snippets(moved, "wrong password"));
        take(unlock_snippets(moved, password));
        take(remember_snippet_access(moved, destination_keys.callbacks()));
        intent.command.invocation.copy_only = true;
        CHECK(take(execute_selection(moved, intent, clipboard, paste)).status == SelectionStatus::Copied);
        CHECK(clipboard.written && clipboard.written->flags.concealed == Flag::Yes && paste.calls == 0);
        auto payload = clipboard.written->representations.front().data;
        CHECK(std::string(payload.begin(), payload.end()) == edited);
    }
    {
        auto reopened = take(open_store(destination.u8string()));
        take(restore_snippet_access(reopened, destination_keys.callbacks()));
        CHECK(take(get_snippet(reopened, id)).content == edited);
        SelectionIntent intent;
        intent.command = {MenuAction::SelectSnippet, id, take(data_revision(reopened)), {"destination"}};
        ClipboardFixture clipboard;
        PasteFixture paste;
        CHECK(take(execute_selection(reopened, intent, clipboard, paste)).status == SelectionStatus::Dispatched);
        CHECK(paste.calls == 1);
        auto payload = clipboard.written->representations.front().data;
        CHECK(std::string(payload.begin(), payload.end()) == edited);
    }
#ifdef _WIN32
    check_security_tab();
    {
        auto timer = SetTimer(nullptr, 0, 50, enter_test_password);
        CHECK(timer);
        auto input = native::ask_vault_password(true);
        KillTimer(nullptr, timer);
        CHECK(visibility_checked && input && input->password == password);
    }
    {
        auto moved = take(open_store(destination.u8string()));
        auto ref = "snippet-vault-" + take(snippet_vault(moved)).credential_id;
        struct RemoveCredential {
            std::string ref;
            ~RemoveCredential() { lan::erase_secret(ref); }
        } cleanup{ref};
        auto native = windows_credentials();
        CHECK(!restore_snippet_access(moved, native));
        auto timer = SetTimer(nullptr, 0, 50, enter_test_password);
        CHECK(timer);
        auto prompted = prompt_snippet_vault(moved, native);
        KillTimer(nullptr, timer);
        CHECK(take(std::move(prompted)));
        CHECK(visibility_checked);
        check_fresh_process(destination.parent_path());
    }
#endif
    {
        auto store = take(open_store(destination.u8string()));
        const auto next = "new master password 123";
        CHECK(!change_snippet_password(store, "incorrect", next));
        CHECK(!change_snippet_password(store, password, ""));
        CHECK(!change_snippet_password(store, password, password));
        take(unlock_snippets(store, password));
        take(change_snippet_password(store, password, next));
        CHECK(take(get_snippet(store, id)).content == edited);
    }
    {
        auto store = take(open_store(destination.u8string()));
        CHECK(!unlock_snippets(store, password));
        CHECK(!get_snippet(store, id));
        take(unlock_snippets(store, "new master password 123"));
        CHECK(take(get_snippet(store, id)).content == edited);
    }
    {
        auto store = take(open_store(destination.u8string()));
        take(restore_snippet_access(store, destination_keys.callbacks()));
        CHECK(take(get_snippet(store, id)).content == edited);
    }
    std::cout << "Migration, locked access, clipboard, and per-computer unlock passed\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
