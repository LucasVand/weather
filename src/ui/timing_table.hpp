#pragma once
#import <AppKit/AppKit.h>

// The table owns its rows, so refreshing a sample preserves selection and scroll position.
@interface TimingTable : NSTableView <NSTableViewDataSource>
@property(copy) NSArray<NSArray<NSString*>*>* rows;
- (instancetype)initWithTitles:(NSArray<NSString*>*)titles;
@end

@implementation TimingTable
- (instancetype)initWithTitles:(NSArray<NSString*>*)titles {
  if ((self = [super initWithFrame:NSMakeRect(0, 0, 400, 120)])) {
    self.usesAlternatingRowBackgroundColors = YES;
    self.rowHeight = 20;
    self.columnAutoresizingStyle = NSTableViewFirstColumnOnlyAutoresizingStyle;
    for (int i = 0; i < 3; ++i) {
      auto column = [[NSTableColumn alloc] initWithIdentifier:@(i).stringValue];
      column.title = titles[i];
      column.width = i ? 82 : 208;
      column.minWidth = i ? 68 : 170;
      NSTextFieldCell* cell = column.dataCell;
      cell.editable = NO;
      if (i) {
        cell.alignment = NSTextAlignmentRight;
        column.headerCell.alignment = NSTextAlignmentRight;
        cell.font = [NSFont monospacedDigitSystemFontOfSize:12 weight:NSFontWeightRegular];
      }
      [self addTableColumn:column];
    }
    self.dataSource = self;
  }
  return self;
}
- (NSInteger)numberOfRowsInTableView:(NSTableView*)table {
  return self.rows.count;
}
- (id)tableView:(NSTableView*)table
    objectValueForTableColumn:(NSTableColumn*)column
                          row:(NSInteger)i {
  return self.rows[i][column.identifier.integerValue];
}
@end
