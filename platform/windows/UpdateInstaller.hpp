#pragma once
#include <filesystem>
#include <string>

namespace cliptiq::windows_update {
constexpr size_t max_size = 5 * 1024 * 1024;
std::filesystem::path installation();
std::wstring release_notes(const std::string& tag, const std::string& installed);
bool verify(const std::string& asset, const std::string& bytes, const std::string& signature);
bool replace_and_restart(const std::filesystem::path& exe, const std::string& bytes);
struct Pending {
  std::string asset, bytes, signature;
};
inline Pending pending;
}
