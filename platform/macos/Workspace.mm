#include "DesktopStyle.hpp"
#include "Workspace.hpp"
#include "../LocaleNative.hpp"
#include <algorithm>
#include <cstring>
namespace {
NSString *wsString(const std::string &s) { return [[NSString alloc] initWithBytes:s.data() length:s.size() encoding:NSUTF8StringEncoding] ?: @"[Invalid text]"; }
NSTextField *label(NSString *text, CGFloat size) { auto v=[NSTextField labelWithString:text];v.font=[NSFont systemFontOfSize:size];return v; }
NSImage *wsImage(const cliptiq::MenuImage &i) {
 if(!i.width||!i.height||i.width>512||i.height>512||i.rgba.size()!=size_t(i.width)*i.height*4)return nil;
 auto rep=[[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr pixelsWide:i.width pixelsHigh:i.height bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:i.width*4 bitsPerPixel:32];
 if(!rep)return nil;memcpy(rep.bitmapData,i.rgba.data(),i.rgba.size());auto result=[[NSImage alloc] initWithSize:NSMakeSize(i.width,i.height)];[result addRepresentation:rep];return result;
}
}
@interface CliptiqWorkspaceView : NSView
@property(copy) void (^arrange)(NSSize);
@property(weak) NSSearchField *search;

@end
@implementation CliptiqWorkspaceView
- (BOOL)performKeyEquivalent:(NSEvent *)event {
 if(!self.search.hidden && (event.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask)==NSEventModifierFlagCommand &&
    [event.charactersIgnoringModifiers.lowercaseString isEqualToString:@"f"]){
   [self.search selectText:nil];
   return YES;
 }
 return [super performKeyEquivalent:event];
}
- (void)layout {
 [super layout];
 if(self.arrange)self.arrange(self.bounds.size);
}
@end
@interface CliptiqWorkspaceTable : NSTableView
@property(nonatomic,weak) NSButton *actionCopyButton;
@property(nonatomic,weak) NSButton *deleteButton;
@property(nonatomic,weak) NSSearchField *filterField;
@end
@implementation CliptiqWorkspaceTable
- (void)keyDown:(NSEvent *)event {
 if(event.keyCode==36||event.keyCode==76){[self.actionCopyButton performClick:nil];return;}
 if(event.keyCode==51||event.keyCode==117){[self.deleteButton performClick:nil];return;}
 [super keyDown:event];
}
- (BOOL)performKeyEquivalent:(NSEvent *)event {
 if(event.modifierFlags & NSEventModifierFlagCommand){
  if([event.charactersIgnoringModifiers.lowercaseString isEqualToString:@"c"]){[self.actionCopyButton performClick:nil];return YES;}
  if([event.charactersIgnoringModifiers.lowercaseString isEqualToString:@"f"]){[self.window makeFirstResponder:self.filterField];return YES;}
 }
 return [super performKeyEquivalent:event];
}
@end
@interface CliptiqWorkspaceController : NSObject <NSTableViewDataSource,NSTableViewDelegate,NSSearchFieldDelegate> {
@public
 cliptiq::NativeMenuOptions options;
 std::function<void(cliptiq::MenuCommand)> action;
 cliptiq::MenuPreviewProvider provider;
 cliptiq::MenuModel model;
 std::vector<cliptiq::WorkspaceRow> rows;
 std::vector<size_t> visible;
 cliptiq::MenuKind page;
 NSView *root,*snippetPanel;
 NSScrollView *listScroll;
 NSBox *previewFrame,*emptyTile;
 NSImageView *emptyIcon;
 NSTextField *emptyTitle;
 NSTextField *previewHeading;
 bool editorMounted;
 NSTableView *table;
 NSSearchField *search;
 NSTextField *heading,*summary,*statusLabel;
 NSTextView *preview;
 NSScrollView *textScroll;
 NSImageView *image;
 NSButton *history,*snippets,*copy,*erase,*clear;
 BOOL changing;
}
- (cliptiq::Result<void>)selectPage:(cliptiq::MenuKind)value;
- (void)filter;
- (void)selected;
- (void)clicked:(NSButton *)sender;
@end
@implementation CliptiqWorkspaceController
- (cliptiq::Result<void>)selectPage:(cliptiq::MenuKind)value {
 using namespace cliptiq;
 if(value!=MenuKind::History&&value!=MenuKind::Snippets)return Error{ErrorCode::InvalidArgument,"Invalid workspace page"};
 if(value==MenuKind::Snippets && options.workspace_snippets && !editorMounted){
  __weak CliptiqWorkspaceController *weakSelf=self;
  auto result=options.workspace_snippets(reinterpret_cast<std::uintptr_t>((__bridge void *)snippetPanel),[weakSelf](const std::string& id){
   auto c=weakSelf;if(!c)return;
   auto latest=c->options.workspace_model?c->options.workspace_model():Result<MenuModel>(c->model);
   if(!latest){c->statusLabel.stringValue=wsString(latest.error().message);return;}
   MenuCommand command{MenuAction::SelectSnippet,id,latest.value().revision};command.invocation.copy_only=true;
   auto cb=c->action;if(cb)cb(std::move(command));
  });
  if(!result){statusLabel.stringValue=wsString(result.error().message);return result;}
  editorMounted=true;
 }
 page=value;bool editing=page==MenuKind::Snippets&&editorMounted;
 for(NSView *view in @[summary,search,listScroll,previewHeading,previewFrame,textScroll,image,copy,erase,clear])view.hidden=editing;
 emptyTitle.hidden=emptyTile.hidden=emptyIcon.hidden=editing;
 snippetPanel.hidden=!editing;root.needsLayout=YES;
 history.state=page==MenuKind::History?NSControlStateValueOn:NSControlStateValueOff;
 snippets.state=page==MenuKind::Snippets?NSControlStateValueOn:NSControlStateValueOff;
 history.image=desktop::navSymbol(@"clock.arrow.circlepath",page==MenuKind::History);
 snippets.image=desktop::navSymbol(@"text.badge.plus",page==MenuKind::Snippets);
 if(editing){heading.stringValue=cliptiq::loc(@"Snippets");if(options.workspace_image)options.workspace_image(std::nullopt);image.image=nil;}
 else [self filter];
 return {};
}
- (NSInteger)numberOfRowsInTableView:(NSTableView *)view { (void)view;return visible.size(); }
- (NSView *)tableView:(NSTableView *)view viewForTableColumn:(NSTableColumn *)column row:(NSInteger)n {
 (void)view;auto &r=rows[visible[n]];
 NSString *value;
 auto source=r.item.source_device.empty()?cliptiq::loc(@"This device"):wsString(r.item.source_device);
 if(page==cliptiq::MenuKind::Snippets)value=wsString(r.group);
 else {switch(r.item.kind){case cliptiq::CanonicalKind::Image:value=cliptiq::loc(@"Image");break;case cliptiq::CanonicalKind::Files:value=cliptiq::loc(@"Files");break;case cliptiq::CanonicalKind::Url:value=cliptiq::loc(@"Link");break;case cliptiq::CanonicalKind::Rtf:value=@"RTF";break;case cliptiq::CanonicalKind::Html:value=@"HTML";break;case cliptiq::CanonicalKind::Pdf:value=@"PDF";break;default:value=cliptiq::loc(@"Text");}}
 auto cell=[[NSTableCellView alloc] initWithFrame:NSMakeRect(0,0,column.width,60)];
 auto title=label(wsString(r.item.label),14);
 title.font=[NSFont systemFontOfSize:14 weight:NSFontWeightMedium];
 auto detail=label([NSString stringWithFormat:@"%@  ·  %@",value,source],12);
 detail.textColor=cliptiq::desktop::secondary();
 detail.identifier=@"workspace-detail";
 title.frame=NSMakeRect(12,31,column.width-24,19);
 detail.frame=NSMakeRect(12,10,column.width-24,17);
 for(NSTextField *field in @[title,detail]){
   field.autoresizingMask=NSViewWidthSizable;
   field.lineBreakMode=NSLineBreakByTruncatingTail;
   [cell addSubview:field];
 }
 cell.textField=title;
 cell.toolTip=wsString(r.item.tooltip);
 return cell;
}
- (void)tableViewSelectionDidChange:(NSNotification *)note {(void)note;if(!changing)[self selected];}
- (void)controlTextDidChange:(NSNotification *)note {(void)note;[self filter];}
- (void)filter {
 auto n=table.selectedRow;std::string old=(n>=0&&size_t(n)<visible.size())?rows[visible[n]].item.id:"";
 changing=YES;rows=cliptiq::workspace_rows(model,page);visible.clear();NSInteger selected=-1;
 for(size_t i=0;i<rows.size();++i){auto &r=rows[i];auto text=wsString(r.item.label+" "+r.item.tooltip+" "+r.group+" "+r.item.source_device);if(search.stringValue.length&&[text rangeOfString:search.stringValue options:NSCaseInsensitiveSearch|NSDiacriticInsensitiveSearch].location==NSNotFound)continue;if(r.item.id==old)selected=visible.size();visible.push_back(i);}
 [table reloadData];if(selected<0&&!visible.empty())selected=0;
 if(selected>=0){[table selectRowIndexes:[NSIndexSet indexSetWithIndex:selected] byExtendingSelection:NO];[table scrollRowToVisible:selected];}else [table deselectAll:nil];
 changing=NO;summary.stringValue=[NSString stringWithFormat:cliptiq::loc(@"%lu of %lu entries"),(unsigned long)visible.size(),(unsigned long)rows.size()];heading.stringValue=page==cliptiq::MenuKind::History?cliptiq::loc(@"Clipboard history"):cliptiq::loc(@"Text snippets");

 clear.enabled=page==cliptiq::MenuKind::History&&!rows.empty();[self selected];
}
- (void)selected {
 auto n=table.selectedRow;auto row=(n>=0&&size_t(n)<visible.size())?&rows[visible[n]]:nullptr;
 copy.enabled=row!=nullptr;erase.enabled=row&&page==cliptiq::MenuKind::History;image.image=nil;image.hidden=YES;textScroll.hidden=NO;
 if(options.workspace_image&&(!row||!row->item.preview))options.workspace_image(std::nullopt);
 emptyTitle.hidden=emptyTile.hidden=emptyIcon.hidden=!visible.empty();
 if(!row&&!visible.empty()){preview.string=@"";return;}
 if(!row){
   emptyIcon.image=cliptiq::desktop::symbol(rows.empty()?@"doc.on.clipboard":@"magnifyingglass");
   emptyTitle.stringValue=rows.empty()?heading.stringValue:cliptiq::loc(@"Search");
   preview.string=rows.empty()?(page==cliptiq::MenuKind::History?cliptiq::loc(@"History is empty.\n\nCopy text, a link or an image. It will appear here if its type is enabled in settings."):cliptiq::loc(@"Your text snippets will appear here.\n\nOpen the snippet editor to create a folder and your first snippet.")):cliptiq::loc(@"No entries match this filter.");return;}
 cliptiq::MenuCommand command{row->item.action,row->item.id,model.revision};
 auto text=options.workspace_preview?options.workspace_preview(command):cliptiq::Result<std::string>(row->item.tooltip);
 preview.string=wsString(text?(text.value().empty()?cliptiq::tr("This entry has no text preview. Copy preserves its available formats."):text.value()):text.error().message);[preview scrollRangeToVisible:NSMakeRange(0,0)];
 if(row->item.preview&&(options.workspace_image||provider)){auto pixels=options.workspace_image?options.workspace_image(row->item.preview):provider(*row->item.preview);if(pixels){image.image=wsImage(*pixels);if(image.image){image.hidden=NO;textScroll.hidden=YES;}}}
}
- (void)clicked:(NSButton *)sender {
 using namespace cliptiq;
 if(sender.tag==1||sender.tag==2){[self selectPage:sender.tag==1?MenuKind::History:MenuKind::Snippets];return;}
 if(sender.tag==5||sender.tag==6){auto n=table.selectedRow;if(n<0||size_t(n)>=visible.size()||(sender.tag==6&&page!=MenuKind::History))return;
 if(sender.tag==6){auto alert=[NSAlert new];alert.messageText=cliptiq::loc(@"Delete this history entry?");[alert addButtonWithTitle:cliptiq::loc(@"Cancel")];[alert addButtonWithTitle:cliptiq::loc(@"Delete")];if([alert runModal]!=NSAlertSecondButtonReturn)return;}
 auto &row=rows[visible[n]];MenuCommand command{row.item.action,row.item.id,model.revision};command.invocation.copy_only=true;command.invocation.delete_only=sender.tag==6;auto cb=action;if(cb)cb(std::move(command));return;}
 MenuAction a=sender.tag==3?MenuAction::OpenSettings:sender.tag==4?MenuAction::OpenEditor:sender.tag==7?MenuAction::ClearHistory:MenuAction::Quit;auto cb=action;if(cb)cb({a,"",model.revision});
}
@end
namespace cliptiq::macos {
struct Workspace::Impl { CliptiqWorkspaceController *controller; };
Workspace::Workspace(NSWindow *window,const NativeMenuOptions &o,std::function<void(MenuCommand)> cb,MenuPreviewProvider p):impl_(std::make_unique<Impl>()){
 auto c=[CliptiqWorkspaceController new];impl_->controller=c;c->options=o;c->action=std::move(cb);c->provider=std::move(p);c->page=MenuKind::History;
 using namespace desktop;
 auto root=[[CliptiqWorkspaceView alloc] initWithFrame:window.contentView.bounds];
 c->root=root;
 window.contentView=root;
 auto background=box(panel());
 auto rail=box(shell());
 auto divider=box(line());
 auto rule=box(divider.fillColor);
 auto brand=label(@"Cliptiq",17);
 brand.font=[NSFont systemFontOfSize:17 weight:NSFontWeightSemibold];
 auto mark=[NSImageView imageViewWithImage:symbol(@"paperclip")];
 auto footerRule=box(line());
 auto navHighlight=box(selection(),5);
 navHighlight.borderWidth=0;
 for(NSView *v in @[background,rail,divider,rule,footerRule,brand,mark,navHighlight])[root addSubview:v];
 auto button=[&](NSString *title,int tag,NSString *icon){
   auto b=[NSButton buttonWithTitle:title target:c action:@selector(clicked:)];
   b.tag=tag;
   if(icon){b.image=symbol(icon);b.imagePosition=NSImageLeading;}
   if(tag<=3||tag==8){
     b.bordered=NO;
     b.alignment=NSTextAlignmentLeft;
     b.font=[NSFont systemFontOfSize:13 weight:NSFontWeightSemibold];
     b.image=navSymbol(icon,false);
   }
   [root addSubview:b];
   return b;
 };
 c->history=button(loc(@"History"),1,@"clock.arrow.circlepath");
 c->snippets=button(loc(@"Snippets"),2,@"text.badge.plus");
 for(NSButton *nav in @[c->history,c->snippets]){
   [nav setButtonType:NSButtonTypePushOnPushOff];
   [(NSButtonCell *)nav.cell setShowsStateBy:NSNoCellMask];
 }
 auto settings=button(loc(@"Settings"),3,@"slider.horizontal.3");
 auto quit=button(loc(@"Quit Cliptiq"),8,@"power");
 auto versionLabel=label(wsString("v" CLIPTIQ_VERSION),12);
 versionLabel.identifier=@"workspace-version";
 versionLabel.textColor=secondary();
 [root addSubview:versionLabel];
 c->heading=label(@"",18);
 c->heading.font=[NSFont systemFontOfSize:18 weight:NSFontWeightSemibold];
 c->summary=label(@"",12);
 c->summary.alignment=NSTextAlignmentRight;
 c->summary.textColor=secondary();
 c->search=[NSSearchField new];
 c->search.placeholderString=[NSString stringWithFormat:@"%@   ⌘F",loc(@"Search")];
 c->search.toolTip=loc(@"Filter by title and list text");
 c->search.delegate=c;
 root.search=c->search;
 c->search.controlSize=NSControlSizeLarge;
 auto table=[CliptiqWorkspaceTable new];
 c->table=table;
 table.delegate=c;
 table.dataSource=c;
 styleTable(table,60);
 table.allowsMultipleSelection=NO;
 c->copy=button(loc(@"Copy"),5,@"doc.on.doc");
 c->erase=button(loc(@"Delete entry"),6,@"trash");
 c->clear=button(loc(@"Clear history…"),7,nil);
 table.target=c->copy;
 table.doubleAction=@selector(performClick:);
 auto col=[[NSTableColumn alloc] initWithIdentifier:@"content"];
 col.title=loc(@"Content");
 [table addTableColumn:col];
 c->listScroll=[NSScrollView new];
 c->listScroll.hasVerticalScroller=YES;
 c->listScroll.documentView=table;
 c->emptyTile=box(group(),8);
 c->emptyIcon=[NSImageView new];
 c->emptyIcon.contentTintColor=secondary();
 c->emptyTitle=[NSTextField wrappingLabelWithString:@""];
 c->emptyTitle.alignment=NSTextAlignmentCenter;
 c->emptyTitle.textColor=secondary();
 c->emptyTitle.identifier=@"workspace-empty";
 c->previewHeading=label(loc(@"Preview"),14);
 c->previewHeading.font=[NSFont systemFontOfSize:14 weight:NSFontWeightMedium];
 c->previewFrame=box(group(),8);
 c->preview=[[NSTextView alloc] initWithFrame:NSMakeRect(0,0,300,300)];
 c->preview.editable=NO;
 c->preview.selectable=YES;
 c->preview.richText=NO;
 c->preview.font=[NSFont systemFontOfSize:14];
 c->preview.backgroundColor=group();
 c->preview.textContainerInset=NSMakeSize(10,12);
 c->preview.autoresizingMask=NSViewWidthSizable;
 c->preview.textContainer.widthTracksTextView=YES;
 c->textScroll=[NSScrollView new];
 c->textScroll.documentView=c->preview;
 c->textScroll.hasVerticalScroller=YES;
 c->textScroll.backgroundColor=group();
 c->image=[NSImageView new];
 c->image.imageScaling=NSImageScaleProportionallyUpOrDown;
 table.actionCopyButton=c->copy;
 table.deleteButton=c->erase;
 table.filterField=c->search;
 c->snippetPanel=[NSView new];
 c->snippetPanel.identifier=@"workspace-snippets-editor";
 c->snippetPanel.hidden=YES;
 c->statusLabel=label(wsString(o.workspace_status),12);
 c->statusLabel.textColor=secondary();
 for(NSView *v in @[c->heading,c->summary,c->search,c->listScroll,c->emptyTile,c->emptyIcon,c->emptyTitle,c->previewHeading,
                     c->previewFrame,c->textScroll,c->image,c->snippetPanel,c->statusLabel])
   [root addSubview:v];
 __weak CliptiqWorkspaceController *weakController=c;
 root.arrange=^(NSSize size){
   auto ui=weakController;
   if(!ui)return;
   CGFloat w=size.width,h=size.height,x=railWidth+inset,available=w-x-inset;
   CGFloat left=round((available-16)*0.53),right=available-left-16,rx=x+left+16;
   background.frame=NSMakeRect(0,0,w,h);
   rail.frame=NSMakeRect(0,0,railWidth,h);
   divider.frame=NSMakeRect(railWidth-1,0,1,h);
   rule.frame=NSMakeRect(railWidth,h-headerHeight,w-railWidth,1);
   mark.frame=NSMakeRect(24,h-40,24,24);
   brand.frame=NSMakeRect(56,h-40,130,24);
   CGFloat first=h-headerHeight-8-navHeight, step=navHeight+navGap;
   ui->history.frame=NSMakeRect(inset,first,railWidth-2*inset,navHeight);
   ui->snippets.frame=NSOffsetRect(ui->history.frame,0,-step);
   settings.frame=NSOffsetRect(ui->history.frame,0,-2*step);
   quit.frame=NSMakeRect(inset,52,railWidth-2*inset,navHeight);
   footerRule.frame=NSMakeRect(8,46,railWidth-16,1);
   versionLabel.frame=NSMakeRect(inset,14,railWidth-2*inset,22);
   navHighlight.frame=NSMakeRect(8,ui->page==MenuKind::History?first:first-step,railWidth-16,navHeight);
   ui->heading.frame=NSMakeRect(x,h-41,available-180,26);
   ui->summary.frame=NSMakeRect(w-196,h-37,180,18);
   ui->search.frame=NSMakeRect(x,h-104,left,32);
   ui->previewHeading.frame=NSMakeRect(rx,h-98,right,20);
   ui->listScroll.frame=NSMakeRect(x,88,left,h-204);
   CGFloat center=NSMidY(ui->listScroll.frame);
   ui->emptyTile.frame=NSMakeRect(x+floor(left/2)-24,center,48,48);
   ui->emptyIcon.frame=NSInsetRect(ui->emptyTile.frame,10,10);
   ui->emptyTitle.frame=NSMakeRect(x+16,center-58,left-32,46);
   ui->previewFrame.frame=NSMakeRect(rx,88,right,h-204);
   ui->textScroll.frame=ui->image.frame=NSInsetRect(ui->previewFrame.frame,5,5);
   ui->clear.frame=NSMakeRect(x,42,left,34);
   CGFloat actionWidth=floor((right-8)/2);
   ui->erase.frame=NSMakeRect(rx,42,actionWidth,34);
   ui->copy.frame=NSMakeRect(rx+actionWidth+8,42,actionWidth,34);
   ui->snippetPanel.frame=NSMakeRect(x,36,available,h-108);
   ui->statusLabel.frame=NSMakeRect(x,8,available,20);
 };
 root.arrange(root.bounds.size);
 c->table.identifier=@"workspace-list";c->search.identifier=@"workspace-filter";c->preview.identifier=@"workspace-preview";c->image.identifier=@"workspace-image";c->statusLabel.identifier=@"workspace-status";
 [c selectPage:MenuKind::History];
}
Workspace::~Workspace(){auto c=impl_->controller;if(c->editorMounted&&c->options.workspace_snippets)c->options.workspace_snippets(0,{});c->action={};c->table.delegate=nil;c->table.dataSource=nil;c->search.delegate=nil;if(c->options.workspace_image)c->options.workspace_image(std::nullopt);[c->root removeFromSuperview];}
void Workspace::update(MenuModel model){auto c=impl_->controller;c->model=std::move(model);if(c->page!=MenuKind::Snippets||!c->editorMounted)[c filter];}
Result<void> Workspace::select_page(MenuKind page){return [impl_->controller selectPage:page];}
void Workspace::status(const std::string &s){impl_->controller->statusLabel.stringValue=wsString(s);}
}
