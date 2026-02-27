#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>

@interface MetalVideoView : NSView

@property (nonatomic, readonly) BOOL isPlaying;
@property (nonatomic, copy) void (^progressCallback)(double currentTime, double totalTime);

- (void)loadVideoFromPath:(NSString *)path;
- (void)togglePlayPause;
- (void)seekToPosition:(double)position;
- (void)updateProgress:(double)currentTime totalTime:(double)totalTime;

@end
