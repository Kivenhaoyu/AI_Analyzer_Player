#pragma once

#include <cstdint>
#include <vector>

namespace player {

enum class AudioFormat {
    Unknown,
    S16,      // Signed 16-bit
    S32,      // Signed 32-bit
    FLT,      // Float 32-bit
    FLTP      // Float 32-bit planar
};

struct AudioBuffer {
    std::vector<uint8_t> data;
    
    int sampleRate = 0;
    int channels = 0;
    AudioFormat format = AudioFormat::Unknown;
    
    // 时间戳（微秒）
    int64_t pts = 0;
    
    // 样本数量
    int numSamples = 0;
    
    AudioBuffer() = default;
};

} // namespace player
