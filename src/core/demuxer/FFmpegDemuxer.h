#pragma once

#include <string>
#include <memory>
#include <functional>

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/rational.h>
}

namespace player {

struct StreamInfo {
    int videoStreamIndex = -1;
    int audioStreamIndex = -1;
    AVCodecParameters* videoCodecPar = nullptr;
    AVCodecParameters* audioCodecPar = nullptr;
    AVRational videoTimeBase = {0, 1};
    AVRational audioTimeBase = {0, 1};
    int64_t duration = 0;  // 微秒
    int fps = 0;
};

class FFmpegDemuxer {
public:
    FFmpegDemuxer();
    ~FFmpegDemuxer();
    
    // 打开文件
    bool open(const std::string& filePath);
    
    // 关闭文件
    void close();
    
    // 读取下一个数据包
    bool readPacket(AVPacket* packet);
    
    // 跳转到指定时间（微秒）
    bool seek(int64_t timestampUs);
    
    // 获取流信息
    const StreamInfo& getStreamInfo() const { return streamInfo_; }
    
    // 检查是否到达文件末尾
    bool isEOF() const { return eof_; }
    
private:
    AVFormatContext* formatCtx_ = nullptr;
    StreamInfo streamInfo_;
    bool eof_ = false;
};

} // namespace player
