#include "MediaPlayer.h"
#include "player/common/Logger.h"
#include <opencv2/opencv.hpp>
#include <algorithm>
#include <chrono>
#ifdef __APPLE__
#include <CoreVideo/CoreVideo.h>
#endif

extern "C" {
#include <libavformat/avformat.h>
}

namespace player {

namespace {
using PerfClock = std::chrono::steady_clock;
inline int64_t elapsedMs(PerfClock::time_point start) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(PerfClock::now() - start).count();
}
inline int64_t nowUs() {
    return std::chrono::duration_cast<std::chrono::microseconds>(PerfClock::now().time_since_epoch()).count();
}

constexpr int64_t kAlignWindowUs = 150000;     // 150ms
constexpr int64_t kMaxWaitUs = 200000;         // 200ms
constexpr int64_t kDropThresholdUs = 100000;   // 100ms
constexpr size_t kPacketQueueHighWater = 100;
constexpr size_t kAudioPacketQueueHighWater = 80;
constexpr size_t kVideoQueueHighWater = 45;
constexpr size_t kVideoQueueLowWater = 20;
constexpr size_t kMinBufferedFrames = 15;  // Priority Queue预填充帧数(确保B帧排序)
constexpr int kBackpressureSleepMs = 5;
constexpr uint64_t kLoadAdjustEveryNFrames = 15;
constexpr int64_t kAudioClockHoldUs = 500000; // 500ms
constexpr int64_t kLateAiSkipUs = 20000; // 20ms
}

MediaPlayer::MediaPlayer() 
    : state_(PlayState::Stopped)
    , duration_(0.0)
    , currentTime_(0.0)
    , audioPts_(0)
    , videoPts_(0)
    , shouldStop_(false) {
    
    LOG_INFO("MediaPlayer 初始化");
    
    // 初始化组件
    demuxer_ = std::make_unique<FFmpegDemuxer>();
    
    // 创建平台相关组件
    auto factory = createPlatformFactory();
    videoDecoder_ = std::make_unique<DecoderManager>(
        factory->createHardwareDecoder(),
        std::make_unique<FFmpegVideoDecoder>()
    );
    
    audioOutput_ = factory->createAudioOutput();
    aiEngine_ = std::make_unique<ONNXInferenceEngine>();
    frameSampler_ = std::make_unique<FrameSampler>();
    audioDecoder_ = std::make_unique<FFmpegAudioDecoder>();
}

MediaPlayer::~MediaPlayer() {
    stop();
    LOG_INFO("MediaPlayer 销毁");
}

bool MediaPlayer::loadFile(const std::string& filePath) {
    LOG_INFO("加载文件: ", filePath);
    
    stop();  // 停止当前播放
    currentFilePath_ = filePath;
    eofReached_ = false;
    completionFired_ = false;
    lastClassifications_.clear();
    audioDecodedOk_ = false;
    videoClockStartPts_ = -1;
    videoClockStartWallUs_ = -1;
    lastAudioClockUs_ = -1;
    lastAudioClockWallUs_ = -1;
    lastVideoDecodeMs_ = 0;
    lastAiMs_ = 0;
    dropCount_ = 0;
    backpressureCount_ = 0;
    videoFirstPtsUs_ = -1;
    videoFirstWallUs_ = -1;
    
    if (!demuxer_->open(filePath)) {
        handleError("无法打开文件: " + filePath);
        fileLoaded_ = false;
        return false;
    }
    fileLoaded_ = true;
    
    const auto& streamInfo = demuxer_->getStreamInfo();
    hasVideo_ = streamInfo.videoStreamIndex >= 0 && streamInfo.videoCodecPar != nullptr;
    hasAudio_ = streamInfo.audioStreamIndex >= 0 && streamInfo.audioCodecPar != nullptr;

    if (!hasVideo_ && !hasAudio_) {
        handleError("文件不包含音频或视频流");
        return false;
    }
    duration_ = static_cast<double>(streamInfo.duration) / AV_TIME_BASE;
    
    // 初始化视频解码器
    if (hasVideo_) {
        CodecParams videoParams;
        videoParams.codecpar = streamInfo.videoCodecPar;
        videoParams.width = streamInfo.videoCodecPar->width;
        videoParams.height = streamInfo.videoCodecPar->height;
        videoParams.timeBase = streamInfo.videoTimeBase;
        
        if (!videoDecoder_->initialize(videoParams)) {
            handleError("视频解码器初始化失败");
            return false;
        }
        
        LOG_INFO("视频解码器初始化完成: ", videoParams.width, "x", videoParams.height);
    } else {
        LOG_WARN("当前文件无视频流，仅播放音频");
    }
    
    // 初始化音频解码器与输出
    if (hasAudio_) {
        if (audioDecoder_->initialize(streamInfo.audioCodecPar)) {
            AudioConfig audioConfig;
            audioConfig.sampleRate = audioDecoder_->getSampleRate();
            audioConfig.channels = audioDecoder_->getChannels();
            audioConfig.format = AudioFormat::FLT;
            if (audioOutput_) {
                audioOutput_->initialize(audioConfig);
            }
        } else {
            LOG_WARN("音频解码器初始化失败，将继续播放但无音频");
        }
    } else {
        LOG_WARN("当前文件无音频流，仅渲染视频");
    }

    // 初始化AI引擎
    std::string modelPath = aiModelPath_.empty() ? "../lib/models/mobilenetv2-12.onnx" : aiModelPath_;
    std::string labelPath = aiLabelPath_.empty() ? "../lib/imagenet_labels_chinese.txt" : aiLabelPath_;
    LOG_INFO("AI模型路径: ", modelPath);
    LOG_INFO("AI标签路径: ", labelPath);
    bool aiReady = aiEngine_->loadModel(modelPath);
    aiReady = aiReady && aiEngine_->loadLabels(labelPath);
    if (!aiReady) {
        LOG_WARN("AI引擎初始化失败，将继续播放但无AI分析");
    }
    
    setState(PlayState::Stopped);
    LOG_INFO("文件加载成功，时长: ", duration_, "秒");
    return true;
}

bool MediaPlayer::play() {
    if (state_ == PlayState::Playing) {
        return true;
    }

    if (state_ == PlayState::Stopped && !fileLoaded_) {
        if (!currentFilePath_.empty()) {
            if (!loadFile(currentFilePath_)) {
                return false;
            }
        } else {
            handleError("未加载文件，无法播放");
            return false;
        }
    }

    eofReached_ = false;
    completionFired_ = false;

    if (state_ == PlayState::Paused) {
        // 使用pause()方法来切换状态，这样会正确调整时钟
        return pause();
    }
    
    // 如果已经停止（包括播放完毕），需要重新加载和seek到开头
    if (state_ == PlayState::Stopped && demuxer_) {
        LOG_INFO("从头开始播放");
        // Seek到开头
        demuxer_->seek(0);
        if (videoDecoder_) videoDecoder_->flush();
        if (audioDecoder_) audioDecoder_->flush();
        currentTime_ = 0.0;
    } else {
        LOG_INFO("开始播放");
    }
    
    shouldStop_ = false;
    setState(PlayState::Playing);

    packetQueue_.restart();
    audioPacketQueue_.restart();
    videoFrameQueue_.restart();
    audioBufferQueue_.restart();
    audioDecodedOk_ = false;
    videoClockStartPts_ = -1;
    videoClockStartWallUs_ = -1;
    lastAudioClockUs_ = -1;
    lastAudioClockWallUs_ = -1;
    
    // 启动各个线程
    demuxThread_ = std::thread(&MediaPlayer::demuxThread, this);
    if (hasVideo_) {
        videoDecodeThread_ = std::thread(&MediaPlayer::videoDecodeThread, this);
        renderThread_ = std::thread(&MediaPlayer::renderThread, this);
    }
    if (hasAudio_) {
        audioDecodeThread_ = std::thread(&MediaPlayer::audioDecodeThread, this);
        if (audioOutput_) {
            audioOutput_->start();
        }
    }
    
    return true;
}

bool MediaPlayer::pause() {
    if (state_ == PlayState::Playing) {
        setState(PlayState::Paused);
        int64_t now = nowUs();
        
        // 计算暂停时刻的视频时钟值（作为新的基准PTS）
        if (videoClockStartPts_ >= 0 && videoClockStartWallUs_ >= 0) {
            int64_t elapsed = now - videoClockStartWallUs_;
            videoClockStartPts_ = videoClockStartPts_ + elapsed;
            LOG_INFO("暂停播放: 当前时钟=", videoClockStartPts_ / 1000000.0, "秒");
        }
        
        // 暂停音频输出
        if (audioOutput_ && audioOutput_->isOutputActive()) {
            audioOutput_->stop();
        }
    } else if (state_ == PlayState::Paused) {
        setState(PlayState::Playing);
        
        // 恢复播放：重置墙上时钟基准为当前时刻
        // videoClockStartPts_保持暂停时的值，videoClockStartWallUs_重置为now
        videoClockStartWallUs_ = nowUs();
        LOG_INFO("恢复播放: 从时钟=", videoClockStartPts_ / 1000000.0, "秒继续");
        
        // 恢复音频输出
        if (hasAudio_ && audioOutput_) {
            audioOutput_->start();
        }
        condition_.notify_all();
    }
    return true;
}

bool MediaPlayer::stop() {
    LOG_INFO("停止播放");
    
    shouldStop_ = true;
    condition_.notify_all();

    packetQueue_.stop();
    audioPacketQueue_.stop();
    videoFrameQueue_.stop();
    audioBufferQueue_.stop();
    
    // 等待线程结束
    if (demuxThread_.joinable()) demuxThread_.join();
    if (videoDecodeThread_.joinable()) videoDecodeThread_.join();
    if (audioDecodeThread_.joinable()) audioDecodeThread_.join();
    if (renderThread_.joinable()) renderThread_.join();
    
    // 清理资源
    if (demuxer_) demuxer_->close();
    if (videoDecoder_) videoDecoder_->flush();
    if (audioDecoder_) audioDecoder_->flush();
    if (audioOutput_) audioOutput_->stop();
    lastClassifications_.clear();
    fileLoaded_ = false;
    
    setState(PlayState::Stopped);
    currentTime_ = 0.0;
    
    return true;
}

bool MediaPlayer::seek(double position) {
    if (position < 0.0 || position > 1.0) {
        return false;
    }
    
    int64_t targetTime = static_cast<int64_t>(position * duration_ * AV_TIME_BASE);
    
    LOG_INFO("跳转到位置: ", position * 100, "% (", targetTime / AV_TIME_BASE, "秒)");
    
    setState(PlayState::Seeking);
    
    // 清空队列
    while (!packetQueue_.empty()) {
        auto pktOpt = packetQueue_.popWithTimeout(1);
        if (!pktOpt.has_value()) {
            break;
        }
        AVPacket* pkt = *pktOpt;
        av_packet_free(&pkt);
    }
    while (!audioPacketQueue_.empty()) {
        auto pktOpt = audioPacketQueue_.popWithTimeout(1);
        if (!pktOpt.has_value()) {
            break;
        }
        AVPacket* pkt = *pktOpt;
        av_packet_free(&pkt);
    }
    videoFrameQueue_.clear();
    audioBufferQueue_.clear();
    videoClockStartPts_ = -1;
    videoClockStartWallUs_ = -1;
    audioDecodedOk_ = false;
    lastAudioClockUs_ = -1;
    lastAudioClockWallUs_ = -1;
    videoFirstPtsUs_ = -1;
    videoFirstWallUs_ = -1;
    
    // 执行跳转
    if (!demuxer_->seek(targetTime)) {
        LOG_WARN("跳转失败");
        setState(PlayState::Playing);
        return false;
    }
    
    // 刷新解码器
    videoDecoder_->flush();
    
    currentTime_ = static_cast<double>(targetTime) / AV_TIME_BASE;
    setState(PlayState::Playing);
    
    return true;
}

void MediaPlayer::setState(PlayState newState) {
    PlayState oldState = state_;
    state_ = newState;
    
    if (stateCallback_ && oldState != newState) {
        stateCallback_(newState);
    }
}

void MediaPlayer::handleError(const std::string& error) {
    LOG_ERROR("播放错误: ", error);
    if (errorCallback_) {
        errorCallback_(error);
    }
    stop();
}

int64_t MediaPlayer::getMainClockUs(int64_t framePtsUs, int64_t nowUs) {
    // 优先级1: 音频时钟（音频正在播放且有有效时间戳）
    if (hasAudio_ && audioOutput_ && audioOutput_->isOutputActive()) {
        uint64_t playbackTs = audioOutput_->getPlaybackTimestampUs();
        if (playbackTs > 0 && audioDecodedOk_.load()) {
            uint64_t latencyUs = audioOutput_->getOutputLatency();
            int64_t clockUs = static_cast<int64_t>(playbackTs) - static_cast<int64_t>(latencyUs);
            lastAudioClockUs_.store(clockUs);
            lastAudioClockWallUs_.store(nowUs);
            return clockUs;
        }
    }

    // 优先级2: 音频时钟保持窗口（500ms内使用上次音频时钟 + 经过时间）
    int64_t lastClock = lastAudioClockUs_.load();
    int64_t lastWall = lastAudioClockWallUs_.load();
    if (lastClock > 0 && lastWall > 0 && (nowUs - lastWall) <= kAudioClockHoldUs) {
        return lastClock + (nowUs - lastWall);
    }

    // 优先级3: 视频时钟（基于实时时间）
    // 初始化视频时钟：记录第一帧的PTS和对应的墙上时钟
    if (videoClockStartPts_ < 0 || videoClockStartWallUs_ < 0) {
        videoClockStartPts_ = framePtsUs;
        videoClockStartWallUs_ = nowUs;
        LOG_INFO("初始化视频时钟: firstFramePts=", framePtsUs, "us, wallClock=", nowUs);
        return framePtsUs;
    }
    
    // 返回：第一帧PTS + 实时经过的时间
    // 这样可以确保播放速度与真实时间1:1
    int64_t elapsed = nowUs - videoClockStartWallUs_;
    int64_t clockUs = videoClockStartPts_ + elapsed;
    return clockUs;
}

void MediaPlayer::demuxThread() {
    LOG_INFO("解封装线程启动");
    
    AVPacket* packet = av_packet_alloc();
    
    while (!shouldStop_ && state_ != PlayState::Stopped) {
        if (state_ == PlayState::Paused || state_ == PlayState::Seeking) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }

        if (packetQueue_.size() >= kPacketQueueHighWater) {
            ++backpressureCount_;
            std::this_thread::sleep_for(std::chrono::milliseconds(kBackpressureSleepMs));
            continue;
        }
        if (hasAudio_ && audioPacketQueue_.size() >= kAudioPacketQueueHighWater) {
            ++backpressureCount_;
            std::this_thread::sleep_for(std::chrono::milliseconds(kBackpressureSleepMs));
            continue;
        }
        
        auto readStart = PerfClock::now();
        if (!demuxer_->readPacket(packet)) {
            const int64_t readMs = elapsedMs(readStart);
            if (readMs > 5) {
                LOG_WARN("性能: 解封装读取耗时 ", readMs, "ms");
            }
            if (demuxer_->isEOF()) {
                LOG_INFO("文件播放完毕");
                eofReached_ = true;
                break;
            }
            continue;
        }
        const int64_t readMs = elapsedMs(readStart);
        if (readMs > 5) {
            LOG_WARN("性能: 解封装读取耗时 ", readMs, "ms");
        }
        
        // 根据流类型放入对应队列
        const auto& streamInfo = demuxer_->getStreamInfo();
        if (hasVideo_ && packet->stream_index == streamInfo.videoStreamIndex) {
            uint64_t count = ++demuxCount_;
            if (count == 1 || count % 60 == 0) {
                LOG_INFO("解封装节点: 获取视频包 #", count, ", size=", packet->size, ", pts=", packet->pts);
            }
            packetQueue_.push(std::move(packet));
            packet = av_packet_alloc();  // 分配新包
        } else if (hasAudio_ && packet->stream_index == streamInfo.audioStreamIndex) {
            audioPacketQueue_.push(std::move(packet));
            packet = av_packet_alloc();
        } else {
            // 音频包暂不处理
            av_packet_free(&packet);
            packet = av_packet_alloc();
        }
    }
    
    av_packet_free(&packet);
    LOG_INFO("解封装线程结束");
}

void MediaPlayer::videoDecodeThread() {
    LOG_INFO("视频解码线程启动");
    
    VideoFrame frame;
    
    while (!shouldStop_ && state_ != PlayState::Stopped) {
        if (state_ == PlayState::Paused || state_ == PlayState::Seeking) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }
        
        auto packetOpt = packetQueue_.popWithTimeout(5);
        if (!packetOpt.has_value()) {
            continue;
        }
        
        AVPacket* packet = *packetOpt;
        auto decodeStart = PerfClock::now();
        auto result = videoDecoder_->decode(packet, frame);
        const int64_t decodeMs = elapsedMs(decodeStart);
        lastVideoDecodeMs_ = decodeMs;
        av_packet_free(&packet);
        
        if (result.isSuccess()) {
            uint64_t count = ++decodeCount_;
            if (count == 1 || count % 60 == 0) {
                LOG_INFO("解码节点: 输出视频帧 #", count, ", pts=", frame.pts, ", fmt=", (int)frame.format);
            }
            if (decodeMs > 10) {
                LOG_WARN("性能: 视频解码耗时 ", decodeMs, "ms");
            }

            // Priority Queue需要充分填充才能正确排序,不随意丢帧
            // 如果队列满,等待渲染线程消费
            while (videoFrameQueue_.size() >= kVideoQueueHighWater && !shouldStop_) {
                std::this_thread::sleep_for(std::chrono::milliseconds(kBackpressureSleepMs));
            }
            if (!shouldStop_) {
                videoFrameQueue_.push(std::move(frame));
            }
            videoPts_ = frame.pts;
            currentTime_ = static_cast<double>(videoPts_) / AV_TIME_BASE;
        }
    }
    
    LOG_INFO("视频解码线程结束，总解码帧数=", decodeCount_.load());
}

void MediaPlayer::audioDecodeThread() {
    LOG_INFO("音频解码线程启动");

    while (!shouldStop_ && state_ != PlayState::Stopped) {
        if (state_ == PlayState::Paused || state_ == PlayState::Seeking) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }

        auto packetOpt = audioPacketQueue_.popWithTimeout(5);
        if (!packetOpt.has_value()) {
            continue;
        }

        AVPacket* packet = *packetOpt;
        AudioBuffer buffer;
        auto audioStart = PerfClock::now();
        if (audioDecoder_ && audioDecoder_->decode(packet, buffer)) {
            audioPts_ = buffer.pts;
            if (audioOutput_ && audioOutput_->write(buffer)) {
                audioDecodedOk_ = true;
                // Removed audioPlaybackStartPts_ logic
            }
        }
        const int64_t audioMs = elapsedMs(audioStart);
        if (audioMs > 8) {
            LOG_WARN("性能: 音频解码/写入耗时 ", audioMs, "ms");
        }
        av_packet_free(&packet);
    }

    LOG_INFO("音频解码线程结束");
}

void MediaPlayer::renderThread() {
    LOG_INFO("渲染线程启动");

    if (!renderer_) {
        LOG_WARN("渲染节点: 渲染器为空，无法输出画面");
    }
    
    // 预缓冲阶段: 等待Priority Queue填充足够帧数以确保B帧正确排序
    LOG_INFO("渲染节点: 等待预缓冲...");
    while (!shouldStop_ && state_ == PlayState::Playing) {
        if (videoFrameQueue_.size() >= kMinBufferedFrames) {
            LOG_INFO("渲染节点: 预缓冲完成，队列帧数=", videoFrameQueue_.size());
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    
    while (!shouldStop_ && state_ != PlayState::Stopped) {
        if (state_ == PlayState::Paused || state_ == PlayState::Seeking) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }
        
        auto frameOpt = videoFrameQueue_.popWithTimeout(5);
        if (!frameOpt.has_value()) {
            if (eofReached_ && videoFrameQueue_.empty() && packetQueue_.empty() &&
                (!hasAudio_ || (audioPacketQueue_.empty() && audioBufferQueue_.empty()))) {
                if (!completionFired_.exchange(true)) {
                    LOG_INFO("播放接近结束，准备停止");
                    shouldStop_ = true;
                    if (completionCallback_) {
                        completionCallback_();
                    }
                }
                break;
            }
            continue;
        }
        
        VideoFrame frame = std::move(*frameOpt);

        // 记录首帧PTS与墙上时钟（用于调试纯视频的真实播放节奏）
        if (videoFirstPtsUs_.load() < 0) {
            videoFirstPtsUs_.store(frame.pts);
            videoFirstWallUs_.store(nowUs());
        }

        // 主时钟对齐（音频输出优先，否则使用视频时钟）
        int64_t now = nowUs();
        int64_t mainClockUs = getMainClockUs(frame.pts, now);
        int64_t diff = frame.pts - mainClockUs;

        // 调试：输出每帧的时间戳与应当渲染的墙上时刻
        const int64_t firstPts = videoFirstPtsUs_.load();
        const int64_t firstWall = videoFirstWallUs_.load();
        if (firstPts >= 0 && firstWall >= 0) {
            int64_t targetWallUs = firstWall + (frame.pts - firstPts);
            LOG_INFO("帧#", renderCount_.load(), ": pts=", frame.pts/1000,
                     "ms, targetWall=", targetWallUs/1000, "ms, now=", now/1000,
                     "ms, diff=", (frame.pts - mainClockUs)/1000, "ms");
        }
        
        // 调试日志：每30帧输出一次同步信息
        if (renderCount_.load() % 30 == 0) {
            LOG_INFO("同步#", renderCount_.load(), ": framePts=", frame.pts/1000, "ms, mainClock=", mainClockUs/1000, "ms, diff=", diff/1000, "ms");
        }
        
        // 如果帧早于主时钟，按段等待直到对齐
        while (diff > 0 && !shouldStop_ && state_ == PlayState::Playing) {
            int64_t waitUs = std::min<int64_t>(diff, kMaxWaitUs);
            std::this_thread::sleep_for(std::chrono::microseconds(waitUs));
            // 重新获取时钟（等待后可能已变化）
            now = nowUs();
            mainClockUs = getMainClockUs(frame.pts, now);
            diff = frame.pts - mainClockUs;
        }
        if (diff < -kDropThresholdUs) {
            // 帧太晚，丢弃
            ++dropCount_;
            continue;
        }
        
        std::vector<Classification> classifications;
        int64_t aiMs = 0;
        
        // 渲染
        if (renderer_) {
            uint64_t count = ++renderCount_;
            if (count == 1 || count % 60 == 0) {
                LOG_INFO("渲染节点: 输出画面 #", count, ", pts=", frame.pts);
            }
            const auto& renderClasses = lastClassifications_;
            auto renderStart = PerfClock::now();
            renderer_->renderFrame(frame, renderClasses);
            const int64_t renderMs = elapsedMs(renderStart);
            if (renderMs > 8) {
                LOG_WARN("性能: 渲染耗时 ", renderMs, "ms");
            }

            if (frameSampler_ && (count % kLoadAdjustEveryNFrames == 0)) {
                float queueRatio = std::min(1.0f, static_cast<float>(videoFrameQueue_.size()) / static_cast<float>(kVideoQueueHighWater));
                float renderFactor = std::min(1.0f, static_cast<float>(renderMs) / 33.0f);
                float decodeFactor = std::min(1.0f, static_cast<float>(lastVideoDecodeMs_.load()) / 33.0f);
                float aiFactor = std::min(1.0f, static_cast<float>(lastAiMs_.load()) / 33.0f);
                float loadScore = std::max({queueRatio, renderFactor, decodeFactor, aiFactor});
                frameSampler_->updateLoad(loadScore);
            }
        }

        // AI推理（渲染后，减少阻塞与卡顿）
        if (aiEngine_ && frameSampler_ && diff >= -kLateAiSkipUs &&
            videoFrameQueue_.size() < kVideoQueueHighWater &&
            frameSampler_->shouldInfer(frame.pts)) {
            auto aiStart = PerfClock::now();
            if (frame.format == PixelFormat::RGB24 && frame.data[0]) {
                cv::Mat rgb(frame.height, frame.width, CV_8UC3, frame.data[0], frame.linesize[0]);
                auto result = aiEngine_->infer(rgb);
                classifications = result.topK;
                uint64_t count = ++aiCount_;
                if (count == 1 || count % 30 == 0) {
                    if (!classifications.empty()) {
                        LOG_INFO("AI节点: 推理完成 #", count, ", top1=", classifications[0].className,
                                ", conf=", classifications[0].confidence);
                    }
                }
            }
#ifdef __APPLE__
            else if (frame.cvPixelBuffer) {
                CVPixelBufferLockBaseAddress(frame.cvPixelBuffer, kCVPixelBufferLock_ReadOnly);
                void* base = CVPixelBufferGetBaseAddress(frame.cvPixelBuffer);
                size_t width = CVPixelBufferGetWidth(frame.cvPixelBuffer);
                size_t height = CVPixelBufferGetHeight(frame.cvPixelBuffer);
                size_t stride = CVPixelBufferGetBytesPerRow(frame.cvPixelBuffer);
                if (base) {
                    cv::Mat bgra((int)height, (int)width, CV_8UC4, base, stride);
                    cv::Mat rgb;
                    cv::cvtColor(bgra, rgb, cv::COLOR_BGRA2RGB);
                    auto result = aiEngine_->infer(rgb);
                    classifications = result.topK;
                    uint64_t count = ++aiCount_;
                    if (count == 1 || count % 30 == 0) {
                        if (!classifications.empty()) {
                            LOG_INFO("AI节点: 推理完成 #", count, ", top1=", classifications[0].className,
                                    ", conf=", classifications[0].confidence);
                        }
                    }
                }
                CVPixelBufferUnlockBaseAddress(frame.cvPixelBuffer, kCVPixelBufferLock_ReadOnly);
            }
#endif
            else if (!aiSkipLogged_) {
                LOG_WARN("AI节点: 当前帧格式不支持推理");
                aiSkipLogged_ = true;
            }
            aiMs = elapsedMs(aiStart);
            if (aiMs > 25) {
                LOG_WARN("性能: AI推理耗时 ", aiMs, "ms");
            }
        }

        lastAiMs_ = aiMs;
        if (!classifications.empty()) {
            lastClassifications_ = classifications;
        }
        
        currentTime_ = static_cast<double>(mainClockUs) / AV_TIME_BASE;
        if (progressCallback_) {
            progressCallback_(currentTime_, duration_);
        }
        
        // 检测播放结束（时长足够准确时）
        if (duration_ > 0 && currentTime_ >= duration_ * 0.98) {
            if (!completionFired_.exchange(true)) {
                LOG_INFO("播放接近结束，准备停止");
                shouldStop_ = true;
                // 通知UI播放完成，由UI调用stop()来清理资源
                if (completionCallback_) {
                    completionCallback_();
                }
            }
            break;
        }
    }
    
    LOG_INFO("渲染线程结束，总渲染帧数=", renderCount_.load());
}

} // namespace player
