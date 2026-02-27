#import <Foundation/Foundation.h>
#import <AudioToolbox/AudioToolbox.h>
#include "player/interfaces/IAudioOutput.h"
#include "player/common/BlockingQueue.h"
#include <thread>
#include <atomic>

namespace player {

class CoreAudioOutput : public IAudioOutput {
public:
    CoreAudioOutput();
    ~CoreAudioOutput() override;
    
    bool initialize(const AudioConfig& config) override;
    bool write(const AudioBuffer& buffer) override;
    void setVolume(float volume) override;
    uint64_t getOutputLatency() const override;
    bool isOutputActive() const override;
    uint64_t getPlaybackPositionUs() const override;
    uint64_t getPlaybackTimestampUs() const override;
    bool start() override;
    void stop() override;
    
private:
    static OSStatus audioCallback(void* inRefCon,
                                  AudioUnitRenderActionFlags* ioActionFlags,
                                  const AudioTimeStamp* inTimeStamp,
                                  UInt32 inBusNumber,
                                  UInt32 inNumberFrames,
                                  AudioBufferList* ioData);
    
    AudioComponentInstance audioUnit_;
    AudioConfig config_;
    BlockingQueue<AudioBuffer> audioQueue_;
    AudioBuffer pendingBuffer_;
    size_t pendingOffset_ = 0; // 以float采样为单位
    bool hasPending_ = false;
    float volume_;
    bool isRunning_;
    std::atomic<uint64_t> playedFrames_{0};
    std::atomic<uint64_t> lastActiveTimeUs_{0};
    std::atomic<int64_t> basePtsUs_{-1};
    std::atomic<uint64_t> basePlayedFrames_{0};
};

} // namespace player
