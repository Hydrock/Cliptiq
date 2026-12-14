#include "cliptiq/snippet_vault.hpp"
#include "snippet_vault_db.hpp"
#ifdef CLIPTIQ_SNIPPET_VAULT
#include "cliptiq/snippet_crypto.hpp"
#include <mbedtls/platform_util.h>
#endif

namespace cliptiq {
namespace {
using namespace detail;

Error locked() { return {ErrorCode::ReadOnly, "Unlock encrypted snippets with the master password"}; }
Error unsupported() { return {ErrorCode::Unsupported, "Snippet encryption is unavailable"}; }

#ifdef CLIPTIQ_SNIPPET_VAULT
template<class T> T checked(Result<T> result) {
    if (!result) throw Failure{result.error()};
    return std::move(result.value());
}

struct Metadata {
    std::string id;
    Bytes envelope, verifier;
};

Metadata metadata(Store& store) {
    Statement row(store.connection(), "SELECT credential_id,envelope,verifier FROM snippet_vault WHERE id=1");
    if (!row.row()) throw Failure{{ErrorCode::Corrupt, "Missing snippet vault metadata"}};
    return {row.text(0), row.bytes(1), row.bytes(2)};
}

void erase_key(Bytes* value) {
    mbedtls_platform_zeroize(value->data(), value->size());
    delete value;
}

std::shared_ptr<const Bytes> secure_key(Bytes value) {
    return std::shared_ptr<const Bytes>(new Bytes(std::move(value)), erase_key);
}

constexpr std::string_view verifier_context = "vault verifier";
constexpr std::string_view verifier_text = "Cliptiq";

std::string hex(const Bytes& bytes) {
    constexpr char alphabet[] = "0123456789abcdef";
    std::string result;
    result.reserve(bytes.size() * 2);
    for (auto byte : bytes) {
        result.push_back(alphabet[byte >> 4]);
        result.push_back(alphabet[byte & 15]);
    }
    return result;
}

Result<void> checkpoint(sqlite3* db) {
    return guarded<void>([&]() -> Result<void> {
        Statement row(db, "PRAGMA wal_checkpoint(TRUNCATE)");
        if (!row.row() || row.number(0) != 0)
            return Error{ErrorCode::Busy, "Close other Cliptiq connections and retry the database checkpoint"};
        return {};
    });
}

Result<void> finish_migration(sqlite3* db) {
    return guarded<void>([&]() -> Result<void> {
        {
            Statement state(db, "SELECT cleanup_pending FROM snippet_vault WHERE id=1");
            if (!state.row()) return Error{ErrorCode::Corrupt, "Missing snippet vault metadata"};
            if (!state.number(0)) return {};
        }
        auto clean = checkpoint(db);
        if (!clean) return clean;
        exec(db, "VACUUM");
        clean = checkpoint(db);
        if (!clean) return clean;
        exec(db, "UPDATE snippet_vault SET cleanup_pending=0 WHERE id=1");
        return {};
    });
}
#endif
}

bool detail::snippets_protected(sqlite3* db) {
    Statement version(db, "PRAGMA user_version");
    return version.row() && version.number(0) == protected_snippet_schema;
}

std::string detail::read_snippet_content(Store& store, const Statement& row, int column,
                                         const std::string& id) {
    if (!row.is_blob(column)) {
        if (snippets_protected(store.connection()))
            throw Failure{{ErrorCode::Corrupt, "Protected snippet contains unencrypted text"}};
        return row.text(column);
    }
#ifdef CLIPTIQ_SNIPPET_VAULT
    auto key = store.snippet_key();
    if (!key) throw Failure{locked()};
    return checked(snippet_crypto::decrypt(*key, id, row.bytes(column)));
#else
    throw Failure{unsupported()};
#endif
}

void detail::bind_snippet_content(Store& store, Statement& write, int column,
                                  const std::string& id, std::string_view text) {
    if (!snippets_protected(store.connection())) {
        write.bind(column, std::string(text));
        return;
    }
#ifdef CLIPTIQ_SNIPPET_VAULT
    auto key = store.snippet_key();
    if (!key) throw Failure{locked()};
    write.bind(column, checked(snippet_crypto::encrypt(*key, id, text)));
#else
    throw Failure{unsupported()};
#endif
}

Result<SnippetVault> snippet_vault(Store& store) {
    return guarded<SnippetVault>([&]() -> Result<SnippetVault> {
        if (!snippets_protected(store.connection())) return SnippetVault{};
#ifdef CLIPTIQ_SNIPPET_VAULT
        return SnippetVault{metadata(store).id, bool(store.snippet_key())};
#else
        return unsupported();
#endif
    });
}

Result<void> protect_snippets(Store& store, std::string_view password) {
#ifdef CLIPTIQ_SNIPPET_VAULT
    return guarded<void>([&]() -> Result<void> {
        auto db = store.connection();
        if (snippets_protected(db)) return Error{ErrorCode::InvalidArgument, "Snippet encryption is already enabled"};
        auto key = secure_key(checked(snippet_crypto::generate_key()));
        auto envelope = checked(snippet_crypto::wrap_key(*key, password));
        auto verifier = checked(snippet_crypto::encrypt(*key, verifier_context, verifier_text));
        auto id = hex(checked(snippet_crypto::generate_key()));
        exec(db, "PRAGMA secure_delete=ON");
        {
            Transaction tx(db);
            if (snippets_protected(db)) return Error{ErrorCode::Busy, "Snippet encryption was enabled by another connection"};
            exec(db, R"SQL(
CREATE TABLE snippet_vault(id INTEGER PRIMARY KEY CHECK(id=1),credential_id TEXT NOT NULL,
                           envelope BLOB NOT NULL,verifier BLOB NOT NULL,
                           cleanup_pending INTEGER NOT NULL DEFAULT 1);
)SQL");
            Statement save(db, "INSERT INTO snippet_vault(id,credential_id,envelope,verifier) VALUES(1,?,?,?)");
            save.bind(1, id);
            save.bind(2, envelope);
            save.bind(3, verifier);
            save.done();
            std::optional<std::string> after;
            for (;;) {
                Statement next(db, after
                    ? "SELECT id,content FROM snippets WHERE id>? ORDER BY id LIMIT 1"
                    : "SELECT id,content FROM snippets ORDER BY id LIMIT 1");
                if (after) next.bind(1, *after);
                if (!next.row()) break;
                after = next.text(0);
                Statement update(db, "UPDATE snippets SET content=? WHERE id=?");
                update.bind(1, checked(snippet_crypto::encrypt(*key, *after, next.text(1))));
                update.bind(2, *after);
                update.done();
            }
            exec(db, R"SQL(
CREATE TRIGGER snippet_vault_insert BEFORE INSERT ON snippets WHEN typeof(new.content)!='blob' OR length(new.content)<28
BEGIN SELECT raise(ABORT,'Protected snippet requires encrypted content'); END;
CREATE TRIGGER snippet_vault_update BEFORE UPDATE OF content ON snippets WHEN typeof(new.content)!='blob' OR length(new.content)<28
BEGIN SELECT raise(ABORT,'Protected snippet requires encrypted content'); END;
PRAGMA user_version=4;
)SQL");
            revision(db);
            tx.commit();
        }
        auto cleaned = finish_migration(db);
        if (cleaned) store.set_snippet_key(std::move(key));
        return cleaned;
    });
#else
    return unsupported();
#endif
}

Result<void> change_snippet_password(Store& store, std::string_view current, std::string_view replacement) {
#ifdef CLIPTIQ_SNIPPET_VAULT
    return guarded<void>([&]() -> Result<void> {
        auto db = store.connection();
        if (!snippets_protected(db))
            return Error{ErrorCode::InvalidArgument, "Enable snippet encryption first."};
        auto info = metadata(store);
        auto raw = snippet_crypto::unwrap_key(info.envelope, current);
        if (!raw) return Error{raw.error().code, "The master password is incorrect or the vault is damaged"};
        auto key = secure_key(std::move(raw.value()));
        auto check = snippet_crypto::decrypt(*key, verifier_context, info.verifier);
        if (!check || check.value() != verifier_text) return locked();
        if (replacement.empty() || replacement == current)
            return Error{ErrorCode::InvalidArgument, "Choose a different, non-empty master password."};
        auto envelope = checked(snippet_crypto::wrap_key(*key, replacement));
        // Compare and swap so a concurrent password change cannot be overwritten.
        Statement update(db, "UPDATE snippet_vault SET envelope=? WHERE id=1 AND envelope=? AND verifier=?");
        update.bind(1, envelope);
        update.bind(2, info.envelope);
        update.bind(3, info.verifier);
        update.done();
        if (sqlite3_changes(db) != 1)
            return Error{ErrorCode::Busy, "The vault changed. Try again."};
        return {};
    });
#else
    return unsupported();
#endif
}

Result<void> unlock_snippets(Store& store, std::string_view password) {
#ifdef CLIPTIQ_SNIPPET_VAULT
    return guarded<void>([&]() -> Result<void> {
        if (!snippets_protected(store.connection()))
            return Error{ErrorCode::InvalidArgument, "Snippet encryption is disabled"};
        auto info = metadata(store);
        auto key = snippet_crypto::unwrap_key(info.envelope, password);
        if (!key) return Error{key.error().code, "The master password is incorrect or the vault is damaged"};
        auto unlocked = secure_key(std::move(key.value()));
        auto cleaned = finish_migration(store.connection());
        if (cleaned) store.set_snippet_key(std::move(unlocked));
        return cleaned;
    });
#else
    return unsupported();
#endif
}

Result<void> restore_snippet_access(Store& store, const SnippetCredentials& credentials) {
#ifdef CLIPTIQ_SNIPPET_VAULT
    return guarded<void>([&]() -> Result<void> {
        auto info = metadata(store);
        auto saved = checked(credentials.read(info.id));
        struct Wipe {
            std::string& value;
            ~Wipe() { mbedtls_platform_zeroize(value.data(), value.size()); }
        } wipe{saved};
        if (saved.size() != 64 || saved.find_first_not_of("0123456789abcdef") != std::string::npos)
            return Error{ErrorCode::Corrupt, "Invalid saved snippet key"};
        Bytes raw(32);
        for (std::size_t i = 0; i < raw.size(); ++i) {
            auto digit = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
            raw[i] = static_cast<std::uint8_t>(16 * digit(saved[2*i]) + digit(saved[2*i+1]));
        }
        auto key = secure_key(std::move(raw));
        auto check = snippet_crypto::decrypt(*key, verifier_context, info.verifier);
        if (!check || check.value() != verifier_text) return locked();
        auto cleaned = finish_migration(store.connection());
        if (cleaned) store.set_snippet_key(std::move(key));
        return cleaned;
    });
#else
    return unsupported();
#endif
}

Result<void> remember_snippet_access(Store& store, const SnippetCredentials& credentials) {
#ifdef CLIPTIQ_SNIPPET_VAULT
    return guarded<void>([&]() -> Result<void> {
        auto key = store.snippet_key();
        if (!key) return locked();
        auto encoded = hex(*key);
        auto result = credentials.write(metadata(store).id, encoded);
        mbedtls_platform_zeroize(encoded.data(), encoded.size());
        return result;
    });
#else
    return unsupported();
#endif
}
}
