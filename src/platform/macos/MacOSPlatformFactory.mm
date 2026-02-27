#import "MacOSPlatformFactory.h"
#import "VideoToolboxDecoder.h"
#import "MetalRenderer.h"
#import "CoreAudioOutput.h"
#include "player/common/Logger.h"

namespace player {

std::unique_ptr<IVideoDecoder> MacOSPlatformFactory::createHardwareDecoder() {
    auto decoder = std::make_unique<VideoToolboxDecoder>();
    LOG_INFO("创建VideoToolbox硬件解码器");
    return decoder;
}

std::unique_ptr<IVideoRenderer> MacOSPlatformFactory::createRenderer(void* nativeView) {
    auto renderer = std::make_unique<MetalRenderer>();
    LOG_INFO("创建Metal渲染器");
    return renderer;
}

std::unique_ptr<IAudioOutput> MacOSPlatformFactory::createAudioOutput() {
    auto audioOutput = std::make_unique<CoreAudioOutput>();
    LOG_INFO("创建CoreAudio输出");
    return audioOutput;
}

// 全局工厂创建函数
std::unique_ptr<IPlatformFactory> createPlatformFactory() {
    return std::make_unique<MacOSPlatformFactory>();
}

} // namespace player
