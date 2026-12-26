#include "DesktopStyle.hpp"
#include "cliptiq/settings.hpp"
#include "../LocaleNative.hpp"
#import <AppKit/AppKit.h>
#include <thread>
#include <array>
using namespace cliptiq;
// A short settings document must stay at the top of its scroll viewport.
@interface CliptiqSettingsClipView : NSClipView
@end
@implementation CliptiqSettingsClipView
- (BOOL)isFlipped { return YES; }
@end
@interface CliptiqShortcutField : NSTextField
@end
@implementation CliptiqShortcutField
@end
@interface CliptiqShortcutEditor : NSTextView
@property(nonatomic, weak) NSTextField *field;
@end
@implementation CliptiqShortcutEditor
- (void)keyDown:(NSEvent *)event {
  auto flags = event.modifierFlags;
  unsigned mods = ((flags & NSEventModifierFlagControl) ? 1u : 0u) |
                  ((flags & NSEventModifierFlagShift) ? 2u : 0u) |
                  ((flags & NSEventModifierFlagOption) ? 4u : 0u) |
                  ((flags & NSEventModifierFlagCommand) ? 8u : 0u);
  if (!mods && event.keyCode == 51) {
    self.string = @"";
    self.field.stringValue = @"";
    return;
  }
  auto characters = event.charactersIgnoringModifiers.uppercaseString;
  std::string key;
  if (characters.length == 1) {
    auto c = [characters characterAtIndex:0];
    if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
      key = char(c);
    else if (c >= NSF1FunctionKey && c <= NSF11FunctionKey)
      key = "F" + std::to_string(c - NSF1FunctionKey + 1);
  }
  if (mods && !key.empty()) {
    auto value = format_chord({mods, key});
    if (parse_chord(value)) {
      auto string = [[NSString alloc] initWithBytes:value.data()
                                             length:value.size()
                                           encoding:NSUTF8StringEncoding];
      self.string = string;
      self.field.stringValue = string;
      return;
    }
  }
  [super keyDown:event];
}
@end
@interface CliptiqSettingsActions : NSObject <NSWindowDelegate, NSTabViewDelegate, NSTableViewDataSource, NSTableViewDelegate> {
@public
  std::function<void()> save;
  std::function<void(unsigned)> selectPage;
  __weak NSTabView *pages;
  __weak NSTableView *sidebar;
  __weak NSTextField *heading;
  std::function<void()> closed;
  std::function<void()> advanced;
  std::function<void()> changePassword;
  std::function<void()> checkUpdates;
  std::function<void()> snippetSecurity;
  std::function<void(bool)> preview;
  CliptiqShortcutEditor *editor;
}
- (void)advanced:(id)sender;
- (void)changePassword:(id)sender;
- (void)checkUpdates:(id)sender;
- (void)snippetSecurity:(id)sender;
- (void)apply:(id)sender;
- (void)preview:(id)sender;
@end
@implementation CliptiqSettingsActions
- (void)windowWillClose:(NSNotification *)note { (void)note;if(closed)closed(); }
- (void)tabView:(NSTabView *)view didSelectTabViewItem:(NSTabViewItem *)item {
  NSInteger index=[view indexOfTabViewItem:item];
  if(index==NSNotFound || index<0)return;
  heading.stringValue=item.label;
  if(sidebar.selectedRow!=index){
    [sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:index] byExtendingSelection:NO];
    [sidebar scrollRowToVisible:index];
  }
  if(selectPage)selectPage(unsigned(index));
}
- (NSInteger)numberOfRowsInTableView:(NSTableView *)table {
  return pages.numberOfTabViewItems;
}
- (NSView *)tableView:(NSTableView *)table viewForTableColumn:(NSTableColumn *)column row:(NSInteger)row {
  NSString *title=[pages tabViewItemAtIndex:row].label;
  auto cell=[[NSTableCellView alloc] initWithFrame:NSMakeRect(0,0,column.width,table.rowHeight)];
  auto text=[NSTextField labelWithString:title];
  text.frame=NSMakeRect(8,7,column.width-16,20);
  text.autoresizingMask=NSViewWidthSizable;
  text.lineBreakMode=NSLineBreakByTruncatingTail;
  cell.textField=text;
  cell.toolTip=title;
  [cell addSubview:text];
  return cell;
}
- (void)tableViewSelectionDidChange:(NSNotification *)note {
  NSInteger row=sidebar.selectedRow;
  if(row>=0 && row<pages.numberOfTabViewItems && pages.selectedTabViewItem!=[pages tabViewItemAtIndex:row])
    [pages selectTabViewItemAtIndex:row];
}
- (void)advanced:(id)sender { (void)sender;if(advanced)advanced(); }
- (void)changePassword:(id)sender { if (changePassword) changePassword(); }
- (void)checkUpdates:(id)sender { (void)sender;if(checkUpdates)checkUpdates(); }
- (void)snippetSecurity:(id)sender { (void)sender;if(snippetSecurity)snippetSecurity(); }
- (void)preview:(id)sender { if (preview) preview([sender tag] != 0); }
- (void)apply:(id)sender {
  (void)sender;
  if (save)
    save();
}
- (id)windowWillReturnFieldEditor:(NSWindow *)window toObject:(id)object {
  (void)window;
  if ([object isKindOfClass:CliptiqShortcutField.class]) {
    if (!editor) {
      editor = [[CliptiqShortcutEditor alloc] initWithFrame:NSZeroRect];
      editor.fieldEditor = YES;
    }
    editor.field = object;
    return editor;
  }
  return nil;
}
@end
namespace cliptiq {
namespace {
NSString *str(const std::string &s) {
  return [[NSString alloc] initWithBytes:s.data()
                                  length:s.size()
                                encoding:NSUTF8StringEncoding]
             ?: @"Invalid UTF-8";
}
using Choices = std::vector<std::pair<std::string, NSString *>>;
Choices choices(const std::string &key) {
  if (key == "sort") return {{"0", loc(@"Copy time")}, {"1", loc(@"Last used")}};
  if (key == "unknown_source") return {{"0", loc(@"Reject when exclusions exist")}, {"1", loc(@"Allow")}, {"2", loc(@"Reject")}};
  if (key.find("modifier") != std::string::npos) return {{"0", loc(@"None")}, {"1", @"Control"}, {"2", @"Shift"}, {"4", @"Option"}, {"8", @"Command"}};
  if (key == "cleanup_seconds") return {{"300", loc(@"5 minutes")}, {"1800", loc(@"30 minutes")}, {"3600", loc(@"1 hour")}, {"14400", loc(@"4 hours")}, {"28800", loc(@"8 hours")}, {"86400", loc(@"1 day")}, {"259200", loc(@"3 days")}, {"604800", loc(@"1 week")}};
  if (key == "updates_interval") return {{"3600", loc(@"Every hour")}, {"86400", loc(@"Every day")}, {"604800", loc(@"Every week")}, {"2592000", loc(@"Every 30 days")}};
  if (key == "locale") return {{"auto", loc(@"System language")}, {"ru", @"\u0420\u0443\u0441\u0441\u043a\u0438\u0439"}, {"en", @"English"}};
  return {};
}
} // namespace
struct NativeSettings::State : std::enable_shared_from_this<State> {
  std::thread::id owner = std::this_thread::get_id();
  NSWindow *window = nil;
  NSTextField *message = nil;
  CliptiqSettingsActions *target = nil;
  Settings settings;
  std::function<void(void*)> advanced;
  std::function<void()> change_password;
  std::function<void()> update_check;
  std::function<void()> snippet_security;
  std::function<Result<void>()> apply_advanced;
  NSTabView *tabs=nil;
  std::array<bool,11> loaded{};
  std::function<void(unsigned)> load_page;
  std::function<void(bool, int)> preview;
  NSButton *previewCopy = nil, *previewPaste = nil;
  std::function<Result<void>(Settings)> apply;
  std::function<Result<void>(const HotkeyMap &)> authorize;
  struct Control {
    std::string key;
    NSView *view;
    bool boolean, multiline;
  };
  std::vector<Control> controls;
  ~State() {
    if (target)
      target->save = {};
    if (target) target->preview = {};
    [window close];
  }
  void save() {
    auto keep = shared_from_this();
    [window makeFirstResponder:nil];
    if(apply_advanced && [tabs indexOfTabViewItem:tabs.selectedTabViewItem]==9){
      auto result=apply_advanced();
      message.stringValue=result?loc(@"Network settings saved."):str(result.error().message);
      return;
    }
    std::map<std::string, std::string> values;
    for (auto &c : controls) {
      if (c.boolean)
        values[c.key] =
            [(NSButton *)c.view state] == NSControlStateValueOn ? "1" : "0";
      else if ([c.view isKindOfClass:NSPopUpButton.class]) {
        NSString *value = [[(NSPopUpButton *)c.view selectedItem] representedObject];
        values[c.key] = value.UTF8String ?: "";
      }
      else if (c.multiline)
        values[c.key] = [(NSTextView *)c.view string].UTF8String ?: "";
      else
        values[c.key] = [(NSTextField *)c.view stringValue].UTF8String ?: "";
    }
    auto draft = edit_settings(settings, values);
    if (!draft) {
      message.stringValue = str(draft.error().message);
      return;
    }
    auto result = apply(draft.value());
    if (!result) {
      message.stringValue = str(result.error().message);
      return;
    }
    settings = std::move(draft.value());
    ++settings.revision;
    message.stringValue = loc(@"Saved. Unsupported functions remain disabled.");
  }
};
NativeSettings::NativeSettings() : state_(std::make_shared<State>()) {}
NativeSettings::~NativeSettings() = default;
Result<void>
NativeSettings::show(Settings settings, const Capabilities &caps,
                     std::function<Result<void>(Settings)> callback,
                     std::function<Result<void>(const HotkeyMap &)> authorize) {
  @autoreleasepool {
  auto s = state_;
  if (s->owner != std::this_thread::get_id() || !NSThread.isMainThread)
    return Error{ErrorCode::InvalidArgument, "Settings require main thread"};
  auto valid = validate_settings(settings);
  if (!valid)
    return valid;
  [NSApplication sharedApplication];
  if (s->target)
    s->target->save = {};
  [s->window close];
  s->controls.clear();s->load_page={};s->loaded={};s->previewCopy=nil;s->previewPaste=nil;
  s->settings = std::move(settings);
  s->apply = std::move(callback);
  s->authorize = std::move(authorize);
  s->window = [[NSWindow alloc]
      initWithContentRect:NSMakeRect(120, 120, 1000, 700)
                styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                          NSWindowStyleMaskResizable
                  backing:NSBackingStoreBuffered
                    defer:NO];
  s->window.releasedWhenClosed = NO;
  s->window.title = loc(@"Cliptiq Settings");
  // The network panel contains 676 pt wide controls.
  s->window.contentMinSize = NSMakeSize(s->advanced ? 960 : 760, 480);
  s->target = [CliptiqSettingsActions new];
  s->window.delegate = s->target;
  std::weak_ptr<State> weak = s;
  s->target->closed=[weak]{if(auto s=weak.lock()){
    s->controls.clear();s->load_page={};s->loaded={};s->tabs.delegate=nil;s->tabs=nil;
    s->previewCopy=nil;s->previewPaste=nil;s->message=nil;s->target->editor=nil;
    s->window.contentView=[NSView new];
  }};
  s->target->save = [weak] {
    if (auto state = weak.lock())
      state->save();
  };
  s->target->preview = [weak](bool paste) {
    if (auto state = weak.lock()) {
      [state->window makeFirstResponder:nil];
      for (const auto &c : state->controls) if (c.key == "sound_volume") {
        auto value = [(NSTextField *)c.view stringValue].UTF8String ?: "";
        auto draft = edit_settings(state->settings, {{"sound_volume", value}});
        if (!draft) { state->message.stringValue = str(draft.error().message); return; }
        if (state->preview) state->preview(paste, std::stoi(draft.value().values.at("sound_volume")));
      }
    }
  };
  constexpr CGFloat rail=200;
  auto root=s->window.contentView;
  auto title=[NSTextField labelWithString:loc(@"Settings")];
  title.font=[NSFont systemFontOfSize:18 weight:NSFontWeightSemibold];
  title.frame=NSMakeRect(16,650,rail-24,28);
  title.autoresizingMask=NSViewMinYMargin;
  [root addSubview:title];
  auto navigation=[[NSScrollView alloc] initWithFrame:NSMakeRect(8,12,rail-16,622)];
  navigation.autoresizingMask=NSViewHeightSizable;
  navigation.hasVerticalScroller=YES;
  navigation.autohidesScrollers=YES;
  navigation.drawsBackground=NO;
  auto sidebar=[[NSTableView alloc] initWithFrame:navigation.contentView.bounds];
  sidebar.identifier=@"settings-sidebar";
  sidebar.headerView=nil;
  sidebar.rowHeight=36;
  sidebar.intercellSpacing=NSMakeSize(0,2);
  sidebar.allowsEmptySelection=NO;
  sidebar.selectionHighlightStyle=NSTableViewSelectionHighlightStyleSourceList;
  sidebar.backgroundColor=NSColor.clearColor;
  sidebar.autoresizingMask=NSViewWidthSizable;
  [sidebar setAccessibilityLabel:loc(@"Settings")];
  auto column=[[NSTableColumn alloc] initWithIdentifier:@"section"];
  column.width=NSWidth(navigation.contentView.bounds);
  column.resizingMask=NSTableColumnAutoresizingMask;
  [sidebar addTableColumn:column];
  navigation.documentView=sidebar;
  [root addSubview:navigation];
  auto heading=[NSTextField labelWithString:@""];
  heading.font=title.font;
  heading.frame=NSMakeRect(rail+16,650,760,28);
  heading.autoresizingMask=NSViewWidthSizable|NSViewMinYMargin;
  [root addSubview:heading];
  auto tabs = [[NSTabView alloc] initWithFrame:NSMakeRect(rail,80,788,554)];
  tabs.tabViewType=NSNoTabsNoBorder;
  s->tabs=tabs;
  tabs.identifier = @"settings-tabs";
  tabs.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
  [s->window.contentView addSubview:tabs];
  NSArray *names = @[
    loc(@"General"), loc(@"Menu"), loc(@"Types"), loc(@"Excluded"),
    loc(@"Shortcuts"), loc(@"Updates"), loc(@"Beta"), loc(@"About"), loc(@"Sounds"), loc(@"Network")
  ];
  auto stacks=[NSMutableArray<NSStackView*> new];
  const unsigned securityPage = s->advanced ? 10u : 9u;
  for (unsigned g = 0; g < securityPage + unsigned(bool(s->snippet_security)); ++g) {
    auto name = g == securityPage ? loc(@"Security") : names[g];
    auto item = [[NSTabViewItem alloc] initWithIdentifier:name];
    item.label = name;
    auto scroll =
        [[NSScrollView alloc] initWithFrame:NSMakeRect(0, 0, 850, 570)];
    scroll.contentView = [[CliptiqSettingsClipView alloc] initWithFrame:scroll.contentView.frame];
    scroll.hasVerticalScroller = YES;
    auto stack = [NSStackView new];
    stack.orientation = NSUserInterfaceLayoutOrientationVertical;
    stack.alignment = NSLayoutAttributeLeading;
    scroll.backgroundColor = desktop::panel();
    stack.spacing = 16;
    stack.edgeInsets = NSEdgeInsetsMake(16, 16, 16, 16);
    stack.translatesAutoresizingMaskIntoConstraints = NO;
    scroll.documentView = stack;
    [NSLayoutConstraint activateConstraints:@[
      [stack.leadingAnchor constraintEqualToAnchor:scroll.contentView.leadingAnchor],
      [stack.topAnchor constraintEqualToAnchor:scroll.contentView.topAnchor],
      [stack.widthAnchor constraintEqualToAnchor:scroll.contentView.widthAnchor]
    ]];
    item.view = scroll;
    [stacks addObject:stack];
    [tabs addTabViewItem:item];
  }
  s->load_page=[weak,caps,stacks,securityPage](unsigned page){
  auto s=weak.lock();if(!s||page>=stacks.count||s->loaded[page])return;s->loaded[page]=true;
  if (page == securityPage) {
    s->target->snippetSecurity = s->snippet_security;
    auto button = [NSButton buttonWithTitle:loc(@"Snippet encryption")
                                     target:s->target action:@selector(snippetSecurity:)];
    [stacks[page] addArrangedSubview:button];
    if (s->change_password) {
      s->target->changePassword = s->change_password;
      auto change = [NSButton buttonWithTitle:loc(@"Change master password")
                                       target:s->target action:@selector(changePassword:)];
      [stacks[page] addArrangedSubview:change];
    }
    return;
  }
  for (auto &f : settings_fields(s->settings, caps)) {
    if(unsigned(f.group)!=page)continue;
    auto row = [NSStackView new];
    row.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    row.spacing = 12;
    auto label = [NSTextField wrappingLabelWithString:str(f.label)];
    [row addArrangedSubview:label];
    [label.widthAnchor constraintEqualToAnchor:row.widthAnchor multiplier:0.48].active = YES;
    NSView *control = nil;
    bool multiline = f.key == "excluded";
    auto options = choices(f.key);
    bool boolean = f.boolean && options.empty();
    if (boolean) {
      auto button = [NSButton checkboxWithTitle:@"" target:nil action:nullptr];
      button.state =
          f.value == "1" ? NSControlStateValueOn : NSControlStateValueOff;
      button.enabled = f.enabled;
      control = button;
    } else if (!options.empty()) {
      auto popup = [NSPopUpButton new];
      bool matched = false;
      for (const auto &option : options) {
        [popup addItemWithTitle:option.second];
        popup.lastItem.representedObject = str(option.first);
        if (option.first == f.value) { [popup selectItem:popup.lastItem]; matched = true; }
      }
      if (!matched) {
        [popup addItemWithTitle:str(f.value)];
        popup.lastItem.representedObject = str(f.value);
        [popup selectItem:popup.lastItem];
      }
      popup.enabled = f.enabled;
      control = popup;
    } else if (multiline) {
      auto text = [[NSTextView alloc] initWithFrame:NSMakeRect(0, 0, 300, 85)];
      text.string = str(f.value);
      text.editable = f.enabled;
      text.richText = NO;
      control = text;
    } else {
      auto field = f.shortcut ? [CliptiqShortcutField new] : [NSTextField new];
      field.stringValue = str(f.value);
      field.enabled = f.enabled;
      control = field;
    }
    control.identifier = str(f.key);
    [control setAccessibilityLabel:str(f.label)];
    control.toolTip = str(f.reason.empty() ? f.label : f.reason);
    [row addArrangedSubview:control];
    [control.widthAnchor constraintEqualToAnchor:row.widthAnchor multiplier:0.48].active = YES;
    if (multiline)
      [control.heightAnchor constraintEqualToConstant:85].active = YES;
    auto group = desktop::box(desktop::group(), 8);
    auto fields = [NSStackView new];
    fields.orientation = NSUserInterfaceLayoutOrientationVertical;
    fields.alignment = NSLayoutAttributeLeading;
    fields.spacing = 4;
    fields.edgeInsets = NSEdgeInsetsMake(12,16,12,16);
    fields.translatesAutoresizingMaskIntoConstraints = NO;
    [group.contentView addSubview:fields];
    [stacks[page] addArrangedSubview:group];
    [fields addArrangedSubview:row];
    [NSLayoutConstraint activateConstraints:@[
      [group.widthAnchor constraintEqualToAnchor:stacks[page].widthAnchor constant:-32],
      [fields.leadingAnchor constraintEqualToAnchor:group.leadingAnchor],
      [fields.trailingAnchor constraintEqualToAnchor:group.trailingAnchor],
      [fields.topAnchor constraintEqualToAnchor:group.topAnchor],
      [fields.bottomAnchor constraintEqualToAnchor:group.bottomAnchor],
      [row.widthAnchor constraintEqualToAnchor:fields.widthAnchor constant:-32]
    ]];
    for (const auto &description : {f.description, f.reason}) {
      if (description.empty()) continue;
      auto help = [NSTextField wrappingLabelWithString:str(description)];
      help.font = [NSFont systemFontOfSize:12];
      help.textColor = desktop::secondary();
      [fields addArrangedSubview:help];
      [help.widthAnchor constraintEqualToAnchor:row.widthAnchor].active = YES;
    }
    s->controls.push_back({f.key, control, boolean, multiline});
  }
  if(page==unsigned(SettingsGroup::Updates) && s->update_check){
    s->target->checkUpdates=s->update_check;
    auto button=[NSButton buttonWithTitle:loc(@"Check for Updates")
                                   target:s->target action:@selector(checkUpdates:)];
    [stacks[page] addArrangedSubview:button];
  }
  if(page==unsigned(SettingsGroup::Sounds)){
  auto previews = [NSStackView new];
  previews.orientation = NSUserInterfaceLayoutOrientationVertical;
  for (int n = 0; n < 2; ++n) {
    auto button = [NSButton buttonWithTitle:n ? loc(@"Test paste sound") : loc(@"Test copy sound") target:s->target action:@selector(preview:)];
    button.tag = n;
    button.enabled = bool(s->preview);
    [previews addArrangedSubview:button];
    if (n) s->previewPaste = button; else s->previewCopy = button;
  }
  [stacks[unsigned(SettingsGroup::Sounds)] addArrangedSubview:previews];
  }
  if(page==9&&s->advanced) s->advanced((__bridge void*)stacks[9]);
  };
  s->target->selectPage=[weak](unsigned page){if(auto s=weak.lock())if(s->load_page)s->load_page(page);};
  s->target->pages=tabs;
  s->target->sidebar=sidebar;
  s->target->heading=heading;
  sidebar.dataSource=s->target;
  sidebar.delegate=s->target;
  [sidebar reloadData];
  [tabs selectTabViewItemAtIndex:0];
  tabs.delegate=s->target;
  [s->target tabView:tabs didSelectTabViewItem:tabs.selectedTabViewItem];
  auto apply = [NSButton buttonWithTitle:loc(@"Apply")
                                  target:s->target
                                  action:@selector(apply:)];
  apply.identifier = @"apply";
  [apply sizeToFit];
  apply.frame = NSMakeRect(984 - apply.frame.size.width, 20, apply.frame.size.width, 32);
  apply.autoresizingMask = NSViewMinXMargin;
  [s->window.contentView addSubview:apply];
  s->message =
      [NSTextField wrappingLabelWithString:loc(@"Shortcut fields record chords. Backspace clears optional bindings; conflicts retain old settings.")];
  s->message.frame = NSMakeRect(rail+16, 12, apply.frame.origin.x - rail - 28, 52);
  s->message.autoresizingMask = NSViewWidthSizable;
  [s->window.contentView addSubview:s->message];
  [s->window makeKeyAndOrderFront:nil];
  return {};
  }
}
Result<void> NativeSettings::process_events() {
  if (state_->owner != std::this_thread::get_id() || !NSThread.isMainThread)
    return Error{ErrorCode::InvalidArgument, "Settings require main thread"};
  return {};
}
std::uintptr_t NativeSettings::native_handle() const {
  return reinterpret_cast<std::uintptr_t>((__bridge void *)state_->window);
}
bool NativeSettings::confirm_clear() const {
  auto alert = [NSAlert new];
  alert.messageText = loc(@"Clear Cliptiq history?");
  alert.informativeText = loc(@"Snippets and current system clipboard remain.");
  [alert addButtonWithTitle:loc(@"Clear")];
  [alert addButtonWithTitle:loc(@"Cancel")];
  return [alert runModal] == NSAlertFirstButtonReturn;
}
void NativeSettings::advanced_apply(std::function<Result<void>()> cb) {state_->apply_advanced=std::move(cb);}
void NativeSettings::advanced(std::function<void(void*)> cb) { state_->advanced=std::move(cb); }
void NativeSettings::change_master_password(std::function<void()> cb) {
  state_->change_password = std::move(cb);
}
void NativeSettings::update_check(std::function<void()> cb) { state_->update_check=std::move(cb); }
void NativeSettings::snippet_security(std::function<void()> cb) { state_->snippet_security=std::move(cb); }
void NativeSettings::sound_preview(std::function<void(bool, int)> callback) {
  state_->preview = std::move(callback);
  state_->previewCopy.enabled = bool(state_->preview);
  state_->previewPaste.enabled = bool(state_->preview);
}
void NativeSettings::status(const std::string &value) {
  if (state_->message)
    state_->message.stringValue = str(value);
}
bool NativeSettings::record_chord(const KeyChord &chord) {
  auto s = state_;
  if (!s->window.isVisible || !s->window.isKeyWindow)
    return false;
  auto responder = s->window.firstResponder;
  NSTextField *field = nil;
  if ([responder isKindOfClass:CliptiqShortcutEditor.class])
    field = [(CliptiqShortcutEditor *)responder field];
  else if ([responder isKindOfClass:CliptiqShortcutField.class])
    field = (NSTextField *)responder;
  if (!field)
    return false;
  auto value = str(format_chord(chord));
  field.stringValue = value;
  if ([responder isKindOfClass:NSTextView.class])
    [(NSTextView *)responder setString:value];
  return true;
}
} // namespace cliptiq
