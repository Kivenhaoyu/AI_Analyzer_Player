#pragma once

#include "player/types/VideoFrame.h"
#include "player/types/ClassificationResult.h"
#include <vector>

namespace player {

struct RenderConfig {
    int displayWidth = 0;
    int displayHeight = 0;
    void* nativeView = nullptr;  // NSView* on macOS
};

class IVideoRenderer {
public:
    virtual ~IVideoRenderer() = default;
    
    // 初始化渲染器
    virtual bool initialize(const RenderConfig& config) = 0;
    
    // 渲染一帧视频和AI分类结果
    virtual bool renderFrame(const VideoFrame& frame, 
                            const std::vector<Classification>& classifications) = 0;
    
    // 调整渲染尺寸
    virtual void resize(int width, int height) = 0;
    
    // 清理资源
    virtual void destroy() = 0;
};

} // namespace player
