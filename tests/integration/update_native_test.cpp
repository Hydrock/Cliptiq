#include "../../platform/Updates.hpp"
#include <iostream>
#include <thread>
#include <chrono>
#ifdef _WIN32
#include <fstream>
#include <windows.h>
namespace cliptiq {
Result<std::string> latest_windows_tag(const std::string&,const std::string&);
Result<std::string> latest_windows_release(const std::string&);
}
#endif
#if defined(__APPLE__) || defined(_WIN32)
namespace cliptiq { Result<std::string> github_release_tag(const std::string&); }
#endif
int main(int argc,char**argv){
#ifdef _WIN32
  using namespace cliptiq::windows_update;
  namespace fs=std::filesystem;
  auto read=[](fs::path path){
    std::ifstream input(path,std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(input),{});
  };
  if(argc==2 && std::string(argv[1])=="--background"){
    Sleep(3500);
    return 0;
  }
  if(argc==2 && std::string(argv[1])=="--replace-fixture"){
    // Only the disposable copy created by the parent test can replace itself.
    auto self=fs::absolute(argv[0]);
    if(self.filename()!="fixture.exe" || self.parent_path().filename().string().find("cliptiq-test-")!=0)return 13;
    auto bytes=read(self);
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX|SEM_NOOPENFILEERRORBOX);
    if(replace_and_restart(self,"invalid PE") || read(self)!=bytes)return 14;
    return replace_and_restart(self,bytes+"updated") && read(self)==bytes+"updated" &&
           read(self.wstring()+L".previous")==bytes ? 0:15;
  }
  if(argc==3 && std::string(argv[1])=="--verify-release"){
    auto name=fs::path(argv[2]).filename().string();
    auto bytes=read(argv[2]), sig=read(std::string(argv[2])+".sig");
    if(!verify(name,bytes,sig) || verify(name+"x",bytes,sig) || verify(name,bytes+"x",sig))return 16;
    sig[0]^=1;
    return verify(name,bytes,sig)?17:0;
  }
  if(argc==3 && std::string(argv[1])=="--check-latest"){
    auto result=cliptiq::latest_windows_release(argv[2]);
    std::cout<<(result ? result.value() : result.error().message)<<'\n';
    return result ? 0 : 1;
  }
  if(argc==1){
    if(!release_notes("","0.1.9").empty() ||
       !release_notes("windows-v0.1.10","0.1.9").empty() ||
       !release_notes("windows-v0.1.8","0.1.9").empty())return 22;
    auto notes=release_notes("windows-v0.1.9","0.1.9");
    if(notes.find(L"v0.1.9")!=0 || notes.find(L"v0.1.8")==notes.npos ||
       notes.find(L"v0.1.10")!=notes.npos || notes!=release_notes("v0.1.9","0.1.9"))return 23;
    if(release_notes("windows-v0.1.10","0.1.10").find(L"v0.1.10")!=0)return 24;
    if(release_notes("windows-v0.1.11","0.1.11").find(L"v0.1.11")!=0)return 25;
    if(release_notes("windows-v0.1.12","0.1.12").find(L"v0.1.12")!=0)return 26;
    if(release_notes("windows-v0.1.13","0.1.13").find(L"v0.1.13")!=0)return 27;
    const std::string url="https://github.com/Hydrock/Cliptiq/releases/tag/windows-v0.1.8";
    auto fallback=cliptiq::latest_windows_tag(url,"0.1.7");
    if(!fallback || fallback.value()!="windows-v0.1.8")return 19;
    if(cliptiq::latest_windows_tag(url,"0.1.8").error().code!=cliptiq::ErrorCode::NotFound)return 20;
    if(cliptiq::latest_windows_tag(url+"-rc1","0.1.7") ||
       cliptiq::latest_windows_tag(url+"/other","0.1.7") ||
       cliptiq::latest_windows_tag("https://example.org/releases/tag/v1.0.0","0.1.7"))return 21;
    auto release=[](std::string v,bool pre=false){
      std::string file="Cliptiq-"+v+"-Windows-x64.exe";
      return R"({"draft":false,"prerelease":)"+std::string(pre?"true":"false")+
        R"(,"tag_name":"v)"+v+R"(","assets":[{"name":")"+file+
        R"(","size":123,"state":"uploaded"},{"name":")"+file+R"(.sig","size":64,"state":"uploaded"}]})";
    };
    auto latest=cliptiq::github_release_tag("["+release("4000.9.0")+","+release("4000.10.0")+","+release("5000.0.0",true)+"]");
    if(!latest || latest.value()!="v4000.10.0")return 7;
    auto windows=release("4000.11.0");
    windows.insert(windows.find("v4000"),"windows-");
    auto selected=cliptiq::github_release_tag("["+windows+","+release("4000.10.0")+"]");
    if(!selected || selected.value()!="windows-v4000.11.0")return 18;
    auto missing=release("4000.9.0");
    missing.replace(missing.find(".sig"),4,".zip");
    if(cliptiq::github_release_tag("["+missing+"]").error().code!=cliptiq::ErrorCode::NotFound)return 8;
    if(cliptiq::github_release_tag("{}").error().code!=cliptiq::ErrorCode::Corrupt)return 9;
    if(verify("test","invalid",std::string(64,'x')))return 10;
    auto dir=fs::temp_directory_path()/("cliptiq-test-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64()));
    if(!fs::create_directory(dir))return 11;
    auto exe=dir/"fixture.exe";
    fs::copy_file(argv[0],exe);
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    auto cmd=L"\""+exe.wstring()+L"\" --replace-fixture";
    if(!CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&si,&pi))return 12;
    CloseHandle(pi.hThread);
    DWORD code=1;
    WaitForSingleObject(pi.hProcess,12000);
    GetExitCodeProcess(pi.hProcess,&code);
    CloseHandle(pi.hProcess);
    if(code)return int(code);
    Sleep(800);
    fs::remove(exe);
    fs::remove(exe.wstring()+L".previous");
    fs::remove(dir);
  }
#endif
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
  // browser, network or installer may run automatically.
  if(!u.automatic_available() || u.manages_schedule())return 1;
  for(auto seconds:{3600,86400,604800,2592000})u.preferences(false,seconds);

  if(u.status().empty())return 3;
  std::cout<<"unconfigured native route fails closed without side effects\n";
}
