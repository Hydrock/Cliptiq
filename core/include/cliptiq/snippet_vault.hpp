#pragma once
#include "storage.hpp"
#include <functional>
#include <string_view>

namespace cliptiq {
struct SnippetVault {
    std::string credential_id;
    bool unlocked = false;
};

struct SnippetCredentials {
    std::function<Result<std::string>(const std::string&)> read;
    std::function<Result<void>(const std::string&, const std::string&)> write;
};

Result<SnippetVault> snippet_vault(Store&);
Result<void> protect_snippets(Store&, std::string_view password);
Result<void> change_snippet_password(Store&, std::string_view current, std::string_view replacement);
Result<void> unlock_snippets(Store&, std::string_view password);
Result<void> restore_snippet_access(Store&, const SnippetCredentials&);
Result<void> remember_snippet_access(Store&, const SnippetCredentials&);
}
