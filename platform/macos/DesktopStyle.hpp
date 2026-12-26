#pragma once
#import <AppKit/AppKit.h>

// Light palette from docs/hex-design-guide.html. Let AppKit choose accessible
// equivalents in Dark Mode and when Increase Contrast is enabled.
namespace cliptiq::desktop {
inline NSColor *gray(int level, NSColor *fallback) {
  return [NSColor colorWithName:nil dynamicProvider:^NSColor *(NSAppearance *appearance) {
    auto match = [appearance bestMatchFromAppearancesWithNames:@[
      NSAppearanceNameAqua, NSAppearanceNameDarkAqua,
      NSAppearanceNameAccessibilityHighContrastAqua,
      NSAppearanceNameAccessibilityHighContrastDarkAqua
    ]];
    return [match isEqual:NSAppearanceNameAqua]
      ? [NSColor colorWithWhite:level / 255.0 alpha:1] : fallback;
  }];
}
inline NSColor *panel() { return gray(255, NSColor.textBackgroundColor); }
inline NSColor *group() { return gray(248, NSColor.controlBackgroundColor); }
inline NSColor *secondary() { return gray(85, NSColor.secondaryLabelColor); }
inline NSBox *box(NSColor *fill, CGFloat radius = 0) {
  auto box = [NSBox new];
  box.boxType = NSBoxCustom;
  box.fillColor = fill;
  box.cornerRadius = radius;
  box.borderWidth = radius ? 1 : 0;
  box.borderColor = gray(220, NSColor.separatorColor);
  box.contentViewMargins = NSZeroSize;
  return box;
}
inline NSImage *symbol(NSString *name) {
  auto config = [NSImageSymbolConfiguration configurationWithPointSize:16 weight:NSFontWeightRegular];
  return [[NSImage imageWithSystemSymbolName:name accessibilityDescription:nil]
          imageWithSymbolConfiguration:config];
}
inline void styleTable(NSTableView *table, CGFloat height) {
  table.style = NSTableViewStylePlain;
  table.headerView = nil;
  table.backgroundColor = panel();
  table.intercellSpacing = NSZeroSize;
  table.rowHeight = height;
  table.columnAutoresizingStyle = NSTableViewLastColumnOnlyAutoresizingStyle;
}
}
