#pragma once
#include <filesystem>
#include <string>

namespace cliptiq::windows_update {
constexpr size_t max_size = 5 * 1024 * 1024;
std::filesystem::path installation();
bool verify(const std::string& asset, const std::string& bytes, const std::string& signature);
bool replace_and_restart(const std::filesystem::path& exe, const std::string& bytes);
struct Pending {
  std::string asset, bytes, signature;
};
inline Pending pending;
}
