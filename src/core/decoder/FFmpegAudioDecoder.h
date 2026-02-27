#pragma once

#include "player/types/AudioBuffer.h"
#include <memory>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/samplefmt.h>
#include <libavutil/channel_layout.h>
}

namespace player {

class FFmpegAudioDecoder {
public:
    FFmpegAudioDecoder();
    ~FFmpegAudioDecoder();

    bool initialize(AVCodecParameters* codecpar);
    bool decode(const AVPacket* packet, AudioBuffer& outBuffer);
    void flush();

    int getSampleRate() const { return sampleRate_; }
    int getChannels() const { return channels_; }

private:
    AVCodecContext* codecCtx_ = nullptr;
    AVFrame* frame_ = nullptr;

    int sampleRate_ = 0;
    int channels_ = 0;
};

} // namespace player
