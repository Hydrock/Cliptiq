#include "../../platform/Updates.hpp"
#include <iostream>
#include <thread>
#include <chrono>
#ifdef __APPLE__
namespace cliptiq { Result<std::string> github_release_tag(const std::string&); }
#endif
int main(int argc,char**argv){
  cliptiq::NativeUpdates u;
  if(argc==2&&std::string(argv[1])=="--network-check"){
    auto r=u.check_now(true);if(!r){std::cout<<r.error().message<<'\n';return 1;}
    for(int n=0;n<1600;++n){if(u.poll()){auto message=u.status();std::cout<<message<<'\n';return message.find("No newer stable release")!=std::string::npos||message.find("advertised;")!=std::string::npos?0:1;}std::this_thread::sleep_for(std::chrono::milliseconds(20));}
    std::cerr<<"metadata check exceeded integration deadline\n";return 1;
  }
#ifdef __APPLE__
  auto latest = cliptiq::github_release_tag(R"([
    {"tag_name":"v4000.9.0","draft":false,"prerelease":false},
    {"tag_name":"v4000.10.0","draft":false,"prerelease":false},
    {"tag_name":"v5000.0.0","draft":true,"prerelease":false},
    {"tag_name":"v6000.0.0","draft":false,"prerelease":true},
    {"tag_name":"v7000.0.0-rc1","draft":false,"prerelease":false}
  ])");
  if (!latest || latest.value() != "v4000.10.0") return 5;
  if (cliptiq::github_release_tag("[]").error().code != cliptiq::ErrorCode::NotFound) return 6;
  if (cliptiq::github_release_tag("{}").error().code != cliptiq::ErrorCode::Corrupt) return 7;
#endif
  // Test bundles intentionally have no release identity/feed: neither shell,
  // browser, network, installer nor diagnostics picker may run automatically.
  if(!u.automatic_available() || u.manages_schedule())return 1;
  for(auto seconds:{86400,604800,2592000})u.preferences(false,seconds);

  if(u.status().empty())return 3;
  if(cliptiq::local_diagnostics().size()>4096)return 4;
  std::cout<<"unconfigured native route fails closed without side effects\n";
}
