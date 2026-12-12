#include "cliptiq/snippet_crypto.hpp"
#include "lan/CryptoRuntime.hpp"
#include <mbedtls/gcm.h>
#include <mbedtls/pkcs5.h>
#include <mbedtls/platform_util.h>
#include <psa/crypto.h>

namespace cliptiq::snippet_crypto {
namespace {
constexpr std::size_t key_size = 32, salt_size = 16, nonce_size = 12, tag_size = 16;
constexpr std::size_t overhead = nonce_size + tag_size;
constexpr unsigned iterations_v1 = 600000;
constexpr std::string_view envelope_context = "Cliptiq snippet key v1";
constexpr std::string_view body_context = "Cliptiq snippet body v1:";

const unsigned char* bytes(std::string_view text) {
    return reinterpret_cast<const unsigned char*>(text.data());
}

Error crypto_error() { return {ErrorCode::Io, "Snippet cryptography failed"}; }
Error invalid_record() { return {ErrorCode::Corrupt, "Snippet data could not be authenticated"}; }

bool random_bytes(unsigned char* output, std::size_t size) {
    return lan::initialize_crypto_runtime() && psa_generate_random(output, size) == PSA_SUCCESS;
}

struct Wipe {
    Bytes& buffer;
    ~Wipe() { mbedtls_platform_zeroize(buffer.data(), buffer.size()); }
};

struct Gcm {
    mbedtls_gcm_context context;
    Gcm() { mbedtls_gcm_init(&context); }
    ~Gcm() { mbedtls_gcm_free(&context); }
};

Result<Bytes> seal(const Bytes& key, std::string_view associated_data,
                   const unsigned char* plaintext, std::size_t size) {
    if (key.size() != key_size) return crypto_error();
    Bytes result(overhead + size);
    if (!random_bytes(result.data(), nonce_size)) return crypto_error();
    Gcm gcm;
    if (mbedtls_gcm_setkey(&gcm.context, MBEDTLS_CIPHER_ID_AES, key.data(), 256) != 0 ||
        mbedtls_gcm_crypt_and_tag(&gcm.context, MBEDTLS_GCM_ENCRYPT, size,
                                  result.data(), nonce_size, bytes(associated_data),
                                  associated_data.size(), plaintext, result.data() + overhead,
                                  tag_size, result.data() + nonce_size) != 0)
        return crypto_error();
    return result;
}

Result<Bytes> open(const Bytes& key, std::string_view associated_data,
                   const unsigned char* record, std::size_t size) {
    if (key.size() != key_size || size < overhead) return invalid_record();
    if (!lan::initialize_crypto_runtime()) return crypto_error();
    Bytes plaintext(size - overhead);
    Gcm gcm;
    if (mbedtls_gcm_setkey(&gcm.context, MBEDTLS_CIPHER_ID_AES, key.data(), 256) != 0)
        return crypto_error();
    if (mbedtls_gcm_auth_decrypt(&gcm.context, plaintext.size(), record, nonce_size,
                                 bytes(associated_data), associated_data.size(),
                                 record + nonce_size, tag_size, record + overhead,
                                 plaintext.data()) != 0) {
        mbedtls_platform_zeroize(plaintext.data(), plaintext.size());
        return invalid_record();
    }
    return plaintext;
}

int derive(std::string_view password, const unsigned char* salt, Bytes& output) {
    if (!lan::initialize_crypto_runtime()) return -1;
    return mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA256, bytes(password), password.size(),
                                        salt, salt_size, iterations_v1, key_size, output.data());
}
}

Result<Bytes> generate_key() {
    Bytes key(key_size);
    if (!random_bytes(key.data(), key.size())) return crypto_error();
    return key;
}

Result<Bytes> wrap_key(const Bytes& key, std::string_view password) {
    if (key.size() != key_size || password.empty())
        return Error{ErrorCode::InvalidArgument, "A snippet encryption key and password are required"};
    Bytes envelope(1 + salt_size);
    envelope[0] = 1;
    auto* salt = envelope.data() + 1;
    Bytes wrapping_key(key_size);
    Wipe wipe{wrapping_key};
    if (!random_bytes(salt, salt_size) || derive(password, salt, wrapping_key) != 0)
        return crypto_error();
    auto record = seal(wrapping_key, envelope_context, key.data(), key.size());
    if (!record) return record.error();
    envelope.insert(envelope.end(), record.value().begin(), record.value().end());
    return envelope;
}

Result<Bytes> unwrap_key(const Bytes& envelope, std::string_view password) {
    if (envelope.size() != 1 + salt_size + overhead + key_size || envelope[0] != 1)
        return invalid_record();
    Bytes wrapping_key(key_size);
    Wipe wipe{wrapping_key};
    if (derive(password, envelope.data() + 1, wrapping_key) != 0) return crypto_error();
    return open(wrapping_key, envelope_context, envelope.data() + 1 + salt_size, overhead + key_size);
}

Result<Bytes> encrypt(const Bytes& key, std::string_view snippet_id, std::string_view text) {
    auto context = std::string(body_context).append(snippet_id);
    return seal(key, context, bytes(text), text.size());
}

Result<std::string> decrypt(const Bytes& key, std::string_view snippet_id, const Bytes& ciphertext) {
    auto context = std::string(body_context).append(snippet_id);
    auto plaintext = open(key, context, ciphertext.data(), ciphertext.size());
    if (!plaintext) return plaintext.error();
    Wipe wipe{plaintext.value()};
    return std::string(plaintext.value().begin(), plaintext.value().end());
}
}
