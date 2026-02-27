#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#include "player/interfaces/IVideoRenderer.h"
#include <vector>

namespace player {

class MetalRenderer : public IVideoRenderer {
public:
    MetalRenderer();
    ~MetalRenderer() override;
    
    bool initialize(const RenderConfig& config) override;
    bool renderFrame(const VideoFrame& frame, 
                    const std::vector<Classification>& classifications) override;
    void resize(int width, int height) override;
    void destroy() override;
    
private:
    bool setupMetal();
    bool setupPipeline();
    id<MTLTexture> createTextureFromPixelBuffer(CVPixelBufferRef pixelBuffer);
    void renderClassifications(id<MTLRenderCommandEncoder> encoder,
                              const std::vector<Classification>& classifications);
    
    id<MTLDevice> device_;
    id<MTLCommandQueue> commandQueue_;
    id<MTLRenderPipelineState> pipelineState_;
    id<MTLBuffer> vertexBuffer_;
    
    CAMetalLayer* metalLayer_;
    CVMetalTextureCacheRef textureCache_;
    CATextLayer* overlayLayer_;
    void* nativeView_;
    
    int displayWidth_;
    int displayHeight_;
};

} // namespace player
