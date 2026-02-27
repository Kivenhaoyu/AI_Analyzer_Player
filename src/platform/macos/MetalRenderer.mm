#import "MetalRenderer.h"
#include "player/common/Logger.h"
#import <Cocoa/Cocoa.h>
#import <CoreText/CoreText.h>
#include <chrono>

namespace player {

// 顶点数据
struct Vertex {
    float position[2];
    float texCoord[2];
};

MetalRenderer::MetalRenderer()
    : device_(nil)
    , commandQueue_(nil)
    , pipelineState_(nil)
    , vertexBuffer_(nil)
    , metalLayer_(nil)
    , textureCache_(nullptr)
    , overlayLayer_(nil)
    , nativeView_(nullptr)
    , displayWidth_(0)
    , displayHeight_(0) {
}

MetalRenderer::~MetalRenderer() {
    destroy();
}

bool MetalRenderer::initialize(const RenderConfig& config) {
    displayWidth_ = config.displayWidth;
    displayHeight_ = config.displayHeight;
    nativeView_ = config.nativeView;
    
    // 获取NSView
    if (!config.nativeView) {
        LOG_ERROR("无效的nativeView");
        return false;
    }
    
    NSView* view = (__bridge NSView*)config.nativeView;
    
    if (!setupMetal()) {
        return false;
    }
    
    // 配置CAMetalLayer
    metalLayer_ = [CAMetalLayer layer];
    metalLayer_.device = device_;
    metalLayer_.pixelFormat = MTLPixelFormatBGRA8Unorm;
    metalLayer_.framebufferOnly = NO;
    metalLayer_.displaySyncEnabled = YES;  // 启用VSync
    
    // 设置drawable尺寸（使用backing scale）
    CGSize viewSize = view.bounds.size;
    CGSize drawableSize = [view convertSizeToBacking:viewSize];
    metalLayer_.drawableSize = drawableSize;
    metalLayer_.frame = view.bounds;
    
    // 设置为view的layer
    view.wantsLayer = YES;
    view.layer = metalLayer_;

    // 添加文字叠加层
    overlayLayer_ = [CATextLayer layer];
    overlayLayer_.frame = CGRectMake(12, displayHeight_ - 40, displayWidth_ - 24, 30);
    NSFont* overlayFont = [NSFont fontWithName:@"PingFang SC" size:16];
    if (!overlayFont) {
        overlayFont = [NSFont systemFontOfSize:16 weight:NSFontWeightSemibold];
    }
    CTFontRef ctFont = CTFontCreateWithName((__bridge CFStringRef)overlayFont.fontName,
                                            overlayFont.pointSize,
                                            nullptr);
    overlayLayer_.font = ctFont;
    overlayLayer_.fontSize = overlayFont.pointSize;
    if (ctFont) {
        CFRelease(ctFont);
    }
    overlayLayer_.foregroundColor = [NSColor colorWithWhite:1.0 alpha:0.9].CGColor;
    overlayLayer_.backgroundColor = [NSColor colorWithWhite:0.0 alpha:0.3].CGColor;
    overlayLayer_.alignmentMode = kCAAlignmentLeft;
    overlayLayer_.wrapped = YES;
    overlayLayer_.truncationMode = kCATruncationEnd;
    overlayLayer_.contentsScale = NSScreen.mainScreen.backingScaleFactor;
    overlayLayer_.string = @"";
    [view.layer addSublayer:overlayLayer_];
    
    // 创建纹理缓存
    CVReturn cvret = CVMetalTextureCacheCreate(
        kCFAllocatorDefault,
        nullptr,
        device_,
        nullptr,
        &textureCache_);
    
    if (cvret != kCVReturnSuccess) {
        LOG_ERROR("创建Metal纹理缓存失败");
        return false;
    }
    
    if (!setupPipeline()) {
        return false;
    }
    
    LOG_INFO("Metal渲染器初始化成功");
    return true;
}

bool MetalRenderer::setupMetal() {
    // 创建Metal设备
    device_ = MTLCreateSystemDefaultDevice();
    if (!device_) {
        LOG_ERROR("无法创建Metal设备");
        return false;
    }
    
    LOG_INFO("Metal设备: ", [device_.name UTF8String]);
    
    // 创建命令队列
    commandQueue_ = [device_ newCommandQueue];
    if (!commandQueue_) {
        LOG_ERROR("无法创建命令队列");
        return false;
    }
    
    return true;
}

bool MetalRenderer::setupPipeline() {
    // 创建顶点缓冲区（全屏四边形）
    Vertex vertices[] = {
        {{-1.0f, -1.0f}, {0.0f, 1.0f}},  // 左下
        {{ 1.0f, -1.0f}, {1.0f, 1.0f}},  // 右下
        {{-1.0f,  1.0f}, {0.0f, 0.0f}},  // 左上
        {{ 1.0f,  1.0f}, {1.0f, 0.0f}}   // 右上
    };
    
    vertexBuffer_ = [device_ newBufferWithBytes:vertices
                                         length:sizeof(vertices)
                                        options:MTLResourceStorageModeShared];
    
    // 创建着色器（内联）
    NSString* shaderSource = @R"(
        #include <metal_stdlib>
        using namespace metal;
        
        struct Vertex {
            float2 position [[attribute(0)]];
            float2 texCoord [[attribute(1)]];
        };
        
        struct RasterizerData {
            float4 position [[position]];
            float2 texCoord;
        };
        
        vertex RasterizerData vertexShader(uint vertexID [[vertex_id]],
                                          constant Vertex* vertices [[buffer(0)]]) {
            RasterizerData out;
            out.position = float4(vertices[vertexID].position, 0.0, 1.0);
            out.texCoord = vertices[vertexID].texCoord;
            return out;
        }
        
        fragment float4 fragmentShader(RasterizerData in [[stage_in]],
                                      texture2d<float> texture [[texture(0)]]) {
            constexpr sampler textureSampler(mag_filter::linear, min_filter::linear);
            return texture.sample(textureSampler, in.texCoord);
        }
    )";
    
    NSError* error = nil;
    id<MTLLibrary> library = [device_ newLibraryWithSource:shaderSource options:nil error:&error];
    if (!library) {
        LOG_ERROR("创建着色器库失败: ", [[error localizedDescription] UTF8String]);
        return false;
    }
    
    id<MTLFunction> vertexFunction = [library newFunctionWithName:@"vertexShader"];
    id<MTLFunction> fragmentFunction = [library newFunctionWithName:@"fragmentShader"];
    
    // 创建渲染管线
    MTLRenderPipelineDescriptor* pipelineDescriptor = [[MTLRenderPipelineDescriptor alloc] init];
    pipelineDescriptor.vertexFunction = vertexFunction;
    pipelineDescriptor.fragmentFunction = fragmentFunction;
    pipelineDescriptor.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
    
    pipelineState_ = [device_ newRenderPipelineStateWithDescriptor:pipelineDescriptor error:&error];
    if (!pipelineState_) {
        LOG_ERROR("创建渲染管线失败: ", [[error localizedDescription] UTF8String]);
        return false;
    }
    
    return true;
}

bool MetalRenderer::renderFrame(const VideoFrame& frame,
                                const std::vector<Classification>& classifications) {
    @autoreleasepool {
        auto renderStart = std::chrono::steady_clock::now();
        // 获取drawable
        id<CAMetalDrawable> drawable = [metalLayer_ nextDrawable];
        if (!drawable) {
            return false;
        }
        
        // 创建命令缓冲区
        id<MTLCommandBuffer> commandBuffer = [commandQueue_ commandBuffer];
        
        // 创建渲染通道
        MTLRenderPassDescriptor* renderPassDescriptor = [MTLRenderPassDescriptor renderPassDescriptor];
        renderPassDescriptor.colorAttachments[0].texture = drawable.texture;
        renderPassDescriptor.colorAttachments[0].loadAction = MTLLoadActionClear;
        renderPassDescriptor.colorAttachments[0].clearColor = MTLClearColorMake(0.0, 0.0, 0.0, 1.0);
        renderPassDescriptor.colorAttachments[0].storeAction = MTLStoreActionStore;
        
        id<MTLRenderCommandEncoder> encoder = [commandBuffer renderCommandEncoderWithDescriptor:renderPassDescriptor];
        
        // 渲染视频帧
        if (frame.cvPixelBuffer) {
            id<MTLTexture> videoTexture = createTextureFromPixelBuffer(frame.cvPixelBuffer);
            if (videoTexture) {
                [encoder setRenderPipelineState:pipelineState_];
                [encoder setVertexBuffer:vertexBuffer_ offset:0 atIndex:0];
                [encoder setFragmentTexture:videoTexture atIndex:0];
                [encoder drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
            }
        }
        
        // AI分类结果叠加（使用CATextLayer）
         if (overlayLayer_) {
             NSString* text = @"";
             if (!classifications.empty()) {
                 const auto& top1 = classifications[0];
                 NSString* className = [NSString stringWithUTF8String:top1.className.c_str()];
                 if (!className) {
                     className = [NSString stringWithFormat:@"Class %d", top1.classId];
                 }
                 text = [NSString stringWithFormat:@"Top1: %@ (%.2f)", className, top1.confidence];
             }
             dispatch_async(dispatch_get_main_queue(), ^{
                 overlayLayer_.string = text;
             });
         }
        
        [encoder endEncoding];
        
        [commandBuffer presentDrawable:drawable];
        [commandBuffer commit];

        auto renderMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - renderStart).count();
        if (renderMs > 8) {
            LOG_WARN("性能: Metal渲染耗时 ", renderMs, "ms");
        }
        
        return true;
    }
}

id<MTLTexture> MetalRenderer::createTextureFromPixelBuffer(CVPixelBufferRef pixelBuffer) {
    if (!pixelBuffer || !textureCache_) {
        return nil;
    }
    
    size_t width = CVPixelBufferGetWidth(pixelBuffer);
    size_t height = CVPixelBufferGetHeight(pixelBuffer);
    
    CVMetalTextureRef textureRef = nullptr;
    CVReturn cvret = CVMetalTextureCacheCreateTextureFromImage(
        kCFAllocatorDefault,
        textureCache_,
        pixelBuffer,
        nullptr,
        MTLPixelFormatBGRA8Unorm,
        width,
        height,
        0,
        &textureRef);
    
    if (cvret != kCVReturnSuccess) {
        LOG_ERROR("从CVPixelBuffer创建纹理失败");
        return nil;
    }
    
    id<MTLTexture> texture = CVMetalTextureGetTexture(textureRef);
    CFRelease(textureRef);
    
    return texture;
}

void MetalRenderer::resize(int width, int height) {
    displayWidth_ = width;
    displayHeight_ = height;
    
    if (metalLayer_) {
        CGSize drawableSize = CGSizeMake(width, height);
        if (nativeView_) {
            NSView* view = (__bridge NSView*)nativeView_;
            drawableSize = [view convertSizeToBacking:CGSizeMake(width, height)];
            metalLayer_.frame = view.bounds;
        }
        metalLayer_.drawableSize = drawableSize;
    }

    if (overlayLayer_) {
        overlayLayer_.frame = CGRectMake(12, height - 40, width - 24, 30);
    }
}

void MetalRenderer::destroy() {
    if (textureCache_) {
        CFRelease(textureCache_);
        textureCache_ = nullptr;
    }
    
    device_ = nil;
    commandQueue_ = nil;
    pipelineState_ = nil;
    vertexBuffer_ = nil;
    metalLayer_ = nil;
    overlayLayer_ = nil;
    nativeView_ = nullptr;
}

} // namespace player
