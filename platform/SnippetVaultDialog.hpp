#pragma once
#include "cliptiq/snippet_vault.hpp"
#include <optional>

namespace cliptiq {
// Prompts on the UI thread and applies the password only to the selected store.
Result<bool> prompt_snippet_vault(Store&, const SnippetCredentials&);
namespace native {
#ifdef __APPLE__
void prompt_password_change(Store&);
#endif
struct VaultPassword {
    std::string password;
    bool remember = false;
};
std::optional<VaultPassword> ask_vault_password(bool setup);
void show_vault_error(const std::string&);
}
}
