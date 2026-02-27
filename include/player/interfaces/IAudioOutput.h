#pragma once

#include "player/types/AudioBuffer.h"
#include <cstdint>

namespace player {

struct AudioConfig {
    int sampleRate = 48000;
    int channels = 2;
    AudioFormat format = AudioFormat::FLT;
};

class IAudioOutput {
public:
    virtual ~IAudioOutput() = default;
    
    // 初始化音频输出设备
    virtual bool initialize(const AudioConfig& config) = 0;
    
    // 写入音频数据
    virtual bool write(const AudioBuffer& buffer) = 0;
    
    // 设置音量 [0.0, 1.0]
    virtual void setVolume(float volume) = 0;
    
    // 获取输出延迟（微秒）
    virtual uint64_t getOutputLatency() const = 0;

    // 输出是否处于活跃消费状态
    virtual bool isOutputActive() const = 0;

    // 获取已播放位置（微秒）
    virtual uint64_t getPlaybackPositionUs() const = 0;

    // 获取已播放时间戳（微秒，绝对PTS）
    virtual uint64_t getPlaybackTimestampUs() const = 0;
    
    // 开始/停止音频输出
    virtual bool start() = 0;
    virtual void stop() = 0;
};

} // namespace player
