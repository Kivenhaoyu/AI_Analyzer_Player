#import "CoreAudioOutput.h"
#include "player/common/Logger.h"
#include <chrono>

namespace player {

CoreAudioOutput::CoreAudioOutput()
    : audioUnit_(nullptr)
    , audioQueue_(30)  // 最多缓冲30个音频块
    , volume_(1.0f)
    , isRunning_(false) {
}

CoreAudioOutput::~CoreAudioOutput() {
    stop();
    
    if (audioUnit_) {
        AudioUnitUninitialize(audioUnit_);
        AudioComponentInstanceDispose(audioUnit_);
        audioUnit_ = nullptr;
    }
}

bool CoreAudioOutput::initialize(const AudioConfig& config) {
    config_ = config;
    
    // 查找默认音频输出设备
    AudioComponentDescription desc;
    desc.componentType = kAudioUnitType_Output;
    desc.componentSubType = kAudioUnitSubType_DefaultOutput;
    desc.componentManufacturer = kAudioUnitManufacturer_Apple;
    desc.componentFlags = 0;
    desc.componentFlagsMask = 0;
    
    AudioComponent component = AudioComponentFindNext(nullptr, &desc);
    if (!component) {
        LOG_ERROR("未找到音频输出组件");
        return false;
    }
    
    // 创建Audio Unit
    OSStatus status = AudioComponentInstanceNew(component, &audioUnit_);
    if (status != noErr) {
        LOG_ERROR("创建Audio Unit失败: ", status);
        return false;
    }
    
    // 配置音频格式
    AudioStreamBasicDescription audioFormat;
    audioFormat.mSampleRate = config_.sampleRate;
    audioFormat.mFormatID = kAudioFormatLinearPCM;
    audioFormat.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
    audioFormat.mBytesPerPacket = sizeof(float) * config_.channels;
    audioFormat.mFramesPerPacket = 1;
    audioFormat.mBytesPerFrame = sizeof(float) * config_.channels;
    audioFormat.mChannelsPerFrame = config_.channels;
    audioFormat.mBitsPerChannel = 32;
    
    status = AudioUnitSetProperty(audioUnit_,
                                 kAudioUnitProperty_StreamFormat,
                                 kAudioUnitScope_Input,
                                 0,
                                 &audioFormat,
                                 sizeof(audioFormat));
    
    if (status != noErr) {
        LOG_ERROR("设置音频格式失败: ", status);
        return false;
    }
    
    // 设置回调
    AURenderCallbackStruct callbackStruct;
    callbackStruct.inputProc = audioCallback;
    callbackStruct.inputProcRefCon = this;
    
    status = AudioUnitSetProperty(audioUnit_,
                                 kAudioUnitProperty_SetRenderCallback,
                                 kAudioUnitScope_Input,
                                 0,
                                 &callbackStruct,
                                 sizeof(callbackStruct));
    
    if (status != noErr) {
        LOG_ERROR("设置音频回调失败: ", status);
        return false;
    }
    
    // 初始化Audio Unit
    status = AudioUnitInitialize(audioUnit_);
    if (status != noErr) {
        LOG_ERROR("初始化Audio Unit失败: ", status);
        return false;
    }
    
    LOG_INFO("CoreAudio输出初始化成功: ", config_.sampleRate, "Hz, ", config_.channels, "声道");
    return true;
}

bool CoreAudioOutput::write(const AudioBuffer& buffer) {
    if (buffer.format != AudioFormat::FLT) {
        LOG_WARN("音频格式非FLT，已丢弃");
        return false;
    }
    if (buffer.channels != config_.channels || buffer.sampleRate != config_.sampleRate) {
        LOG_WARN("音频配置不匹配，已丢弃: ", buffer.sampleRate, "Hz/", buffer.channels,
                 "ch (期望 ", config_.sampleRate, "Hz/", config_.channels, "ch)");
        return false;
    }
    return audioQueue_.push(AudioBuffer(buffer));
}

void CoreAudioOutput::setVolume(float volume) {
    volume_ = std::max(0.0f, std::min(1.0f, volume));
}

uint64_t CoreAudioOutput::getOutputLatency() const {
    // CoreAudio典型延迟：5-20ms
    return 10000;  // 10ms = 10000微秒
}

bool CoreAudioOutput::isOutputActive() const {
    if (!isRunning_) {
        return false;
    }
    uint64_t last = lastActiveTimeUs_.load();
    if (last == 0) {
        return false;
    }
    auto now = std::chrono::steady_clock::now();
    uint64_t nowUs = std::chrono::duration_cast<std::chrono::microseconds>(now.time_since_epoch()).count();
    return nowUs > last && (nowUs - last) <= 200000; // 200ms窗口
}

uint64_t CoreAudioOutput::getPlaybackPositionUs() const {
    if (config_.sampleRate <= 0) {
        return 0;
    }
    uint64_t frames = playedFrames_.load();
    return (frames * 1000000ull) / static_cast<uint64_t>(config_.sampleRate);
}

uint64_t CoreAudioOutput::getPlaybackTimestampUs() const {
    int64_t basePts = basePtsUs_.load();
    if (basePts < 0 || config_.sampleRate <= 0) {
        return 0;
    }
    uint64_t frames = playedFrames_.load();
    uint64_t baseFrames = basePlayedFrames_.load();
    uint64_t deltaFrames = frames > baseFrames ? (frames - baseFrames) : 0;
    uint64_t deltaUs = (deltaFrames * 1000000ull) / static_cast<uint64_t>(config_.sampleRate);
    return static_cast<uint64_t>(basePts) + deltaUs;
}

bool CoreAudioOutput::start() {
    if (isRunning_) {
        return true;
    }
    
    OSStatus status = AudioOutputUnitStart(audioUnit_);
    if (status != noErr) {
        LOG_ERROR("启动音频输出失败: ", status);
        return false;
    }
    
    isRunning_ = true;
    audioQueue_.restart();
    playedFrames_.store(0);
    lastActiveTimeUs_.store(0);
    basePtsUs_.store(-1);
    basePlayedFrames_.store(0);
    LOG_INFO("音频输出已启动");
    return true;
}

void CoreAudioOutput::stop() {
    if (!isRunning_) {
        return;
    }
    
    if (audioUnit_) {
        AudioOutputUnitStop(audioUnit_);
    }
    
    isRunning_ = false;
    audioQueue_.stop();
    LOG_INFO("音频输出已停止");
}

OSStatus CoreAudioOutput::audioCallback(void* inRefCon,
                                       AudioUnitRenderActionFlags* ioActionFlags,
                                       const AudioTimeStamp* inTimeStamp,
                                       UInt32 inBusNumber,
                                       UInt32 inNumberFrames,
                                       AudioBufferList* ioData) {
    CoreAudioOutput* output = static_cast<CoreAudioOutput*>(inRefCon);

    // 默认静音填充，避免未写满导致杂音
    for (UInt32 i = 0; i < ioData->mNumberBuffers; i++) {
        memset(ioData->mBuffers[i].mData, 0, ioData->mBuffers[i].mDataByteSize);
    }

    if (ioData->mNumberBuffers == 0) {
        return noErr;
    }

    // 仅处理交错输出（mNumberBuffers==1）
    ::AudioBuffer* outBuf = &ioData->mBuffers[0];
    size_t bytesNeeded = outBuf->mDataByteSize;
    size_t samplesNeeded = bytesNeeded / sizeof(float);
    float* outSamples = reinterpret_cast<float*>(outBuf->mData);

    size_t samplesFilled = 0;
    while (samplesFilled < samplesNeeded) {
        if (!output->hasPending_ || output->pendingOffset_ >= (output->pendingBuffer_.data.size() / sizeof(float))) {
            auto next = output->audioQueue_.popWithTimeout(0);
            if (!next.has_value() || next->data.empty()) {
                break;
            }
            output->pendingBuffer_ = std::move(*next);
            output->pendingOffset_ = 0;
            output->hasPending_ = true;
            if (output->basePtsUs_.load() < 0 && output->pendingBuffer_.pts > 0) {
                output->basePtsUs_.store(output->pendingBuffer_.pts);
                output->basePlayedFrames_.store(output->playedFrames_.load());
            }
        }

        const float* src = reinterpret_cast<const float*>(output->pendingBuffer_.data.data());
        size_t totalSamples = output->pendingBuffer_.data.size() / sizeof(float);
        size_t available = (totalSamples > output->pendingOffset_)
                               ? (totalSamples - output->pendingOffset_)
                               : 0;
        if (available == 0) {
            output->hasPending_ = false;
            continue;
        }

        size_t toCopy = std::min(available, samplesNeeded - samplesFilled);
        for (size_t i = 0; i < toCopy; ++i) {
            outSamples[samplesFilled + i] = src[output->pendingOffset_ + i] * output->volume_;
        }
        samplesFilled += toCopy;
        output->pendingOffset_ += toCopy;

        if (toCopy > 0 && output->config_.channels > 0) {
            uint64_t frames = static_cast<uint64_t>(toCopy / output->config_.channels);
            output->playedFrames_.fetch_add(frames);
            auto now = std::chrono::steady_clock::now();
            uint64_t nowUs = std::chrono::duration_cast<std::chrono::microseconds>(now.time_since_epoch()).count();
            output->lastActiveTimeUs_.store(nowUs);
        }

        if (output->pendingOffset_ >= totalSamples) {
            output->hasPending_ = false;
        }
    }
    
    return noErr;
}

} // namespace player
