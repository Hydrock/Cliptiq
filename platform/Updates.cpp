#include "Updates.hpp"
#include <future>
#include <chrono>
namespace cliptiq {
Result<std::string> native_update_feed();
struct NativeUpdates::State {
  std::future<Result<std::string>> work;
  std::string message="Version " CLIPTIQ_VERSION "; update metadata not checked";
};
NativeUpdates::NativeUpdates():state_(std::make_shared<State>()){}
Result<void> NativeUpdates::check_metadata(){
  if(state_->work.valid())return Error{ErrorCode::Busy,"Update check in progress"};
  state_->message="Checking project release metadata (not signature verification)";
  try{state_->work=std::async(std::launch::async,[]()->Result<std::string>{try{
    auto feed = native_update_feed();
#if defined(__APPLE__) || defined(_WIN32)
    return feed; // The GitHub JSON provider already filtered release tags.
#else
    if (!feed) return feed.error();
    return release_hint(feed.value(), CLIPTIQ_VERSION);
#endif
  }catch(...){return Error{ErrorCode::Io,"Release metadata check failed"};}});}
  catch(...){return Error{ErrorCode::Io,"Cannot start update worker"};}
  return {};
}
bool NativeUpdates::poll(){
#ifdef _WIN32
  if (download_.valid()) return poll_download();
#endif
  if(!state_->work.valid()||state_->work.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return false;
  auto r=state_->work.get();
  const bool successful = r || r.error().code == ErrorCode::NotFound;
  if (successful) available_tag_ = r ? r.value() : "";
#if defined(__APPLE__) || defined(_WIN32)
  successful_ = successful;
#endif
  state_->message=r?"Version "+r.value()+" advertised; authenticity not verified. Install through the signed native/package route.":r.error().message;
  return true;
}
std::string NativeUpdates::metadata_status()const{return state_->message;}
}
