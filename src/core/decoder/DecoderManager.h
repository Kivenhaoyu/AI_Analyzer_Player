#pragma once

#include "player/interfaces/IVideoDecoder.h"
#include <memory>

extern "C" {
#include <libavcodec/avcodec.h>
}

namespace player {

// 解码器管理器：硬解优先，失败后切换到软解
class DecoderManager {
public:
    DecoderManager(std::unique_ptr<IVideoDecoder> hardwareDecoder,
                  std::unique_ptr<IVideoDecoder> softwareDecoder);
    ~DecoderManager() = default;
    
    bool initialize(const CodecParams& params);
    DecodeResult decode(const AVPacket* packet, VideoFrame& outFrame);
    bool flush();
    
    bool isUsingHardwareDecoder() const { return usingHardware_; }
    
private:
    std::unique_ptr<IVideoDecoder> hardwareDecoder_;
    std::unique_ptr<IVideoDecoder> softwareDecoder_;
    bool usingHardware_ = false;
    bool hardwareInitialized_ = false;
    CodecParams cachedParams_;
};

} // namespace player
