#pragma once

#include "player/interfaces/IVideoDecoder.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
#include <libavutil/imgutils.h>
#include <libavutil/rational.h>
}

namespace player {

// FFmpeg软件解码器（跨平台fallback）
class FFmpegVideoDecoder : public IVideoDecoder {
public:
    FFmpegVideoDecoder();
    ~FFmpegVideoDecoder() override;
    
    bool initialize(const CodecParams& params) override;
    DecodeResult decode(const AVPacket* packet, VideoFrame& outFrame) override;
    bool flush() override;
    bool isHardwareAccelerated() const override { return false; }
    
private:
    bool convertFrame(AVFrame* srcFrame, VideoFrame& dstFrame);
    
    AVCodecContext* codecCtx_ = nullptr;
    AVFrame* avFrame_ = nullptr;
    SwsContext* swsCtx_ = nullptr;
    
    int width_ = 0;
    int height_ = 0;
    AVRational timeBase_{0, 1};
    int64_t lastPtsUs_ = -1;
    int64_t frameDurationUs_ = 33333;
};

} // namespace player
