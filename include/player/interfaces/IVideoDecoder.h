#pragma once

#include "player/types/VideoFrame.h"
#include <memory>
#include <string>

// Forward declaration for FFmpeg
struct AVPacket;
struct AVCodecParameters;

extern "C" {
#include <libavutil/rational.h>
}

namespace player {

enum class CodecType {
    Unknown,
    H264,
    H265,
    VP9,
    AV1
};

struct CodecParams {
    CodecType codec = CodecType::Unknown;
    int width = 0;
    int height = 0;
    AVCodecParameters* codecpar = nullptr;  // FFmpeg参数
    AVRational timeBase = {0, 1};
};

enum class DecodeStatus {
    Success,
    NeedMoreData,
    HardwareError,
    SoftwareError,
    NotSupported
};

struct DecodeResult {
    DecodeStatus status;
    std::string errorMsg;
    
    static DecodeResult success() {
        return {DecodeStatus::Success, ""};
    }
    
    static DecodeResult failure(DecodeStatus status, const std::string& msg) {
        return {status, msg};
    }
    
    bool isSuccess() const { return status == DecodeStatus::Success; }
    bool isFailure() const { return status != DecodeStatus::Success && status != DecodeStatus::NeedMoreData; }
};

class IVideoDecoder {
public:
    virtual ~IVideoDecoder() = default;
    
    // 初始化解码器
    virtual bool initialize(const CodecParams& params) = 0;
    
    // 解码一个数据包
    virtual DecodeResult decode(const AVPacket* packet, VideoFrame& outFrame) = 0;
    
    // 刷新解码器缓冲区
    virtual bool flush() = 0;
    
    // 检查是否支持硬件解码
    virtual bool isHardwareAccelerated() const = 0;
};

} // namespace player
