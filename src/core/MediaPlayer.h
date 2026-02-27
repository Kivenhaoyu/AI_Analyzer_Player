#pragma once

#include "demuxer/FFmpegDemuxer.h"
#include "decoder/DecoderManager.h"
#include "decoder/FFmpegVideoDecoder.h"
#include "decoder/FFmpegAudioDecoder.h"
#include "ai/ONNXInferenceEngine.h"
#include "ai/FrameSampler.h"
#include "player/interfaces/IVideoRenderer.h"
#include "player/interfaces/IAudioOutput.h"
#include "player/interfaces/IPlatformFactory.h"
#include "player/common/BlockingQueue.h"
#include "player/common/PriorityBlockingQueue.h"
#include <thread>
#include <atomic>
#include <memory>

struct AVPacket;

namespace player {

enum class PlayState {
    Stopped,
    Playing,
    Paused,
    Seeking
};

class MediaPlayer {
public:
    MediaPlayer();
    ~MediaPlayer();
    
    // 播放控制
    bool loadFile(const std::string& filePath);
    bool play();
    bool pause();
    bool stop();
    bool seek(double position);  // 0.0-1.0
    
    // 状态查询
    PlayState getState() const { return state_; }
    double getDuration() const { return duration_; }
    double getCurrentTime() const { return currentTime_; }
    bool isPlaying() const { return state_ == PlayState::Playing; }
    
    // 渲染器设置
    void setRenderer(std::unique_ptr<IVideoRenderer> renderer) {
        renderer_ = std::move(renderer);
    }

    IVideoRenderer* getRenderer() const {
        return renderer_.get();
    }

    // AI资源路径设置
    void setAIResources(const std::string& modelPath, const std::string& labelPath) {
        aiModelPath_ = modelPath;
        aiLabelPath_ = labelPath;
    }
    
    // 回调函数
    using ProgressCallback = std::function<void(double currentTime, double duration)>;
    using StateCallback = std::function<void(PlayState state)>;
    using ErrorCallback = std::function<void(const std::string& error)>;
    using CompletionCallback = std::function<void()>;
    
    void setProgressCallback(ProgressCallback callback) { progressCallback_ = callback; }
    void setStateCallback(StateCallback callback) { stateCallback_ = callback; }
    void setErrorCallback(ErrorCallback callback) { errorCallback_ = callback; }
    void setCompletionCallback(CompletionCallback callback) { completionCallback_ = callback; }
    
private:
    // 线程函数
    void demuxThread();
    void videoDecodeThread();
    void audioDecodeThread();
    void renderThread();
    
    // 状态管理
    void setState(PlayState newState);
    void handleError(const std::string& error);
    
    // 同步机制
    void syncClocks();
    int64_t getMainClockUs(int64_t framePtsUs, int64_t nowUs);
    
    // 组件
    std::unique_ptr<FFmpegDemuxer> demuxer_;
    std::unique_ptr<DecoderManager> videoDecoder_;
    std::unique_ptr<FFmpegAudioDecoder> audioDecoder_;
    std::unique_ptr<IAudioOutput> audioOutput_;
    std::unique_ptr<ONNXInferenceEngine> aiEngine_;
    std::unique_ptr<FrameSampler> frameSampler_;
    std::unique_ptr<IVideoRenderer> renderer_;
    
    // 线程控制
    std::atomic<bool> shouldStop_;
    std::thread demuxThread_;
    std::thread videoDecodeThread_;
    std::thread audioDecodeThread_;
    std::thread renderThread_;
    
    // 状态
    std::atomic<PlayState> state_;
    double duration_;
    double currentTime_;
    int64_t audioPts_;
    int64_t videoPts_;
    std::atomic<bool> audioDecodedOk_{false};
    std::atomic<bool> eofReached_{false};
    std::atomic<bool> completionFired_{false};
    std::atomic<int64_t> videoClockStartPts_{-1};
    std::atomic<int64_t> videoClockStartWallUs_{-1};
    std::atomic<int64_t> lastAudioClockUs_{-1};
    std::atomic<int64_t> lastAudioClockWallUs_{-1};
    std::atomic<int64_t> lastVideoDecodeMs_{0};
    std::atomic<int64_t> lastAiMs_{0};
    bool hasVideo_ = false;
    bool hasAudio_ = false;
    bool fileLoaded_ = false;
    int64_t pauseWallUs_ = 0;  // 暂停时的墙上时钟，用于恢复播放时调整时钟
    std::atomic<int64_t> videoFirstPtsUs_{-1};
    std::atomic<int64_t> videoFirstWallUs_{-1};
    
    // 队列
    BlockingQueue<AVPacket*> packetQueue_{120};
    BlockingQueue<AVPacket*> audioPacketQueue_{120};
    PriorityBlockingQueue<VideoFrame> videoFrameQueue_{60};  // 按PTS排序的优先队列
    BlockingQueue<AudioBuffer> audioBufferQueue_{60};
    
    // 回调
    ProgressCallback progressCallback_;
    StateCallback stateCallback_;
    ErrorCallback errorCallback_;
    CompletionCallback completionCallback_;
    
    // 同步
    mutable std::mutex mutex_;
    std::condition_variable condition_;

    // AI资源路径
    std::string aiModelPath_;
    std::string aiLabelPath_;
    std::string currentFilePath_;

    // 日志计数（避免过于频繁）
    std::atomic<uint64_t> demuxCount_{0};
    std::atomic<uint64_t> decodeCount_{0};
    std::atomic<uint64_t> renderCount_{0};
    std::atomic<uint64_t> aiCount_{0};
    std::atomic<uint64_t> dropCount_{0};
    std::atomic<uint64_t> backpressureCount_{0};
    bool aiSkipLogged_ = false;
    std::vector<Classification> lastClassifications_;
};

} // namespace player