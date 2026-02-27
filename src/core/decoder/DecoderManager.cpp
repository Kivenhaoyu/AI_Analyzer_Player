#include "DecoderManager.h"
#include "player/common/Logger.h"

namespace player {

DecoderManager::DecoderManager(std::unique_ptr<IVideoDecoder> hardwareDecoder,
                               std::unique_ptr<IVideoDecoder> softwareDecoder)
    : hardwareDecoder_(std::move(hardwareDecoder))
    , softwareDecoder_(std::move(softwareDecoder)) {
}

bool DecoderManager::initialize(const CodecParams& params) {
    cachedParams_ = params;
    
    // 优先尝试硬件解码器
    if (hardwareDecoder_) {
        LOG_INFO("尝试初始化硬件解码器...");
        if (hardwareDecoder_->initialize(params)) {
            usingHardware_ = true;
            hardwareInitialized_ = true;
            LOG_INFO("硬件解码器初始化成功");
            return true;
        } else {
            LOG_WARN("硬件解码器初始化失败，将使用软件解码");
            hardwareDecoder_.reset();
        }
    }
    
    // Fallback到软件解码
    if (softwareDecoder_) {
        LOG_INFO("初始化软件解码器...");
        if (softwareDecoder_->initialize(params)) {
            usingHardware_ = false;
            LOG_INFO("软件解码器初始化成功");
            return true;
        } else {
            LOG_ERROR("软件解码器初始化失败");
            return false;
        }
    }
    
    LOG_ERROR("没有可用的解码器");
    return false;
}

DecodeResult DecoderManager::decode(const AVPacket* packet, VideoFrame& outFrame) {
    // 如果正在使用硬件解码器
    if (usingHardware_ && hardwareDecoder_) {
        auto result = hardwareDecoder_->decode(packet, outFrame);
        
        // 硬件解码失败，切换到软件解码
        if (result.isFailure()) {
            LOG_ERROR("硬件解码失败: ", result.errorMsg);
            LOG_WARN("切换到软件解码器");
            
            // 禁用硬件解码器
            hardwareDecoder_.reset();
            usingHardware_ = false;
            
            // 初始化软件解码器
            if (softwareDecoder_ && softwareDecoder_->initialize(cachedParams_)) {
                LOG_INFO("软件解码器已就绪");
                // 重新尝试解码当前数据包
                return softwareDecoder_->decode(packet, outFrame);
            } else {
                LOG_ERROR("无法初始化软件解码器");
                return DecodeResult::failure(DecodeStatus::SoftwareError, "软件解码器初始化失败");
            }
        }
        
        return result;
    }
    
    // 使用软件解码器
    if (softwareDecoder_) {
        return softwareDecoder_->decode(packet, outFrame);
    }
    
    return DecodeResult::failure(DecodeStatus::NotSupported, "没有可用的解码器");
}

bool DecoderManager::flush() {
    if (usingHardware_ && hardwareDecoder_) {
        return hardwareDecoder_->flush();
    }
    if (softwareDecoder_) {
        return softwareDecoder_->flush();
    }
    return false;
}

} // namespace player
