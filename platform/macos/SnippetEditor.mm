#include "DesktopStyle.hpp"
#include "../LocaleNative.hpp"
#include "../SaveFeedback.hpp"
#include "cliptiq/editor.hpp"
#import <AppKit/AppKit.h>
#include <algorithm>
#include <thread>
using namespace cliptiq;
@interface CliptiqEditorPane : NSView
@property(copy) void (^arrange)(NSSize);
@end
@implementation CliptiqEditorPane
- (void)layout {
  [super layout];
  if (self.arrange) self.arrange(self.bounds.size);
}
@end

@interface CliptiqSnippetNode : NSObject
@property(nonatomic, copy) NSString *itemID, *title;
@property(nonatomic) BOOL folder, enabled;
@property(nonatomic, strong) NSMutableArray<CliptiqSnippetNode *> *children;
@end
@implementation CliptiqSnippetNode
@end
@interface CliptiqSnippetBridge
    : NSObject <NSOutlineViewDataSource, NSOutlineViewDelegate, NSSplitViewDelegate,
                NSTextFieldDelegate, NSTextViewDelegate, NSWindowDelegate> {
@public
  NSArray<CliptiqSnippetNode *> *roots;
  std::function<void(int)> action;
  bool copy_enabled;
  std::function<void(CliptiqSnippetNode *)> select;
  std::function<void(int, NSString *)> edit;
  std::function<NSPasteboardItem *(CliptiqSnippetNode *)> drag;
  std::function<NSDragOperation(id<NSDraggingInfo>, id, NSInteger, BOOL)> drop;
  std::function<void()> cancel;
  std::function<bool()> can_close;
  NSOutlineView *outline;
  BOOL undo_enabled, redo_enabled;
  NSTextField *renaming;
  NSString *originalTitle;
  CliptiqSnippetNode *renamedNode;
  std::function<void(CliptiqSnippetNode *, NSString *)> renameTitle;
}
- (void)rename:(id)sender;
- (void)cancelRename;
- (void)copySnippet:(id)sender;
- (void)addFolder:(id)sender;
- (void)addSnippet:(id)sender;
- (void)remove:(id)sender;
- (void)undo:(id)sender;
- (void)redo:(id)sender;
- (void)enable:(id)sender;
@end
@interface CliptiqSnippetOutline : NSOutlineView
@property(nonatomic, weak) CliptiqSnippetBridge *bridge;
@end
@implementation CliptiqSnippetOutline
- (void)keyDown:(NSEvent *)event {
  if (event.keyCode == 120) { [self.bridge rename:nil]; return; }
  if(self.bridge && self.bridge->copy_enabled && (event.keyCode==36||event.keyCode==76)){[self.bridge copySnippet:nil];return;}
  [super keyDown:event];
}
- (BOOL)performKeyEquivalent:(NSEvent *)event {
  if(self.window.firstResponder==self && self.bridge && self.bridge->copy_enabled && (event.modifierFlags&NSEventModifierFlagCommand) && [event.charactersIgnoringModifiers.lowercaseString isEqualToString:@"c"]){[self.bridge copySnippet:nil];return YES;}
  return [super performKeyEquivalent:event];
}
@end
@interface CliptiqSnippetText : NSTextView
@property(nonatomic, weak) CliptiqSnippetBridge *bridge;
@end
@implementation CliptiqSnippetText
- (void)undo:(id)sender {[self.bridge undo:sender];}
- (void)redo:(id)sender {[self.bridge redo:sender];}
- (BOOL)validateMenuItem:(NSMenuItem*)item {
  if(item.action==@selector(undo:) || item.action==@selector(redo:))
    return [self validateUserInterfaceItem:item];
  return [super validateMenuItem:item];
}
- (BOOL)validateUserInterfaceItem:(id<NSValidatedUserInterfaceItem>)item {
  if(item.action==@selector(undo:))return self.bridge && self.bridge->undo_enabled;
  if(item.action==@selector(redo:))return self.bridge && self.bridge->redo_enabled;
  return [super validateUserInterfaceItem:item];
}
- (BOOL)performKeyEquivalent:(NSEvent *)event {
  if (self.window.firstResponder==self && (event.modifierFlags & NSEventModifierFlagCommand)) {
    auto key = event.charactersIgnoringModifiers.lowercaseString;
    if ([key isEqualToString:@"z"] || [key isEqualToString:@"y"]) {
      BOOL redo = [key isEqualToString:@"y"] ||
                  (event.modifierFlags & NSEventModifierFlagShift);
      if (redo)
        [self.bridge redo:nil];
      else
        [self.bridge undo:nil];
      return YES;
    }
  }
  return [super performKeyEquivalent:event];
}
@end
@implementation CliptiqSnippetBridge
- (CGFloat)splitView:(NSSplitView *)split constrainMinCoordinate:(CGFloat)proposed
         ofSubviewAt:(NSInteger)index { return 204; }
- (CGFloat)splitView:(NSSplitView *)split constrainMaxCoordinate:(CGFloat)proposed
         ofSubviewAt:(NSInteger)index { return 320; }
- (void)splitView:(NSSplitView *)split resizeSubviewsWithOldSize:(NSSize)old {
  auto size = split.bounds.size;
  CGFloat w = std::clamp(round(size.width * 0.35), 204., 320.);
  split.subviews[0].frame = NSMakeRect(0, 0, w, size.height);
  CGFloat x = w + split.dividerThickness;
  split.subviews[1].frame = NSMakeRect(x, 0, size.width - x, size.height);
}
- (void)copySnippet:(id)sender { (void)sender;if(action)action(515); }
- (NSInteger)outlineView:(NSOutlineView *)view numberOfChildrenOfItem:(id)item {
  (void)view;
  return item ? [(CliptiqSnippetNode *)item children].count : roots.count;
}
- (id)outlineView:(NSOutlineView *)view child:(NSInteger)index ofItem:(id)item {
  (void)view;
  return item ? [(CliptiqSnippetNode *)item children][index] : roots[index];
}
- (BOOL)outlineView:(NSOutlineView *)view isItemExpandable:(id)item {
  (void)view;
  return [(CliptiqSnippetNode *)item folder];
}
- (NSView *)outlineView:(NSOutlineView *)view
     viewForTableColumn:(NSTableColumn *)column
                   item:(id)item {
  (void)view;
  (void)column;
  auto node = (CliptiqSnippetNode *)item;
  auto cell = [[NSTableCellView alloc] initWithFrame:NSMakeRect(0, 0, column.width, 32)];
  auto text = [NSTextField labelWithString:node.title];
  auto icon = [NSImageView imageViewWithImage:desktop::symbol(node.folder ? @"folder" : @"doc.text")];
  icon.frame = NSMakeRect(0, 6, 20, 20);
  [cell addSubview:icon];
  cell.imageView = icon;
  text.frame = NSMakeRect(26, 7, column.width - 30, 18);
  text.toolTip = node.title;
  text.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
  text.delegate = self;
  text.selectable = YES;
  text.textColor = node.enabled ? NSColor.labelColor : NSColor.secondaryLabelColor;
  text.lineBreakMode = NSLineBreakByTruncatingTail;
  [cell addSubview:text];
  cell.textField = text;
  return cell;
}
- (BOOL)outlineView:(NSOutlineView *)view shouldSelectItem:(id)item {
  (void)item;
  if (renaming) [view.window makeFirstResponder:view];
  return YES;
}
- (void)outlineViewSelectionDidChange:(NSNotification *)notification {
  auto view = (NSOutlineView *)notification.object;
  auto node = [view itemAtRow:view.selectedRow];
  if (select)
    select(node);
}
- (void)rename:(id)sender {
  (void)sender;
  if (renaming || outline.selectedRow < 0) return;
  auto node = (CliptiqSnippetNode *)[outline itemAtRow:outline.selectedRow];
  if (!node.itemID.length) return;
  auto cell = (NSTableCellView *)[outline viewAtColumn:0 row:outline.selectedRow makeIfNecessary:YES];
  renaming = cell.textField;
  originalTitle = node.title;
  renamedNode = node;
  renaming.editable = YES;
  [renaming selectText:nil];
}
- (void)cancelRename {
  if (!renaming) return;
  auto field = renaming;
  auto original = originalTitle;
  // Drop the identity before ending editing, so stale field-editor callbacks
  // cannot write into a rebuilt outline or the newly selected item.
  renaming = nil;
  renamedNode = nil;
  originalTitle = nil;
  auto editor = (NSTextView *)[outline.window fieldEditor:NO forObject:field];
  editor.string = original;
  field.stringValue = original;
  field.editable = NO;
  [outline.window makeFirstResponder:outline];
}
- (void)controlTextDidEndEditing:(NSNotification *)notification {
  auto text = (NSTextField *)notification.object;
  if (text != renaming) return;
  auto value = text.stringValue;
  text.editable = NO;
  renaming = nil;
  if (renameTitle && ![value isEqualToString:originalTitle]) renameTitle(renamedNode, value);
  renamedNode = nil;
  originalTitle = nil;
}
- (BOOL)control:(NSControl *)control textView:(NSTextView *)textView doCommandBySelector:(SEL)selector {
  (void)textView;
  if (control != renaming) return NO;
  if (selector == @selector(cancelOperation:)) {
    textView.string = originalTitle;
    renaming.stringValue = originalTitle;
    [outline.window makeFirstResponder:outline];
    return YES;
  }
  if (selector == @selector(insertNewline:)) {
    [outline.window makeFirstResponder:outline];
    return YES;
  }
  return NO;
}
- (void)textDidChange:(NSNotification *)notification {
  if (edit)
    edit(1, [(NSTextView *)notification.object string]);
}
- (void)addFolder:(id)sender {
  (void)sender;
  if (action)
    action(507);
}
- (void)addSnippet:(id)sender {
  (void)sender;
  if (action)
    action(508);
}
- (void)remove:(id)sender {
  (void)sender;
  if (action)
    action(509);
}
- (void)undo:(id)sender {
  (void)sender;
  if (action)
    action(510);
}
- (void)redo:(id)sender {
  (void)sender;
  if (action)
    action(511);
}
- (void)enable:(id)sender {
  (void)sender;
  if (action)
    action(503);
}

- (BOOL)windowShouldClose:(NSWindow *)window {
  if (can_close && !can_close())
    return NO;
  [window orderOut:nil];
  return NO;
}

- (id<NSPasteboardWriting>)outlineView:(NSOutlineView *)view
               pasteboardWriterForItem:(id)item {
  (void)view;
  return drag ? drag(item) : nil;
}
- (NSDragOperation)outlineView:(NSOutlineView *)view
                  validateDrop:(id<NSDraggingInfo>)info
                  proposedItem:(id)item
            proposedChildIndex:(NSInteger)index {
  if (!drop || info.draggingSource != view)
    return NSDragOperationNone;
  auto node = (CliptiqSnippetNode *)item;
  if (node && !node.folder)
    return NSDragOperationNone;
  return drop(info, item, index, NO);
}
- (BOOL)outlineView:(NSOutlineView *)view
         acceptDrop:(id<NSDraggingInfo>)info
               item:(id)item
         childIndex:(NSInteger)index {
  if (!drop || info.draggingSource != view)
    return NO;
  return drop(info, item, index, YES) == NSDragOperationMove;
}
- (void)outlineView:(NSOutlineView *)view
    draggingSession:(NSDraggingSession *)session
       endedAtPoint:(NSPoint)point
          operation:(NSDragOperation)operation {
  (void)view;
  (void)session;
  (void)point;
  (void)operation;
  if (cancel)
    cancel();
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
std::string utf8(NSString *s) {
  auto bytes = [s dataUsingEncoding:NSUTF8StringEncoding];
  return bytes
             ? std::string(static_cast<const char *>(bytes.bytes), bytes.length)
             : std::string();
}
} // namespace
struct NativeSnippetEditor::State : std::enable_shared_from_this<State> {
  std::thread::id owner = std::this_thread::get_id();
  NSWindow *window = nil;
  NSView *panel = nil;
  bool embedded = false;
  NSButton *copyButton = nil;
  std::function<void(const SnippetId &)> copy;
  NSOutlineView *tree = nil;
  NSTextField *message = nil;
  CliptiqSnippetText *body = nil;
  NSTextField *heading = nil;
  NSSwitch *enabled = nil;
  NSButton *undo = nil, *redo = nil, *addSnippet = nil;
  CliptiqSnippetBridge *bridge = nil;
  std::shared_ptr<SnippetEditorSession> model;
  std::string window_locale, rendered_structure;
  bool updating = false;
  int pending_command = 0;
  std::uint64_t drag = 0;
  std::optional<SnippetItemId> dragged;
  ~State() {
    if (bridge) {
      bridge->action = {};
      bridge->select = {};
      bridge->edit = {};
      bridge->renameTitle = {};
      bridge->drag = {};
      bridge->drop = {};
      bridge->cancel = {};
      bridge->can_close = {};
    }
    if(embedded)[panel removeFromSuperview];else [window close];
  }
  SaveFeedback feedback;
  using Phase = SaveFeedback::Phase;
  using Event = SaveFeedback::Event;
  NSProgressIndicator *spinner = nil;
  void render_status() {
    spinner.hidden = feedback.phase != Phase::Saving;
    if (!spinner.hidden) [spinner startAnimation:nil];
    else [spinner stopAnimation:nil];
    message.stringValue = str(feedback.label());
    message.textColor = feedback.phase == Phase::Saved ? NSColor.labelColor :
                        feedback.phase == Phase::Failed ? NSColor.systemRedColor : desktop::secondary();
    message.superview.needsLayout = YES;
  }
  void status(Result<void> r, Event event = Event::Change) {
    if (feedback.update(r, *model, event)) render_status();
  }
  void poll() {
    if(!model || !window) return;
    auto result=model->poll_saves();
    if(!result) { pending_command = 0; status(result.error()); }
    else if(result.value()) {status({}, Event::Completed);selected_label();}
    else if (feedback.tick(*model)) render_status();
    history();
    if (pending_command && !model->saving()) {
      auto command = pending_command;
      pending_command = 0;
      if (!model->has_unsaved()) perform(command);
    }
  }
  void history() {
    undo.enabled = model->can_undo();
    redo.enabled = model->can_redo();
    // A key command can wait for the in-flight save before changing history.
    bridge->undo_enabled=undo.enabled || model->saving();
    bridge->redo_enabled=redo.enabled || model->saving();
    auto selected=model->selected();copyButton.enabled=selected && selected->kind==SnippetItemKind::Snippet;
  }
  void restore_selection() {
    auto selected = model->selected();
    if (!selected) {
      updating=true;[tree deselectAll:nil];updating=false;return;
    }
    auto item = node(*selected);
    auto row = [tree rowForItem:item];
    if (row >= 0) {
      updating = true;
      [tree selectRowIndexes:[NSIndexSet indexSetWithIndex:NSUInteger(row)]
          byExtendingSelection:NO];
      updating = false;
    }
  }
  bool confirm_close() {
    [window makeFirstResponder:nil];
    if(model && model->saving()) {status(Error{ErrorCode::Busy,"Save pending; wait before closing"});return false;}

    if (!model || !model->has_unsaved())
      return true;
    auto alert = [NSAlert new];
    alert.messageText = loc(@"Discard unsaved draft?");
    alert.informativeText =
        loc(@"Keep editing to correct the error, or discard the local draft.");
    [alert addButtonWithTitle:loc(@"Keep Editing")];
    [alert addButtonWithTitle:loc(@"Discard Draft")];
    if ([alert runModal] != NSAlertSecondButtonReturn)
      return false;
    auto loaded = model->reload();
    status(loaded, Event::Selection);
    if (loaded)
      rebuild();
    return bool(loaded);
  }
  void detail() {

    updating = true;
    auto selected = model->selected();
    bool folder = selected && selected->kind == SnippetItemKind::Folder;
    heading.stringValue = selected ? node(*selected).title ?: @"" : loc(@"Snippets");
    heading.toolTip = heading.stringValue;
    enabled.enabled = bool(selected);
    enabled.state =
        model->enabled() ? NSControlStateValueOn : NSControlStateValueOff;
    body.editable = selected && !folder;
    body.string = str(model->content());
    [body.undoManager removeAllActions];
    addSnippet.enabled = bool(selected);
    history();
    updating = false;
  }
  CliptiqSnippetNode *node(const SnippetItemId &id) {
    for (CliptiqSnippetNode *f in bridge->roots) {
      if (id.kind == SnippetItemKind::Folder &&
          [f.itemID isEqualToString:str(id.value)])
        return f;
      for (CliptiqSnippetNode *s in f.children)
        if (id.kind == SnippetItemKind::Snippet &&
            [s.itemID isEqualToString:str(id.value)])
          return s;
    }
    return nil;
  }
  void selected_label() {
    auto selected = model->selected();
    if (selected && !bridge->renaming) {
      auto item = node(*selected);
      item.title = str(model->title().empty() ? std::string(lc("Untitled")) : model->title());
      heading.stringValue = item.title;
      heading.toolTip = item.title;
      item.enabled = model->enabled();
      updating = true;
      [tree reloadItem:item];
      updating = false;
    }
    history();
  }
  std::string structure() const {
    std::string value;
    auto field=[&](const std::string& text){value+=std::to_string(text.size())+":"+text;};
    for(const auto& folder:model->folders()) {field(folder.id);field(folder.title);field(std::to_string(folder.index));field(folder.enabled?"1":"0");}
    field("snippets");
    for(const auto& snippet:model->snippets()) {field(snippet.id);field(snippet.folder_id);field(snippet.title);field(std::to_string(snippet.index));field(snippet.enabled?"1":"0");}
    return value;
  }
  void rebuild() {
    [bridge cancelRename];
    updating = true;
    auto roots = [NSMutableArray<CliptiqSnippetNode *> new];
    auto parents = [NSMutableDictionary<NSString *, CliptiqSnippetNode *> new];
    for (auto &f : model->folders()) {
      auto n = [CliptiqSnippetNode new];
      n.itemID = str(f.id);
      n.title = str(f.title.empty() ? std::string(lc("Untitled folder")) : f.title);
      n.folder = YES;
      n.enabled = f.enabled;
      n.children = [NSMutableArray new];
      [roots addObject:n];
      parents[n.itemID] = n;
    }
    for (auto &s : model->snippets()) {
      auto parent = parents[str(s.folder_id)];
      if (!parent) {
        parent = [CliptiqSnippetNode new];
        parent.itemID = @"";
        parent.title = loc(@"Unfiled legacy items: move to a folder");
        parent.folder = YES;
        parent.children = [NSMutableArray new];
        [roots addObject:parent];
        parents[str(s.folder_id)] = parent;
      }
      auto n = [CliptiqSnippetNode new];
      n.itemID = str(s.id);
      n.title = str(s.title.empty() ? std::string(lc("Untitled snippet")) : s.title);
      n.enabled = s.enabled;
      n.children = [NSMutableArray new];
      [parent.children addObject:n];
    }
    rendered_structure=structure();
    bridge->roots = roots;
    [tree reloadData];
    [tree expandItem:nil expandChildren:YES];
    auto selected = model->selected();
    if (selected) {
      auto n = node(*selected);
      auto row = [tree rowForItem:n];
      if (row >= 0) {
        [tree selectRowIndexes:[NSIndexSet indexSetWithIndex:NSUInteger(row)]
            byExtendingSelection:NO];
        [tree scrollRowToVisible:row];
      }
    }
    updating = false;
    detail();
  }
  void perform(int command) {

    auto keep = shared_from_this();
    if (bridge->renaming) {
      // Toolbar buttons need not take first-responder status themselves.
      // Commit the field editor while its original node is still selected.
      if (![window makeFirstResponder:tree]) return;
      if (command >= 507 && command <= 511 && model->saving()) {
        // Finish structural actions after asynchronous title persistence.
        pending_command = command;
        status({});
        return;
      }
    }
    if((command==510 || command==511) && model->saving()) {
      pending_command=command;
      status({});
      return;
    }
    Result<void> r;
    if(command==515) {
      if(model->saving()){pending_command=515;status({});return;}
      if(model->has_unsaved()){status(Error{ErrorCode::Busy,"Unsaved draft retained; correct the save error before copying"});return;}
      auto selected=model->selected();
      if(selected && selected->kind==SnippetItemKind::Snippet && copy)copy(selected->value);
      return;
    }
    if (command == 507 || command == 508) {
      auto added = command == 507 ? model->add_folder() : model->add_snippet();
      if (!added)
        r = added.error();
      else {
        rebuild();
        [bridge rename:nil];
      }
    } else if (command == 509) {
      auto alert = [NSAlert new];
      alert.messageText = loc(@"Delete selected item?");
      alert.informativeText = loc(@"A folder also deletes its snippets.");
      [alert addButtonWithTitle:loc(@"Cancel")];
      [alert addButtonWithTitle:loc(@"Delete")];
      bool confirmed = [alert runModal] == NSAlertSecondButtonReturn;
      if (!confirmed) return;
      r = model->erase_selected(confirmed);
      if (r)
        rebuild();
    } else if (command == 510 || command == 511) {
      r = command == 510 ? model->undo() : model->redo();
      if (r) {
        detail();
        selected_label();
      }

    } else if (command == 503) {
      r = model->enable(enabled.state == NSControlStateValueOn);
      if (r)
        selected_label();
      else
        enabled.state =
            model->enabled() ? NSControlStateValueOn : NSControlStateValueOff;
    }
    status(r);
  }
};
NativeSnippetEditor::NativeSnippetEditor()
    : state_(std::make_shared<State>()) {}
NativeSnippetEditor::~NativeSnippetEditor() = default;
Result<void>
NativeSnippetEditor::show(std::shared_ptr<SnippetEditorSession> model) {
  return show_embedded(std::move(model),0,{});
}
Result<void> NativeSnippetEditor::show_embedded(std::shared_ptr<SnippetEditorSession> model,
    std::uintptr_t parent, std::function<void(const SnippetId &)> copy) {
  @autoreleasepool {
  auto s = state_;
  if (s->owner != std::this_thread::get_id() || !NSThread.isMainThread)
    return Error{ErrorCode::InvalidArgument, "Editor requires main thread"};
  if (!model)
    return Error{ErrorCode::InvalidArgument, "No editor session"};
  if (s->window && s->model && s->model->has_unsaved())
    return Error{ErrorCode::Busy, "Unsaved draft retained in existing editor"};
  [NSApplication sharedApplication];
  // Reuse the outline for an unchanged session/locale. Discarding a populated
  // outline on every opening accumulates AppKit disclosure-button observers.
  auto container=parent?(__bridge NSView *)(void *)parent:nil;
  if(s->panel && s->model==model && s->window_locale==active_locale() && s->embedded==bool(parent)) {
    s->copy=std::move(copy);
    if(parent){s->window=container.window;[container addSubview:s->panel];s->panel.frame=container.bounds;s->panel.hidden=NO;}
    if(s->rendered_structure!=s->structure()) s->rebuild();
    else {s->restore_selection();s->detail();}
    if(!parent)[s->window makeKeyAndOrderFront:nil];
    return {};
  }
  s->window_locale=active_locale();
  if (s->bridge) {
    s->bridge->action = {};
    s->bridge->select = {};
    s->bridge->edit = {};
    s->bridge->renameTitle = {};
    s->bridge->drag = {};
    s->bridge->drop = {};
    s->bridge->cancel = {};
    s->bridge->can_close = {};
  }
  if(s->embedded)[s->panel removeFromSuperview];else [s->window close];
  s->window=nil;s->panel=nil;
  s->model = std::move(model);
  s->feedback = {};
  auto background=s->model->background_saves();if(!background) return background;
  s->embedded=bool(parent);s->copy=std::move(copy);s->pending_command=0;
  if(parent)s->window=container.window;
  else s->window = [[NSWindow alloc]
      initWithContentRect:NSMakeRect(100, 100, 900, 650)
                styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                          NSWindowStyleMaskResizable
                  backing:NSBackingStoreBuffered
                    defer:NO];
  if(!parent){s->window.releasedWhenClosed = NO;
  s->window.title = loc(@"Cliptiq Snippets");
  s->window.minSize = NSMakeSize(700, 400);}
  s->bridge = [CliptiqSnippetBridge new];s->bridge->copy_enabled=bool(parent);
  if(!parent)s->window.delegate = s->bridge;
  auto root = [[CliptiqEditorPane alloc] initWithFrame:parent ? container.bounds : s->window.contentView.bounds];
  s->panel = root;
  root.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
  if (parent) [container addSubview:root];
  else s->window.contentView = root;
  auto tools = [NSStackView new];
  auto edits = [NSStackView new];
  for (NSStackView *bar in @[tools, edits]) {
    bar.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    bar.spacing = 4;
    [root addSubview:bar];
  }
  auto button = [&](NSStackView *bar, NSString *label, NSString *name, NSString *icon, SEL action) {
    auto b = [NSButton buttonWithTitle:label target:s->bridge action:action];
    b.identifier = name;
    b.image = desktop::symbol(icon);
    b.imagePosition = NSImageLeading;
    [bar addArrangedSubview:b];
    return b;
  };
  button(tools, loc(@"Add Folder"), @"editor-add-folder", @"folder.badge.plus", @selector(addFolder:));
  s->addSnippet = button(tools, loc(@"Add Snippet"), @"editor-add-snippet", @"doc.badge.plus", @selector(addSnippet:));
  button(tools, loc(@"Rename"), @"editor-rename", @"pencil", @selector(rename:));
  button(tools, loc(@"Delete…"), @"editor-delete", @"trash", @selector(remove:));
  s->undo = button(edits, loc(@"Undo"), @"editor-undo", @"arrow.uturn.backward", @selector(undo:));
  s->redo = button(edits, loc(@"Redo"), @"editor-redo", @"arrow.uturn.forward", @selector(redo:));
  auto split = [[NSSplitView alloc] initWithFrame:NSMakeRect(0, 0, 876, 528)];
  split.vertical = YES;
  split.dividerStyle = NSSplitViewDividerStyleThin;
  [root addSubview:split];
  auto left = [[NSScrollView alloc] initWithFrame:NSMakeRect(0, 0, 280, 528)];
  left.hasVerticalScroller = YES;
  s->tree = [[CliptiqSnippetOutline alloc] initWithFrame:left.bounds];
  [(CliptiqSnippetOutline *)s->tree setBridge:s->bridge];
  s->bridge->outline = s->tree;
  s->tree.target = s->bridge;
  s->tree.doubleAction = @selector(rename:);
  s->tree.identifier = @"editor-tree";
  auto column = [[NSTableColumn alloc] initWithIdentifier:@"item"];
  column.width = 260;
  [s->tree addTableColumn:column];
  s->tree.outlineTableColumn = column;
  desktop::styleTable(s->tree, 32);
  s->tree.delegate = s->bridge;
  s->tree.dataSource = s->bridge;
  left.documentView = s->tree;
  [split addSubview:left];
  auto right = [[CliptiqEditorPane alloc] initWithFrame:NSMakeRect(281, 0, 595, 528)];
  [split addSubview:right];
  split.delegate = s->bridge;
  root.arrange = ^(NSSize size) {
    auto mainSize = tools.fittingSize, editSize = edits.fittingSize;
    bool wrap = mainSize.width + editSize.width + 16 > size.width;
    CGFloat y = size.height - 34;
    tools.frame = NSMakeRect(0, y, mainSize.width, 34);
    if (wrap) y -= 36;
    edits.frame = NSMakeRect(size.width - editSize.width, y, editSize.width, 34);
    split.frame = NSMakeRect(0, 0, size.width, y - 12);
  };
  root.arrange(root.bounds.size);
  auto heading = [NSTextField labelWithString:@""];
  s->heading = heading;
  heading.identifier = @"editor-heading";
  heading.font = [NSFont systemFontOfSize:15 weight:NSFontWeightSemibold];
  heading.lineBreakMode = NSLineBreakByTruncatingTail;
  auto caption = [NSTextField labelWithString:loc(@"Enabled in menu")];
  caption.font = [NSFont systemFontOfSize:12];
  caption.textColor = desktop::secondary();
  auto toggle = [NSSwitch new];
  s->enabled = toggle;
  toggle.target = s->bridge;
  toggle.action = @selector(enable:);
  toggle.identifier = @"editor-enabled";
  toggle.accessibilityLabel = caption.stringValue;
  auto frame = desktop::box(desktop::group(),8);
  auto scroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(12, 12, 571, 438)];
  scroll.hasVerticalScroller = YES;
  scroll.backgroundColor = desktop::group();
  s->body = [[CliptiqSnippetText alloc] initWithFrame:scroll.bounds];
  s->body.identifier = @"editor-content";
  s->body.bridge = s->bridge;
  s->body.delegate = s->bridge;
  s->body.richText = NO;
  s->body.importsGraphics = NO;
  s->body.allowsUndo = NO;
  s->body.automaticQuoteSubstitutionEnabled = NO;
  s->body.automaticDashSubstitutionEnabled = NO;
  s->body.automaticTextReplacementEnabled = NO;
  s->body.font = [NSFont userFixedPitchFontOfSize:13];
  s->body.verticallyResizable = YES;
  s->body.horizontallyResizable = NO;
  s->body.autoresizingMask = NSViewWidthSizable;
  s->body.textContainer.widthTracksTextView = YES;
  s->body.accessibilityLabel = loc(@"Snippet text");
  scroll.documentView = s->body;
  s->body.textContainerInset = NSMakeSize(8,10);
  s->body.backgroundColor = desktop::group();
  auto spinner = [NSProgressIndicator new];
  s->spinner = spinner;
  spinner.style = NSProgressIndicatorStyleSpinning;
  spinner.controlSize = NSControlSizeSmall;
  spinner.displayedWhenStopped = NO;
  spinner.hidden = YES;
  [right addSubview:spinner];
  auto message = [NSTextField wrappingLabelWithString:str(s->feedback.label())];
  s->message = message;
  message.identifier = @"editor-status";
  message.font = [NSFont systemFontOfSize:12];
  message.textColor = desktop::secondary();
  for (NSView *v in @[heading, caption, toggle, frame, scroll, message]) [right addSubview:v];
  NSButton *copy = nil;
  if (parent) {
    copy = [NSButton buttonWithTitle:loc(@"Copy") target:s->bridge action:@selector(copySnippet:)];
    copy.identifier = @"editor-copy";
    copy.image = desktop::symbol(@"doc.on.doc");
    copy.imagePosition = NSImageLeading;
    [right addSubview:copy];
  }
  s->copyButton = copy;
  right.arrange = ^(NSSize size) {
    CGFloat w = size.width, h = size.height;
    CGFloat labelWidth = ceil(caption.intrinsicContentSize.width);
    auto toggleSize = toggle.fittingSize;
    CGFloat labelX = w - toggleSize.width - 12 - labelWidth;
    toggle.frame = NSMakeRect(w - toggleSize.width - 4, h - 22 - toggleSize.height / 2,
                              toggleSize.width, toggleSize.height);
    caption.frame = NSMakeRect(labelX, h - 31, labelWidth, 18);
    heading.frame = NSMakeRect(16, h - 33, labelX - 28, 22);
    frame.frame = NSMakeRect(16, 56, w - 16, h - 100);
    scroll.frame = NSInsetRect(frame.frame, 5, 5);
    spinner.frame = NSMakeRect(16, 18, 16, 16);
    CGFloat inset = spinner.hidden ? 0 : 22;
    CGFloat available = w - (copy ? 156 : 16) - inset;
    CGFloat height = MIN(48, ceil([message.cell cellSizeForBounds:NSMakeRect(0, 0, available, 48)].height));
    message.frame = NSMakeRect(16 + inset, 26 - height / 2, available, height);
    copy.frame = NSMakeRect(w - 132, 10, 132, 34);
  };
  std::weak_ptr<State> weak = s;
  s->bridge->can_close = [weak] {
    auto s = weak.lock();
    return !s || s->confirm_close();
  };
  s->bridge->action = [weak](int command) {
    if (auto s = weak.lock())
      s->perform(command);
  };
  s->bridge->select = [weak](CliptiqSnippetNode *n) {
    if (auto s = weak.lock()) {
      if (s->updating)
        return;

      std::optional<SnippetItemId> item;
      if (n && n.itemID.length)
        item = SnippetItemId{n.folder ? SnippetItemKind::Folder
                                      : SnippetItemKind::Snippet,
                             utf8(n.itemID)};
      auto r = s->model->select(item);
      s->status(r, SaveFeedback::Event::Selection);
      if (r)
        s->detail();
      else
        s->restore_selection();
    }
  };
  s->bridge->renameTitle = [weak](CliptiqSnippetNode *node, NSString *value) {
    if (auto state = weak.lock()) {
      auto selected = state->model->selected();
      if (!selected || selected->value != utf8(node.itemID) ||
          (selected->kind == SnippetItemKind::Folder) != bool(node.folder)) return;
      if (![value stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet].length) {
        state->status(Error{ErrorCode::InvalidArgument, std::string(lc("Title cannot be empty"))});
        state->selected_label();
        return;
      }
      auto result = state->model->queue_title(utf8(value));
      state->status(result);
      state->selected_label();
    }
  };
  s->bridge->edit = [weak](int field, NSString *value) {
    if (auto s = weak.lock()) {
      if (s->updating)
        return;
      auto r = field ? s->model->queue_content(utf8(value))
                     : s->model->queue_title(utf8(value));
      s->status(r);
      if (r)
        s->selected_label();
    }
  };
  [s->tree registerForDraggedTypes:@[ @"app.cliptiq.snippet-move" ]];
  [s->tree setDraggingSourceOperationMask:NSDragOperationMove forLocal:YES];
  s->bridge->drag = [weak](CliptiqSnippetNode *n) -> NSPasteboardItem * {
    auto s = weak.lock();
    if (!s || !n.itemID.length)
      return nil;
    s->dragged = SnippetItemId{n.folder ? SnippetItemKind::Folder
                                        : SnippetItemKind::Snippet,
                               utf8(n.itemID)};
    auto r = s->model->begin_drag(*s->dragged);
    if (!r) {
      s->status(r.error());
      return nil;
    }
    s->drag = r.value();
    auto item = [NSPasteboardItem new];
    [item setString:str(std::to_string(s->drag))
            forType:@"app.cliptiq.snippet-move"];
    return item;
  };
  s->bridge->drop = [weak](id<NSDraggingInfo> info, id target,
                           NSInteger proposed, BOOL commit) -> NSDragOperation {
    auto s = weak.lock();
    if (!s || !s->drag || !s->dragged ||
        info.draggingSource != s->tree)
      return NSDragOperationNone;
    auto value =
        [info.draggingPasteboard stringForType:@"app.cliptiq.snippet-move"];
    if (![value isEqualToString:str(std::to_string(s->drag))])
      return NSDragOperationNone;
    auto node = (CliptiqSnippetNode *)target;
    FolderId folder;
    std::size_t index = proposed < 0 ? snippet_append : std::size_t(proposed);
    if (s->dragged->kind == SnippetItemKind::Folder) {
      if (node) {
        index = 0;
        for (std::size_t n = 0; n < s->model->folders().size(); ++n)
          if (s->model->folders()[n].id == utf8(node.itemID))
            index = n;
        [s->tree setDropItem:nil dropChildIndex:NSInteger(index)];
      }
      std::size_t source = 0;
      for (std::size_t n = 0; n < s->model->folders().size(); ++n)
        if (s->model->folders()[n].id == s->dragged->value)
          source = n;
      if (index != snippet_append && source < index)
        --index;
    } else {
      if (!node || !node.folder || !node.itemID.length)
        return NSDragOperationNone;
      folder = utf8(node.itemID);
      std::size_t ordinal = 0;
      for (auto &h : s->model->snippets())
        if (h.folder_id == folder) {
          if (h.id == s->dragged->value && index != snippet_append &&
              ordinal < index) {
            --index;
            break;
          }
          ++ordinal;
        }
    }
    if (!commit)
      return NSDragOperationMove;
    auto r = s->model->finish_drag(s->drag, folder, index, true);
    s->drag = 0;
    s->dragged.reset();
    s->status(r);
    if (r)
      s->rebuild();
    return r ? NSDragOperationMove : NSDragOperationNone;
  };
  s->bridge->cancel = [weak] {
    if (auto s = weak.lock()) {
      if (s->drag)
        s->model->finish_drag(s->drag, "", 0, false);
      s->drag = 0;
      s->dragged.reset();
    }
  };
  s->rebuild();
  if(parent)root.frame=container.bounds;else [s->window makeKeyAndOrderFront:nil];
  return {};
  }
}
Result<void> NativeSnippetEditor::process_events() {
  if (state_->owner != std::this_thread::get_id())
    return Error{ErrorCode::InvalidArgument, "Editor requires main thread"};
  auto keep=state_;keep->poll();
  return {};
}
Result<bool> NativeSnippetEditor::can_close() {return !state_->window || state_->confirm_close();}
void NativeSnippetEditor::unmount() {
  auto s=state_;if(!s->embedded)return;
  [s->bridge cancelRename];[s->panel removeFromSuperview];s->window=nil;s->copy={};s->pending_command=0;
}
Result<bool> NativeSnippetEditor::request_close() {
  auto s = state_;
  if (!s->window)
    return true;
  if (!s->confirm_close())
    return false;
  if(s->embedded)s->panel.hidden=YES;else [s->window orderOut:nil];
  return true;
}
std::uintptr_t NativeSnippetEditor::native_handle() const {
  return reinterpret_cast<std::uintptr_t>((__bridge void *)state_->window);
}
bool NativeSnippetEditor::record_chord(const KeyChord &) { return false; }
} // namespace cliptiq
