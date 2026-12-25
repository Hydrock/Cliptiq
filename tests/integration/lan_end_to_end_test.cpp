#include "platform/lan/Service.hpp"
#include "platform/lan/Secrets.hpp"
#include "cliptiq/snippets.hpp"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <stdexcept>
#include <thread>
#include <iostream>
#include "../fixtures/LoopbackPort.hpp"
using namespace cliptiq;
#define CHECK(x) do{if(!(x))throw std::runtime_error(#x);}while(false)
template<class T>T take(Result<T>r){if(!r)throw std::runtime_error(r.error().message);return std::move(r.value());}
void ok(Result<void>r){if(!r)throw std::runtime_error(r.error().message);}
namespace cliptiq::lan {
static std::map<std::string,std::string> test_keys;
Result<std::string> read_secret(const std::string&r){auto i=test_keys.find(r);if(i==test_keys.end())return Error{ErrorCode::NotFound,"missing fixture key"};return i->second;}
Result<void> write_secret(const std::string&r,const std::string&k){test_keys[r]=k;return {};}
Result<void> erase_secret(const std::string&r){test_keys.erase(r);return {};}
Result<std::string> generate_key(){return std::string(64,'a');}
}
struct Device {
 std::filesystem::path directory=std::filesystem::temp_directory_path()/("cliptiq-real-lan-"+lan::new_id());
 std::optional<Store> store;std::unique_ptr<lan::Service> service;std::string token="start";std::vector<ClipboardSnapshot> writes;unsigned short port=free_port();unsigned writeSerial=0;
 Device(){std::filesystem::create_directories(directory);auto path=(directory/"history.db").u8string();store.emplace(take(open_store(path)));lan::ClipboardHooks hooks;hooks.token=[&]()->Result<std::string>{return token;};hooks.write=[&](const ClipboardSnapshot&s)->Result<std::string>{writes.push_back(s);token="own-"+std::to_string(++writeSerial);return token;};hooks.compare_write=[&,write=hooks.write](const ClipboardSnapshot&s,const std::string&e)->Result<std::string>{if(token!=e)return Error{ErrorCode::Busy,"local copy wins"};return write(s);};
#ifdef _WIN32
 auto platform=CapturePlatform::Windows;
#elif defined(__APPLE__)
 auto platform=CapturePlatform::MacOS;
#else
 auto platform=CapturePlatform::X11;
#endif
 service=std::make_unique<lan::Service>(*store,path,platform,std::move(hooks));ok(service->initialize());}
 ~Device(){service.reset();store.reset();std::error_code e;std::filesystem::remove_all(directory,e);}
 void configure(const std::string&name,unsigned short remote){auto c=take(service->config());c.device_name=name;c.port=port;lan::Peer p;p.id=lan::new_id();p.name=name=="A"?"B":"A";p.host="localhost";p.port=remote;c.peers.push_back(p);ok(service->save(c,{{p.id,std::string(64,'a')}}));}
 void send(std::vector<Representation> representations){lan::Event e{take(service->config()).device_id,lan::new_id(),1,1,std::move(representations)};
#ifdef _WIN32
 auto native=take(lan::native_snapshot(e,CapturePlatform::Windows));
#elif defined(__APPLE__)
 auto native=take(lan::native_snapshot(e,CapturePlatform::MacOS));
#else
 auto native=take(lan::native_snapshot(e,CapturePlatform::X11));
#endif
 token="local-"+lan::new_id();auto id=take(ingest(*store,std::move(native),{},std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count()));CHECK(id);service->captured(*id);}
 // Stored identity alone can predate a reconnect. Check the sender's
 // live links before publishing a new event (offline events never replay).
 bool connected_to_all(){
  auto peers=take(service->config()).peers;
  auto status=service->peer_statuses();
  return !peers.empty() && std::all_of(peers.begin(),peers.end(),[&](const auto& p){
   return !p.remote_device_id.empty() && status[p.id]=="Connected (TLS 1.3)";
  });
 }
 size_t count(){return take(list_history(*store,SortOrder::LastUsed,1000)).size();}
};
int main(){try{Device a,b;while(a.port==b.port)b.port=free_port();CHECK(!a.service->running()&&!b.service->running());a.configure("A",b.port);b.configure("B",a.port);
 std::string stage="connect";
 auto pump=[&](auto predicate){auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(12);while(!predicate()){a.service->poll();b.service->poll();if(std::chrono::steady_clock::now()>=deadline)throw std::runtime_error(stage+" A="+a.service->status()+" B="+b.service->status()+" counts="+std::to_string(a.count())+","+std::to_string(b.count())+" writes="+std::to_string(a.writes.size())+","+std::to_string(b.writes.size()));std::this_thread::sleep_for(std::chrono::milliseconds(2));}};
 pump([&]{return a.connected_to_all()&&b.connected_to_all();});
 stage="text";std::string text="  Cross-platform clipboard\nwith whitespace  ";a.send({{0,"portable","text/plain",CanonicalKind::Text,Bytes(text.begin(),text.end())}});pump([&]{return b.count()==1&&b.writes.size()==1;});
 auto first=take(list_history(*b.store))[0].id;CHECK(take(lan::entry_origin(*b.store,first))=="A");auto snapshot=take(load_snapshot(*b.store,first));CHECK(snapshot.representations[0].platform!="portable");
 b.service->captured(first);for(int i=0;i<100;++i){a.service->poll();b.service->poll();std::this_thread::sleep_for(std::chrono::milliseconds(2));}CHECK(a.count()==1);
 stage="PNG";Bytes png={137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,1,0,0,0,1,8,6,0,0,0,31,21,196,137,0,0,0,13,73,68,65,84,120,156,99,248,207,192,240,31,0,5,0,1,255,137,153,61,29,0,0,0,0,73,69,78,68,174,66,96,130};b.send({{0,"portable","image/png",CanonicalKind::Image,png}});pump([&]{return a.count()==2&&a.writes.size()==1;});CHECK(a.writes.back().representations[0].data==png);
 stage="history-only reconnect";
 auto config=take(b.service->config());
 config.receive_mode=lan::ReceiveMode::HistoryOnly;
 // Let A observe the old socket closing before either side can report
 // readiness for the replacement connection.
 b.service->stop();
 pump([&]{return !a.connected_to_all();});
 ok(b.service->save(config,{}));
 pump([&]{return a.connected_to_all()&&b.connected_to_all();});
 stage="URL history-only";std::string url="https://example.com/cliptiq";a.send({{0,"portable","text/uri-list",CanonicalKind::Url,Bytes(url.begin(),url.end())}});pump([&]{return b.count()==3;});CHECK(b.writes.size()==1);
 stage="snippet sync requires both devices";
 auto set_sync=[](Device& device,bool enabled){
  auto config=take(device.service->config());config.snippets=enabled;ok(device.service->save(config,{}));
 };
 auto folder_a=take(create_folder(*a.store,"A snippets"));
 auto folder_b=take(create_folder(*b.store,"B snippets"));
 Snippet local;local.folder_id=folder_a;local.title="Greeting";local.content="  Multi-line snippet\nwith whitespace  ";
 auto id=take(save_snippet(*a.store,local));
 set_sync(a,true);
 pump([&]{return a.service->status().find("Connected")!=std::string::npos;});
 a.send({{0,"portable","text/plain",CanonicalKind::Text,{'s','t','i','l','l',' ','c','l','i','p','b','o','a','r','d'}}});
 pump([&]{return b.count()==4;});
 CHECK(take(list_folders(*b.store)).size()==1);
 CHECK(!get_snippet(*b.store,id));

 stage="initial snippet merge";
 auto clipboard_a=a.writes.size(),clipboard_b=b.writes.size();
 auto history_a=a.count(),history_b=b.count();
 set_sync(b,true);
 pump([&]{return bool(get_snippet(*b.store,id))&&take(list_folders(*a.store)).size()==2;});
 CHECK(take(list_folders(*b.store)).size()==2);
 CHECK(take(get_snippet(*b.store,id)).content==local.content);

 stage="snippet edits reach the peer";
 auto edited=take(get_snippet(*b.store,id));edited.content="Edited on B";edited.enabled=false;
 take(save_snippet_committed(*b.store,edited));
 ok(move_snippet(*b.store,id,folder_b,0));
 pump([&]{auto copy=take(get_snippet(*a.store,id));return copy.content==edited.content&&!copy.enabled&&copy.folder_id==folder_b;});

 stage="snippet changes catch up after reconnect";
 set_sync(b,false);
 ok(erase_snippet_item(*a.store,{SnippetItemKind::Folder,folder_b}));
 auto offline=take(create_folder(*b.store,"Created while sync was off"));
 CHECK(get_snippet(*b.store,id));
 set_sync(b,true);
 pump([&]{
  auto folders=take(list_folders(*a.store));
  return !get_snippet(*b.store,id)&&std::any_of(folders.begin(),folders.end(),[&](const auto& f){return f.id==offline;});
 });
 CHECK(a.writes.size()==clipboard_a&&b.writes.size()==clipboard_b);
 CHECK(a.count()==history_a&&b.count()==history_b);

 stage="three device mesh";Device c;
 while(c.port==a.port||c.port==b.port)c.port=free_port();
 auto ca=take(a.service->config()),cb=take(b.service->config()),cc=take(c.service->config());
 lan::Peer ac;ac.id=lan::new_id();ac.name="C";ac.host="localhost";ac.port=c.port;ca.peers.push_back(ac);
 lan::Peer bc=ac;bc.id=lan::new_id();cb.peers.push_back(bc);
 lan::Peer cpa;cpa.id=lan::new_id();cpa.name="A";cpa.host="localhost";cpa.port=a.port;
 lan::Peer cpb=cpa;cpb.id=lan::new_id();cpb.name="B";cpb.port=b.port;cc.device_name="C";cc.port=c.port;cc.peers={cpa,cpb};
 ok(a.service->save(ca,{{ac.id,std::string(64,'b')}}));ok(b.service->save(cb,{{bc.id,std::string(64,'c')}}));ok(c.service->save(cc,{{cpa.id,std::string(64,'b')},{cpb.id,std::string(64,'c')}}));
 // Both sides dial on startup. A HELLO can belong to a socket that
 // loses duplicate arbitration. Watch both ends of C's links continuously
 // before the first capture, which is intentionally never sent offline.
 auto linked=[](Device& device,const std::string& peer){
  auto status=device.service->peer_statuses();
  return status[peer]=="Connected (TLS 1.3)";
 };
 auto mesh=[&](auto predicate){auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(15);while(!predicate()){a.service->poll();b.service->poll();c.service->poll();if(std::chrono::steady_clock::now()>=deadline)throw std::runtime_error(stage+" A="+a.service->status()+" B="+b.service->status()+" C="+c.service->status()+" history="+std::to_string(a.count())+","+std::to_string(b.count())+" writes="+std::to_string(a.writes.size())+","+std::to_string(b.writes.size()));std::this_thread::sleep_for(std::chrono::milliseconds(2));}};
 auto stable_since=std::chrono::steady_clock::now();
 mesh([&]{
  auto now=std::chrono::steady_clock::now();
  if(!linked(a,ac.id)||!linked(b,bc.id)||!linked(c,cpa.id)||!linked(c,cpb.id)){
   stable_since=now;
   return false;
  }
  if(now-stable_since<std::chrono::milliseconds(500))return false;
  for(auto device:{&a,&b,&c}){
   auto peers=take(device->service->config()).peers;
   if(peers.size()!=2)return false;
   for(const auto& peer:peers)if(peer.remote_device_id.empty())return false;
  }
  return true;
 });
 stage="three device delivery";
 auto an=a.count(),bn=b.count();std::string third="copy from C";c.send({{0,"portable","text/plain",CanonicalKind::Text,Bytes(third.begin(),third.end())}});
 mesh([&]{return a.count()==an+1&&b.count()==bn+1&&a.writes.size()==2;});
 CHECK(take(lan::entry_origin(*a.store,take(list_history(*a.store))[0].id))=="C");CHECK(c.count()==1);CHECK(b.writes.size()==1);
 if(const char* cycles=std::getenv("CLIPTIQ_LAN_STABILITY_CYCLES")){
  unsigned total=unsigned(std::stoul(cycles));
  for(unsigned n=0;n<total;++n){
   a.writes.clear();b.writes.clear();c.writes.clear();
   auto& sender=n%2?a:c;auto& receiver=n%2?c:a;
   std::string marker="Cliptiq stress "+std::to_string(n)+std::string(4096,'x');
   std::vector<Representation> payload{{0,"portable","text/plain",CanonicalKind::Text,Bytes(marker.begin(),marker.end())}};
#ifdef _WIN32
   // Windows carries the two formats on one clipboard item and stores text in UTF-16LE.
   constexpr unsigned image_item=0;
   auto expected=take(lan::native_snapshot(
       {lan::new_id(),lan::new_id(),1,1,payload},CapturePlatform::Windows)).representations.front().data;
#else
   constexpr unsigned image_item=1;
   auto expected=payload.front().data;
#endif
   if(n%3==0)payload.push_back({image_item,"portable","image/png",CanonicalKind::Image,png});
   stage="stress "+std::to_string(n);sender.send(std::move(payload));
   mesh([&]{return !receiver.writes.empty()&&std::any_of(receiver.writes.back().representations.begin(),receiver.writes.back().representations.end(),[&](const Representation& r){return r.kind==CanonicalKind::Text&&r.data==expected;});});
   CHECK(a.count()<=30&&b.count()<=30&&c.count()<=30);
   if((n+1)%50==0)std::cout<<"STRESS "<<n+1<<" bounded history, bidirectional TLS text/PNG"<<std::endl;
  }
 }
 if(std::getenv("CLIPTIQ_LAN_IDLE_BENCH")){std::cout<<"READY three connected services idle"<<std::endl;auto until=std::chrono::steady_clock::now()+std::chrono::seconds(40);while(std::chrono::steady_clock::now()<until){a.service->poll();b.service->poll();c.service->poll();std::this_thread::sleep_for(std::chrono::milliseconds(20));}}
 a.service->stop();b.service->stop();c.service->stop();CHECK(!a.service->running()&&!b.service->running()&&!c.service->running());std::cout<<"PASS real TLS Service pair: text/PNG/URL, provenance, no echo, history-only, snippet sync, stop\n";
 }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
