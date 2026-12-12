#include "cliptiq/snippet_sync.hpp"
#include "snippet_text.hpp"
#include "snippet_vault_db.hpp"
#include <algorithm>
#include <climits>
#include <tuple>

namespace cliptiq::lan {
namespace {
using namespace detail;
constexpr std::int64_t max_clock = INT64_MAX / 2;
constexpr std::size_t text_limit = 1024 * 1024;

// The clock and origin resolve edits to the same item. The local sequence
// lets each connection page through changed items, including incoming edits.
struct Record {
  std::int64_t kind, clock, position;
  bool deleted, enabled;
  std::string id, origin, folder, title, content;
};

constexpr const char *records = R"SQL(
SELECT m.kind,m.clock,m.id,m.origin,m.deleted,
       CASE WHEN m.kind=0 THEN f.title ELSE s.title END,
       coalesce(f.position,s.position,0),coalesce(fs.enabled,ss.enabled,1),
       s.folder_id,s.content,m.sequence
FROM snippet_sync_items m
LEFT JOIN snippet_folders f ON m.kind=0 AND m.id=f.id
LEFT JOIN snippets s ON m.kind=1 AND m.id=s.id
LEFT JOIN snippet_folder_states fs ON f.id=fs.id
LEFT JOIN snippet_states ss ON s.id=ss.id
)SQL";

Record read(Statement &q) {
  return {q.number(0),q.number(1),q.number(6),q.number(4)!=0,q.number(7)!=0,
          q.text(2),q.text(3),q.text(8),q.text(5),q.text(9)};
}

void put(Bytes &wire, std::uint64_t number, unsigned length) {
  while (length) wire.push_back(static_cast<std::uint8_t>(number >> (8 * --length)));
}
void put(Bytes &wire, const std::string &value) {
  put(wire,value.size(),4);
  wire.insert(wire.end(),value.begin(),value.end());
}
void encode(Bytes &wire, const Record &record) {
  put(wire,record.kind,1);
  put(wire,record.clock,8);
  put(wire,record.position,4);
  put(wire,record.deleted,1);
  put(wire,record.enabled,1);
  for (const auto *field : {&record.id,&record.origin,&record.folder,&record.title,&record.content})
    put(wire,*field);
}

struct Reader {
  const Bytes &wire;
  std::size_t offset=0;
  std::uint64_t number(unsigned length) {
    if (length>wire.size()-offset) invalid("Truncated snippet sync frame");
    std::uint64_t value=0;
    while (length--) value=(value<<8)|wire[offset++];
    return value;
  }
  bool flag() {
    auto value=number(1);
    if (value>1) invalid("Invalid snippet sync flag");
    return value!=0;
  }
  std::string text(std::size_t limit) {
    auto length=number(4);
    if (length>limit || length>wire.size()-offset) invalid("Invalid snippet sync text length");
    std::string value(wire.begin()+offset,wire.begin()+offset+length);
    offset+=static_cast<std::size_t>(length);
    validate_snippet_text(value,limit);
    return value;
  }
  Record record() {
    auto kind=number(1), clock=number(8), position=number(4);
    if (kind>1 || !clock || clock>=max_clock || position>=10000)
      invalid("Invalid snippet sync version or position");
    Record item{std::int64_t(kind),std::int64_t(clock),std::int64_t(position),
                flag(),flag(),text(1024),text(128),text(1024),text(1024),text(text_limit)};
    if (item.id.empty() || item.origin.empty() ||
        (!item.deleted && (item.kind==1)!=!item.folder.empty()) ||
        (!item.kind && !item.content.empty()))
      invalid("Invalid snippet sync item");
    return item;
  }
};

void create_trigger(sqlite3 *db,const std::string &table,const char *operation,
                    std::int64_t kind,bool deleted) {
  std::string id=deleted?"old.id":"new.id";
  std::string sql="CREATE TRIGGER snippet_sync_"+table+"_"+operation+" AFTER "+
    operation+" ON "+table+" WHEN (SELECT applying FROM snippet_sync_state)=0 BEGIN "
    "UPDATE snippet_sync_state SET clock=clock+1; "
    "INSERT INTO snippet_sync_items(kind,id,clock,origin,deleted,sequence) SELECT "+
    std::to_string(kind)+","+id+",clock,device,"+(deleted?"1":"0")+
    ",clock FROM snippet_sync_state WHERE true "
    "ON CONFLICT(kind,id) DO UPDATE SET clock=excluded.clock,origin=excluded.origin,"
    "deleted=excluded.deleted,sequence=excluded.sequence; END";
  exec(db,sql.c_str());
}

bool apply(sqlite3 *db,const Record &item) {
  Statement old(db,"SELECT deleted,clock,origin FROM snippet_sync_items WHERE kind=? AND id=?");
  old.bind(1,item.kind);
  old.bind(2,item.id);
  // Item IDs are permanent. A tombstone wins over an edit, including when
  // an offline device reconnects with an edited copy of a deleted item.
  if (old.row() && std::make_tuple(old.number(0)!=0,old.number(1),old.text(2)) >=
                   std::tie(item.deleted,item.clock,item.origin))
    return false;

  if (item.deleted) {
    if (!item.kind) {
      Statement children(db,"DELETE FROM snippets WHERE folder_id=?");
      children.bind(1,item.id);
      children.done();
      Statement hotkey(db,"DELETE FROM settings WHERE key=?");
      hotkey.bind(1,"t09.hotkey:folder:"+item.id);
      hotkey.done();
      if (sqlite3_changes(db))
        exec(db,"UPDATE settings SET value=min(CAST(value AS INTEGER)+1,2147483646) WHERE key='t09.revision'");
    }
    Statement erase(db,item.kind?"DELETE FROM snippets WHERE id=?":"DELETE FROM snippet_folders WHERE id=?");
    erase.bind(1,item.id);
    erase.done();
  } else {
    if (item.kind) {
      Statement parent(db,"SELECT 1 FROM snippet_folders WHERE id=?");
      parent.bind(1,item.folder);
      if (!parent.row()) return false;  // The parent was deleted on this replica.
      Statement budget(db,"SELECT count(*),coalesce(sum(length(CAST(content AS BLOB))),0) FROM snippets WHERE id<>?");
      budget.bind(1,item.id);
      budget.row();
      if (budget.number(0)>=10000 || budget.number(1)+item.content.size()>16*text_limit)
        throw Failure{{ErrorCode::TooLarge,"Snippet collection exceeds count/text budget"}};
      Statement write(db,"INSERT INTO snippets(id,folder_id,title,content,position) VALUES(?,?,?,?,?) "
                         "ON CONFLICT(id) DO UPDATE SET folder_id=excluded.folder_id,title=excluded.title,"
                         "content=excluded.content,position=excluded.position");
      write.bind(1,item.id);
      write.bind(2,item.folder);
      write.bind(3,item.title);
      write.bind(4,item.content);
      write.bind(5,item.position);
      write.done();
    } else {
      Statement budget(db,"SELECT count(*) FROM snippet_folders WHERE id<>?");
      budget.bind(1,item.id);
      budget.row();
      if (budget.number(0)>=1000) throw Failure{{ErrorCode::TooLarge,"Folder count limit"}};
      Statement write(db,"INSERT INTO snippet_folders(id,title,position) VALUES(?,?,?) "
                         "ON CONFLICT(id) DO UPDATE SET title=excluded.title,position=excluded.position");
      write.bind(1,item.id);
      write.bind(2,item.title);
      write.bind(3,item.position);
      write.done();
    }
    Statement state(db,item.kind?
      "INSERT INTO snippet_states(id,enabled,revision) VALUES(?,?,1) "
      "ON CONFLICT(id) DO UPDATE SET enabled=excluded.enabled,revision=snippet_states.revision+1":
      "INSERT INTO snippet_folder_states(id,enabled,revision) VALUES(?,?,1) "
      "ON CONFLICT(id) DO UPDATE SET enabled=excluded.enabled,revision=snippet_folder_states.revision+1");
    state.bind(1,item.id);
    state.bind(2,std::int64_t(item.enabled));
    state.done();
  }
  Statement clock(db,"UPDATE snippet_sync_state SET clock=max(clock,?)+1");
  clock.bind(1,item.clock);
  clock.done();
  Statement version(db,"INSERT INTO snippet_sync_items(kind,id,clock,origin,deleted,sequence) "
                       "VALUES(?,?,?,?,?,(SELECT clock FROM snippet_sync_state)) "
                       "ON CONFLICT(kind,id) DO UPDATE SET clock=excluded.clock,origin=excluded.origin,"
                       "deleted=excluded.deleted,sequence=excluded.sequence");
  version.bind(1,item.kind);
  version.bind(2,item.id);
  version.bind(3,item.clock);
  version.bind(4,item.origin);
  version.bind(5,std::int64_t(item.deleted));
  version.done();
  return true;
}
}

Result<void> initialize_snippet_sync(Store &store,const std::string &device) {
  return guarded<void>([&]()->Result<void>{
    auto db=store.connection();
    Transaction tx(db);
    if (snippets_protected(db)) return {};
    Statement exists(db,"SELECT 1 FROM sqlite_schema WHERE type='table' AND name='snippet_sync_state'");
    if (!exists.row()) {
      exec(db,R"SQL(
CREATE TABLE snippet_sync_state(device TEXT NOT NULL,clock INTEGER NOT NULL,applying INTEGER NOT NULL);
CREATE TABLE snippet_sync_items(kind INTEGER NOT NULL,id TEXT NOT NULL,clock INTEGER NOT NULL,
    origin TEXT NOT NULL,deleted INTEGER NOT NULL,sequence INTEGER NOT NULL,PRIMARY KEY(kind,id));
CREATE INDEX snippet_sync_sequence ON snippet_sync_items(sequence);
)SQL");
      Statement state(db,"INSERT INTO snippet_sync_state(device,clock,applying) VALUES(?,0,0)");
      state.bind(1,device);
      state.done();
      for (std::int64_t kind : {0,1}) {
        std::string table=kind?"snippets":"snippet_folders";
        create_trigger(db,table,"insert",kind,false);
        create_trigger(db,table,"update",kind,false);
        create_trigger(db,table,"delete",kind,true);
        auto state_table=kind?"snippet_states":"snippet_folder_states";
        create_trigger(db,state_table,"insert",kind,false);
        create_trigger(db,state_table,"update",kind,false);
        auto seed="UPDATE "+table+" SET position=position";
        exec(db,seed.c_str());
      }
    }
    tx.commit();
    return {};
  });
}

Result<std::optional<SnippetSyncFrame>> next_snippet_sync(Store &store,std::int64_t cursor) {
  return guarded<std::optional<SnippetSyncFrame>>([&]()->Result<std::optional<SnippetSyncFrame>>{
    auto db=store.connection();
    if (snippets_protected(db)) return std::optional<SnippetSyncFrame>{};
    // The active read statement keeps the item and its parent in the same snapshot.
    auto sql=std::string(records)+" WHERE m.sequence>? AND (m.deleted OR f.id IS NOT NULL OR typeof(s.content)='text')"
                                  " ORDER BY m.sequence LIMIT 1";
    Statement query(db,sql.c_str());
    query.bind(1,cursor);
    if (!query.row()) return std::optional<SnippetSyncFrame>{};
    auto item=read(query);
    SnippetSyncFrame frame{query.number(10),{}};
    bool has_parent=item.kind && !item.deleted;
    put(frame.bytes,has_parent,1);
    if (has_parent) {
      sql=std::string(records)+" WHERE m.kind=0 AND m.id=? AND NOT m.deleted";
      Statement parent(db,sql.c_str());
      parent.bind(1,item.folder);
      if (!parent.row()) invalid("Missing snippet sync parent");
      encode(frame.bytes,read(parent));
    }
    encode(frame.bytes,item);
    return std::optional<SnippetSyncFrame>(std::move(frame));
  });
}

Result<bool> accept_snippet_sync(Store &store,const Bytes &wire) {
  return guarded<bool>([&]()->Result<bool>{
    Reader reader{wire};
    std::optional<Record> parent;
    if (reader.flag()) parent=reader.record();
    auto item=reader.record();
    if (reader.offset!=wire.size() || bool(parent)!=bool(item.kind && !item.deleted) ||
        (parent && (parent->kind || parent->deleted || parent->id!=item.folder)))
      invalid("Invalid snippet sync frame");
    auto db=store.connection();
    Transaction tx(db);
    if (snippets_protected(db)) return false;
    exec(db,"UPDATE snippet_sync_state SET applying=1");
    bool changed=parent && apply(db,*parent);
    changed=apply(db,item) || changed;
    exec(db,"UPDATE snippet_sync_state SET applying=0");
    if (changed) revision(db);
    tx.commit();
    return changed;
  });
}
}
