#pragma once

#include <string>
#include <vector>
#include <cstdint>

namespace player {

struct Classification {
    int classId = -1;
    std::string className;
    float confidence = 0.0f;
};

struct ClassificationResult {
    std::vector<Classification> topK;  // Top-K分类结果
    int64_t frameTimestamp = 0;        // 对应帧的时间戳（微秒）
    int64_t inferenceTime = 0;         // 推理耗时（微秒）
    
    ClassificationResult() = default;
};

} // namespace player
