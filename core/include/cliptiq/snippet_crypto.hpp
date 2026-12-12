#pragma once
#include "cliptiq/types.hpp"
#include <string_view>

namespace cliptiq::snippet_crypto {
Result<Bytes> generate_key();
Result<Bytes> wrap_key(const Bytes& key, std::string_view password);
Result<Bytes> unwrap_key(const Bytes& envelope, std::string_view password);
Result<Bytes> encrypt(const Bytes& key, std::string_view snippet_id, std::string_view text);
Result<std::string> decrypt(const Bytes& key, std::string_view snippet_id, const Bytes& ciphertext);
}
