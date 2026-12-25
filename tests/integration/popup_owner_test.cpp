#include "cliptiq/native_menu.hpp"
#define NOMINMAX
#include <windows.h>
#include <iostream>
#include <stdexcept>
static HWND popup_owner=nullptr;
static POINT anchor{};
static bool choose=false;
static int selection=0, menu_count=0;
extern "C" UINT cliptiq_test_track_popup(HMENU menu,UINT,int x,int y,HWND owner,LPTPMPARAMS){
 popup_owner=owner;anchor={x,y};menu_count=GetMenuItemCount(menu);if(selection)return GetMenuItemID(menu,selection-1);return choose?GetMenuItemID(menu,0):0;
}
int main(){try{
 using namespace cliptiq;
 NativeMenuOptions options;options.workspace_enabled=true;options.start_hidden=true;options.transient_popup=true;
 MenuCommand selected;
 NativeMenu ui(options,[&](auto command){selected=std::move(command);});
 auto initialized=ui.initialize();if(!initialized)throw std::runtime_error(initialized.error().message);
 MenuModel model;model.revision=1;MenuItem item;item.label="Test";item.id="entry";item.action=MenuAction::SelectHistory;model.items.push_back(item);
 if(!ui.update(model))throw std::runtime_error("model");
 if(ui.native_handles().menu)throw std::runtime_error("Closed popup retained native menu");
 auto main=reinterpret_cast<HWND>(ui.native_handles().window);
 SendMessageW(main,WM_THEMECHANGED,0,0);
 if(ui.native_handles().menu)throw std::runtime_error("Theme change allocated closed popup");
 RECT rect{0,0,1000,700};
 SendMessageW(main,WM_DPICHANGED,MAKELONG(144,144),reinterpret_cast<LPARAM>(&rect));
 if(ui.native_handles().menu)throw std::runtime_error("DPI change allocated closed popup");
 ShowWindow(main,SW_HIDE);
 InvocationContext ctx;ctx.keyboard=true;ctx.target="external-target";ctx.x=-200;ctx.y=160;
 if(!ui.show(ctx))throw std::runtime_error("show");
 if(!popup_owner||popup_owner==main)throw std::runtime_error("Popup raised workspace owner");
 if(IsWindowVisible(main)||IsWindowVisible(popup_owner))throw std::runtime_error("Popup left a visible application window");
 if(anchor.x!=-200||anchor.y!=160)throw std::runtime_error("Popup anchor changed");
 choose=true;
 if(!ui.show(ctx)||selected.invocation.target!=ctx.target||!selected.invocation.keyboard)
   throw std::runtime_error("Popup lost original paste target");
 if(ui.native_handles().menu)throw std::runtime_error("Selected popup retained native menu");
 model.revision=2;model.items[0].id="new-entry";
 if(!ui.update(model)||!ui.show(ctx)||selected.id!="new-entry"||selected.revision!=2)
   throw std::runtime_error("Transient popup used stale model");
 choose=false;selection=2;
 SendMessageW(main,WM_APP+1,0,MAKELPARAM(WM_CONTEXTMENU,1));
 if(menu_count!=4||selected.action!=MenuAction::OpenSettings||IsWindowVisible(main))
   throw std::runtime_error("Tray settings raised workspace or wrong menu");
 selection=3;SendMessageW(main,WM_APP+1,0,MAKELPARAM(WM_CONTEXTMENU,1));
 if(selected.action!=MenuAction::CheckUpdates)throw std::runtime_error("Tray update check missing");
 selection=4;SendMessageW(main,WM_APP+1,0,MAKELPARAM(WM_CONTEXTMENU,1));
 if(selected.action!=MenuAction::Quit)throw std::runtime_error("Tray exit missing");
 selection=1;SendMessageW(main,WM_APP+1,0,MAKELPARAM(WM_CONTEXTMENU,1));
 if(!IsWindowVisible(main))throw std::runtime_error("Tray open failed");
 std::cout<<"PASS independent popup owner, hidden workspace and screen anchor\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
