#include "../SnippetVaultDialog.hpp"
#include "cliptiq/locale.hpp"
#import <AppKit/AppKit.h>
#include <mbedtls/platform_util.h>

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

static std::optional<VaultPassword> password_dialog(bool setup, Store* change = nullptr) {
    auto alert = [NSAlert new];
    alert.messageText = title("Snippet encryption");
    alert.informativeText = title(change ? "Change master password" : setup ? "Create a master password" : "Enter the master password");
    [alert addButtonWithTitle:title(change ? "Change master password" : setup ? "Encrypt snippets" : "Unlock snippets")];
    [alert addButtonWithTitle:title("Cancel")];
    alert.showsSuppressionButton = !change;
    if (!change) alert.suppressionButton.title = title("Remember on this computer");
    auto view = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 300, change ? 148 : setup ? 116 : 52)];
    NSSecureTextField* current = nil;
    if (change) {
        current = [[NSSecureTextField alloc] initWithFrame:NSMakeRect(0, 124, 300, 24)];
        current.placeholderString = title("Current master password");
        [view addSubview:current];
    }
    auto password = [[NSSecureTextField alloc] initWithFrame:NSMakeRect(0, setup ? 92 : 28, 300, 24)];
    password.placeholderString = change ? title("New master password") : alert.informativeText;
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
    visibility.maskedFields = change ? @[current, password, confirm] : setup ? @[password, confirm] : @[password];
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
        for (NSUInteger i = 1; i < fields.count; ++i)
            fields[i-1].nextKeyView = fields[i];
        fields.lastObject.nextKeyView = show;
    }
    alert.accessoryView = view;
    alert.window.initialFirstResponder = visibility.maskedFields.firstObject;
    [NSApp activateIgnoringOtherApps:YES];
    std::optional<VaultPassword> result;
    while ([alert runModal] == NSAlertFirstButtonReturn) {
        auto fields = show.state == NSControlStateValueOn ? visibility.visibleFields : visibility.maskedFields;
        auto value = fields[change ? 1 : 0].stringValue;
        const bool matches = !setup || [value isEqualToString:fields.lastObject.stringValue];
        if (change && !fields.firstObject.stringValue.length) {
            alert.informativeText = title("Enter the master password");
            continue;
        }
        if (change && value.length && matches) {
            std::string oldPassword(fields.firstObject.stringValue.UTF8String);
            std::string newPassword(value.UTF8String);
            auto changed = change_snippet_password(*change, oldPassword, newPassword);
            mbedtls_platform_zeroize(oldPassword.data(), oldPassword.size());
            mbedtls_platform_zeroize(newPassword.data(), newPassword.size());
            if (!changed) {
                alert.informativeText = title(changed.error().message.c_str());
                continue;
            }
            result = VaultPassword{};
            break;
        }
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

std::optional<VaultPassword> ask_vault_password(bool setup) {
    return password_dialog(setup);
}

void prompt_password_change(Store& store) {
    auto state = snippet_vault(store);
    if (!state) return show_vault_error(tr(state.error().message));
    if (state.value().credential_id.empty())
        return show_vault_error(tr("Enable snippet encryption first."));
    if (password_dialog(true, &store))
        show_vault_error(tr("Master password changed."));
}

void show_vault_error(const std::string& error) {
    auto alert = [NSAlert new];
    alert.messageText = title("Snippet encryption");
    alert.informativeText = [NSString stringWithUTF8String:error.c_str()];
    [alert runModal];
}
}
