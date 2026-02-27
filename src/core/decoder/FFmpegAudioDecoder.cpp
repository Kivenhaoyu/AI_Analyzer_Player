#include "FFmpegAudioDecoder.h"
#include "player/common/Logger.h"

namespace player {

FFmpegAudioDecoder::FFmpegAudioDecoder() {
    frame_ = av_frame_alloc();
}

FFmpegAudioDecoder::~FFmpegAudioDecoder() {
    if (frame_) {
        av_frame_free(&frame_);
    }
    if (codecCtx_) {
        avcodec_free_context(&codecCtx_);
    }
}

bool FFmpegAudioDecoder::initialize(AVCodecParameters* codecpar) {
    if (!codecpar) {
        LOG_ERROR("音频解码器参数为空");
        return false;
    }

    const AVCodec* codec = avcodec_find_decoder(codecpar->codec_id);
    if (!codec) {
        LOG_ERROR("未找到音频解码器: ", avcodec_get_name(codecpar->codec_id));
        return false;
    }

    codecCtx_ = avcodec_alloc_context3(codec);
    if (!codecCtx_) {
        LOG_ERROR("无法分配音频解码器上下文");
        return false;
    }

    if (avcodec_parameters_to_context(codecCtx_, codecpar) < 0) {
        LOG_ERROR("无法复制音频解码器参数");
        return false;
    }

    if (avcodec_open2(codecCtx_, codec, nullptr) < 0) {
        LOG_ERROR("无法打开音频解码器");
        return false;
    }

    sampleRate_ = codecCtx_->sample_rate;
    channels_ = codecCtx_->ch_layout.nb_channels;

    LOG_INFO("音频解码器初始化成功: ", avcodec_get_name(codecpar->codec_id), ", ", sampleRate_, "Hz, ", channels_, "声道");
    return true;
}

bool FFmpegAudioDecoder::decode(const AVPacket* packet, AudioBuffer& outBuffer) {
    if (!codecCtx_) {
        return false;
    }

    int ret = avcodec_send_packet(codecCtx_, packet);
    if (ret < 0) {
        return false;
    }

    ret = avcodec_receive_frame(codecCtx_, frame_);
    if (ret < 0) {
        return false;
    }

    int outChannels = frame_->ch_layout.nb_channels;
    int outSamples = frame_->nb_samples;
    outBuffer.sampleRate = frame_->sample_rate;
    outBuffer.channels = outChannels;
    outBuffer.format = AudioFormat::FLT;
    outBuffer.numSamples = outSamples;
    outBuffer.data.resize(outSamples * outChannels * sizeof(float));

    float* dst = reinterpret_cast<float*>(outBuffer.data.data());
    AVSampleFormat fmt = (AVSampleFormat)frame_->format;

    if (fmt == AV_SAMPLE_FMT_FLT) {
        // 交错浮点
        const float* src = reinterpret_cast<const float*>(frame_->data[0]);
        std::copy(src, src + outSamples * outChannels, dst);
    } else if (fmt == AV_SAMPLE_FMT_FLTP) {
        // 平面浮点 -> 交错
        for (int i = 0; i < outSamples; ++i) {
            for (int ch = 0; ch < outChannels; ++ch) {
                const float* src = reinterpret_cast<const float*>(frame_->data[ch]);
                dst[i * outChannels + ch] = src[i];
            }
        }
    } else if (fmt == AV_SAMPLE_FMT_S16 || fmt == AV_SAMPLE_FMT_S16P) {
        // 16位整型 -> 浮点
        if (fmt == AV_SAMPLE_FMT_S16) {
            const int16_t* src = reinterpret_cast<const int16_t*>(frame_->data[0]);
            for (int i = 0; i < outSamples * outChannels; ++i) {
                dst[i] = src[i] / 32768.0f;
            }
        } else {
            for (int i = 0; i < outSamples; ++i) {
                for (int ch = 0; ch < outChannels; ++ch) {
                    const int16_t* src = reinterpret_cast<const int16_t*>(frame_->data[ch]);
                    dst[i * outChannels + ch] = src[i] / 32768.0f;
                }
            }
        }
    } else {
        LOG_WARN("不支持的音频格式: ", av_get_sample_fmt_name(fmt));
        av_frame_unref(frame_);
        return false;
    }

    if (frame_->pts != AV_NOPTS_VALUE) {
        outBuffer.pts = av_rescale_q(frame_->pts, codecCtx_->time_base, {1, AV_TIME_BASE});
    }

    av_frame_unref(frame_);
    return true;
}

void FFmpegAudioDecoder::flush() {
    if (codecCtx_) {
        avcodec_flush_buffers(codecCtx_);
    }
}

} // namespace player
