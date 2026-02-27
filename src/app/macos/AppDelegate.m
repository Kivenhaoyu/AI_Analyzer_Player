#import "AppDelegate.h"
#import "PlayerWindow.h"

static BOOL isAutotestEnabled(void) {
    NSDictionary *env = [[NSProcessInfo processInfo] environment];
    NSString *flag = env[@"AIAP_AUTOTEST"];
    return flag && flag.length > 0 && ![flag isEqualToString:@"0"];
}

@implementation AppDelegate

- (void)applicationDidFinishLaunching:(NSNotification *)notification {
    // 创建主窗口
    NSRect frame = NSMakeRect(0, 0, 1280, 800);
    _mainWindow = [[PlayerWindow alloc] initWithContentRect:frame];
    
    [_mainWindow makeKeyAndOrderFront:nil];
    [_mainWindow center];

    NSArray<NSString *> *args = [[NSProcessInfo processInfo] arguments];
    if (args.count > 1) {
        NSString *path = args[1];
        if ([[NSFileManager defaultManager] fileExistsAtPath:path]) {
            [_mainWindow openFileAtPath:path];

            if (isAutotestEnabled()) {
                dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(2 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
                    [_mainWindow togglePlayPause:nil];
                    NSLog(@"自动测试: 暂停");
                });
                dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(4 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
                    [_mainWindow togglePlayPause:nil];
                    NSLog(@"自动测试: 播放");
                });
            }
        } else {
            NSLog(@"自动加载失败，文件不存在: %@", path);
        }
    }
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)sender {
    return YES;
}

@end
