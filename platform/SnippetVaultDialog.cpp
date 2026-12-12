#include "SnippetVaultDialog.hpp"
#include "cliptiq/locale.hpp"
#include <mbedtls/platform_util.h>

namespace cliptiq {
Result<bool> prompt_snippet_vault(Store& store, const SnippetCredentials& credentials) {
    auto state = snippet_vault(store);
    if (!state) return state.error();
    const bool setup = state.value().credential_id.empty();
    for (;;) {
        auto input = native::ask_vault_password(setup);
        if (!input) return false;
        auto opened = setup ? protect_snippets(store, input->password)
                            : unlock_snippets(store, input->password);
        mbedtls_platform_zeroize(input->password.data(), input->password.size());
        if (!opened) {
            native::show_vault_error(tr(opened.error().message));
            if (!setup && opened.error().code == ErrorCode::Corrupt) continue;
            return opened.error();
        }
        if (input->remember) {
            auto saved = remember_snippet_access(store, credentials);
            if (!saved)
                native::show_vault_error(tr("The key could not be saved on this computer. Snippets are unlocked for this session."));
        }
        return true;
    }
}
}
