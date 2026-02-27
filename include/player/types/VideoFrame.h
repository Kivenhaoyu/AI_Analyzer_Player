#pragma once

#include <cstdint>
#include <memory>

#ifdef __APPLE__
#include <CoreVideo/CoreVideo.h>
#endif

namespace player {

enum class PixelFormat {
    Unknown,
    YUV420P,
    NV12,
    RGB24,
    RGBA,
    BGRA
};

struct VideoFrame {
    // 原始数据指针（平面格式）
    uint8_t* data[4] = {nullptr};
    int linesize[4] = {0};
    
    // 视频参数
    int width = 0;
    int height = 0;
    PixelFormat format = PixelFormat::Unknown;
    
    // 时间戳（微秒）
    int64_t pts = 0;
    int64_t dts = 0;
    
    // macOS特定：CVPixelBuffer（零拷贝）
#ifdef __APPLE__
    CVPixelBufferRef cvPixelBuffer = nullptr;
#endif
    
    // 析构时释放资源
    ~VideoFrame() {
#ifdef __APPLE__
        if (cvPixelBuffer) {
            CVPixelBufferRelease(cvPixelBuffer);
            cvPixelBuffer = nullptr;
        }
#endif
    }
    
    // 禁止拷贝，只允许移动
    VideoFrame() = default;
    VideoFrame(const VideoFrame&) = delete;
    VideoFrame& operator=(const VideoFrame&) = delete;
    VideoFrame(VideoFrame&& other) noexcept {
        *this = std::move(other);
    }
    VideoFrame& operator=(VideoFrame&& other) noexcept {
        if (this != &other) {
            for (int i = 0; i < 4; i++) {
                data[i] = other.data[i];
                linesize[i] = other.linesize[i];
                other.data[i] = nullptr;
                other.linesize[i] = 0;
            }
            width = other.width;
            height = other.height;
            format = other.format;
            pts = other.pts;
            dts = other.dts;
#ifdef __APPLE__
            cvPixelBuffer = other.cvPixelBuffer;
            other.cvPixelBuffer = nullptr;
#endif
        }
        return *this;
    }
};

} // namespace player
