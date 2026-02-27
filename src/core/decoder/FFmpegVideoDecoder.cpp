#include "FFmpegVideoDecoder.h"
#include "player/common/Logger.h"
#include <libavutil/frame.h>

namespace player {

FFmpegVideoDecoder::FFmpegVideoDecoder() {
    avFrame_ = av_frame_alloc();
}

FFmpegVideoDecoder::~FFmpegVideoDecoder() {
    if (avFrame_) {
        av_frame_free(&avFrame_);
    }
    if (swsCtx_) {
        sws_freeContext(swsCtx_);
    }
    if (codecCtx_) {
        avcodec_free_context(&codecCtx_);
    }
}

bool FFmpegVideoDecoder::initialize(const CodecParams& params) {
    if (!params.codecpar) {
        LOG_ERROR("无效的编码器参数");
        return false;
    }
    
    const AVCodec* codec = avcodec_find_decoder(params.codecpar->codec_id);
    if (!codec) {
        LOG_ERROR("未找到解码器: ", avcodec_get_name(params.codecpar->codec_id));
        return false;
    }
    
    codecCtx_ = avcodec_alloc_context3(codec);
    if (!codecCtx_) {
        LOG_ERROR("无法分配解码器上下文");
        return false;
    }
    
    if (avcodec_parameters_to_context(codecCtx_, params.codecpar) < 0) {
        LOG_ERROR("无法复制解码器参数");
        return false;
    }
    
    // 设置多线程解码
    codecCtx_->thread_count = 4;
    codecCtx_->thread_type = FF_THREAD_FRAME | FF_THREAD_SLICE;
    
    if (avcodec_open2(codecCtx_, codec, nullptr) < 0) {
        LOG_ERROR("无法打开解码器");
        return false;
    }
    
    width_ = params.width;
    height_ = params.height;
    if (params.timeBase.num > 0 && params.timeBase.den > 0) {
        timeBase_ = params.timeBase;
    } else {
        timeBase_ = codecCtx_->time_base;
    }
    lastPtsUs_ = -1;
    double fps = 0.0;
    if (codecCtx_->framerate.num > 0 && codecCtx_->framerate.den > 0) {
        fps = av_q2d(codecCtx_->framerate);
    }
    if (fps <= 1e-3) {
        fps = 30.0;
    }
    frameDurationUs_ = static_cast<int64_t>(1000000.0 / fps);
    
    LOG_INFO("FFmpeg软解初始化成功: ", avcodec_get_name(params.codecpar->codec_id),
            ", ", width_, "x", height_);
    
    return true;
}

DecodeResult FFmpegVideoDecoder::decode(const AVPacket* packet, VideoFrame& outFrame) {
    if (!codecCtx_) {
        return DecodeResult::failure(DecodeStatus::SoftwareError, "解码器未初始化");
    }
    
    // 发送数据包到解码器
    int ret = avcodec_send_packet(codecCtx_, packet);
    if (ret < 0) {
        if (ret == AVERROR(EAGAIN)) {
            return {DecodeStatus::NeedMoreData, ""};
        }
        char errbuf[AV_ERROR_MAX_STRING_SIZE];
        av_strerror(ret, errbuf, sizeof(errbuf));
        return DecodeResult::failure(DecodeStatus::SoftwareError, 
                                    std::string("发送数据包失败: ") + errbuf);
    }
    
    // 接收解码后的帧
    ret = avcodec_receive_frame(codecCtx_, avFrame_);
    if (ret < 0) {
        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
            return {DecodeStatus::NeedMoreData, ""};
        }
        char errbuf[AV_ERROR_MAX_STRING_SIZE];
        av_strerror(ret, errbuf, sizeof(errbuf));
        return DecodeResult::failure(DecodeStatus::SoftwareError,
                                    std::string("接收帧失败: ") + errbuf);
    }
    
    // 转换为RGB格式
    if (!convertFrame(avFrame_, outFrame)) {
        return DecodeResult::failure(DecodeStatus::SoftwareError, "格式转换失败");
    }
    
    int64_t bestPts = avFrame_->best_effort_timestamp;
    if (bestPts == AV_NOPTS_VALUE) {
        bestPts = avFrame_->pts;
    }

    int64_t ptsUs = 0;
    if (bestPts != AV_NOPTS_VALUE) {
        ptsUs = av_rescale_q(bestPts, timeBase_, {1, AV_TIME_BASE});
    } else if (lastPtsUs_ >= 0) {
        ptsUs = lastPtsUs_ + frameDurationUs_;
    }

    if (lastPtsUs_ >= 0 && ptsUs <= lastPtsUs_) {
        ptsUs = lastPtsUs_ + frameDurationUs_;
    }
    lastPtsUs_ = ptsUs;
    outFrame.pts = ptsUs;
    
    av_frame_unref(avFrame_);
    return DecodeResult::success();
}

bool FFmpegVideoDecoder::convertFrame(AVFrame* srcFrame, VideoFrame& dstFrame) {
    // 初始化swscale上下文（YUV -> RGB24）
    if (!swsCtx_) {
        swsCtx_ = sws_getContext(
            srcFrame->width, srcFrame->height, (AVPixelFormat)srcFrame->format,
            srcFrame->width, srcFrame->height, AV_PIX_FMT_RGB24,
            SWS_BILINEAR, nullptr, nullptr, nullptr);
        
        if (!swsCtx_) {
            LOG_ERROR("无法创建swscale上下文");
            return false;
        }
    }
    
    // 分配RGB缓冲区
    int rgbSize = av_image_get_buffer_size(AV_PIX_FMT_RGB24, srcFrame->width, srcFrame->height, 1);
    dstFrame.data[0] = new uint8_t[rgbSize];
    
    uint8_t* dstData[4] = {dstFrame.data[0], nullptr, nullptr, nullptr};
    int dstLinesize[4];
    av_image_fill_linesizes(dstLinesize, AV_PIX_FMT_RGB24, srcFrame->width);
    
    // 执行转换
    sws_scale(swsCtx_, srcFrame->data, srcFrame->linesize, 0, srcFrame->height,
             dstData, dstLinesize);
    
    dstFrame.width = srcFrame->width;
    dstFrame.height = srcFrame->height;
    dstFrame.format = PixelFormat::RGB24;
    dstFrame.linesize[0] = dstLinesize[0];
    
    return true;
}

bool FFmpegVideoDecoder::flush() {
    if (codecCtx_) {
        avcodec_flush_buffers(codecCtx_);
    }
    lastPtsUs_ = -1;
    return true;
}

} // namespace player
