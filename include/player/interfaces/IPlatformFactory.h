#pragma once

#include "IVideoDecoder.h"
#include "IAudioOutput.h"
#include "IVideoRenderer.h"
#include <memory>

namespace player {

class IPlatformFactory {
public:
    virtual ~IPlatformFactory() = default;
    
    // 创建硬件解码器（可能返回nullptr表示不支持）
    virtual std::unique_ptr<IVideoDecoder> createHardwareDecoder() = 0;
    
    // 创建视频渲染器
    virtual std::unique_ptr<IVideoRenderer> createRenderer(void* nativeView) = 0;
    
    // 创建音频输出
    virtual std::unique_ptr<IAudioOutput> createAudioOutput() = 0;
};

// 工厂创建函数（平台特定实现）
std::unique_ptr<IPlatformFactory> createPlatformFactory();

} // namespace player
