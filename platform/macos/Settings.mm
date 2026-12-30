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
@interface CliptiqSettingsRow : NSTableRowView
@end
@implementation CliptiqSettingsRow
- (void)drawSelectionInRect:(NSRect)rect {
  [desktop::selection() setFill];
  [[NSBezierPath bezierPathWithRoundedRect:self.bounds xRadius:5 yRadius:5] fill];
}
- (NSBackgroundStyle)interiorBackgroundStyle { return NSBackgroundStyleNormal; }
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
- (void)openProject:(id)sender {
  [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:@"https://github.com/Hydrock/Cliptiq"]];
}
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
- (NSTableRowView *)tableView:(NSTableView *)table rowViewForRow:(NSInteger)row {
  return [CliptiqSettingsRow new];
}
- (NSView *)tableView:(NSTableView *)table viewForTableColumn:(NSTableColumn *)column row:(NSInteger)row {
  NSString *title=[pages tabViewItemAtIndex:row].label;
  auto cell=[[NSTableCellView alloc] initWithFrame:NSMakeRect(0,0,column.width,table.rowHeight)];
  auto text=[NSTextField labelWithString:title];
  text.frame=NSMakeRect(8,9,column.width-16,18);
  text.font=[NSFont systemFontOfSize:13 weight:NSFontWeightSemibold];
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
  if (key == "sound_pair") return {{"0", loc(@"Classic")}, {"1", loc(@"Drops")}, {"2", loc(@"Bells")}};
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
  std::function<Result<bool>()> encryption_status;
  std::function<void()> change_password;
  std::function<void()> update_check;
  std::function<void()> snippet_security;
  std::function<Result<void>()> apply_advanced;
  NSTabView *tabs=nil;
  std::array<bool,11> loaded{};
  std::function<void(unsigned)> load_page;
  std::function<void(bool, unsigned, unsigned)> preview;
  NSButton *previewCopy = nil, *previewPaste = nil;
  std::function<Result<void>(Settings)> apply;
  std::function<Result<void>(const HotkeyMap &)> authorize;
  struct Control {
    std::string key;
    NSView *view;
    bool boolean, multiline;
  };
  std::map<std::string, std::string> control_values(bool sound_only = false) const {
    std::map<std::string, std::string> values;
    for (const auto &c : controls) {
      if (sound_only && c.key != "sound_volume" && c.key != "sound_pair") continue;
      if (c.boolean)
        values[c.key] =
            [(NSSwitch *)c.view state] == NSControlStateValueOn ? "1" : "0";
      else if ([c.view isKindOfClass:NSPopUpButton.class]) {
        NSString *value = [[(NSPopUpButton *)c.view selectedItem] representedObject];
        values[c.key] = value.UTF8String ?: "";
      }
      else if (c.multiline)
        values[c.key] = [(NSTextView *)c.view string].UTF8String ?: "";
      else
        values[c.key] = [(NSTextField *)c.view stringValue].UTF8String ?: "";
    }
    return values;
  }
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
    auto draft = edit_settings(settings, control_values());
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
      auto draft = edit_settings(state->settings, state->control_values(true));
      if (!draft) { state->message.stringValue = str(draft.error().message); return; }
      const auto& values = draft.value().values;
      if (state->preview) state->preview(paste, std::stoul(values.at("sound_volume")),
                                         std::stoul(values.at("sound_pair")));
    }
  };
  constexpr CGFloat rail=desktop::railWidth;
  auto root=s->window.contentView;
  auto railBackground=desktop::box(desktop::shell());
  railBackground.frame=root.bounds;
  railBackground.autoresizingMask=NSViewWidthSizable|NSViewHeightSizable;
  [root addSubview:railBackground];
  auto panel=desktop::box(desktop::panel(),8);
  panel.frame=NSMakeRect(rail,8,792,692);
  panel.autoresizingMask=NSViewWidthSizable|NSViewHeightSizable;
  [root addSubview:panel];
  for (bool top : {true,false}) {
    auto rule=desktop::box(desktop::line());
    rule.frame=NSMakeRect(rail,top ? 700-desktop::headerHeight : 72,792,1);
    rule.autoresizingMask=NSViewWidthSizable|(top ? NSViewMinYMargin : NSViewMaxYMargin);
    [root addSubview:rule];
  }
  auto title=[NSTextField labelWithString:loc(@"Settings")];
  title.font=[NSFont systemFontOfSize:18 weight:NSFontWeightSemibold];
  title.frame=NSMakeRect(16,659,rail-24,26);
  title.autoresizingMask=NSViewMinYMargin;
  [root addSubview:title];
  auto navigation=[[NSScrollView alloc] initWithFrame:NSMakeRect(8,12,rail-16,624)];
  navigation.autoresizingMask=NSViewHeightSizable;
  navigation.hasVerticalScroller=YES;
  navigation.autohidesScrollers=YES;
  navigation.drawsBackground=NO;
  auto sidebar=[[NSTableView alloc] initWithFrame:navigation.contentView.bounds];
  sidebar.identifier=@"settings-sidebar";
  desktop::styleTable(sidebar,desktop::navHeight);
  sidebar.intercellSpacing=NSMakeSize(0,desktop::navGap);
  sidebar.allowsEmptySelection=NO;
  sidebar.allowsColumnResizing=NO;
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
  heading.identifier=@"settings-heading";
  heading.frame=NSMakeRect(rail+16,659,760,26);
  heading.autoresizingMask=NSViewWidthSizable|NSViewMinYMargin;
  [root addSubview:heading];
  auto tabs = [[NSTabView alloc] initWithFrame:NSMakeRect(rail+1,73,790,571)];
  tabs.tabViewType=NSNoTabsNoBorder;
  s->tabs=tabs;
  tabs.identifier = @"settings-tabs";
  tabs.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
  [s->window.contentView addSubview:tabs];
  NSArray *names = @[
    loc(@"General"), loc(@"Menu"), loc(@"Types"), loc(@"Excluded"),
    loc(@"Shortcuts"), loc(@"Updates"), loc(@"More"), loc(@"About"), loc(@"Sounds"), loc(@"Network")
  ];
  auto stacks=[NSMutableArray<NSStackView*> new];
  const unsigned securityPage = s->advanced ? 10u : 9u;
  for (unsigned g = 0; g < securityPage + unsigned(bool(s->snippet_security)); ++g) {
    NSString *name = g == securityPage ? loc(@"Security") : names[g];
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
    stack.spacing = 24;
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
    auto status = [NSTextField labelWithString:@""];
    status.identifier = @"settings-encryption-status";
    status.textColor = desktop::secondary();
    auto refresh = [weak,status] {
      auto state = weak.lock();
      if (!state || !state->encryption_status) return;
      auto encrypted = state->encryption_status();
      status.stringValue = encrypted ? (encrypted.value() ? loc(@"On") : loc(@"Off")) : @"—";
      status.toolTip = encrypted ? nil : str(encrypted.error().message);
    };
    refresh();
    s->target->snippetSecurity = [weak,refresh] {
      if (auto state=weak.lock()) state->snippet_security();
      refresh();
    };
    auto button = [NSButton buttonWithTitle:loc(@"Snippet encryption")
                                     target:s->target action:@selector(snippetSecurity:)];
    auto security = desktop::section(stacks[page]);
    button.identifier = @"settings-encryption";
    button.image = desktop::symbol(@"lock");
    button.imagePosition = NSImageLeading;
    auto actions = [NSStackView stackViewWithViews:@[button, [NSView new], status]];
    actions.spacing = 12;
    desktop::addRow(security, actions, 60);
    if (s->change_password) {
      s->target->changePassword = s->change_password;
      auto change = [NSButton buttonWithTitle:loc(@"Change master password")
                                       target:s->target action:@selector(changePassword:)];
      auto passwordRow = [NSStackView stackViewWithViews:@[change, [NSView new]]];
      desktop::addRow(security, passwordRow);
    }
    return;
  }
  NSStackView *fields = nil;
  if (page == unsigned(SettingsGroup::Donate)) {
    fields = desktop::section(stacks[page]);
    auto version = [NSTextField labelWithString:@"v" CLIPTIQ_VERSION];
    version.identifier = @"settings-version";
    version.textColor = desktop::secondary();
    auto row = [NSStackView stackViewWithViews:@[[NSTextField labelWithString:@"Cliptiq"], [NSView new], version]];
    desktop::addRow(fields, row);
  }
  for (auto &f : settings_fields(s->settings, caps)) {
    if(unsigned(f.group)!=page)continue;
    if (!fields || f.key == "confirm_clear" || f.key == "login" ||
        f.key == "numbered" || f.key == "screenshots" || f.key == "excluded")
      fields = desktop::section(stacks[page]);
    auto row = [NSStackView new];
    row.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    row.alignment = NSLayoutAttributeCenterY;
    row.spacing = 12;
    auto labels = [NSStackView new];
    labels.orientation = NSUserInterfaceLayoutOrientationVertical;
    labels.alignment = NSLayoutAttributeLeading;
    labels.spacing = 2;
    labels.edgeInsets = NSEdgeInsetsMake(10,0,10,0);
    [row addArrangedSubview:labels];
    auto addLabel = [&](NSString *text, bool secondary) {
      auto label = [NSTextField wrappingLabelWithString:text];
      label.font = [NSFont systemFontOfSize:secondary ? 12 : 13];
      label.textColor = secondary ? desktop::secondary() : NSColor.labelColor;
      [labels addArrangedSubview:label];
      [label.widthAnchor constraintEqualToAnchor:labels.widthAnchor].active = YES;
    };
    NSString *name = str(f.label);
    if (f.key == "sort") name = loc(@"Sort by");
    if (f.key == "locale") name = loc(@"Language");
    if (f.key == "cleanup_seconds") name = loc(@"Cleanup interval");
    if (f.key == "unknown_source") name = loc(@"Unknown source");
    addLabel(name, false);
    if (!f.description.empty()) addLabel(str(f.description), true);
    if (!f.reason.empty() && f.key != "support") addLabel(str(f.reason), true);
    if (f.key == "support") {
      auto link = [NSButton buttonWithTitle:@"GitHub" target:s->target action:@selector(openProject:)];
      link.image = desktop::symbol(@"arrow.up.right.square");
      link.imagePosition = NSImageLeading;
      link.toolTip = str(f.value);
      [row addArrangedSubview:link];
      desktop::addRow(fields, row, 60);
      continue;
    }
    NSView *control = nil;
    bool multiline = f.key == "excluded";
    auto options = choices(f.key);
    bool boolean = f.boolean && options.empty();
    if (boolean) {
      auto button = [NSSwitch new];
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
    [control setAccessibilityLabel:name];
    control.toolTip = f.reason.empty() ? name : str(f.reason);
    NSView *widget = control;
    if (multiline) {
      auto scroll = [NSScrollView new];
      scroll.borderType = NSBezelBorder;
      scroll.hasVerticalScroller = YES;
      auto text = (NSTextView *)control;
      text.font = [NSFont systemFontOfSize:13];
      text.autoresizingMask = NSViewWidthSizable;
      text.textContainer.widthTracksTextView = YES;
      scroll.documentView = text;
      [scroll.heightAnchor constraintEqualToConstant:85].active = YES;
      widget = scroll;
    }
    [row addArrangedSubview:widget];
    [widget.trailingAnchor constraintEqualToAnchor:row.trailingAnchor].active = YES;
    if (boolean)
      [widget.widthAnchor constraintEqualToConstant:widget.fittingSize.width].active = YES;
    else
      [widget.widthAnchor constraintEqualToAnchor:row.widthAnchor multiplier:0.42].active = YES;
    desktop::addRow(fields, row, multiline ? 109 : (f.description.empty() ? 44 : 60));
    s->controls.push_back({f.key, control, boolean, multiline});
  }
  if(page==unsigned(SettingsGroup::Updates) && s->update_check){
    s->target->checkUpdates=s->update_check;
    auto button=[NSButton buttonWithTitle:loc(@"Check for Updates")
                                   target:s->target action:@selector(checkUpdates:)];
    button.identifier=@"settings-check-updates";
    button.image=desktop::symbol(@"arrow.triangle.2.circlepath");
    button.imagePosition=NSImageLeading;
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
  s->target->selectPage=[weak](unsigned page){
    if (auto s=weak.lock()) {
      s->message.stringValue = page == unsigned(SettingsGroup::Shortcuts)
        ? loc(@"Shortcut fields record chords. Backspace clears optional bindings; conflicts retain old settings.") : @"";
      if(s->load_page)s->load_page(page);
    }
  };
  s->message = [NSTextField wrappingLabelWithString:@""];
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
  apply.frame = NSMakeRect(976 - apply.frame.size.width, 24, apply.frame.size.width, 32);
  apply.autoresizingMask = NSViewMinXMargin;
  [s->window.contentView addSubview:apply];
  s->message.font = [NSFont systemFontOfSize:12];
  s->message.textColor = desktop::secondary();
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
void NativeSettings::encryption_status(std::function<Result<bool>()> cb) {
  state_->encryption_status = std::move(cb);
}
void NativeSettings::snippet_security(std::function<void()> cb) { state_->snippet_security=std::move(cb); }
void NativeSettings::sound_preview(std::function<void(bool, unsigned, unsigned)> callback) {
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
