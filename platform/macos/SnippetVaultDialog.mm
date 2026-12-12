#include "../SnippetVaultDialog.hpp"
#include "cliptiq/locale.hpp"
#import <AppKit/AppKit.h>

@interface CliptiqPasswordVisibility : NSObject
@property(nonatomic, strong) NSArray<NSTextField*>* maskedFields;
@property(nonatomic, strong) NSArray<NSTextField*>* visibleFields;
- (void)toggle:(NSButton*)sender;
@end

@implementation CliptiqPasswordVisibility
- (void)toggle:(NSButton*)sender {
    [sender.window makeFirstResponder:nil];
    const bool showing = sender.state == NSControlStateValueOn;
    auto source = showing ? self.maskedFields : self.visibleFields;
    auto target = showing ? self.visibleFields : self.maskedFields;
    for (NSUInteger i = 0; i < source.count; ++i) {
        target[i].stringValue = source[i].stringValue;
        source[i].stringValue = @"";
        source[i].hidden = YES;
        target[i].hidden = NO;
    }
}
@end

namespace cliptiq::native {
namespace {
NSString* title(const char* key) {
    return [NSString stringWithUTF8String:lc(key)];
}
}

std::optional<VaultPassword> ask_vault_password(bool setup) {
    auto alert = [NSAlert new];
    alert.messageText = title("Snippet encryption");
    alert.informativeText = title(setup ? "Create a master password" : "Enter the master password");
    [alert addButtonWithTitle:title(setup ? "Encrypt snippets" : "Unlock snippets")];
    [alert addButtonWithTitle:title("Cancel")];
    alert.showsSuppressionButton = YES;
    alert.suppressionButton.title = title("Remember on this computer");
    auto view = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 300, setup ? 116 : 52)];
    auto password = [[NSSecureTextField alloc] initWithFrame:NSMakeRect(0, setup ? 92 : 28, 300, 24)];
    password.placeholderString = alert.informativeText;
    [view addSubview:password];
    NSSecureTextField* confirm = nil;
    if (setup) {
        confirm = [[NSSecureTextField alloc] initWithFrame:NSMakeRect(0, 60, 300, 24)];
        confirm.placeholderString = title("Confirm master password");
        [view addSubview:confirm];
        auto advice = [NSTextField wrappingLabelWithString:title("We recommend a long, unique passphrase.")];
        advice.frame = NSMakeRect(0, 24, 300, 32);
        [view addSubview:advice];
    }
    auto visibility = [CliptiqPasswordVisibility new];
    visibility.maskedFields = setup ? @[password, confirm] : @[password];
    auto visible = [NSMutableArray<NSTextField*> new];
    for (NSTextField* field in visibility.maskedFields) {
        auto plain = [[NSTextField alloc] initWithFrame:field.frame];
        plain.placeholderString = field.placeholderString;
        plain.hidden = YES;
        [view addSubview:plain];
        [visible addObject:plain];
    }
    visibility.visibleFields = visible;
    auto show = [NSButton checkboxWithTitle:title("Show password") target:visibility action:@selector(toggle:)];
    show.frame = NSMakeRect(0, 0, 300, 22);
    [view addSubview:show];
    for (NSArray<NSTextField*>* fields in @[visibility.maskedFields, visibility.visibleFields]) {
        fields.firstObject.nextKeyView = setup ? fields[1] : show;
        fields.lastObject.nextKeyView = show;
    }
    alert.accessoryView = view;
    alert.window.initialFirstResponder = password;
    [NSApp activateIgnoringOtherApps:YES];
    std::optional<VaultPassword> result;
    while ([alert runModal] == NSAlertFirstButtonReturn) {
        auto fields = show.state == NSControlStateValueOn ? visibility.visibleFields : visibility.maskedFields;
        auto value = fields.firstObject.stringValue;
        const bool matches = !setup || [value isEqualToString:fields[1].stringValue];
        if (value.length && matches) {
            result = VaultPassword{value.UTF8String, alert.suppressionButton.state == NSControlStateValueOn};
            break;
        }
        alert.informativeText = title(value.length && !matches ? "The master passwords do not match."
                                                               : "Enter the master password");
    }
    for (NSTextField* field in visibility.maskedFields) field.stringValue = @"";
    for (NSTextField* field in visibility.visibleFields) field.stringValue = @"";
    return result;
}

void show_vault_error(const std::string& error) {
    auto alert = [NSAlert new];
    alert.messageText = title("Snippet encryption");
    alert.informativeText = [NSString stringWithUTF8String:error.c_str()];
    [alert runModal];
}
}
