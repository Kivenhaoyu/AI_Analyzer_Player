#include "FFmpegDemuxer.h"
#include "player/common/Logger.h"

namespace player {

FFmpegDemuxer::FFmpegDemuxer() {
}

FFmpegDemuxer::~FFmpegDemuxer() {
    close();
}

bool FFmpegDemuxer::open(const std::string& filePath) {
    int ret = avformat_open_input(&formatCtx_, filePath.c_str(), nullptr, nullptr);
    if (ret < 0) {
        char errbuf[AV_ERROR_MAX_STRING_SIZE];
        av_strerror(ret, errbuf, sizeof(errbuf));
        LOG_ERROR("无法打开文件: ", filePath, ", 错误: ", errbuf);
        return false;
    }
    
    ret = avformat_find_stream_info(formatCtx_, nullptr);
    if (ret < 0) {
        LOG_ERROR("无法获取流信息");
        close();
        return false;
    }
    
    // 查找视频流和音频流
    for (unsigned int i = 0; i < formatCtx_->nb_streams; i++) {
        AVCodecParameters* codecpar = formatCtx_->streams[i]->codecpar;
        
        if (codecpar->codec_type == AVMEDIA_TYPE_VIDEO && streamInfo_.videoStreamIndex == -1) {
            streamInfo_.videoStreamIndex = i;
            streamInfo_.videoCodecPar = codecpar;
            streamInfo_.videoTimeBase = formatCtx_->streams[i]->time_base;
            
            // 计算FPS
            AVRational framerate = formatCtx_->streams[i]->avg_frame_rate;
            if (framerate.den > 0) {
                streamInfo_.fps = framerate.num / framerate.den;
            }
            
            LOG_INFO("视频流: 索引=", i, ", 编码器=", avcodec_get_name(codecpar->codec_id),
                    ", 分辨率=", codecpar->width, "x", codecpar->height, ", FPS=", streamInfo_.fps);
        }
        else if (codecpar->codec_type == AVMEDIA_TYPE_AUDIO && streamInfo_.audioStreamIndex == -1) {
            streamInfo_.audioStreamIndex = i;
            streamInfo_.audioCodecPar = codecpar;
            streamInfo_.audioTimeBase = formatCtx_->streams[i]->time_base;
            
            LOG_INFO("音频流: 索引=", i, ", 编码器=", avcodec_get_name(codecpar->codec_id),
                    ", 采样率=", codecpar->sample_rate, ", 声道=", codecpar->ch_layout.nb_channels);
        }
    }
    
    if (streamInfo_.videoStreamIndex == -1 && streamInfo_.audioStreamIndex == -1) {
        LOG_ERROR("未找到音视频流");
        close();
        return false;
    }
    
    // 获取时长
    if (formatCtx_->duration != AV_NOPTS_VALUE) {
        streamInfo_.duration = formatCtx_->duration;  // 已经是微秒
    }
    
    LOG_INFO("文件打开成功: ", filePath, ", 时长=", streamInfo_.duration / 1000000.0, "秒");
    
    eof_ = false;
    return true;
}

void FFmpegDemuxer::close() {
    if (formatCtx_) {
        avformat_close_input(&formatCtx_);
        formatCtx_ = nullptr;
    }
    streamInfo_ = StreamInfo();
    eof_ = false;
}

bool FFmpegDemuxer::readPacket(AVPacket* packet) {
    if (!formatCtx_ || eof_) {
        return false;
    }
    
    int ret = av_read_frame(formatCtx_, packet);
    if (ret < 0) {
        if (ret == AVERROR_EOF) {
            LOG_INFO("文件读取完成");
            eof_ = true;
        } else {
            char errbuf[AV_ERROR_MAX_STRING_SIZE];
            av_strerror(ret, errbuf, sizeof(errbuf));
            LOG_ERROR("读取数据包失败: ", errbuf);
        }
        return false;
    }
    
    return true;
}

bool FFmpegDemuxer::seek(int64_t timestampUs) {
    if (!formatCtx_) {
        return false;
    }
    
    // 转换为AVStream的时间基准
    int streamIndex = streamInfo_.videoStreamIndex >= 0 ? 
                     streamInfo_.videoStreamIndex : streamInfo_.audioStreamIndex;
    
    AVStream* stream = formatCtx_->streams[streamIndex];
    int64_t timestamp = av_rescale_q(timestampUs, {1, AV_TIME_BASE}, stream->time_base);
    
    int ret = av_seek_frame(formatCtx_, streamIndex, timestamp, AVSEEK_FLAG_BACKWARD);
    if (ret < 0) {
        char errbuf[AV_ERROR_MAX_STRING_SIZE];
        av_strerror(ret, errbuf, sizeof(errbuf));
        LOG_ERROR("跳转失败: ", errbuf);
        return false;
    }
    
    eof_ = false;
    LOG_INFO("跳转到时间: ", timestampUs / 1000000.0, "秒");
    return true;
}

} // namespace player
