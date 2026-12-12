#include "../SnippetVaultDialog.hpp"
#include "cliptiq/locale.hpp"
#include <windows.h>

namespace cliptiq::native {
namespace {
constexpr int password_id = 101, confirm_id = 102, remember_id = 103, show_id = 104;
constexpr int max_password = 1024;

std::wstring wide(const std::string& text) {
    const int count = MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0);
    std::wstring result(count, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), result.data(), count);
    return result;
}

struct Dialog {
    bool setup;
    std::optional<VaultPassword> result;
    WPARAM password_mask = 0;
};

HWND control(HWND dialog, const wchar_t* type, const std::wstring& label, DWORD style,
             int id, int x, int y, int width, int height) {
    RECT geometry{x, y, x + width, y + height};
    MapDialogRect(dialog, &geometry);
    auto handle = CreateWindowExW(0, type, label.c_str(), WS_CHILD | WS_VISIBLE | style,
                                 geometry.left, geometry.top, geometry.right - geometry.left,
                                 geometry.bottom - geometry.top, dialog,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                 GetModuleHandleW(nullptr), nullptr);
    SendMessageW(handle, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
    return handle;
}

INT_PTR CALLBACK dialog_proc(HWND hwnd, UINT message, WPARAM command, LPARAM data) {
    if (message == WM_INITDIALOG) {
        auto state = reinterpret_cast<Dialog*>(data);
        SetWindowLongPtrW(hwnd, DWLP_USER, data);
        SetWindowTextW(hwnd, wide(tr("Snippet encryption")).c_str());
        const auto label = state->setup ? "Create a master password" : "Enter the master password";
        control(hwnd, L"STATIC", wide(tr(label)), 0, 0, 8, 8, 222, 14);
        auto field = control(hwnd, L"EDIT", L"", WS_BORDER | WS_TABSTOP | ES_PASSWORD | ES_AUTOHSCROLL,
                             password_id, 8, 22, 222, 14);
        SendMessageW(field, EM_SETLIMITTEXT, max_password, 0);
        state->password_mask = SendMessageW(field, EM_GETPASSWORDCHAR, 0, 0);
        int y = 44;
        if (state->setup) {
            control(hwnd, L"STATIC", wide(tr("Confirm master password")), 0, 0, 8, y, 222, 14);
            auto confirm = control(hwnd, L"EDIT", L"", WS_BORDER | WS_TABSTOP | ES_PASSWORD | ES_AUTOHSCROLL,
                                   confirm_id, 8, y + 14, 222, 14);
            SendMessageW(confirm, EM_SETLIMITTEXT, max_password, 0);
            y += 34;
            control(hwnd, L"STATIC", wide(tr("We recommend a long, unique passphrase.")),
                    SS_NOPREFIX, 0, 8, y, 222, 26);
            y += 28;
        }
        control(hwnd, L"BUTTON", wide(tr("Show password")), BS_AUTOCHECKBOX | WS_TABSTOP,
                show_id, 8, y, 222, 15);
        y += 18;
        control(hwnd, L"BUTTON", wide(tr("Remember on this computer")), BS_AUTOCHECKBOX | WS_TABSTOP,
                remember_id, 8, y, 222, 15);
        control(hwnd, L"BUTTON", wide(tr(state->setup ? "Encrypt snippets" : "Unlock snippets")),
                BS_DEFPUSHBUTTON | WS_TABSTOP, IDOK, 85, y + 24, 86, 16);
        control(hwnd, L"BUTTON", wide(tr("Cancel")), BS_PUSHBUTTON | WS_TABSTOP, IDCANCEL, 177, y + 24, 53, 16);
        SetFocus(field);
        return FALSE;
    }
    if (message == WM_CLOSE || (message == WM_COMMAND && LOWORD(command) == IDCANCEL)) {
        EndDialog(hwnd, IDCANCEL);
        return TRUE;
    }
    if (message == WM_COMMAND && LOWORD(command) == show_id) {
        auto state = reinterpret_cast<Dialog*>(GetWindowLongPtrW(hwnd, DWLP_USER));
        const auto mask = IsDlgButtonChecked(hwnd, show_id) == BST_CHECKED ? 0 : state->password_mask;
        for (auto id : {password_id, confirm_id}) {
            if (auto field = GetDlgItem(hwnd, id)) {
                SendMessageW(field, EM_SETPASSWORDCHAR, mask, 0);
                InvalidateRect(field, nullptr, TRUE);
            }
        }
        return TRUE;
    }
    if (message != WM_COMMAND || LOWORD(command) != IDOK) return FALSE;
    auto state = reinterpret_cast<Dialog*>(GetWindowLongPtrW(hwnd, DWLP_USER));
    wchar_t password[max_password + 1]{}, confirm[max_password + 1]{};
    const int length = GetDlgItemTextW(hwnd, password_id, password, max_password + 1);
    if (state->setup) GetDlgItemTextW(hwnd, confirm_id, confirm, max_password + 1);
    const bool matches = !state->setup || wcscmp(password, confirm) == 0;
    const int count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, password, length,
                                          nullptr, 0, nullptr, nullptr);
    if (matches && count > 0) {
        std::string value(count, '\0');
        WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, password, length,
                            value.data(), count, nullptr, nullptr);
        state->result = VaultPassword{std::move(value), IsDlgButtonChecked(hwnd, remember_id) == BST_CHECKED};
    }
    SecureZeroMemory(password, sizeof(password));
    SecureZeroMemory(confirm, sizeof(confirm));
    if (!state->result) {
        auto error = length && state->setup && !matches ? "The master passwords do not match."
                                                       : "Enter the master password";
        MessageBoxW(hwnd, wide(tr(error)).c_str(), L"Cliptiq", MB_OK | MB_ICONWARNING);
        return TRUE;
    }
    SetDlgItemTextW(hwnd, password_id, L"");
    if (state->setup) SetDlgItemTextW(hwnd, confirm_id, L"");
    EndDialog(hwnd, IDOK);
    return TRUE;
}
}

std::optional<VaultPassword> ask_vault_password(bool setup) {
    struct Template {
        DLGTEMPLATE info;
        WORD menu, window_class, title;
    };
    alignas(DWORD) Template layout{};
    layout.info.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER | DS_SETFOREGROUND;
    layout.info.cx = 238;
    layout.info.cy = setup ? 172 : 110;
    Dialog state{setup, {}};
    DialogBoxIndirectParamW(GetModuleHandleW(nullptr), &layout.info, GetActiveWindow(), dialog_proc,
                            reinterpret_cast<LPARAM>(&state));
    return std::move(state.result);
}

void show_vault_error(const std::string& error) {
    MessageBoxW(GetActiveWindow(), wide(error).c_str(), L"Cliptiq", MB_OK | MB_ICONWARNING);
}
}
