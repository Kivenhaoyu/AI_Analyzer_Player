#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>

@interface MetalVideoView : NSView

@property (nonatomic, readonly) BOOL isPlaying;
@property (nonatomic, copy) void (^progressCallback)(double currentTime, double totalTime);
@property (nonatomic, copy) void (^stateChangeCallback)(int state); // 0=Stopped, 1=Playing, 2=Paused, 3=Seeking

- (void)loadVideoFromPath:(NSString *)path;
- (void)togglePlayPause;
- (void)seekToPosition:(double)position;
- (void)updateProgress:(double)currentTime totalTime:(double)totalTime;

@end
