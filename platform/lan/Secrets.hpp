#pragma once
#include "cliptiq/types.hpp"
namespace cliptiq::lan {
inline bool snippet_credential(const std::string& ref) {
    return ref.rfind("snippet-vault-", 0) == 0;
}
Result<std::string> read_secret(const std::string& ref);
Result<void> write_secret(const std::string& ref, const std::string& key64hex);
Result<void> erase_secret(const std::string& ref);
Result<std::string> generate_key();
}
