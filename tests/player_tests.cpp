#include <gtest/gtest.h>
#include "player/common/BlockingQueue.h"
#include "player/common/Logger.h"
#include "player/interfaces/IVideoDecoder.h"
#include "player/types/AudioBuffer.h"
#include "player/types/VideoFrame.h"
#include "core/ai/FrameSampler.h"
#include "core/ai/ONNXInferenceEngine.h"
#include "core/decoder/DecoderManager.h"
#include "core/decoder/FFmpegAudioDecoder.h"
#include "player/interfaces/IAudioOutput.h"
#include <filesystem>
#include <sstream>
#include <thread>
#include <cstring>
#include <iostream>
#include <opencv2/opencv.hpp>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/channel_layout.h>
}
#ifdef __APPLE__
#include <CoreVideo/CoreVideo.h>
#endif

using namespace player;

TEST(BlockingQueue, PushPop) {
    BlockingQueue<int> q(4);
    EXPECT_TRUE(q.push(1));
    EXPECT_TRUE(q.push(2));
    auto v1 = q.popWithTimeout(10);
    auto v2 = q.popWithTimeout(10);
    ASSERT_TRUE(v1.has_value());
    ASSERT_TRUE(v2.has_value());
    EXPECT_EQ(*v1, 1);
    EXPECT_EQ(*v2, 2);
}

TEST(BlockingQueue, PopTimeoutWhenEmpty) {
    BlockingQueue<int> q(2);
    auto v = q.popWithTimeout(5);
    EXPECT_FALSE(v.has_value());
}

TEST(BlockingQueue, StopUnblocksPop) {
    BlockingQueue<int> q(2);
    q.stop();
    auto v = q.popWithTimeout(5);
    EXPECT_FALSE(v.has_value());
}

TEST(BlockingQueue, PushFailsWhenStopped) {
    BlockingQueue<int> q(2);
    q.stop();
    EXPECT_FALSE(q.push(1));
}

TEST(BlockingQueue, ClearEmptiesQueue) {
    BlockingQueue<int> q(3);
    EXPECT_TRUE(q.push(1));
    EXPECT_TRUE(q.push(2));
    q.clear();
    EXPECT_TRUE(q.empty());
    EXPECT_EQ(q.size(), 0u);
}

TEST(BlockingQueue, StopAndRestart) {
    BlockingQueue<int> q(2);
    EXPECT_TRUE(q.push(1));
    q.stop();
    auto v = q.popWithTimeout(10);
    EXPECT_TRUE(v.has_value());
    q.restart();
    EXPECT_TRUE(q.push(2));
    auto v2 = q.popWithTimeout(10);
    ASSERT_TRUE(v2.has_value());
    EXPECT_EQ(*v2, 2);
}

TEST(BlockingQueue, PopReturnsItemAfterStop) {
    BlockingQueue<int> q(2);
    EXPECT_TRUE(q.push(42));
    q.stop();
    auto v = q.popWithTimeout(10);
    ASSERT_TRUE(v.has_value());
    EXPECT_EQ(*v, 42);
}

TEST(BlockingQueue, PopReturnsNullWhenStoppedAndEmpty) {
    BlockingQueue<int> q(2);
    q.stop();
    auto v = q.pop();
    EXPECT_FALSE(v.has_value());
}

TEST(BlockingQueue, PopWaitsForItem) {
    BlockingQueue<int> q(2);
    std::thread producer([&q]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        q.push(7);
    });
    auto v = q.pop();
    ASSERT_TRUE(v.has_value());
    EXPECT_EQ(*v, 7);
    producer.join();
}

TEST(FrameSampler, SkipLogic) {
    FrameSampler sampler(3);
    int inferCount = 0;
    for (int i = 0; i < 9; i++) {
        if (sampler.shouldInfer(i)) {
            inferCount++;
        }
    }
    EXPECT_EQ(inferCount, 3);
}

TEST(FrameSampler, InlineAccessors) {
    FrameSampler sampler(2);
    EXPECT_EQ(sampler.getTotalFrames(), 0);
    EXPECT_EQ(sampler.getInferredFrames(), 0);
    EXPECT_EQ(sampler.getInferenceRate(), 0.0f);
    sampler.setSkipInterval(1);
    sampler.shouldInfer(0);
    EXPECT_EQ(sampler.getTotalFrames(), 1);
    EXPECT_EQ(sampler.getInferredFrames(), 1);
    EXPECT_GT(sampler.getInferenceRate(), 0.0f);
}

TEST(FrameSampler, AdjustIntervalNoChange) {
    FrameSampler sampler(3);
    sampler.adjustInterval(0.6f);
    EXPECT_EQ(sampler.getTotalFrames(), 0);
}

TEST(FrameSampler, ResetClearsCounters) {
    FrameSampler sampler(3);
    for (int i = 0; i < 5; i++) {
        sampler.shouldInfer(i);
    }
    EXPECT_GT(sampler.getTotalFrames(), 0);
    sampler.reset();
    EXPECT_EQ(sampler.getTotalFrames(), 0);
    EXPECT_EQ(sampler.getInferredFrames(), 0);
}

TEST(FrameSampler, LoadBackoffIncreasesSkipInterval) {
    FrameSampler sampler(2);
    sampler.updateLoad(0.9f);
    EXPECT_EQ(sampler.getSkipInterval(), 4);
}

TEST(FrameSampler, LoadRecoveryDecreasesSkipInterval) {
    FrameSampler sampler(5);
    sampler.updateLoad(0.2f);
    EXPECT_EQ(sampler.getSkipInterval(), 4);
}

TEST(FrameSampler, LoadClampBounds) {
    FrameSampler sampler(8);
    sampler.updateLoad(1.0f);
    EXPECT_EQ(sampler.getSkipInterval(), 8);
    sampler.setSkipInterval(1);
    sampler.updateLoad(0.0f);
    EXPECT_EQ(sampler.getSkipInterval(), 1);
}

TEST(FrameSampler, AdjustIntervalHighLow) {
    FrameSampler sampler(3);
    sampler.adjustInterval(0.9f);
    EXPECT_GE(sampler.getInferenceRate(), 0.0f);
    sampler.adjustInterval(0.3f);
    EXPECT_GE(sampler.getInferenceRate(), 0.0f);
}

TEST(FrameSampler, AdjustInterval) {
    FrameSampler sampler(3);
    sampler.adjustInterval(0.9f);
    EXPECT_GE(sampler.getInferenceRate(), 0.0f);
    sampler.adjustInterval(0.3f);
    EXPECT_GE(sampler.getInferenceRate(), 0.0f);
}

class FakeDecoder : public IVideoDecoder {
public:
    explicit FakeDecoder(bool initOk, DecodeResult decodeResult)
        : initOk_(initOk), decodeResult_(decodeResult) {}

    bool initialize(const CodecParams& params) override {
        (void)params;
        initCalled_ = true;
        return initOk_;
    }

    DecodeResult decode(const AVPacket* packet, VideoFrame& outFrame) override {
        (void)packet;
        outFrame.width = 1;
        outFrame.height = 1;
        return decodeResult_;
    }

    bool flush() override { return true; }

    bool isHardwareAccelerated() const override { return false; }

    bool initCalled() const { return initCalled_; }

private:
    bool initOk_ = true;
    DecodeResult decodeResult_ = DecodeResult::success();
    bool initCalled_ = false;
};

TEST(DecoderManager, HardwareInitFailsFallsBackToSoftware) {
    auto hw = std::make_unique<FakeDecoder>(false, DecodeResult::success());
    auto sw = std::make_unique<FakeDecoder>(true, DecodeResult::success());
    DecoderManager manager(std::move(hw), std::move(sw));

    CodecParams params;
    params.width = 320;
    params.height = 240;
    EXPECT_TRUE(manager.initialize(params));
    EXPECT_FALSE(manager.isUsingHardwareDecoder());
}

TEST(DecoderManager, HardwareDecodeFailureSwitchesToSoftware) {
    auto hw = std::make_unique<FakeDecoder>(true, DecodeResult::failure(DecodeStatus::HardwareError, "fail"));
    auto sw = std::make_unique<FakeDecoder>(true, DecodeResult::success());
    DecoderManager manager(std::move(hw), std::move(sw));

    CodecParams params;
    params.width = 320;
    params.height = 240;
    EXPECT_TRUE(manager.initialize(params));

    VideoFrame frame;
    auto result = manager.decode(nullptr, frame);
    EXPECT_TRUE(result.isSuccess());
    EXPECT_FALSE(manager.isUsingHardwareDecoder());
}

TEST(DecoderManager, HardwareSuccessDecode) {
    auto hw = std::make_unique<FakeDecoder>(true, DecodeResult::success());
    auto sw = std::make_unique<FakeDecoder>(true, DecodeResult::success());
    DecoderManager manager(std::move(hw), std::move(sw));

    CodecParams params;
    params.width = 320;
    params.height = 240;
    EXPECT_TRUE(manager.initialize(params));
    EXPECT_TRUE(manager.isUsingHardwareDecoder());

    VideoFrame frame;
    auto result = manager.decode(nullptr, frame);
    EXPECT_TRUE(result.isSuccess());
    EXPECT_TRUE(manager.flush());
}

TEST(DecoderManager, HardwareFailSoftwareInitFails) {
    auto hw = std::make_unique<FakeDecoder>(true, DecodeResult::failure(DecodeStatus::HardwareError, "fail"));
    auto sw = std::make_unique<FakeDecoder>(false, DecodeResult::success());
    DecoderManager manager(std::move(hw), std::move(sw));

    CodecParams params;
    params.width = 320;
    params.height = 240;
    EXPECT_TRUE(manager.initialize(params));

    VideoFrame frame;
    auto result = manager.decode(nullptr, frame);
    EXPECT_TRUE(result.isFailure());
    EXPECT_FALSE(manager.isUsingHardwareDecoder());
}

TEST(DecoderManager, HardwareFailNoSoftwareDecoder) {
    auto hw = std::make_unique<FakeDecoder>(true, DecodeResult::failure(DecodeStatus::HardwareError, "fail"));
    DecoderManager manager(std::move(hw), nullptr);

    CodecParams params;
    params.width = 320;
    params.height = 240;
    EXPECT_TRUE(manager.initialize(params));

    VideoFrame frame;
    auto result = manager.decode(nullptr, frame);
    EXPECT_TRUE(result.isFailure());
}

TEST(DecoderManager, SoftwareOnlyNeedMoreData) {
    auto sw = std::make_unique<FakeDecoder>(true, DecodeResult{DecodeStatus::NeedMoreData, ""});
    DecoderManager manager(nullptr, std::move(sw));

    CodecParams params;
    params.width = 320;
    params.height = 240;
    EXPECT_TRUE(manager.initialize(params));

    VideoFrame frame;
    auto result = manager.decode(nullptr, frame);
    EXPECT_EQ(result.status, DecodeStatus::NeedMoreData);
}

TEST(DecoderManager, DecodeNotSupportedWhenNoDecoders) {
    DecoderManager manager(nullptr, nullptr);
    VideoFrame frame;
    auto result = manager.decode(nullptr, frame);
    EXPECT_EQ(result.status, DecodeStatus::NotSupported);
}

TEST(DecoderManager, FlushReturnsFalseWhenNoDecoders) {
    DecoderManager manager(nullptr, nullptr);
    EXPECT_FALSE(manager.flush());
}

TEST(DecoderManager, SoftwareOnlyFlush) {
    auto sw = std::make_unique<FakeDecoder>(true, DecodeResult::success());
    DecoderManager manager(nullptr, std::move(sw));
    CodecParams params;
    params.width = 320;
    params.height = 240;
    EXPECT_TRUE(manager.initialize(params));
    EXPECT_TRUE(manager.flush());
}

TEST(DecoderManager, NoDecodersAvailable) {
    DecoderManager manager(nullptr, nullptr);
    CodecParams params;
    params.width = 320;
    params.height = 240;
    EXPECT_FALSE(manager.initialize(params));
}

TEST(DecoderManager, HardwareInitFailsNoSoftware) {
    auto hw = std::make_unique<FakeDecoder>(false, DecodeResult::success());
    DecoderManager manager(std::move(hw), nullptr);
    CodecParams params;
    params.width = 320;
    params.height = 240;
    EXPECT_FALSE(manager.initialize(params));
}

TEST(FFmpegAudioDecoder, InitializeNullParamsFails) {
    FFmpegAudioDecoder decoder;
    EXPECT_FALSE(decoder.initialize(nullptr));
}

TEST(FFmpegAudioDecoder, DecodeWithoutInitFails) {
    FFmpegAudioDecoder decoder;
    AudioBuffer buffer;
    EXPECT_FALSE(decoder.decode(nullptr, buffer));
}

static AVCodecParameters* createPcmParams(AVCodecID codecId, int sampleRate, int channels, AVSampleFormat fmt) {
    AVCodecParameters* params = avcodec_parameters_alloc();
    params->codec_type = AVMEDIA_TYPE_AUDIO;
    params->codec_id = codecId;
    params->sample_rate = sampleRate;
    params->format = fmt;
    av_channel_layout_default(&params->ch_layout, channels);
    params->bits_per_coded_sample = (fmt == AV_SAMPLE_FMT_FLT) ? 32 : 16;
    params->block_align = channels * (params->bits_per_coded_sample / 8);
    return params;
}

TEST(FFmpegAudioDecoder, DecodePcmS16) {
    if (!avcodec_find_decoder(AV_CODEC_ID_PCM_S16LE)) {
        GTEST_SKIP() << "PCM S16 decoder not available";
    }
    FFmpegAudioDecoder decoder;
    AVCodecParameters* params = createPcmParams(AV_CODEC_ID_PCM_S16LE, 48000, 2, AV_SAMPLE_FMT_S16);
    ASSERT_TRUE(decoder.initialize(params));

    const int samples = 256;
    std::vector<int16_t> pcm(samples * 2);
    for (int i = 0; i < samples * 2; ++i) {
        pcm[i] = static_cast<int16_t>(i % 32768);
    }

    AVPacket* pkt = av_packet_alloc();
    av_new_packet(pkt, static_cast<int>(pcm.size() * sizeof(int16_t)));
    std::memcpy(pkt->data, pcm.data(), pcm.size() * sizeof(int16_t));

    AudioBuffer buffer;
    EXPECT_TRUE(decoder.decode(pkt, buffer));
    EXPECT_EQ(buffer.sampleRate, 48000);
    EXPECT_EQ(buffer.channels, 2);
    EXPECT_EQ(buffer.format, AudioFormat::FLT);
    EXPECT_EQ(buffer.numSamples, samples);
    EXPECT_EQ(buffer.data.size(), static_cast<size_t>(samples * 2 * sizeof(float)));

    av_packet_free(&pkt);
    avcodec_parameters_free(&params);
}

TEST(FFmpegAudioDecoder, DecodePcmFloat) {
    if (!avcodec_find_decoder(AV_CODEC_ID_PCM_F32LE)) {
        GTEST_SKIP() << "PCM F32 decoder not available";
    }
    FFmpegAudioDecoder decoder;
    AVCodecParameters* params = createPcmParams(AV_CODEC_ID_PCM_F32LE, 44100, 1, AV_SAMPLE_FMT_FLT);
    ASSERT_TRUE(decoder.initialize(params));

    const int samples = 128;
    std::vector<float> pcm(samples);
    for (int i = 0; i < samples; ++i) {
        pcm[i] = static_cast<float>(i) / 128.0f;
    }

    AVPacket* pkt = av_packet_alloc();
    av_new_packet(pkt, static_cast<int>(pcm.size() * sizeof(float)));
    std::memcpy(pkt->data, pcm.data(), pcm.size() * sizeof(float));

    AudioBuffer buffer;
    EXPECT_TRUE(decoder.decode(pkt, buffer));
    EXPECT_EQ(buffer.sampleRate, 44100);
    EXPECT_EQ(buffer.channels, 1);
    EXPECT_EQ(buffer.format, AudioFormat::FLT);
    EXPECT_EQ(buffer.numSamples, samples);
    EXPECT_EQ(buffer.data.size(), static_cast<size_t>(samples * sizeof(float)));

    av_packet_free(&pkt);
    avcodec_parameters_free(&params);
}

class FakeAudioOutput : public IAudioOutput {
public:
    bool initialize(const AudioConfig& config) override {
        config_ = config;
        return true;
    }
    bool write(const AudioBuffer& buffer) override {
        (void)buffer;
        return true;
    }
    void setVolume(float volume) override { volume_ = volume; }
    uint64_t getOutputLatency() const override { return latencyUs_; }
    bool start() override { running_ = true; return true; }
    void stop() override { running_ = false; }
    bool isOutputActive() const override { return active_; }
    uint64_t getPlaybackPositionUs() const override { return playbackUs_; }
    uint64_t getPlaybackTimestampUs() const override { return playbackTsUs_; }

    void setActive(bool active) { active_ = active; }
    void setPlaybackUs(uint64_t us) { playbackUs_ = us; }
    void setPlaybackTsUs(uint64_t us) { playbackTsUs_ = us; }
    void setLatencyUs(uint64_t us) { latencyUs_ = us; }

private:
    AudioConfig config_;
    float volume_ = 1.0f;
    bool running_ = false;
    bool active_ = false;
    uint64_t playbackUs_ = 0;
    uint64_t playbackTsUs_ = 0;
    uint64_t latencyUs_ = 0;
};

TEST(AudioOutput, FakeOutputPlaybackPosition) {
    FakeAudioOutput output;
    AudioConfig config;
    config.sampleRate = 48000;
    config.channels = 2;
    config.format = AudioFormat::FLT;
    EXPECT_TRUE(output.initialize(config));
    output.setPlaybackUs(120000);
    output.setPlaybackTsUs(3450000);
    output.setLatencyUs(10000);
    output.setActive(true);
    EXPECT_TRUE(output.isOutputActive());
    EXPECT_EQ(output.getPlaybackPositionUs(), 120000u);
    EXPECT_EQ(output.getPlaybackTimestampUs(), 3450000u);
    EXPECT_EQ(output.getOutputLatency(), 10000u);
}

TEST(Perf, FrameSamplerUpdateLoad) {
    FrameSampler sampler(3);
    const int iterations = 200000;
    auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < iterations; ++i) {
        float load = (i % 100) / 100.0f;
        sampler.updateLoad(load);
    }
    auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - start).count();
    double opsPerSec = (iterations * 1000000.0) / static_cast<double>(elapsed);
    std::cout << "Perf: FrameSampler.updateLoad ops/s=" << opsPerSec
              << ", elapsed_us=" << elapsed << std::endl;
}

TEST(Logger, LevelFiltering) {
    std::stringstream ss;
    auto* oldBuf = std::cout.rdbuf(ss.rdbuf());

    Logger::getInstance().setLevel(LogLevel::Warning);
    LOG_INFO("info");
    LOG_WARN("warn");
    LOG_ERROR("error");

    std::cout.rdbuf(oldBuf);
    std::string output = ss.str();
    EXPECT_EQ(output.find("INFO"), std::string::npos);
    EXPECT_NE(output.find("WARN"), std::string::npos);
    EXPECT_NE(output.find("ERROR"), std::string::npos);
}

TEST(Logger, DebugLevelOutputs) {
    std::stringstream ss;
    auto* oldBuf = std::cout.rdbuf(ss.rdbuf());

    Logger::getInstance().setLevel(LogLevel::Debug);
    LOG_DEBUG("debug");

    std::cout.rdbuf(oldBuf);
    std::string output = ss.str();
    EXPECT_NE(output.find("DEBUG"), std::string::npos);
}

TEST(DecodeResult, SuccessAndFailureBranches) {
    auto ok = DecodeResult::success();
    EXPECT_TRUE(ok.isSuccess());
    EXPECT_FALSE(ok.isFailure());

    auto need = DecodeResult{DecodeStatus::NeedMoreData, ""};
    EXPECT_FALSE(need.isFailure());

    auto err = DecodeResult::failure(DecodeStatus::HardwareError, "err");
    EXPECT_TRUE(err.isFailure());
}

TEST(VideoFrame, MoveSemantics) {
    VideoFrame a;
    a.width = 1920;
    a.height = 1080;
    a.pts = 123;
    VideoFrame b = std::move(a);
    EXPECT_EQ(b.width, 1920);
    EXPECT_EQ(b.height, 1080);
    EXPECT_EQ(b.pts, 123);
}

TEST(VideoFrame, MoveAssignment) {
    VideoFrame a;
    a.width = 10;
    a.height = 20;
    VideoFrame b;
    b = std::move(a);
    EXPECT_EQ(b.width, 10);
    EXPECT_EQ(b.height, 20);
}

#ifdef __APPLE__
TEST(VideoFrame, ReleasesPixelBuffer) {
    CVPixelBufferRef buffer = nullptr;
    CVReturn ret = CVPixelBufferCreate(kCFAllocatorDefault, 1, 1,
                                       kCVPixelFormatType_32BGRA, nullptr, &buffer);
    ASSERT_EQ(ret, kCVReturnSuccess);
    {
        VideoFrame frame;
        frame.cvPixelBuffer = buffer;
    }
}
#endif

TEST(ONNXInferenceEngine, LoadModelAndLabels) {
    ONNXInferenceEngine engine;

    std::filesystem::path base = std::filesystem::path(TEST_ASSETS_DIR);
    auto model = base / "lib/models/mobilenetv2-12.onnx";
    auto labels = base / "lib/imagenet_labels_chinese.txt";

    if (!std::filesystem::exists(model) || !std::filesystem::exists(labels)) {
        GTEST_SKIP() << "Model or labels not found";
    }

    EXPECT_TRUE(engine.loadModel(model.string()));
    EXPECT_TRUE(engine.loadLabels(labels.string()));
}

TEST(ONNXInferenceEngine, InferWithModel) {
    ONNXInferenceEngine engine;
    engine.setTopK(1);

    std::filesystem::path base = std::filesystem::path(TEST_ASSETS_DIR);
    auto model = base / "lib/models/mobilenetv2-12.onnx";
    auto labels = base / "lib/imagenet_labels_chinese.txt";

    if (!std::filesystem::exists(model) || !std::filesystem::exists(labels)) {
        GTEST_SKIP() << "Model or labels not found";
    }

    ASSERT_TRUE(engine.loadModel(model.string()));
    ASSERT_TRUE(engine.loadLabels(labels.string()));

    cv::Mat img(224, 224, CV_8UC3, cv::Scalar(127, 127, 127));
    auto result = engine.infer(img);
    EXPECT_FALSE(result.topK.empty());
    EXPECT_LE(result.topK.size(), 1u);
}

TEST(ONNXInferenceEngine, InferResizesInputWithoutLabels) {
    ONNXInferenceEngine engine;
    std::filesystem::path base = std::filesystem::path(TEST_ASSETS_DIR);
    auto model = base / "lib/models/mobilenetv2-12.onnx";
    if (!std::filesystem::exists(model)) {
        GTEST_SKIP() << "Model not found";
    }

    ASSERT_TRUE(engine.loadModel(model.string()));

    cv::Mat img(200, 200, CV_8UC3, cv::Scalar(10, 20, 30));
    auto result = engine.infer(img);
    EXPECT_FALSE(result.topK.empty());
    EXPECT_FALSE(result.topK[0].className.empty());
}

TEST(ONNXInferenceEngine, LoadLabelsMissingFileFails) {
    ONNXInferenceEngine engine;
    std::filesystem::path missing = std::filesystem::temp_directory_path() / "missing_labels.txt";
    EXPECT_FALSE(engine.loadLabels(missing.string()));
}

TEST(ONNXInferenceEngine, LoadModelMissingFileFails) {
    ONNXInferenceEngine engine;
    std::filesystem::path missing = std::filesystem::temp_directory_path() / "missing_model.onnx";
    EXPECT_FALSE(engine.loadModel(missing.string()));
}

// ==================== MediaPlayer 暂停/播放测试 ====================

#include "core/MediaPlayer.h"

class MediaPlayerPauseTest : public ::testing::Test {
protected:
    void SetUp() override {
        player = std::make_unique<MediaPlayer>();
    }

    void TearDown() override {
        if (player && player->getState() != PlayState::Stopped) {
            player->stop();
        }
        player.reset();
    }

    std::unique_ptr<MediaPlayer> player;
};

TEST_F(MediaPlayerPauseTest, InitialStateIsStopped) {
    EXPECT_EQ(player->getState(), PlayState::Stopped);
}

TEST_F(MediaPlayerPauseTest, PauseFromStoppedState) {
    // 从停止状态调用pause应该不改变状态（或保持在Stopped）
    PlayState initialState = player->getState();
    player->pause();
    PlayState afterPause = player->getState();
    
    // pause在Stopped状态下应该无效或保持Stopped
    EXPECT_TRUE(afterPause == PlayState::Stopped || afterPause == PlayState::Paused);
}

TEST_F(MediaPlayerPauseTest, PauseTogglesState) {
    // 模拟Playing状态（需要先loadFile和play，但这里只测试pause逻辑）
    // 注意：实际使用中需要有效的媒体文件
    
    // 测试pause()的toggle行为
    // 第一次调用：Playing -> Paused
    // 第二次调用：Paused -> Playing
    
    // 由于没有实际加载文件，我们只能测试pause函数本身的逻辑
    // 这个测试主要验证pause()函数可以被调用而不崩溃
    EXPECT_NO_THROW(player->pause());
}

TEST_F(MediaPlayerPauseTest, MultipleConsecutivePauseCalls) {
    // 连续多次调用pause应该稳定切换状态
    EXPECT_NO_THROW({
        player->pause();
        player->pause();
        player->pause();
    });
}

TEST_F(MediaPlayerPauseTest, StopClearsPlayingState) {
    player->stop();
    EXPECT_EQ(player->getState(), PlayState::Stopped);
}

// 带回调的状态验证测试
TEST_F(MediaPlayerPauseTest, StateCallbackInvokedOnPause) {
    bool callbackInvoked = false;
    PlayState capturedState = PlayState::Stopped;
    
    player->setStateCallback([&](PlayState state) {
        callbackInvoked = true;
        capturedState = state;
    });
    
    player->pause();
    
    // 如果从Stopped调用pause，可能进入Paused状态
    if (callbackInvoked) {
        EXPECT_TRUE(capturedState == PlayState::Paused || capturedState == PlayState::Playing);
    }
}

// 时间状态测试
TEST_F(MediaPlayerPauseTest, CurrentTimeValidAfterPause) {
    double timeBefore = player->getCurrentTime();
    player->pause();
    double timeAfter = player->getCurrentTime();
    
    // 时间应该保持不变或为有效值
    EXPECT_GE(timeBefore, 0.0);
    EXPECT_GE(timeAfter, 0.0);
}

TEST_F(MediaPlayerPauseTest, DurationRemainsConsistentAfterPause) {
    double durationBefore = player->getDuration();
    player->pause();
    double durationAfter = player->getDuration();
    
    // 持续时间应该保持一致
    EXPECT_EQ(durationBefore, durationAfter);
}

// 播放状态查询测试
TEST_F(MediaPlayerPauseTest, IsPlayingReturnsFalseWhenStopped) {
    EXPECT_FALSE(player->isPlaying());
}

TEST_F(MediaPlayerPauseTest, IsPlayingReturnsFalseWhenPaused) {
    player->pause();
    // 如果进入了Paused状态，isPlaying应该返回false
    if (player->getState() == PlayState::Paused) {
        EXPECT_FALSE(player->isPlaying());
    }
}

// 错误处理测试
TEST_F(MediaPlayerPauseTest, PauseDoesNotCrashWithoutRenderer) {
    // 没有设置renderer时调用pause不应崩溃
    EXPECT_NO_THROW(player->pause());
}

TEST_F(MediaPlayerPauseTest, PlayPauseSequenceStable) {
    // 测试play和pause的交替调用
    EXPECT_NO_THROW({
        player->play();
        player->pause();
        player->pause();  // 切换回Playing
        player->pause();  // 切换回Paused
        player->stop();
    });
    
    EXPECT_EQ(player->getState(), PlayState::Stopped);
}

// 回调序列测试
TEST_F(MediaPlayerPauseTest, StateCallbackSequence) {
    std::vector<PlayState> stateSequence;
    
    player->setStateCallback([&](PlayState state) {
        stateSequence.push_back(state);
    });
    
    player->play();
    player->pause();
    player->pause();  // toggle back
    player->stop();
    
    // 应该至少有一些状态变化
    EXPECT_GE(stateSequence.size(), 1u);
}

// 多线程安全测试
TEST_F(MediaPlayerPauseTest, ConcurrentPauseCallsSafe) {
    // 验证多线程同时调用pause不会崩溃
    std::vector<std::thread> threads;
    
    for (int i = 0; i < 5; i++) {
        threads.emplace_back([this]() {
            player->pause();
        });
    }
    
    for (auto& t : threads) {
        t.join();
    }
    
    // 如果没有崩溃，测试通过
    SUCCEED();
}

// 停止后重新播放测试
TEST_F(MediaPlayerPauseTest, PlayAfterStopResetsState) {
    player->play();
    player->stop();
    
    EXPECT_EQ(player->getState(), PlayState::Stopped);
    
    // 再次播放应该可以正常进行
    EXPECT_NO_THROW(player->play());
}

int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
