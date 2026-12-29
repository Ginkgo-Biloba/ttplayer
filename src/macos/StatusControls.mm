#import "StatusControls.h"
#import "Playback.h"
#import "SkinPanel.h"

@implementation StatusControls {
  __weak Playback *_player;
  NSTextField *_title;
  NSButton *_previous, *_toggle, *_next;
}

- (NSButton *)button:(NSString *)command x:(CGFloat)x {
  NSButton *button = [NSButton buttonWithTitle:@"" target:self action:@selector(press:)];
  button.identifier = command;
  button.frame = NSMakeRect(x, 5, 64, 38);
  button.bordered = NO;
  button.font = [NSFont systemFontOfSize:13];
  [self addSubview:button];
  return button;
}

- (void)configure:(NSButton *)button symbol:(NSString *)symbol icon:(unsigned)icon label:(NSString *)label {
  if ([button.toolTip isEqual:label]) return;
  NSImage *image = [NSImage imageWithSystemSymbolName:symbol accessibilityDescription:label];
  if (image) {
    image = [image imageWithSymbolConfiguration:[NSImageSymbolConfiguration
      configurationWithPointSize:button == _toggle ? 22 : 18 weight:NSFontWeightMedium]];
  } else image = TTMenuIcon(NSBundle.mainBundle.resourceURL, icon);
  button.image = image;
  button.imagePosition = image ? NSImageOnly : NSNoImage;
  button.title = image ? @"" : label;
  button.toolTip = label;
  button.accessibilityLabel = label;
}

- (instancetype)initWithPlayback:(Playback *)playback {
  if (!(self = [super initWithFrame:NSMakeRect(0, 0, 248, 76)])) return nil;
  _player = playback;
  _title = [NSTextField labelWithString:@""];
  _title.frame = NSMakeRect(12, 48, 224, 19);
  _title.alignment = NSTextAlignmentCenter;
  _title.lineBreakMode = NSLineBreakByTruncatingTail;
  _title.font = [NSFont systemFontOfSize:13 weight:NSFontWeightMedium];
  [self addSubview:_title];
  _previous = [self button:@"prev" x:20];
  _toggle = [self button:@"toggle" x:92];
  _next = [self button:@"next" x:164];
  [self configure:_previous symbol:@"backward.end.fill" icon:32005 label:@"上一首"];
  [self configure:_next symbol:@"forward.end.fill" icon:32006 label:@"下一首"];
  [self refresh];
  __weak StatusControls *weakSelf = self;
  playback.refreshStatus = ^{
    if (weakSelf.window.visible) [weakSelf refresh];
  };
  return self;
}

- (void)menuWillOpen:(NSMenu *)menu {
  [self refresh];
}

- (void)refresh {
  NSString *name = _player.infoItems.firstObject ?: @"千千静听";
  if (![_title.stringValue isEqual:name]) {
    _title.stringValue = name;
    _title.toolTip = name;
  }
  BOOL playing = [_player canPerform:@"pause"];
  [self configure:_toggle symbol:playing ? @"pause.fill" : @"play.fill"
             icon:playing ? 32001 : 32000 label:playing ? @"暂停" : @"播放"];
  _toggle.enabled = playing || [_player canPerform:@"play"];
  _previous.enabled = [_player canPerform:@"prev"];
  _next.enabled = [_player canPerform:@"next"];
}

- (void)press:(NSButton *)sender {
  [_player perform:sender.identifier];
  [self refresh];
}
@end
