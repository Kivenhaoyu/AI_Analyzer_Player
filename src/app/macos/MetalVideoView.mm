#import "MetalVideoView.h"
#include "player/interfaces/IPlatformFactory.h"
#include "player/interfaces/IVideoRenderer.h"
#include "MediaPlayer.h"  // 新增MediaPlayer头文件
#include "player/common/Logger.h"
#include <memory>
#include <thread>

@implementation MetalVideoView {
    CAMetalLayer *_metalLayer;
    id<MTLDevice> _device;
    
    // C++对象
    std::unique_ptr<player::IVideoRenderer> _renderer;
    std::unique_ptr<player::MediaPlayer> _mediaPlayer;  // 新增MediaPlayer
}

- (instancetype)initWithFrame:(NSRect)frameRect {
    self = [super initWithFrame:frameRect];
    if (self) {
        [self setupMetal];
        [self setupMediaPlayer];  // 新增初始化
    }
    return self;
}

- (void)setupMetal {
    self.wantsLayer = YES;
    
    _metalLayer = [CAMetalLayer layer];
    _device = MTLCreateSystemDefaultDevice();
    _metalLayer.device = _device;
    _metalLayer.pixelFormat = MTLPixelFormatBGRA8Unorm;
    _metalLayer.framebufferOnly = NO;
    _metalLayer.displaySyncEnabled = YES;
    
    self.layer = _metalLayer;
    
    // 初始化渲染器
    auto factory = player::createPlatformFactory();
    _renderer = factory->createRenderer((__bridge void*)self);
    
    if (_renderer) {
        player::RenderConfig config;
        config.displayWidth = (int)self.frame.size.width;
        config.displayHeight = (int)self.frame.size.height;
        config.nativeView = (__bridge void*)self;
        _renderer->initialize(config);
    }
    
    NSLog(@"Metal视图初始化完成");
}

// 新增MediaPlayer初始化方法
- (void)setupMediaPlayer {
    _mediaPlayer = std::make_unique<player::MediaPlayer>();
    LOG_INFO("UI节点: MediaPlayer创建完成");

    // 初始化日志输出文件（每次覆盖）
    NSString *bundlePath = [[NSBundle mainBundle] bundlePath];
    NSString *buildDir = [bundlePath stringByDeletingLastPathComponent];
    NSString *logPath = [buildDir stringByAppendingPathComponent:@"AIAnalyzerPlayer.log"];
    player::Logger::getInstance().setLogFile(logPath.UTF8String, true);
    LOG_INFO("日志输出文件: ", logPath.UTF8String);

    // 设置AI资源路径（从Bundle获取）
    NSString *modelPath = [[NSBundle mainBundle] pathForResource:@"mobilenetv2-12" ofType:@"onnx"];
    NSString *labelPath = [[NSBundle mainBundle] pathForResource:@"imagenet_classes_zh" ofType:@"txt"];

    // 回退到lib目录（开发环境）
    NSFileManager *fm = [NSFileManager defaultManager];
    if (!modelPath) {
        NSString *cwd = [fm currentDirectoryPath];
        NSString *fallbackModel = [cwd stringByAppendingPathComponent:@"lib/models/mobilenetv2-12.onnx"];
        if ([fm fileExistsAtPath:fallbackModel]) {
            modelPath = fallbackModel;
        }
    }
    if (!labelPath) {
        NSString *cwd = [fm currentDirectoryPath];
        NSString *fallbackLabel = [cwd stringByAppendingPathComponent:@"lib/imagenet_labels_chinese.txt"];
        if ([fm fileExistsAtPath:fallbackLabel]) {
            labelPath = fallbackLabel;
        }
    }

    if (modelPath && labelPath) {
        _mediaPlayer->setAIResources(modelPath.UTF8String, labelPath.UTF8String);
        LOG_INFO("UI节点: 设置AI资源路径");
    }
    
    // 设置渲染器
    _mediaPlayer->setRenderer(std::move(_renderer));
    LOG_INFO("UI节点: 渲染器已注入MediaPlayer");
    
    // 设置回调
    _mediaPlayer->setProgressCallback([self](double currentTime, double duration) {
        dispatch_async(dispatch_get_main_queue(), ^{
            [self updateProgress:currentTime totalTime:duration];
        });
    });
    
    _mediaPlayer->setStateCallback([self](player::PlayState state) {
        dispatch_async(dispatch_get_main_queue(), ^{
            if (self.stateChangeCallback) {
                // 将 C++ enum 转换为 int: 0=Stopped, 1=Playing, 2=Paused, 3=Seeking
                self.stateChangeCallback(static_cast<int>(state));
            }
        });
    });
    
    _mediaPlayer->setErrorCallback([self](const std::string& error) {
        dispatch_async(dispatch_get_main_queue(), ^{
            NSLog(@"播放错误: %s", error.c_str());
            // 显示错误提示
        });
    });
    
    _mediaPlayer->setCompletionCallback([self]() {
        dispatch_async(dispatch_get_main_queue(), ^{
            NSLog(@"播放完成");
            // 停止播放并清理资源
            if (_mediaPlayer) {
                _mediaPlayer->stop();
            }
        });
    });
    
    NSLog(@"MediaPlayer初始化完成");
}

- (void)setFrameSize:(NSSize)newSize {
    [super setFrameSize:newSize];
    
    // 更新Metal layer尺寸
    CGSize drawableSize = [self convertSizeToBacking:newSize];
    _metalLayer.drawableSize = drawableSize;
    
    // 通知渲染器尺寸变化
    if (_mediaPlayer && _mediaPlayer->getRenderer()) {
        _mediaPlayer->getRenderer()->resize((int)newSize.width, (int)newSize.height);
    }
}

- (void)loadVideoFromPath:(NSString *)path {
    NSLog(@"加载视频: %@", path);
    LOG_INFO("UI节点: 请求加载视频");
    
    if (_mediaPlayer) {
        std::string filePath = [path UTF8String];
        if (!_mediaPlayer->loadFile(filePath)) {
            NSLog(@"加载视频失败");
            return;
        }
        _mediaPlayer->play();
    }
}

- (void)togglePlayPause {
    if (!_mediaPlayer) return;
    
    auto state = _mediaPlayer->getState();
    if (state == player::PlayState::Playing) {
        _mediaPlayer->pause();
        LOG_INFO("UI节点: 暂停");
        NSLog(@"暂停播放");
    } else {
        _mediaPlayer->play();
        LOG_INFO("UI节点: 播放");
        NSLog(@"开始播放");
    }
}

- (void)seekToPosition:(double)position {
    if (!_mediaPlayer) return;
    
    NSLog(@"跳转到位置: %.2f", position);
    _mediaPlayer->seek(position);
}

- (void)updateProgress:(double)currentTime totalTime:(double)totalTime {
    if (self.progressCallback) {
        self.progressCallback(currentTime, totalTime);
    }
}

- (BOOL)isPlaying {
    return _mediaPlayer ? _mediaPlayer->isPlaying() : NO;
}

@end
