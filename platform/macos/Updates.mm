#import <AppKit/AppKit.h>
#include "../Updates.hpp"
#include "../LocaleNative.hpp"
#ifdef CLIPTIQ_SPARKLE
#import <Sparkle/Sparkle.h>

// GitHub discovery is independent of Sparkle. Only an explicit click starts
// this driver, and that consent applies to one exact release.
@interface CliptiqUpdateDriver : SPUStandardUserDriver <SPUUpdaterDelegate>

@property(copy) NSString *version;
@property(copy) NSString *asset;
@property(copy) NSString *feed;
@property(copy) BOOL (^canRestart)(void);
@end

@implementation CliptiqUpdateDriver
- (NSString *)feedURLStringForUpdater:(SPUUpdater *)updater { return self.feed; }
- (BOOL)updater:(SPUUpdater *)updater shouldProceedWithUpdate:(SUAppcastItem *)item
    updateCheck:(SPUUpdateCheck)check error:(NSError **)error {
  BOOL valid = check == SPUUpdateCheckUpdates && !item.informationOnlyUpdate &&
      [item.versionString isEqualToString:self.version] &&
      [item.fileURL.absoluteString isEqualToString:self.asset] &&
      item.contentLength > 0 && item.contentLength <= 5ull * 1024 * 1024;
  if (!valid && error)
    *error = [NSError errorWithDomain:@"CliptiqUpdate" code:1
      userInfo:@{NSLocalizedDescriptionKey:cliptiq::loc(@"The download does not match the selected release.")}];
  return valid;
}
- (BOOL)updater:(SPUUpdater *)updater shouldDownloadReleaseNotesForUpdate:(SUAppcastItem *)item {
  return NO;
}
- (void)showUpdateFoundWithAppcastItem:(SUAppcastItem *)item state:(SPUUserUpdateState *)state
    reply:(void (^)(SPUUserUpdateChoice))reply {
  [super dismissUpdateInstallation];
  BOOL matches = [item.versionString isEqualToString:self.version] &&
                 [item.fileURL.absoluteString isEqualToString:self.asset];
  reply(matches ? SPUUserUpdateChoiceInstall : SPUUserUpdateChoiceDismiss);
}
- (void)showReadyToInstallAndRelaunch:(void (^)(SPUUserUpdateChoice))reply {
  reply(!self.canRestart || self.canRestart() ? SPUUserUpdateChoiceInstall : SPUUserUpdateChoiceSkip);
}
@end

static SPUUpdater *installer;
static CliptiqUpdateDriver *driver;

static bool installRelease(NSString *tag, std::function<bool()> canRestart) {
  NSBundle *bundle = NSBundle.mainBundle;
  if (installer.sessionInProgress) {
    [driver showUpdateInFocus];
    return true;
  }
  if (!driver) driver = [[CliptiqUpdateDriver alloc] initWithHostBundle:bundle delegate:nil];

  driver.version = [tag hasPrefix:@"v"] ? [tag substringFromIndex:1] : tag;
  driver.canRestart = ^BOOL { return !canRestart || canRestart(); };
  NSString *base = [@"https://github.com/Hydrock/Cliptiq/releases/download/" stringByAppendingString:tag];
#if defined(__arm64__)
  NSString *arch = @"arm64";
#else
  NSString *arch = @"x86_64";
#endif
  driver.feed = [NSString stringWithFormat:@"%@/appcast-%@.xml", base, arch];
  driver.asset = [NSString stringWithFormat:@"%@/Cliptiq-%@-macOS-%@.zip", base, driver.version, arch];
  if (!installer) {
    installer = [[SPUUpdater alloc] initWithHostBundle:bundle applicationBundle:bundle
                                           userDriver:driver delegate:driver];
    installer.automaticallyChecksForUpdates = NO;
    installer.automaticallyDownloadsUpdates = NO;
    installer.sendsSystemProfile = NO;
    NSError *error = nil;
    if (![installer startUpdater:&error]) {
      installer = nil;
      return false;
    }
  }
  [installer checkForUpdates];
  return true;
}
#endif

@interface CliptiqReleaseRequest : NSObject <NSURLSessionDataDelegate>
@property(nonatomic,strong) NSMutableData *body;
@property(nonatomic,strong) dispatch_semaphore_t finished;
@property(nonatomic) BOOL success;
@end

@implementation CliptiqReleaseRequest
- (void)URLSession:(NSURLSession*)session task:(NSURLSessionTask*)task
    willPerformHTTPRedirection:(NSHTTPURLResponse*)response newRequest:(NSURLRequest*)request
    completionHandler:(void (^)(NSURLRequest*))completion {
  completion(nil);
}
- (void)URLSession:(NSURLSession*)session dataTask:(NSURLSessionDataTask*)task didReceiveData:(NSData*)chunk {
  if (chunk.length > 131072 - self.body.length) {
    self.body = nil;
    [task cancel];
    return;
  }
  [self.body appendData:chunk];
}
- (void)URLSession:(NSURLSession*)session task:(NSURLSessionTask*)task didCompleteWithError:(NSError*)error {
  self.success = !error && self.body && [(NSHTTPURLResponse*)task.response statusCode] == 200;
  dispatch_semaphore_signal(self.finished);
}
@end

namespace cliptiq {
Result<std::string> github_release_tag(const std::string& json) {
  @autoreleasepool {
    auto data = [NSData dataWithBytes:json.data() length:json.size()];
    id releases = [NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
    if (![releases isKindOfClass:NSArray.class])
      return Error{ErrorCode::Corrupt, "Invalid GitHub response"};
    std::string best;
    for (id item in releases) {
      if (![item isKindOfClass:NSDictionary.class] ||
          ![item[@"tag_name"] isKindOfClass:NSString.class] ||
          ![item[@"draft"] isKindOfClass:NSNumber.class] ||
          ![item[@"prerelease"] isKindOfClass:NSNumber.class])
        return Error{ErrorCode::Corrupt, "Invalid GitHub release"};
      if ([item[@"draft"] boolValue] || [item[@"prerelease"] boolValue]) continue;
      NSString *name = item[@"tag_name"];
      if (name.length > 33) continue;
      std::string tag(name.UTF8String, [name lengthOfBytesUsingEncoding:NSUTF8StringEncoding]);
      if (newer_release_tag(tag, best.empty() ? CLIPTIQ_VERSION : best)) best = tag;
    }
    if (best.empty()) return Error{ErrorCode::NotFound, "No newer stable release"};
    return best;
  }
}

Result<std::string> native_update_feed() {
  @autoreleasepool {
    auto request = [CliptiqReleaseRequest new];
    request.finished = dispatch_semaphore_create(0);
    request.body = [NSMutableData data];
    auto config = NSURLSessionConfiguration.ephemeralSessionConfiguration;
    config.HTTPCookieStorage = nil;
    config.URLCredentialStorage = nil;
    config.URLCache = nil;
    config.timeoutIntervalForResource = 20;
    config.HTTPAdditionalHeaders = @{@"User-Agent": @"Cliptiq/" CLIPTIQ_VERSION};
    auto session = [NSURLSession sessionWithConfiguration:config delegate:request delegateQueue:nil];
    auto url = [NSURL URLWithString:@"https://api.github.com/repos/Hydrock/Cliptiq/releases?per_page=10"];
    [[session dataTaskWithURL:url] resume];
    auto timeout = dispatch_semaphore_wait(request.finished, dispatch_time(DISPATCH_TIME_NOW, 22 * NSEC_PER_SEC));
    [session invalidateAndCancel];
    if (timeout || !request.success) return Error{ErrorCode::Io, "GitHub release check failed"};
    return github_release_tag(std::string((const char*)request.body.bytes, request.body.length));
  }
}

static NSString *const cachedTag = @"CliptiqAvailableRelease";
static NSString *const offeredTag = @"CliptiqOfferedRelease";

void NativeUpdates::present_result() {
  auto defaults = NSUserDefaults.standardUserDefaults;
  auto tag = [NSString stringWithUTF8String:available_tag_.c_str()];
  if (successful_) [defaults setObject:tag forKey:cachedTag];
  bool offer = successful_ && tag.length;
  if (!manual_ && (!offer || [tag isEqualToString:[defaults stringForKey:offeredTag]])) return;
  auto alert = [NSAlert new];
  if (offer) {
    [defaults setObject:tag forKey:offeredTag];
    alert.messageText = [NSString stringWithFormat:@"%@ %@", loc(@"A new version of Cliptiq is available"), tag];
#ifdef CLIPTIQ_SPARKLE
    [alert addButtonWithTitle:loc(@"Update")];
#else
    [alert addButtonWithTitle:loc(@"Open GitHub Release")];
#endif
    [alert addButtonWithTitle:loc(@"Later")];
  } else {
    alert.messageText = successful_ ? loc(@"Cliptiq is up to date.") : loc(@"Could not check for updates. Try again later.");
  }
  alert.informativeText = [NSString stringWithFormat:@"%@ %@", loc(@"Installed version"), @CLIPTIQ_VERSION];
  [NSApp activateIgnoringOtherApps:YES];
#ifdef CLIPTIQ_SPARKLE
  if (offer) alert.informativeText = [alert.informativeText stringByAppendingFormat:@"\n%@",
      loc(@"Cliptiq will download the update from GitHub, install it and restart.")];
#endif
  if ([alert runModal] == NSAlertFirstButtonReturn && offer) install_update();
}

Result<void> NativeUpdates::initialize(){
  auto saved = [NSUserDefaults.standardUserDefaults stringForKey:cachedTag];
  if (saved && newer_release_tag(saved.UTF8String, CLIPTIQ_VERSION)) available_tag_ = saved.UTF8String;
  return {};
}
bool NativeUpdates::manages_schedule()const{return false;}
std::int64_t NativeUpdates::last_check()const{return 0;}
bool NativeUpdates::automatic_available()const{return true;}
void NativeUpdates::preferences(bool, std::int64_t) {}
std::string NativeUpdates::status()const{return metadata_status();}
Result<void> NativeUpdates::check_now(bool automatic){
  manual_ = !automatic;
  auto result = check_metadata();
  if (!result && result.error().code == ErrorCode::Busy) return {};
  return result;
}
void NativeUpdates::install_update() {
  if (!newer_release_tag(available_tag_, CLIPTIQ_VERSION)) return;
#ifdef CLIPTIQ_SPARKLE
  if (installRelease([NSString stringWithUTF8String:available_tag_.c_str()], can_restart)) return;
  auto alert = [NSAlert new];
  alert.messageText = loc(@"The automatic installer is unavailable in this build.");
  [alert addButtonWithTitle:loc(@"Open GitHub Release")];
  [alert addButtonWithTitle:loc(@"Cancel")];
  if ([alert runModal] != NSAlertFirstButtonReturn) return;
#endif
  if (!open_download()) {
    auto error = [NSAlert new];
    error.messageText = loc(@"Could not open GitHub.");
    [error runModal];
  }
}

Result<void> NativeUpdates::open_download(){
  NSString *url = @"https://github.com/Hydrock/Cliptiq/releases";
  if (!available_tag_.empty())
    url = [url stringByAppendingFormat:@"/tag/%s", available_tag_.c_str()];
  if(![NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:url]])return Error{ErrorCode::Io,"Cannot open project releases"};return {};
}
Result<void> NativeUpdates::export_diagnostics(){
  auto panel=NSSavePanel.savePanel;panel.nameFieldStringValue=@"Cliptiq-diagnostics.txt";
  if([panel runModal]!=NSModalResponseOK)return {};
  auto text=local_diagnostics();auto data=[NSData dataWithBytes:text.data() length:text.size()];
  if(![data writeToURL:panel.URL options:NSDataWritingAtomic error:nil])return Error{ErrorCode::Io,"Cannot export local diagnostics"};return {};
}
}
