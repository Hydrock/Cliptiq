#include <windows.h>
#include <shellapi.h>
#include <winhttp.h>
#include "../Updates.hpp"
#include <chrono>
#include "UpdateInstaller.hpp"
#include "../LocaleNative.hpp"
#include <sqlite3.h>
namespace cliptiq {
namespace {
std::wstring wide(const std::string& ascii) { return {ascii.begin(), ascii.end()}; }
std::string version_tag(const std::string& tag) {
  return tag.rfind("windows-v",0)==0 ? tag.substr(8) : tag;
}
std::string asset_name(const std::string& tag) {
  auto version=version_tag(tag);
  return "Cliptiq-" + version.substr(version.front()=='v') + "-Windows-x64.exe";
}
constexpr auto cache = L"Software\\Hydrock\\Cliptiq\\Updates";
std::string cached(const wchar_t* key) {
  wchar_t value[48]{};
  DWORD size = sizeof(value);
  if (RegGetValueW(HKEY_CURRENT_USER, cache, key, RRF_RT_REG_SZ, nullptr, value, &size)) return {};
  std::wstring tag(value);
  if (tag.find_first_not_of(L"windows-v0123456789.") != tag.npos) return {};
  std::string result;
  for(auto c:tag) result.push_back(static_cast<char>(c));
  return result;
}
void remember(const wchar_t* key, const std::string& tag) {
  auto value = wide(tag);
  RegSetKeyValueW(HKEY_CURRENT_USER, cache, key, REG_SZ, value.c_str(), DWORD((value.size()+1)*sizeof(wchar_t)));
}

enum class Request { Feed, Latest, AssetSize, Download };
Result<std::string> get(const wchar_t* host, const std::wstring& path, size_t limit,
                        Request kind, DWORD* response_status=nullptr){
  const bool asset=kind==Request::Download || kind==Request::AssetSize;
  const bool head=kind==Request::Latest || kind==Request::AssetSize;
  auto session=WinHttpOpen(L"Cliptiq/" CLIPTIQ_VERSION,WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,nullptr,nullptr,0);
  if(!session)return Error{ErrorCode::Io,"Release check offline"};
  WinHttpSetTimeouts(session,5000,5000,5000,5000);
  auto connection=WinHttpConnect(session,host,443,0);
  auto request=connection?WinHttpOpenRequest(connection,head?L"HEAD":L"GET",path.c_str(),nullptr,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE):nullptr;
  DWORD redirect=asset ? WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP : WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
  DWORD disabled=WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
  if(request && !WinHttpSetOption(request, WINHTTP_OPTION_DISABLE_FEATURE, &disabled, sizeof(disabled))){
    WinHttpCloseHandle(request); request=nullptr;
  }
  bool good=request&&WinHttpSetOption(request,WINHTTP_OPTION_REDIRECT_POLICY,&redirect,sizeof(redirect))&&WinHttpSendRequest(request,WINHTTP_NO_ADDITIONAL_HEADERS,0,WINHTTP_NO_REQUEST_DATA,0,0,0)&&WinHttpReceiveResponse(request,nullptr);
  DWORD status=0,bytes=sizeof(status);
  good=good&&WinHttpQueryHeaders(request,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,nullptr,&status,&bytes,nullptr);
  if(response_status) *response_status=status;
  good=good && (kind==Request::Latest ? status==302 : status==200);
  std::string body;char block[4096];auto started=std::chrono::steady_clock::now();
  if(good && kind==Request::Latest){
    wchar_t location[256]{};
    bytes=sizeof(location);
    good=WinHttpQueryHeaders(request,WINHTTP_QUERY_LOCATION,nullptr,location,&bytes,nullptr);
    if(good) for(wchar_t c:std::wstring(location)){
      if(c>127){good=false;break;}
      body.push_back(static_cast<char>(c));
    }
  }else if(good && kind==Request::AssetSize){
    DWORD length=0;
    bytes=sizeof(length);
    good=WinHttpQueryHeaders(request,WINHTTP_QUERY_CONTENT_LENGTH|WINHTTP_QUERY_FLAG_NUMBER,
                             nullptr,&length,&bytes,nullptr) && length>0 && length<=limit;
    if(good) body=std::to_string(length);
  }
  while(good && !head){DWORD n=0;if(std::chrono::steady_clock::now()-started>std::chrono::seconds(15)){good=false;break;}
    if(!WinHttpReadData(request,block,sizeof(block),&n)){good=false;break;}if(!n)break;
    if(body.size()+n>limit){good=false;break;}body.append(block,n);
  }
  if(request)WinHttpCloseHandle(request);if(connection)WinHttpCloseHandle(connection);WinHttpCloseHandle(session);
  if(!good)return Error{ErrorCode::Io,"Release check offline, timed out or exceeded size limit"};return body;
}
}

Result<std::string> github_release_tag(const std::string& json) {
  Error invalid{ErrorCode::Corrupt,"Invalid GitHub release data"};
  auto first=json.find_first_not_of(" \t\r\n");
  if(first==json.npos || json[first]!='[') return invalid;
  if (json.size()>131072 || json.find('\0')!=json.npos) return invalid;
  sqlite3* raw=nullptr;
  int rc=sqlite3_open(":memory:", &raw);
  std::unique_ptr<sqlite3,decltype(&sqlite3_close)> db(raw,sqlite3_close);
  if(rc!=SQLITE_OK) return invalid;
  // Only count files uploaded to the same, published release.
  const char* sql=R"(
    SELECT json_type(?1), r.type, json_type(r.value,'$.tag_name'),
           r.value->>'$.tag_name', json_type(r.value,'$.draft'),
           json_type(r.value,'$.prerelease'), json_type(r.value,'$.assets'),
           a.value->>'$.name', a.value->>'$.size'
    FROM json_each(?1) r LEFT JOIN json_each(r.value,'$.assets') a
      ON a.value->>'$.state'='uploaded'
  )";
  sqlite3_stmt* stmt=nullptr;
  if(sqlite3_prepare_v2(raw,sql,-1,&stmt,nullptr)!=SQLITE_OK) return invalid;
  std::unique_ptr<sqlite3_stmt,decltype(&sqlite3_finalize)> cleanup(stmt,sqlite3_finalize);
  sqlite3_bind_text(stmt,1,json.data(),int(json.size()),SQLITE_STATIC);
  auto field=[&](int i){
    auto p=reinterpret_cast<const char*>(sqlite3_column_text(stmt,i));
    return p?std::string(p,sqlite3_column_bytes(stmt,i)):std::string();
  };
  std::map<std::string,unsigned> files;
  while((rc=sqlite3_step(stmt))==SQLITE_ROW){
    if(field(0)!="array" || field(1)!="object" || field(2)!="text" ||
       (field(4)!="true" && field(4)!="false") || (field(5)!="true" && field(5)!="false") ||
       field(6)!="array") return invalid;
    auto tag=field(3);
    if(field(4)!="false" || field(5)!="false" || !newer_release_tag(version_tag(tag),CLIPTIQ_VERSION)) continue;
    auto name=asset_name(tag);
    auto size=sqlite3_column_int64(stmt,8);
    if(field(7)==name && size>0 && size<=windows_update::max_size) files[tag]|=1;
    if(field(7)==name+".sig" && size==64) files[tag]|=2;
  }
  if(rc!=SQLITE_DONE) return invalid;
  std::string best;
  for(auto& [tag,mask]:files)
    if(mask==3 && (best.empty() || newer_release_tag(version_tag(tag),version_tag(best)))) best=tag;
  if(best.empty())return Error{ErrorCode::NotFound,"No newer stable release"};
  return best;
}

Result<std::string> latest_windows_tag(const std::string& location,const std::string& current){
  const std::string prefix="https://github.com/Hydrock/Cliptiq/releases/tag/";
  if(location.rfind(prefix,0)!=0)
    return Error{ErrorCode::Corrupt,"Unexpected release location"};
  auto tag=location.substr(prefix.size());
  auto version=version_tag(tag);
  if(!newer_release_tag(version,"0.0.0"))
    return Error{ErrorCode::Corrupt,"Invalid stable release tag"};
  if(!newer_release_tag(version,current))
    return Error{ErrorCode::NotFound,"No newer stable release"};
  return tag;
}

// The unauthenticated API quota can be shared by many users. Only inspect
// headers here. Downloads and signature verification stay in install_update().
Result<std::string> latest_windows_release(const std::string& current){
  auto location=get(L"github.com",L"/Hydrock/Cliptiq/releases/latest",0,Request::Latest);
  if(!location)return location.error();
  auto tag=latest_windows_tag(location.value(),current);
  if(!tag)return tag.error();
  auto path=L"/Hydrock/Cliptiq/releases/download/"+wide(tag.value())+L"/"+wide(asset_name(tag.value()));
  auto sig=get(L"github.com",path+L".sig",64,Request::AssetSize);
  if(!sig || sig.value()!="64")return Error{ErrorCode::Io,"Cannot confirm release signature size"};
  auto exe=get(L"github.com",path,windows_update::max_size,Request::AssetSize);
  if(!exe)return exe.error();
  return tag;
}

Result<std::string> native_update_feed(){
  DWORD status=0;
  auto feed=get(L"api.github.com",L"/repos/Hydrock/Cliptiq/releases?per_page=10",131072,Request::Feed,&status);
  if(status==403 || status==429)return latest_windows_release(CLIPTIQ_VERSION);
  if(!feed)return feed.error();
  return github_release_tag(feed.value());
}

std::wstring windows_update::release_notes(const std::string& tag,const std::string& installed){
  if(tag!="windows-v"+installed && tag!="v"+installed)return {};
  // Keep the recent Windows changes inside the signed executable for offline use.
  static const struct {const char* version;const wchar_t* description;} entries[]={
    {"0.1.13",L"The snippet editor now shows a spinner while saving and a checkmark after your latest changes are saved."},
    {"0.1.12",L"Menu labels are now darker and bolder. Icons and the blue highlight have more contrast in the main window and settings."},
    {"0.1.11",L"Choose Classic, Drops or Bells in Settings under Sounds. Preview both copy and paste sounds before saving."},
    {"0.1.10",L"Updates no longer interrupt your work. Cliptiq minimizes when you start an update and shows what changed after installation."},
    {"0.1.9",L"Cliptiq checks for updates at startup. You can also choose hourly checks in Settings."},
    {"0.1.8",L"A blue update button now appears in the sidebar when a new version is available."},
    {"0.1.7",L"History and snippets share one window. You can check for updates from Settings."},
  };
  std::wstring notes;
  for(const auto& entry:entries){
    if(newer_release_tag(entry.version,installed))continue;
    if(!notes.empty())notes+=L"\n\n";
    notes+=L"v"+wide(entry.version)+L"\n• "+lw(entry.description);
  }
  return notes;
}

Result<void> NativeUpdates::initialize(){
  auto tag=cached(L"Available");
  if(newer_release_tag(version_tag(tag),CLIPTIQ_VERSION)) available_tag_=tag;
  else if(!tag.empty()){
    // Existing installers launch --background and leave the old EXE beside the new one.
    auto notes=windows_update::release_notes(tag,CLIPTIQ_VERSION);
    if(!notes.empty()){
      auto exe=windows_update::installation();
      std::error_code error;
      if(!exe.empty() && std::filesystem::is_regular_file(exe.wstring()+L".previous",error))
        installed_notes_=std::move(notes);
    }
    remember(L"Available","");
  }
  return {};
}
bool NativeUpdates::manages_schedule()const{return false;}
std::int64_t NativeUpdates::last_check()const{return 0;}
bool NativeUpdates::automatic_available()const{return true;}
void NativeUpdates::preferences(bool,std::int64_t){}
std::string NativeUpdates::status()const{return metadata_status();}
Result<void> NativeUpdates::check_now(bool automatic){
  if(download_.valid()) return Error{ErrorCode::Busy,"Update in progress"};
  auto r=check_metadata();
  if(r) manual_=!automatic;
  else if(r.error().code==ErrorCode::Busy && !automatic) manual_=true;
  return r;
}

void NativeUpdates::present_result(){
  if(successful_) remember(L"Available",available_tag_);
  // Discovery is passive. Only the sidebar or tray command starts installation.
  if(!manual_ || (successful_ && !available_tag_.empty())) return;
  std::wstring text=lw(successful_?L"Cliptiq is up to date.":L"Could not check for updates. Try again later.");
  text+=L"\n"+std::wstring(lw(L"Installed version"))+L" " CLIPTIQ_VERSION;
  MessageBoxW(nullptr,text.c_str(),L"Cliptiq",MB_OK|MB_ICONINFORMATION);
}

void NativeUpdates::install_update(){
  if(download_.valid() || !newer_release_tag(version_tag(available_tag_),CLIPTIQ_VERSION))return;
  if(!quit_for_update || windows_update::installation().empty()){
    if(!open_download())MessageBoxW(nullptr,lw(L"Could not open GitHub."),L"Cliptiq",MB_ICONERROR);
    return;
  }
  auto name=asset_name(available_tag_);
  auto path=L"/Hydrock/Cliptiq/releases/download/"+wide(available_tag_)+L"/"+wide(name);
  try {
    download_=std::async(std::launch::async,[name,path]()->Result<windows_update::Pending>{
      auto sig=get(L"github.com",path+L".sig",64,Request::Download);
      if(!sig || sig.value().size()!=64)return Error{ErrorCode::Io,"Missing signature"};
      auto bytes=get(L"github.com",path,windows_update::max_size,Request::Download);
      if(!bytes || !windows_update::verify(name,bytes.value(),sig.value()))
        return Error{ErrorCode::Corrupt,"Unverified download"};
      return windows_update::Pending{name,std::move(bytes.value()),std::move(sig.value())};
    });
  }catch(...){MessageBoxW(nullptr,lw(L"The automatic installer is unavailable in this build."),L"Cliptiq",MB_ICONERROR);}
}

bool NativeUpdates::poll_download(){
  if(download_.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return false;
  try{
    auto result=download_.get();
    if(result){
      if(can_restart && !can_restart()) return false;
      windows_update::pending=std::move(result.value());
      quit_for_update();
      return false;
    }
  }catch(...){}
  MessageBoxW(nullptr,lw(L"Could not download or verify the update. Try again later."),L"Cliptiq",MB_ICONERROR);
  return false;
}
Result<void> NativeUpdates::open_download(){
  std::wstring url=L"https://github.com/Hydrock/Cliptiq/releases";
  if(newer_release_tag(version_tag(available_tag_),CLIPTIQ_VERSION))url+=L"/tag/"+wide(available_tag_);
  auto r=ShellExecuteW(nullptr,L"open",url.c_str(),nullptr,nullptr,SW_SHOWNORMAL);
  if(reinterpret_cast<INT_PTR>(r)<=32)return Error{ErrorCode::Io,"Cannot open project releases"};return {};
}
}
