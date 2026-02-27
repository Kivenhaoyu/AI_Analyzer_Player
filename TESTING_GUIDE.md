# 测试指南

## 目录

1. [测试架构](#测试架构)
2. [单元测试](#单元测试)
3. [集成测试](#集成测试)
4. [性能测试](#性能测试)
5. [回归测试](#回归测试)
6. [测试数据](#测试数据)
7. [CI/CD 集成](#cicd-集成)

---

## 测试架构

### 测试框架

**使用 Google Test (gtest)**：
- 文件：`tests/`
- 编译目标：`AIAnalyzerPlayerTests`
- 运行命令：`ctest --output-on-failure`

### 测试分类

```
┌─────────────────────────────────────────┐
│       AI Analyzer Player 测试体系       │
├─────────────────────────────────────────┤
│                                         │
│  ┌──────────────────────────────────┐  │
│  │  单元测试 (Unit Tests)           │  │
│  │  - 时间戳单调性                  │  │
│  │  - 解码器状态机                  │  │
│  │  - 音频缓冲队列                  │  │
│  └──────────────────────────────────┘  │
│                                         │
│  ┌──────────────────────────────────┐  │
│  │  集成测试 (Integration Tests)    │  │
│  │  - 单音频播放                    │  │
│  │  - 单视频播放                    │  │
│  │  - 音视频同步                    │  │
│  │  - Seek 操作                     │  │
│  └──────────────────────────────────┘  │
│                                         │
│  ┌──────────────────────────────────┐  │
│  │  性能测试 (Performance Tests)    │  │
│  │  - 渲染帧率                      │  │
│  │  - 内存占用                      │  │
│  │  - 同步精度                      │  │
│  └──────────────────────────────────┘  │
│                                         │
│  ┌──────────────────────────────────┐  │
│  │  回归测试 (Regression Tests)     │  │
│  │  - 兼容性（不同格式）           │  │
│  │  - 崩溃测试（异常输入）         │  │
│  └──────────────────────────────────┘  │
│                                         │
└─────────────────────────────────────────┘
```

---

## 单元测试

### 构建与运行

```bash
# 构建测试二进制
cd /path/to/AI_Analyzer_Player
mkdir -p build && cd build
cmake -DCMAKE_BUILD_TYPE=Debug ..
cmake --build . -j 4

# 运行所有单元测试
ctest --output-on-failure

# 运行特定测试
ctest -R "Timestamp" --output-on-failure

# 详细输出
ctest --output-on-failure --verbose
```

### 时间戳单调性测试

**文件**：`tests/timestamp_tests.cpp`

**目标**：验证解码器输出的 PTS 严格单调递增

```cpp
TEST(FFmpegVideoDecoderTests, TimestampMonotonicity) {
    // 初始化解码器
    FFmpegVideoDecoder decoder;
    ASSERT_TRUE(decoder.initialize(codecParams));
    
    // 记录前一帧的 PTS
    int64_t lastPts = -1;
    
    // 解码多帧
    VideoFrame frame;
    for (int i = 0; i < 100; ++i) {
        AVPacket* packet = demuxer.readPacket();
        ASSERT_TRUE(decoder.decode(packet, frame));
        
        // 验证单调性
        if (lastPts >= 0) {
            EXPECT_GT(frame.pts, lastPts)
                << "Frame " << i << ": PTS 不单调递增 "
                << "(" << frame.pts << " <= " << lastPts << ")";
        }
        lastPts = frame.pts;
    }
}
```

**验证点**：
- ✓ 每一帧的 PTS > 前一帧的 PTS
- ✓ PTS 增量接近帧间隔（1000000 / fps 微秒）
- ✓ 无重复、无倒退、无跳跃

---

### 音频缓冲队列测试

**目标**：验证音频缓冲队列的 FIFO 特性和时间戳正确性

```cpp
TEST(AudioBufferQueueTests, FIFOOrdering) {
    AudioBufferQueue queue(48000);  // 48kHz
    
    // 入队 10 个缓冲
    std::vector<int64_t> ptsValues;
    for (int i = 0; i < 10; ++i) {
        AudioBuffer buf;
        buf.pts = i * 1000000;  // 每个 1 秒间隔
        buf.sampleCount = 48000;
        
        queue.enqueue(buf);
        ptsValues.push_back(buf.pts);
    }
    
    // 出队并验证顺序
    for (int i = 0; i < 10; ++i) {
        AudioBuffer buf = queue.dequeue();
        EXPECT_EQ(buf.pts, ptsValues[i])
            << "缓冲队列 FIFO 顺序错误";
    }
}
```

---

### 状态机测试

**目标**：验证播放器状态转移的正确性

```cpp
TEST(MediaPlayerStateTests, StateTransitions) {
    MediaPlayer player;
    
    // 初始状态：IDLE
    EXPECT_EQ(player.getState(), MediaState::IDLE);
    
    // 初始化 → INITIALIZING
    player.initialize(config);
    EXPECT_EQ(player.getState(), MediaState::INITIALIZING);
    
    // 等待初始化完成
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    
    // play() → PLAYING
    player.play();
    EXPECT_EQ(player.getState(), MediaState::PLAYING);
    
    // pause() → PAUSED
    player.pause();
    EXPECT_EQ(player.getState(), MediaState::PAUSED);
    
    // play() → PLAYING
    player.play();
    EXPECT_EQ(player.getState(), MediaState::PLAYING);
    
    // stop() → STOPPED
    player.stop();
    EXPECT_EQ(player.getState(), MediaState::STOPPED);
}
```

---

## 集成测试

### 单音频播放测试

**文件**：`tests/integration/audio_playback_tests.cpp`

**场景**：纯音频文件（无视频）

```cpp
TEST(AudioPlaybackTests, SingleAudioFile) {
    MediaPlayer player;
    MediaPlayerConfig config;
    config.mediaPath = "test_audio.mp3";
    config.enableAI = false;  // 不需要 AI
    
    ASSERT_TRUE(player.initialize(config));
    
    // 验证音频属性
    EXPECT_EQ(player.getAudioSampleRate(), 48000);
    EXPECT_EQ(player.getAudioChannels(), 2);
    
    // 播放并验证进度
    int64_t lastProgress = 0;
    player.registerProgressCallback([&](int64_t cur, int64_t dur) {
        EXPECT_GE(cur, lastProgress)
            << "进度回调非单调递增";
        lastProgress = cur;
    });
    
    player.play();
    std::this_thread::sleep_for(std::chrono::seconds(5));
    
    // 验证进度
    int64_t finalProgress = player.getCurrentTimestampUs();
    EXPECT_GE(finalProgress, 5 * 1000000);
    
    player.stop();
}
```

**验证项**：
- ✓ 音频格式参数正确解析
- ✓ 进度回调单调递增
- ✓ 无卡顿或断音
- ✓ 音量输出正常

---

### 单视频播放测试

**场景**：纯视频文件（无音频）

```cpp
TEST(VideoPlaybackTests, SingleVideoFile) {
    MediaPlayer player;
    MediaPlayerConfig config;
    config.mediaPath = "test_video_1080p.mp4";
    config.renderConfig.displayWidth = 1920;
    config.renderConfig.displayHeight = 1080;
    config.enableAI = false;
    
    ASSERT_TRUE(player.initialize(config));
    
    // 验证视频属性
    EXPECT_EQ(player.getFrameRate(), 30.0);  // 或实际帧率
    EXPECT_EQ(player.getVideoWidth(), 1920);
    EXPECT_EQ(player.getVideoHeight(), 1080);
    
    // 播放 10 秒并统计渲染帧数
    int frameCount = 0;
    player.registerClassificationCallback([&](const auto&) {
        frameCount++;
    });
    
    player.play();
    std::this_thread::sleep_for(std::chrono::seconds(10));
    player.stop();
    
    // 验证帧率（允许 ±10% 误差）
    int expectedFrames = 30 * 10;  // 30fps * 10s
    EXPECT_NEAR(frameCount, expectedFrames, expectedFrames * 0.1);
}
```

---

### 音视频同步测试

**场景**：包含音视频的文件，验证唇同步

```cpp
TEST(SyncTests, AudioVideoSynchronization) {
    MediaPlayer player;
    MediaPlayerConfig config;
    config.mediaPath = "test_av.mp4";
    config.enableAI = false;
    
    ASSERT_TRUE(player.initialize(config));
    
    // 记录音视频时间戳差值
    std::vector<int64_t> syncDeltas;
    
    player.registerProgressCallback([&](int64_t cur, int64_t dur) {
        int64_t audioTs = player.getAudioPlaybackTimestampUs();
        int64_t videoTs = player.getVideoPlaybackTimestampUs();
        
        if (audioTs >= 0 && videoTs >= 0) {
            syncDeltas.push_back(audioTs - videoTs);
        }
    });
    
    player.play();
    std::this_thread::sleep_for(std::chrono::seconds(10));
    player.stop();
    
    // 统计分析
    if (!syncDeltas.empty()) {
        std::sort(syncDeltas.begin(), syncDeltas.end());
        int64_t median = syncDeltas[syncDeltas.size() / 2];
        
        // 验证：中位数在 -150ms 到 +150ms 范围内
        EXPECT_NEAR(median, 0, 150000)
            << "音视频同步偏差过大: " << median << "us";
    }
}
```

**验证指标**：
- ✓ 音视频延迟 < 150ms
- ✓ 不出现"唇形对不齐"现象
- ✓ 音频不先于视频播放（通常音频稍后）

---

### Seek 操作测试

```cpp
TEST(SeekTests, BasicSeek) {
    MediaPlayer player;
    MediaPlayerConfig config;
    config.mediaPath = "test_av.mp4";
    
    ASSERT_TRUE(player.initialize(config));
    
    int64_t duration = player.getDurationUs();
    EXPECT_GT(duration, 0);
    
    // 测试 Seek 到多个位置
    std::vector<int64_t> seekPositions = {
        0,                          // 起始
        duration / 4,               // 25%
        duration / 2,               // 50%
        3 * duration / 4,           // 75%
        duration - 1000000          // 接近末尾
    };
    
    for (int64_t pos : seekPositions) {
        player.play();
        ASSERT_TRUE(player.seek(pos));
        
        // 等待解码器重新同步
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        
        int64_t currentPos = player.getCurrentTimestampUs();
        
        // 允许 ± 500ms 误差（Seek 到关键帧）
        EXPECT_NEAR(currentPos, pos, 500000)
            << "Seek 到 " << pos << " 失败";
        
        player.pause();
    }
}
```

---

## 性能测试

### 渲染帧率测试

**目标**：验证渲染能否稳定达到目标帧率

```cpp
TEST(PerformanceTests, RenderFrameRate) {
    MediaPlayer player;
    MediaPlayerConfig config;
    config.mediaPath = "test_1080p_60fps.mp4";
    config.enableAI = false;  // 关闭 AI 减少干扰
    
    ASSERT_TRUE(player.initialize(config));
    
    // 统计帧数和耗时
    auto startTime = std::chrono::steady_clock::now();
    int frameCount = 0;
    
    player.registerClassificationCallback([&](const auto&) {
        frameCount++;
    });
    
    player.play();
    std::this_thread::sleep_for(std::chrono::seconds(10));
    player.stop();
    
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - startTime);
    
    double actualFps = frameCount * 1000.0 / elapsed.count();
    double targetFps = player.getFrameRate();
    
    // 允许 ±5% 误差
    EXPECT_NEAR(actualFps, targetFps, targetFps * 0.05)
        << "实际帧率 " << actualFps << " fps, 目标 " << targetFps << " fps";
}
```

---

### 内存占用测试

```cpp
TEST(PerformanceTests, MemoryUsage) {
    // 记录初始内存
    size_t initialMemory = getCurrentMemoryUsage();
    
    MediaPlayer player;
    MediaPlayerConfig config;
    config.mediaPath = "test_video.mp4";
    
    ASSERT_TRUE(player.initialize(config));
    size_t initMemory = getCurrentMemoryUsage();
    
    player.play();
    std::this_thread::sleep_for(std::chrono::seconds(30));
    
    size_t playingMemory = getCurrentMemoryUsage();
    
    player.stop();
    size_t stoppedMemory = getCurrentMemoryUsage();
    
    // 验证内存不持续增长（无泄漏）
    EXPECT_LT(stoppedMemory - initialMemory, 50 * 1024 * 1024)
        << "可能存在内存泄漏";
}
```

---

### AI 推理性能测试

```cpp
TEST(PerformanceTests, AIInferenceThroughput) {
    MediaPlayer player;
    MediaPlayerConfig config;
    config.mediaPath = "test_video.mp4";
    config.enableAI = true;  // 启用 AI
    
    ASSERT_TRUE(player.initialize(config));
    
    // 统计 AI 推理频率
    int inferenceCount = 0;
    player.registerClassificationCallback([&](const auto&) {
        inferenceCount++;
    });
    
    player.play();
    auto startTime = std::chrono::steady_clock::now();
    std::this_thread::sleep_for(std::chrono::seconds(10));
    player.stop();
    auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::steady_clock::now() - startTime);
    
    double inferenceHz = inferenceCount / (double)elapsed.count();
    
    // 验证：AI 推理频率在 15-30 fps 范围内（动态跳帧）
    EXPECT_GE(inferenceHz, 15);
    EXPECT_LE(inferenceHz, 30);
}
```

---

## 回归测试

### 兼容性测试

**目标**：验证对多种格式和编码的支持

| 文件格式 | 视频编码 | 音频编码 | 分辨率 | 帧率 | 测试用例 |
|---------|---------|---------|--------|------|---------|
| MP4 | H.264 | AAC | 1080p | 30fps | regression_h264_aac |
| MP4 | H.265 | AAC | 1080p | 30fps | regression_h265_aac |
| MKV | VP9 | Vorbis | 720p | 60fps | regression_vp9_vorbis |
| MOV | ProRes | PCM | 2K | 24fps | regression_prores_pcm |
| WebM | VP8 | Opus | 480p | 24fps | regression_vp8_opus |

```cpp
TEST(RegressionTests, FormatCompatibility) {
    std::vector<std::pair<std::string, std::string>> testCases = {
        {"test_h264_aac.mp4", "H.264/AAC"},
        {"test_h265_aac.mp4", "H.265/AAC"},
        // ... 更多格式
    };
    
    for (const auto& [filePath, description] : testCases) {
        SCOPED_TRACE("Testing: " + description);
        
        MediaPlayer player;
        MediaPlayerConfig config;
        config.mediaPath = filePath;
        
        if (!player.initialize(config)) {
            GTEST_SKIP() << description << " 不支持";
        }
        
        player.play();
        std::this_thread::sleep_for(std::chrono::seconds(2));
        
        // 验证基本功能
        EXPECT_TRUE(player.isPlaying());
        EXPECT_GT(player.getCurrentTimestampUs(), 0);
        
        player.stop();
    }
}
```

---

### 崩溃和异常处理测试

```cpp
TEST(RegressionTests, ExceptionHandling) {
    MediaPlayer player;
    
    // 测试 1：无效文件路径
    MediaPlayerConfig config;
    config.mediaPath = "/nonexistent/file.mp4";
    EXPECT_FALSE(player.initialize(config))
        << "应该正确处理不存在的文件";
    
    // 测试 2：无效的 Seek 时间
    config.mediaPath = "valid_video.mp4";
    ASSERT_TRUE(player.initialize(config));
    
    int64_t duration = player.getDurationUs();
    EXPECT_FALSE(player.seek(duration + 1000000))
        << "应该拒绝超过文件时长的 Seek";
    
    // 测试 3：多次初始化
    EXPECT_TRUE(player.initialize(config));
    EXPECT_TRUE(player.initialize(config))
        << "应该支持多次初始化";
    
    player.stop();
}
```

---

## 测试数据

### 准备测试视频

**使用 FFmpeg 生成测试视频**：

```bash
# 生成纯红色 30fps 1080p H.264 视频（60 秒）
ffmpeg -f lavfi -i color=c=red:s=1920x1080:d=60 \
       -c:v libx264 -pix_fmt yuv420p -r 30 \
       test_red_h264_1080p_30fps.mp4

# 生成带正弦波音频的视频
ffmpeg -f lavfi -i color=c=blue:s=1920x1080:d=30 \
       -f lavfi -i sine=f=1000:d=30 \
       -c:v libx264 -c:a aac \
       test_sine_1000hz.mp4

# 生成 H.265 视频
ffmpeg -f lavfi -i color=c=green:s=1920x1080:d=30 \
       -c:v libx265 -pix_fmt yuv420p \
       test_green_h265.mp4

# 生成用于唇同步测试的视频
# （需要包含清晰的音视频内容，如演讲视频）
```

**测试视频检查清单**：

- [ ] 单音频 MP3 文件
- [ ] 单视频 MP4 文件（H.264）
- [ ] 单视频 MP4 文件（H.265）
- [ ] 音视频同步测试文件（已知的唇同步视频）
- [ ] 不同分辨率（480p, 720p, 1080p, 2K, 4K）
- [ ] 不同帧率（24fps, 30fps, 60fps）
- [ ] 损坏的文件（用于异常处理测试）

---

## CI/CD 集成

### GitHub Actions 示例

**文件**：`.github/workflows/test.yml`

```yaml
name: Tests

on: [push, pull_request]

jobs:
  test:
    runs-on: macos-latest
    
    steps:
      - uses: actions/checkout@v3
      
      - name: Install dependencies
        run: |
          brew install cmake ffmpeg
      
      - name: Build
        run: |
          mkdir build && cd build
          cmake -DCMAKE_BUILD_TYPE=Release ..
          cmake --build . -j 4
      
      - name: Run tests
        run: |
          cd build
          ctest --output-on-failure --timeout 300
      
      - name: Upload test results
        if: always()
        uses: actions/upload-artifact@v3
        with:
          name: test-results
          path: build/Testing/
```

---

### 本地测试检查清单

在提交前运行：

```bash
#!/bin/bash
# pre-commit-test.sh

cd build

echo "===== 单元测试 ====="
ctest -R "Unit" --output-on-failure || exit 1

echo ""
echo "===== 集成测试 ====="
ctest -R "Integration" --output-on-failure || exit 1

echo ""
echo "===== 性能测试 ====="
ctest -R "Performance" --output-on-failure || exit 1

echo ""
echo "✅ 所有测试通过"
```

---

## 调试测试失败

### 运行单个测试

```bash
# 运行特定测试套件
ctest -R "TimestampMonotonicity" --output-on-failure

# 使用 GTest 过滤器
./AIAnalyzerPlayerTests --gtest_filter="FFmpegVideoDecoderTests.TimestampMonotonicity"

# 启用 GDB 调试
gdb ./AIAnalyzerPlayerTests
(gdb) run --gtest_filter="..."
```

### 查看详细输出

```bash
# 详细输出
ctest --output-on-failure --verbose

# 只显示失败的测试
ctest --output-on-failure | grep FAILED

# 查看测试日志
tail -f build/Testing/Temporary/LastTest.log
```

---

## 性能基准报告

生成定期报告，对标历史数据：

```cpp
// generate_benchmark_report.cpp
#include <fstream>
#include <chrono>

void generateBenchmarkReport(const std::string& outputFile) {
    std::ofstream report(outputFile);
    report << "# 性能基准报告\n";
    report << "时间: " << getCurrentTimestamp() << "\n\n";
    
    // 运行基准测试
    auto renderTime = benchmarkRenderFrame();
    auto inferenceTime = benchmarkAIInference();
    auto syncError = benchmarkSyncAccuracy();
    
    report << "| 指标 | 值 |\n";
    report << "|------|-----|\n";
    report << "| 单帧渲染 | " << renderTime << " ms |\n";
    report << "| AI 推理 | " << inferenceTime << " ms |\n";
    report << "| 音视频延迟 | " << syncError << " ms |\n";
    report << "\n";
}
```

---

## 常见问题

**Q: 为什么测试经常超时？**
A: 检查 CMakeLists.txt 中的 TIMEOUT 设置，或在命令行指定：`ctest --timeout 300`

**Q: 如何并行运行测试？**
A: `ctest -j 4 --output-on-failure`

**Q: 测试中如何模拟真实的视频文件？**
A: 使用 `FFmpeg 编程接口` 或预生成的测试视频文件

**Q: 内存泄漏检测？**
A: 使用 Valgrind（Linux）或 Instruments（macOS）

---

## 参考资源

- [Google Test 文档](https://github.com/google/googletest)
- [CMake CTest 手册](https://cmake.org/cmake/help/latest/module/CTest.html)
- [FFmpeg 文档](https://ffmpeg.org/documentation.html)

