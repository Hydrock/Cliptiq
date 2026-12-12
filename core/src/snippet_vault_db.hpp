#pragma once
#include "db.hpp"
#include <string_view>

namespace cliptiq::detail {
constexpr int protected_snippet_schema = 4;
constexpr int snippet_cipher_overhead = 28;
bool snippets_protected(sqlite3*);
std::string read_snippet_content(Store&, const Statement&, int, const std::string&);
void bind_snippet_content(Store&, Statement&, int, const std::string&, std::string_view);
}
