#include "db.hpp"
namespace cliptiq {
struct Store::Impl {sqlite3* db;Limits limits;std::shared_ptr<const Bytes> snippet_key;~Impl(){sqlite3_close_v2(db);}};
Store::Store(sqlite3* db, Limits limits):impl_(new Impl{db,limits}){}
Store::~Store()=default;
Store::Store(Store&&) noexcept=default;
Store& Store::operator=(Store&&) noexcept=default;
sqlite3* Store::connection() const{return impl_->db;}
const Limits& Store::limits() const{return impl_->limits;}
std::shared_ptr<const Bytes> Store::snippet_key() const{return impl_->snippet_key;}
void Store::set_snippet_key(std::shared_ptr<const Bytes> key){impl_->snippet_key=std::move(key);}
Result<Store> open_store(const std::string& path,Limits limits){return detail::guarded<Store>([&]()->Result<Store>{
 if(path.empty()||path.find('\0')!=std::string::npos)detail::invalid("invalid database path");
 if(!limits.representation_bytes||limits.representation_bytes>32ull*1024*1024||!limits.entry_bytes||limits.entry_bytes>64ull*1024*1024||!limits.history_bytes||limits.history_bytes>256ull*1024*1024||!limits.max_representations||limits.max_representations>4096)detail::invalid("limits exceed hard ceilings or are zero");
 sqlite3* raw=nullptr;int rc=sqlite3_open_v2(path.c_str(),&raw,SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE|SQLITE_OPEN_FULLMUTEX,nullptr);
 std::unique_ptr<sqlite3,decltype(&sqlite3_close_v2)> owner(raw,sqlite3_close_v2);
 if(rc!=SQLITE_OK)throw detail::Failure{detail::db_error(raw,rc)};
 detail::check(raw,sqlite3_create_module(raw,"fts5",nullptr,nullptr));
 detail::check(raw,sqlite3_create_module(raw,"fts5vocab",nullptr,nullptr));
 sqlite3_extended_result_codes(raw,1);sqlite3_busy_timeout(raw,1000);sqlite3_limit(raw,SQLITE_LIMIT_LENGTH,65*1024*1024);
 detail::exec(raw,"PRAGMA foreign_keys=ON; PRAGMA trusted_schema=OFF");
 std::int64_t v,aid;
 {detail::Statement version(raw,"PRAGMA user_version");version.row();v=version.number(0);
 detail::Statement app(raw,"PRAGMA application_id");app.row();aid=app.number(0);}
#ifdef CLIPTIQ_SNIPPET_VAULT
 if(v<0||v>4)return Error{ErrorCode::Unsupported,"unsupported database schema version"};
#else
 if(v<0||v>3)return Error{ErrorCode::Unsupported,"unsupported database schema version"};
#endif
 if(v!=0&&aid!=0x43544951)return Error{ErrorCode::Corrupt,"database application identity mismatch"};
 if(v==0){
  {detail::Statement tables(raw,"SELECT count(*) FROM sqlite_schema WHERE name NOT LIKE 'sqlite_%'");tables.row();
  if(tables.number(0)!=0)return Error{ErrorCode::Unsupported,"refusing to initialize a nonempty foreign database"};}
  detail::exec(raw,"PRAGMA journal_mode=WAL");
  detail::Transaction tx(raw);
  detail::exec(raw,R"SQL(
CREATE TABLE store_state(id INTEGER PRIMARY KEY CHECK(id=1),data_revision INTEGER NOT NULL DEFAULT 0,cleanup_interval INTEGER NOT NULL DEFAULT 0,cleanup_last INTEGER);
INSERT INTO store_state(id) VALUES(1);
CREATE TABLE history(id TEXT PRIMARY KEY,digest TEXT NOT NULL,created_ms INTEGER NOT NULL,used_ms INTEGER NOT NULL,payload_bytes INTEGER NOT NULL CHECK(payload_bytes>=0),sequence_token TEXT NOT NULL,source_app TEXT,source_confidence INTEGER NOT NULL,transient INTEGER NOT NULL,concealed INTEGER NOT NULL,remote INTEGER NOT NULL,ocr_text TEXT,ocr_state INTEGER);
CREATE INDEX history_digest ON history(digest);
CREATE INDEX history_created ON history(created_ms);
CREATE INDEX history_used ON history(used_ms);
CREATE TABLE representations(entry_id TEXT NOT NULL REFERENCES history(id) ON DELETE CASCADE,ordinal INTEGER NOT NULL,item_index INTEGER NOT NULL,platform TEXT NOT NULL,native_type TEXT NOT NULL,kind INTEGER NOT NULL,data BLOB NOT NULL,text_encoding INTEGER NOT NULL DEFAULT 0,PRIMARY KEY(entry_id,ordinal));
CREATE TABLE history_assets(entry_id TEXT NOT NULL REFERENCES history(id) ON DELETE CASCADE,kind TEXT NOT NULL,data BLOB NOT NULL,PRIMARY KEY(entry_id,kind));
CREATE TABLE snippet_folders(id TEXT PRIMARY KEY,title TEXT NOT NULL,position INTEGER NOT NULL);
CREATE TABLE snippets(id TEXT PRIMARY KEY,folder_id TEXT REFERENCES snippet_folders(id),title TEXT NOT NULL,content TEXT NOT NULL,position INTEGER NOT NULL);
CREATE TABLE settings(key TEXT PRIMARY KEY,value BLOB NOT NULL);
PRAGMA application_id=1129597265;
PRAGMA user_version=1;
)SQL");tx.commit();
 }else detail::exec(raw,"PRAGMA journal_mode=WAL");
 if(v<2){detail::Transaction migration(raw);detail::exec(raw,R"SQL(
CREATE TABLE snippet_folder_states(id TEXT PRIMARY KEY REFERENCES snippet_folders(id) ON DELETE CASCADE,enabled INTEGER NOT NULL CHECK(enabled IN(0,1)),revision INTEGER NOT NULL CHECK(revision>=0));
CREATE TABLE snippet_states(id TEXT PRIMARY KEY REFERENCES snippets(id) ON DELETE CASCADE,enabled INTEGER NOT NULL CHECK(enabled IN(0,1)),revision INTEGER NOT NULL CHECK(revision>=0));
PRAGMA user_version=2;
)SQL");migration.commit();}
 if(v<3){detail::Transaction migration(raw);detail::exec(raw,R"SQL(
CREATE TABLE lan_state(id INTEGER PRIMARY KEY CHECK(id=1),config BLOB NOT NULL,revision INTEGER NOT NULL DEFAULT 0,sequence INTEGER NOT NULL DEFAULT 0);
INSERT INTO lan_state(id,config) VALUES(1,x'');
CREATE TABLE lan_origins(device_id TEXT PRIMARY KEY,highwater INTEGER NOT NULL);
CREATE TABLE lan_seen(origin TEXT NOT NULL,event_id TEXT NOT NULL,PRIMARY KEY(origin,event_id));
CREATE TABLE lan_entry_origins(entry_id TEXT PRIMARY KEY REFERENCES history(id) ON DELETE CASCADE,device_id TEXT NOT NULL,peer_name TEXT NOT NULL,event_id TEXT NOT NULL);
PRAGMA user_version=3;
)SQL");migration.commit();}
 detail::Statement integrity(raw,"PRAGMA quick_check");if(!integrity.row()||integrity.text(0)!="ok")return Error{ErrorCode::Corrupt,"database integrity check failed"};
 detail::Statement state(raw,"SELECT data_revision,cleanup_interval,cleanup_last FROM store_state WHERE id=1");if(!state.row())return Error{ErrorCode::Corrupt,"missing store state"};
 if(v==4){
  detail::Statement vault(raw,"SELECT 1 FROM snippet_vault WHERE id=1 AND length(credential_id)=64 AND typeof(envelope)='blob' AND typeof(verifier)='blob' AND cleanup_pending IN (0,1)");
  if(!vault.row())return Error{ErrorCode::Corrupt,"invalid snippet vault metadata"};
 }
 sqlite3_db_config(raw,SQLITE_DBCONFIG_DEFENSIVE,1,nullptr);
 detail::invalidate_companion(raw);
 Store result(raw,limits);owner.release();return result;
});}
Result<std::uint64_t> data_revision(Store& s){return detail::guarded<std::uint64_t>([&]()->Result<std::uint64_t>{detail::Statement q(s.connection(),"SELECT data_revision FROM store_state WHERE id=1");if(!q.row())return Error{ErrorCode::Corrupt,"missing store state"};return static_cast<std::uint64_t>(q.number(0));});}
Result<void> compact_store(Store& s){return detail::guarded<void>([&]()->Result<void>{detail::exec(s.connection(),"PRAGMA wal_checkpoint(TRUNCATE); VACUUM");return {};});}
}
