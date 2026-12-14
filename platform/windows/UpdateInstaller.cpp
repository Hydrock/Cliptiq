#include "../Updates.hpp"
#include "../LocaleNative.hpp"
#include "UpdateInstaller.hpp"
#include <bcrypt.h>
#include <shlobj.h>
#include <appmodel.h>
#include <cstring>

namespace cliptiq::windows_update {
namespace fs=std::filesystem;

fs::path installation(){
#if defined(_M_X64)
  UINT32 length=0;
  if(GetCurrentPackageFullName(&length,nullptr)!=APPMODEL_ERROR_NO_PACKAGE) return {};
  wchar_t module[32768]{},local[MAX_PATH]{};
  DWORD n=GetModuleFileNameW(nullptr,module,32768);
  if(!n || n>=32768 || FAILED(SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,0,local)))return {};
  auto expected=fs::path(local)/L"Programs"/L"Cliptiq"/L"Cliptiq.exe";
  if(!_wcsicmp(expected.c_str(),module) &&
     !(GetFileAttributesW(expected.parent_path().c_str())&FILE_ATTRIBUTE_REPARSE_POINT)) return expected;
#endif
  return {};
}

bool verify(const std::string& asset,const std::string& bytes,const std::string& signature){
  if(bytes.empty() || bytes.size()>max_size || signature.size()!=64)return false;
  // CNG BCRYPT_ECCPUBLIC_BLOB, ECDSA P-256. Bind the version and platform to the payload.
  static unsigned char key[]={
    0x45,0x43,0x53,0x31,0x20,0x00,0x00,0x00,0x7D,0x0B,0x63,0x34,
    0x86,0xD6,0x24,0x1A,0x04,0x52,0x6A,0xC1,0x63,0x38,0x03,0xE7,
    0xBC,0xFB,0xB4,0x0B,0x2A,0xD6,0xBC,0x70,0xEC,0xC0,0xDA,0x3A,
    0x7A,0xAA,0x63,0xB0,0xE5,0xEF,0x5C,0x28,0x52,0x5C,0x25,0x39,
    0x3A,0xB3,0xDD,0x6A,0xA8,0x94,0x6C,0xF0,0xBA,0x53,0xE4,0x5F,
    0x08,0xA3,0xAA,0xEE,0xAB,0x4C,0xA0,0xE3,0xB1,0xAB,0xB3,0x20
  };
  std::string message=asset+"\n"+bytes;
  unsigned char digest[32];
  if(BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,reinterpret_cast<PUCHAR>(message.data()),
                ULONG(message.size()),digest,sizeof(digest))<0)return false;
  BCRYPT_KEY_HANDLE pub=nullptr;
  if(BCryptImportKeyPair(BCRYPT_ECDSA_P256_ALG_HANDLE,nullptr,BCRYPT_ECCPUBLIC_BLOB,
                         &pub,key,sizeof(key),0)<0)return false;
  auto result=BCryptVerifySignature(pub,nullptr,digest,sizeof(digest),
      reinterpret_cast<PUCHAR>(const_cast<char*>(signature.data())),64,0);
  BCryptDestroyKey(pub);
  return result>=0;
}

namespace {
struct File {
  HANDLE h;
  ~File(){if(h!=INVALID_HANDLE_VALUE)CloseHandle(h);}
};
bool start(const fs::path& exe){
  STARTUPINFOW si{sizeof(si)};
  PROCESS_INFORMATION pi{};
  auto cmd=L"\""+exe.wstring()+L"\" --background";
  if(!CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,FALSE,0,nullptr,
                     exe.parent_path().c_str(),&si,&pi))return false;
  CloseHandle(pi.hThread);
  File process{pi.hProcess};
  return WaitForSingleObject(pi.hProcess,3000)==WAIT_TIMEOUT;
}
bool launch_matching(const fs::path& exe,const std::string& bytes){
  File file{CreateFileW(exe.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                       FILE_FLAG_OPEN_REPARSE_POINT,nullptr)};
  if(file.h==INVALID_HANDLE_VALUE)return false;
  BY_HANDLE_FILE_INFORMATION info{};
  if(!GetFileInformationByHandle(file.h,&info) || (info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) ||
      info.nFileSizeHigh || info.nFileSizeLow!=bytes.size())return false;
  char block[16384];
  for(size_t pos=0;pos<bytes.size();){
    DWORD read=0;
    if(!ReadFile(file.h,block,sizeof(block),&read,nullptr) || !read ||
       read>bytes.size()-pos || std::memcmp(block,bytes.data()+pos,read))return false;
    pos+=read;
  }
  return start(exe);
}
}

bool replace_and_restart(const fs::path& exe,const std::string& bytes){
  if(bytes.empty() || bytes.size()>max_size)return false;
  auto stage=exe.wstring()+L"."+std::to_wstring(GetCurrentProcessId())+L".tmp";
  auto backup=exe.wstring()+L".previous";
  {
    File file{CreateFileW(stage.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr)};
    if(file.h==INVALID_HANDLE_VALUE)return false;
    DWORD written=0;
    if(!WriteFile(file.h,bytes.data(),DWORD(bytes.size()),&written,nullptr) ||
       written!=bytes.size() || !FlushFileBuffers(file.h)){
      CloseHandle(file.h);file.h=INVALID_HANDLE_VALUE;
      DeleteFileW(stage.c_str());
      return false;
    }
  }
  // Windows permits renaming a running image. Keep it for rollback.
  if(!MoveFileExW(exe.c_str(),backup.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){
    DeleteFileW(stage.c_str());
    return false;
  }
  if(MoveFileExW(stage.c_str(),exe.c_str(),MOVEFILE_WRITE_THROUGH)){
    if(launch_matching(exe,bytes))return true;
  }else DeleteFileW(stage.c_str());
  MoveFileExW(backup.c_str(),exe.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
  return false;
}
}

namespace cliptiq {
int NativeUpdates::finish_update(int result){
  using namespace windows_update;
  if(result || pending.bytes.empty())return result;
  auto exe=installation();
  if(!exe.empty() && verify(pending.asset,pending.bytes,pending.signature) &&
     replace_and_restart(exe,pending.bytes))return 0;
  MessageBoxW(nullptr,lw(L"Could not install the update."),L"Cliptiq",MB_ICONERROR);
  return 1;
}
}
