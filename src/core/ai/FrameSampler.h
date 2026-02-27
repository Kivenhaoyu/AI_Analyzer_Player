#pragma once

#include <cstdint>
#include <chrono>

namespace player {

// AI推理跳帧采样器
class FrameSampler {
public:
    FrameSampler(int initialSkipInterval = 3);
    
    // 判断当前帧是否应该推理
    bool shouldInfer(int64_t pts);
    
    // 设置跳帧间隔
    void setSkipInterval(int interval) { skipInterval_ = interval; }
    
    // 根据CPU占用率动态调整跳帧间隔
    void adjustInterval(float cpuUsage);

    // 根据综合负载自适应调整（0.0-1.0）
    void updateLoad(float loadScore);
    
    // 重置计数器
    void reset();
    
    // 获取统计信息
    int getTotalFrames() const { return totalFrames_; }
    int getInferredFrames() const { return inferredFrames_; }
    int getSkipInterval() const { return skipInterval_; }
    float getInferenceRate() const {
        return totalFrames_ > 0 ? (float)inferredFrames_ / totalFrames_ : 0.0f;
    }
    
private:
    int skipInterval_;
    int frameCounter_;
    int totalFrames_;
    int inferredFrames_;
    
    const float cpuHighThreshold_ = 0.75f;
    const float cpuLowThreshold_ = 0.50f;
};

} // namespace player
