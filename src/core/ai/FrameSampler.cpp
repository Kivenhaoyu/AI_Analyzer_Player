#include "FrameSampler.h"
#include "player/common/Logger.h"
#include <algorithm>

namespace player {

FrameSampler::FrameSampler(int initialSkipInterval)
    : skipInterval_(initialSkipInterval)
    , frameCounter_(0)
    , totalFrames_(0)
    , inferredFrames_(0) {
}

bool FrameSampler::shouldInfer(int64_t pts) {
    totalFrames_++;
    frameCounter_++;
    
    // 每skipInterval_帧推理一次
    if (frameCounter_ >= skipInterval_) {
        frameCounter_ = 0;
        inferredFrames_++;
        return true;
    }
    
    return false;
}

void FrameSampler::adjustInterval(float cpuUsage) {
    int oldInterval = skipInterval_;
    
    // CPU占用率过高，增加跳帧间隔
    if (cpuUsage > cpuHighThreshold_) {
        skipInterval_ = std::min(skipInterval_ + 1, 8);
    }
    // CPU占用率较低，减少跳帧间隔
    else if (cpuUsage < cpuLowThreshold_) {
        skipInterval_ = std::max(skipInterval_ - 1, 1);
    }
    
    if (oldInterval != skipInterval_) {
        LOG_INFO("跳帧间隔调整: ", oldInterval, " -> ", skipInterval_, 
                " (CPU: ", (int)(cpuUsage * 100), "%)");
    }
}

void FrameSampler::updateLoad(float loadScore) {
    int oldInterval = skipInterval_;
    if (loadScore >= 0.9f) {
        skipInterval_ = std::min(skipInterval_ + 2, 8);
    } else if (loadScore >= 0.7f) {
        skipInterval_ = std::min(skipInterval_ + 1, 8);
    } else if (loadScore <= 0.3f) {
        skipInterval_ = std::max(skipInterval_ - 1, 1);
    }

    if (oldInterval != skipInterval_) {
        LOG_INFO("跳帧间隔负载调整: ", oldInterval, " -> ", skipInterval_,
                " (Load: ", (int)(loadScore * 100), "%)");
    }
}

void FrameSampler::reset() {
    frameCounter_ = 0;
    totalFrames_ = 0;
    inferredFrames_ = 0;
}

} // namespace player
