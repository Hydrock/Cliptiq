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
inline constexpr CGFloat railWidth = 200, headerHeight = 56, inset = 16;
inline constexpr CGFloat navHeight = 36, navGap = 2;
inline NSColor *shell() { return gray(250, NSColor.windowBackgroundColor); }
inline NSColor *line() { return gray(229, NSColor.separatorColor); }
inline NSColor *selection() { return gray(231, NSColor.unemphasizedSelectedContentBackgroundColor); }
inline NSColor *accent() {
  return [NSColor colorWithName:nil dynamicProvider:^NSColor *(NSAppearance *appearance) {
    auto match = [appearance bestMatchFromAppearancesWithNames:@[
      NSAppearanceNameAqua, NSAppearanceNameDarkAqua,
      NSAppearanceNameAccessibilityHighContrastAqua, NSAppearanceNameAccessibilityHighContrastDarkAqua
    ]];
    return [match isEqual:NSAppearanceNameAqua]
      ? [NSColor colorWithSRGBRed:72./255 green:93./255 blue:221./255 alpha:1]
      : NSColor.controlAccentColor;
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
inline NSImage *navSymbol(NSString *name, bool selected) {
  auto color = selected ? accent() : gray(115, NSColor.secondaryLabelColor);
  auto palette = [NSImageSymbolConfiguration configurationWithPaletteColors:@[color]];
  return [symbol(name) imageWithSymbolConfiguration:palette];
}
inline NSStackView *section(NSStackView *parent) {
  auto group = box(desktop::group(), 8);
  auto fields = [NSStackView new];
  fields.orientation = NSUserInterfaceLayoutOrientationVertical;
  fields.alignment = NSLayoutAttributeLeading;
  fields.spacing = 0;
  fields.translatesAutoresizingMaskIntoConstraints = NO;
  [group.contentView addSubview:fields];
  [parent addArrangedSubview:group];
  [NSLayoutConstraint activateConstraints:@[
    [group.widthAnchor constraintEqualToAnchor:parent.widthAnchor constant:-2*inset],
    [fields.leadingAnchor constraintEqualToAnchor:group.leadingAnchor constant:inset],
    [fields.trailingAnchor constraintEqualToAnchor:group.trailingAnchor constant:-inset],
    [fields.topAnchor constraintEqualToAnchor:group.topAnchor constant:1],
    [fields.bottomAnchor constraintEqualToAnchor:group.bottomAnchor constant:-1]
  ]];
  return fields;
}
inline void addRow(NSStackView *fields, NSView *row, CGFloat minHeight = 44) {
  if (fields.arrangedSubviews.count) {
    auto divider = box(line());
    [fields addArrangedSubview:divider];
    [divider.widthAnchor constraintEqualToAnchor:fields.widthAnchor].active = YES;
    [divider.heightAnchor constraintEqualToConstant:1].active = YES;
  }
  [fields addArrangedSubview:row];
  [row.widthAnchor constraintEqualToAnchor:fields.widthAnchor].active = YES;
  [row.heightAnchor constraintGreaterThanOrEqualToConstant:minHeight].active = YES;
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
