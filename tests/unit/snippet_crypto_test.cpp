#include "cliptiq/snippet_crypto.hpp"
#include <iostream>

int main() {
    using namespace cliptiq::snippet_crypto;
    auto key = generate_key();
    if (!key) return 1;
    auto envelope = wrap_key(key.value(), "correct horse portable battery");
    if (!envelope) return 2;
    auto moved_key = unwrap_key(envelope.value(), "correct horse portable battery");
    if (!moved_key) return 3;
    if (unwrap_key(envelope.value(), "wrong password")) return 4;
    auto damaged = envelope.value();
    damaged.back() ^= 1;
    if (unwrap_key(damaged, "correct horse portable battery")) return 5;

    auto first = encrypt(key.value(), "snippet-id", "secret");
    auto second = encrypt(key.value(), "snippet-id", "secret");
    if (!first || !second || first.value() == second.value()) return 6;
    auto text = decrypt(moved_key.value(), "snippet-id", first.value());
    if (!text || text.value() != "secret") return 7;
    if (decrypt(moved_key.value(), "another-id", first.value())) return 8;
    first.value().back() ^= 1;
    if (decrypt(moved_key.value(), "snippet-id", first.value())) return 9;
    auto empty = encrypt(key.value(), "empty", "");
    if (!empty) return 10;
    auto empty_text = decrypt(moved_key.value(), "empty", empty.value());
    if (!empty_text || !empty_text.value().empty()) return 11;
    std::cout << "Snippet encryption checks passed\n";
}
