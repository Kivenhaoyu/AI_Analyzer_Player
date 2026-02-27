#import <Cocoa/Cocoa.h>

@class MetalVideoView;

@interface PlayerWindow : NSWindow

@property (nonatomic, strong) MetalVideoView *videoView;
@property (nonatomic, strong) NSView *controlPanel;
@property (nonatomic, strong) NSButton *openButton;
@property (nonatomic, strong) NSButton *playButton;
@property (nonatomic, strong) NSSlider *progressSlider;
@property (nonatomic, strong) NSTextField *timeLabel;

- (instancetype)initWithContentRect:(NSRect)contentRect;
- (void)openFile:(id)sender;
- (void)openFileAtPath:(NSString *)path;
- (void)togglePlayPause:(id)sender;
- (void)seekToPosition:(id)sender;

@end
