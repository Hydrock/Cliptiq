#pragma once
#include "cliptiq/update.hpp"
#include <functional>
#ifdef _WIN32
#include <future>
#include "windows/UpdateInstaller.hpp"
#endif
namespace cliptiq {
// UI thread only; no calls are made in smoke/isolation mode. OS providers own
// their network, signature and installation lifecycle.
class NativeUpdates {
  struct State;
  std::shared_ptr<State> state_;
  Result<void> check_metadata();
  std::string available_tag_;
#if defined(__APPLE__) || defined(_WIN32)
  bool manual_ = false, successful_ = false;
#endif
#ifdef _WIN32
  std::future<Result<windows_update::Pending>> download_;
  bool poll_download();
  std::wstring installed_notes_;
#endif
public:
#ifdef _WIN32
  std::function<void()> quit_for_update;
  static int finish_update(int host_result);
  std::wstring take_installed_notes(){std::wstring notes;notes.swap(installed_notes_);return notes;}
#endif
  const std::string& available_tag() const { return available_tag_; }
#if defined(__APPLE__) || defined(_WIN32)
  bool last_check_succeeded() const { return successful_; }
  void present_result();
  std::function<bool()> can_restart;
  void install_update();
#endif
  NativeUpdates();
  bool poll();
  std::string metadata_status() const;
  Result<void> initialize();
  bool manages_schedule() const;
  std::int64_t last_check() const;
  bool automatic_available() const;
  Result<void> check_now(bool automatic=false);
  void preferences(bool automatic,std::int64_t interval);
  std::string status() const;
  Result<void> open_download();
};
}
