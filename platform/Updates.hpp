#pragma once
#include "cliptiq/update.hpp"
#include <functional>
namespace cliptiq {
// UI thread only; no calls are made in smoke/isolation mode. OS providers own
// their network, signature and installation lifecycle.
class NativeUpdates {
  struct State;
  std::shared_ptr<State> state_;
  Result<void> check_metadata();
  std::string available_tag_;
#ifdef __APPLE__
  bool manual_ = false, successful_ = false;
#endif
public:
  const std::string& available_tag() const { return available_tag_; }
#ifdef __APPLE__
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
  Result<void> export_diagnostics();
  Result<void> open_download();
};
}
