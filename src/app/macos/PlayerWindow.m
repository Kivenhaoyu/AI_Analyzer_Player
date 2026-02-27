#import "PlayerWindow.h"
#import "MetalVideoView.h"

@implementation PlayerWindow

- (instancetype)initWithContentRect:(NSRect)contentRect {
    self = [super initWithContentRect:contentRect
                            styleMask:NSWindowStyleMaskTitled |
                                     NSWindowStyleMaskClosable |
                                     NSWindowStyleMaskMiniaturizable |
                                     NSWindowStyleMaskResizable
                              backing:NSBackingStoreBuffered
                                defer:NO];
    if (self) {
        self.title = @"AI Analyzer Player";
        self.minSize = NSMakeSize(800, 600);
        [self setupUI];
    }
    return self;
}

- (void)setupUI {
    // 视频视图（占据大部分空间）
    NSRect videoFrame = NSMakeRect(0, 60, self.contentView.bounds.size.width, 
                                  self.contentView.bounds.size.height - 60);
    _videoView = [[MetalVideoView alloc] initWithFrame:videoFrame];
    _videoView.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    __unsafe_unretained typeof(self) weakSelf = self;
    _videoView.progressCallback = ^(double currentTime, double totalTime) {
        if (totalTime > 0) {
            double percent = (currentTime / totalTime) * 100.0;
            weakSelf.progressSlider.doubleValue = percent;
        }
        int cur = (int)currentTime;
        int total = (int)totalTime;
        weakSelf.timeLabel.stringValue = [NSString stringWithFormat:@"%02d:%02d / %02d:%02d",
                                          cur / 60, cur % 60, total / 60, total % 60];
        static int lastLoggedSec = -1;
        if (cur != lastLoggedSec) {
            lastLoggedSec = cur;
            NSLog(@"Progress: %02d:%02d / %02d:%02d (%.1f%%)",
                  cur / 60, cur % 60, total / 60, total % 60,
                  total > 0 ? (currentTime / totalTime) * 100.0 : 0.0);
        }
    };
    
    _videoView.stateChangeCallback = ^(int state) {
        // 0=Stopped, 1=Playing, 2=Paused, 3=Seeking
        if (state == 1) { // Playing
            weakSelf.playButton.image = [NSImage imageNamed:NSImageNameTouchBarPauseTemplate];
        } else {
            weakSelf.playButton.image = [NSImage imageNamed:NSImageNameTouchBarPlayTemplate];
        }
    };
    
    [self.contentView addSubview:_videoView];
    
    // 控制面板（底部60像素）
    NSRect controlFrame = NSMakeRect(0, 0, self.contentView.bounds.size.width, 60);
    _controlPanel = [[NSView alloc] initWithFrame:controlFrame];
    _controlPanel.autoresizingMask = NSViewWidthSizable | NSViewMaxYMargin;
    [self setupControlPanel];
    [self.contentView addSubview:_controlPanel];
}

- (void)setupControlPanel {
    // 打开文件按钮
    _openButton = [[NSButton alloc] initWithFrame:NSMakeRect(10, 15, 80, 30)];
    _openButton.title = @"打开文件";
    _openButton.bezelStyle = NSBezelStyleRounded;
    _openButton.target = self;
    _openButton.action = @selector(openFile:);
    [_controlPanel addSubview:_openButton];
    
    // 播放/暂停按钮
    _playButton = [[NSButton alloc] initWithFrame:NSMakeRect(100, 15, 40, 30)];
    _playButton.bezelStyle = NSBezelStyleTexturedRounded;
    _playButton.image = [NSImage imageNamed:NSImageNameTouchBarPlayTemplate];
    _playButton.target = self;
    _playButton.action = @selector(togglePlayPause:);
    _playButton.enabled = NO;  // 初始禁用
    [_controlPanel addSubview:_playButton];
    
    // 进度条
    _progressSlider = [[NSSlider alloc] initWithFrame:NSMakeRect(150, 20, 900, 20)];
    _progressSlider.minValue = 0.0;
    _progressSlider.maxValue = 100.0;
    _progressSlider.continuous = YES;
    _progressSlider.target = self;
    _progressSlider.action = @selector(seekToPosition:);
    _progressSlider.enabled = NO;  // 初始禁用
    _progressSlider.autoresizingMask = NSViewWidthSizable;
    [_controlPanel addSubview:_progressSlider];
    
    // 时间标签
    _timeLabel = [[NSTextField alloc] initWithFrame:NSMakeRect(1060, 18, 200, 20)];
    _timeLabel.editable = NO;
    _timeLabel.bordered = NO;
    _timeLabel.backgroundColor = [NSColor clearColor];
    _timeLabel.stringValue = @"00:00 / 00:00";
    _timeLabel.autoresizingMask = NSViewMinXMargin;
    [_controlPanel addSubview:_timeLabel];
}

- (void)openFile:(id)sender {
    NSOpenPanel *panel = [NSOpenPanel openPanel];
    panel.canChooseFiles = YES;
    panel.canChooseDirectories = NO;
    panel.allowsMultipleSelection = NO;
    
    // 设置允许的文件类型（兼容性更好的方式）
    panel.allowedFileTypes = @[@"mp4", @"mov", @"avi", @"mkv"];
    
    [panel beginSheetModalForWindow:self completionHandler:^(NSModalResponse result) {
        if (result == NSModalResponseOK) {
            NSURL *fileURL = panel.URL;
            NSLog(@"选择文件: %@", fileURL.path);
            [self openFileAtPath:fileURL.path];
        }
    }];
}

- (void)openFileAtPath:(NSString *)path {
    if (!path || path.length == 0) {
        return;
    }
    NSLog(@"加载文件(自动): %@", path);
    [self.videoView loadVideoFromPath:path];
    self.playButton.enabled = YES;
    self.progressSlider.enabled = YES;
}

- (void)togglePlayPause:(id)sender {
    [self.videoView togglePlayPause];
    // 按钮图标现在由 stateChangeCallback 自动更新
}

- (void)seekToPosition:(id)sender {
    NSSlider *slider = (NSSlider *)sender;
    double position = slider.doubleValue / 100.0;  // 转换为0-1范围
    
    [self.videoView seekToPosition:position];
    
    NSLog(@"跳转到位置: %.2f%%", position * 100);
}

@end
