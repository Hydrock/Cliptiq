#pragma once
#include "lan.hpp"

namespace cliptiq::lan {
constexpr std::size_t max_snippet_sync_frame = 1024 * 1024 + 8 * 1024;
struct SnippetSyncFrame {
  std::int64_t cursor;
  Bytes bytes;
};

Result<void> initialize_snippet_sync(Store &, const std::string &device);
Result<std::optional<SnippetSyncFrame>> next_snippet_sync(Store &, std::int64_t cursor);
Result<bool> accept_snippet_sync(Store &, const Bytes &);
}
