#import <Foundation/Foundation.h>
#import <VideoToolbox/VideoToolbox.h>
#include "player/interfaces/IVideoDecoder.h"
#include <queue>
#include <mutex>
#include <atomic>

namespace player {

// VideoToolbox硬件解码器（macOS）
class VideoToolboxDecoder : public IVideoDecoder {
public:
    VideoToolboxDecoder();
    ~VideoToolboxDecoder() override;
    
    bool initialize(const CodecParams& params) override;
    DecodeResult decode(const AVPacket* packet, VideoFrame& outFrame) override;
    bool flush() override;
    bool isHardwareAccelerated() const override { return true; }
    
    // 检查硬件支持
    static bool checkHardwareSupport(CodecType codec);
    
private:
    bool createDecompressionSession(const CodecParams& params);
    void cleanupSession();
    
    static void decompressionOutputCallback(void* decompressionOutputRefCon,
                                           void* sourceFrameRefCon,
                                           OSStatus status,
                                           VTDecodeInfoFlags infoFlags,
                                           CVImageBufferRef imageBuffer,
                                           CMTime presentationTimeStamp,
                                           CMTime presentationDuration);
    
    VTDecompressionSessionRef session_ = nullptr;
    CMFormatDescriptionRef formatDesc_ = nullptr;
    
    std::queue<VideoFrame> frameQueue_;
    std::mutex queueMutex_;
    
    int width_ = 0;
    int height_ = 0;
    int nalLengthSize_ = 4;
    std::atomic<OSStatus> lastStatus_{noErr};
    AVRational timeBase_ = {0, 1};
};

} // namespace player
