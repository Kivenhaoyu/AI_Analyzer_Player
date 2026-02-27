# API 参考文档

## 目录

1. [公共 API](#公共-api)
2. [核心接口](#核心接口)
3. [平台特定 API](#平台特定-api)
4. [枚举与常量](#枚举与常量)
5. [错误码](#错误码)
6. [代码示例](#代码示例)

---

## 公共 API

### MediaPlayer

**文件**：`src/player/MediaPlayer.h`

主要的播放器类，提供视频播放控制接口。

#### 构造与析构

```cpp
class MediaPlayer {
public:
    MediaPlayer();
    ~MediaPlayer();
    
    // 禁止拷贝
    MediaPlayer(const MediaPlayer&) = delete;
    MediaPlayer& operator=(const MediaPlayer&) = delete;
};
```

#### 初始化

```cpp
bool initialize(const MediaPlayerConfig& config);
```

**参数**：
- `config.mediaPath`：视频文件路径
- `config.nativeView`：macOS NSView 指针（macOS 平台）
- `config.renderConfig`：渲染配置（分辨率、格式等）

**返回值**：
- `true`：初始化成功
- `false`：初始化失败（查看日志获取详细信息）

**异常**：无

**示例**：
```cpp
MediaPlayer player;
MediaPlayerConfig cfg;
cfg.mediaPath = "/path/to/video.mp4";
cfg.nativeView = (__bridge void*)NSView;
if (!player.initialize(cfg)) {
    LOG_ERROR("初始化失败");
}
```

#### 播放控制

##### play()

```cpp
void play();
```

**功能**：开始播放或从暂停恢复

**返回值**：无

**异常**：无

**前置条件**：已调用 `initialize()`

**示例**：
```cpp
player.play();
```

---

##### pause()

```cpp
void pause();
```

**功能**：暂停播放

**返回值**：无

**异常**：无

**示例**：
```cpp
player.pause();
```

---

##### seek(int64_t timestampUs)

```cpp
bool seek(int64_t timestampUs);
```

**功能**：跳转到指定时间戳

**参数**：
- `timestampUs`：目标时间戳（单位：微秒）

**返回值**：
- `true`：跳转成功
- `false`：跳转失败（超出范围或解码错误）

**异常**：无

**注意**：
- 时间戳单位为**微秒**（1秒 = 1,000,000 微秒）
- 对于无效的时间戳，会自动调整到最近的有效关键帧
- Seek 操作是异步的，可能需要 50-200ms 完成

**示例**：
```cpp
// 跳转到 10 秒
player.seek(10 * 1000000);

// 跳转到 30.5 秒
player.seek(30500000);
```

---

##### stop()

```cpp
void stop();
```

**功能**：停止播放并释放资源

**返回值**：无

**异常**：无

**示例**：
```cpp
player.stop();
```

---

#### 查询接口

##### isPlaying()

```cpp
bool isPlaying() const;
```

**功能**：查询播放器是否正在播放

**返回值**：
- `true`：正在播放
- `false`：已停止或暂停

**异常**：无

---

##### getCurrentTimestampUs()

```cpp
int64_t getCurrentTimestampUs() const;
```

**功能**：获取当前播放位置（主时钟）

**返回值**：当前时间戳（单位：微秒）

**异常**：无

**说明**：
- 返回的时间戳基于以下优先级：
  1. 音频输出实际播放位置（如果音频有效）
  2. 视频帧时间戳 + 系统时钟（音频不可用时）

**示例**：
```cpp
int64_t nowUs = player.getCurrentTimestampUs();
double nowSeconds = nowUs / 1000000.0;
printf("当前播放时间: %.2f 秒\n", nowSeconds);
```

---

##### getDurationUs()

```cpp
int64_t getDurationUs() const;
```

**功能**：获取媒体总时长

**返回值**：总时长（单位：微秒）

**异常**：无

**返回值为 0 的情况**：
- 尚未初始化
- 直播流（无固定时长）

---

##### getFrameRate()

```cpp
double getFrameRate() const;
```

**功能**：获取视频帧率

**返回值**：帧率（单位：fps）

**异常**：无

**示例**：
```cpp
double fps = player.getFrameRate();
printf("视频帧率: %.2f fps\n", fps);  // 输出：视频帧率: 29.97 fps
```

---

#### 回调注册

##### registerProgressCallback()

```cpp
using ProgressCallback = std::function<void(int64_t currentTimeUs, int64_t durationUs)>;

void registerProgressCallback(ProgressCallback callback);
```

**功能**：注册播放进度回调

**参数**：
- `callback`：进度回调函数
  - `currentTimeUs`：当前播放时间（微秒）
  - `durationUs`：总时长（微秒）

**调用频率**：约 30Hz（每 33ms 一次）

**异常**：无

**示例**：
```cpp
player.registerProgressCallback([](int64_t cur, int64_t dur) {
    double percent = (double)cur / dur * 100;
    printf("进度: %.1f%%\n", percent);
});
```

---

##### registerClassificationCallback()

```cpp
using ClassificationCallback = 
    std::function<void(const std::vector<Classification>&)>;

void registerClassificationCallback(ClassificationCallback callback);
```

**功能**：注册 AI 分类结果回调

**参数**：
- `callback`：分类结果回调函数
  - 传入 Top-K 分类结果（默认 Top-1）

**调用频率**：
- 根据动态跳帧策略，通常 20-30Hz
- 当视频队列堆积时会自动跳帧

**异常**：无

**数据结构**：
```cpp
struct Classification {
    uint32_t classId;           // 分类 ID
    float confidence;           // 置信度（0.0-1.0）
    std::string className;      // 分类名称
};
```

**示例**：
```cpp
player.registerClassificationCallback([](const auto& results) {
    if (!results.empty()) {
        const auto& top1 = results[0];
        printf("检测到: %s (%.2f)\n", 
               top1.className.c_str(), 
               top1.confidence);
    }
});
```

---

### MediaPlayerConfig

**文件**：`src/player/MediaPlayer.h`

播放器配置结构体。

```cpp
struct MediaPlayerConfig {
    std::string mediaPath;           // 视频文件路径（绝对路径）
    void* nativeView;                // 平台特定的视图对象指针
    RenderConfig renderConfig;       // 渲染配置
    std::string modelPath;           // AI 模型路径（可选）
    bool enableAI = true;            // 是否启用 AI 推理
    bool hardwareDecodePreferred = true;  // 优先使用硬件解码
};
```

**字段说明**：

| 字段 | 类型 | 必填 | 说明 |
|------|------|------|------|
| `mediaPath` | string | ✓ | 视频文件完整路径，必须存在 |
| `nativeView` | void* | ✓ | macOS: NSView 指针；其他平台: SDL_Window* |
| `renderConfig` | struct | ✓ | 渲染相关配置 |
| `modelPath` | string | ✗ | AI 模型文件路径，留空时使用默认模型 |
| `enableAI` | bool | ✗ | 默认 true，设置 false 禁用 AI 推理 |
| `hardwareDecodePreferred` | bool | ✗ | 默认 true，优先用 VideoToolbox（macOS） |

---

### RenderConfig

**文件**：`src/platform/macos/MetalRenderer.h`

```cpp
struct RenderConfig {
    uint32_t displayWidth;       // 显示宽度（像素）
    uint32_t displayHeight;      // 显示高度（像素）
    void* nativeView;            // NSView 指针
    bool enableVSync = true;     // 启用垂直同步
};
```

---

## 核心接口

### IVideoDecoder

**文件**：`src/core/interfaces/IVideoDecoder.h`

视频解码器抽象接口。

```cpp
class IVideoDecoder {
public:
    virtual ~IVideoDecoder() = default;
    
    // 初始化解码器
    virtual bool initialize(const AVCodecParameters* codecParams) = 0;
    
    // 解码单个 AVPacket
    virtual bool decode(const AVPacket* packet, VideoFrame& outFrame) = 0;
    
    // 刷新解码器（Seek 时调用）
    virtual void flush() = 0;
};
```

#### 实现类

**FFmpegVideoDecoder**（软解，跨平台）
- 文件：`src/core/decoder/FFmpegVideoDecoder.h`
- 支持格式：H.264, H.265, VP8, VP9 等（FFmpeg 支持的所有格式）

**VideoToolboxDecoder**（硬解，macOS only）
- 文件：`src/platform/macos/VideoToolboxDecoder.h`
- 支持格式：H.264, H.265（macOS 特定硬解码）

---

### IAudioDecoder

**文件**：`src/core/interfaces/IAudioDecoder.h`

```cpp
class IAudioDecoder {
public:
    virtual ~IAudioDecoder() = default;
    
    virtual bool initialize(const AVCodecParameters* codecParams) = 0;
    
    // frame 可能包含多个采样点，调用者需要处理可变长度
    virtual bool decode(const AVPacket* packet, AudioBuffer& outBuffer) = 0;
    
    virtual void flush() = 0;
};
```

---

### IAudioOutput

**文件**：`src/core/interfaces/IAudioOutput.h`

```cpp
class IAudioOutput {
public:
    virtual ~IAudioOutput() = default;
    
    virtual bool initialize(const AudioFormat& format) = 0;
    
    virtual bool enqueue(const AudioBuffer& buffer) = 0;
    
    // 获取当前音频输出的实际播放时间戳
    virtual int64_t getPlaybackTimestampUs() const = 0;
    
    virtual bool isActive() const = 0;
    
    virtual void pause() = 0;
    virtual void resume() = 0;
    virtual void flush() = 0;
};
```

**关键方法说明**：

##### getPlaybackTimestampUs()

返回音频设备**实际播放的位置**时间戳，而非仅解码位置。

**精度**：± 10ms（取决于设备驱动）

**用途**：作为主时钟源用于音视频同步

---

### IVideoRenderer

**文件**：`src/core/interfaces/IVideoRenderer.h`

```cpp
class IVideoRenderer {
public:
    virtual ~IVideoRenderer() = default;
    
    virtual bool initialize(const RenderConfig& config) = 0;
    
    virtual bool renderFrame(const VideoFrame& frame,
                            const std::vector<Classification>& classifications) = 0;
    
    virtual void resize(int width, int height) = 0;
    virtual void destroy() = 0;
};
```

**实现类**：

**MetalRenderer**（macOS）
- 文件：`src/platform/macos/MetalRenderer.h`
- 特性：
  - GPU 加速（Metal 3+）
  - VSync 同步
  - 零复制 CVPixelBuffer 纹理映射

---

## 平台特定 API

### CoreAudioOutput（macOS）

**文件**：`src/platform/macos/CoreAudioOutput.h`

```cpp
class CoreAudioOutput : public IAudioOutput {
public:
    // 从 IAudioOutput 继承所有接口
    
    // 平台特定方法（高级用户）
    AudioQueueRef getAudioQueue() const;
};
```

**特性**：
- 低延迟（约 42ms 缓冲）
- 精确时间戳追踪
- 自动采样率转换（如需要）

---

### VideoToolboxDecoder（macOS）

**文件**：`src/platform/macos/VideoToolboxDecoder.h`

```cpp
class VideoToolboxDecoder : public IVideoDecoder {
public:
    // 从 IVideoDecoder 继承所有接口
    
    // 平台特定查询
    VTDecoderSessionRef getDecoderSession() const;
};
```

**特性**：
- 硬件加速（H.264/H.265）
- 低功耗（相比软解节省 50% CPU）
- 自动帧率适配

---

### MetalRenderer（macOS）

**文件**：`src/platform/macos/MetalRenderer.h`

```cpp
class MetalRenderer : public IVideoRenderer {
public:
    // 从 IVideoRenderer 继承所有接口
    
    // 平台特定方法
    id<MTLTexture> getLastRenderedTexture() const;
};
```

**性能参数**：
- 单帧渲染时间：2-4ms @ 1080p
- 支持分辨率：480p ~ 4K
- VSync 延迟：0-16.67ms（取决于刷新率）

---

## 枚举与常量

### MediaState

```cpp
enum class MediaState {
    IDLE = 0,        // 空闲状态
    INITIALIZING,    // 初始化中
    PLAYING,         // 播放中
    PAUSED,          // 暂停
    STOPPED,         // 已停止
    ERROR            // 错误状态
};
```

---

### AudioFormat

```cpp
struct AudioFormat {
    uint32_t sampleRate;        // 采样率（Hz）
    uint32_t channels;          // 声道数
    uint32_t bitsPerSample;     // 位深（8, 16, 24, 32）
    
    enum class SampleFormat {
        UNSIGNED_8BIT,
        SIGNED_16BIT,
        SIGNED_24BIT,
        SIGNED_32BIT,
        FLOAT_32BIT
    } sampleFormat;
};
```

---

### VideoFrame

```cpp
struct VideoFrame {
    uint8_t* rgbData;              // RGB24 格式像素数据（平面）
    size_t width;                  // 帧宽度（像素）
    size_t height;                 // 帧高度（像素）
    int64_t pts;                   // 时间戳（微秒）
    CVPixelBufferRef cvPixelBuffer;// macOS CVPixelBuffer（如果可用）
};
```

---

### AudioBuffer

```cpp
struct AudioBuffer {
    float* samples;                // PCM 采样数据（浮点，[-1.0, 1.0]）
    size_t sampleCount;            // 采样数
    int64_t pts;                   // 时间戳（微秒）
};
```

---

### Classification

```cpp
struct Classification {
    uint32_t classId;              // 分类 ID
    float confidence;              // 置信度（0.0-1.0）
    std::string className;         // 分类名称
};
```

---

## 错误码

### 初始化错误

| 错误 | 说明 | 解决方案 |
|------|------|---------|
| `文件不存在` | 视频路径错误 | 检查文件路径和权限 |
| `无效的容器格式` | 不支持的媒体格式 | 使用 ffmpeg 转码 |
| `无可用解码器` | 视频编码格式不支持 | 检查编码格式，更新 FFmpeg |
| `初始化渲染失败` | Metal/OpenGL 初始化失败 | 更新显卡驱动或切换渲染器 |

### 运行时错误

| 错误 | 说明 | 解决方案 |
|------|------|---------|
| `Seek 超出范围` | 请求的时间戳超出媒体时长 | 验证时间戳范围 |
| `解码超时` | 解码耗时过长（可能是格式问题） | 检查视频文件完整性 |
| `音频输出失败` | CoreAudio 初始化失败 | 检查系统音频设置 |

---

## 代码示例

### 示例 1：基本播放

```cpp
#include "player/MediaPlayer.h"

int main() {
    MediaPlayer player;
    
    // 配置
    MediaPlayerConfig config;
    config.mediaPath = "/path/to/video.mp4";
    config.nativeView = cocoaView;
    config.renderConfig.displayWidth = 1920;
    config.renderConfig.displayHeight = 1080;
    
    // 初始化
    if (!player.initialize(config)) {
        fprintf(stderr, "初始化失败\n");
        return 1;
    }
    
    // 注册进度回调
    player.registerProgressCallback([](int64_t cur, int64_t dur) {
        printf("进度: %.1f%%\n", (double)cur / dur * 100);
    });
    
    // 播放
    player.play();
    
    // ... 保持应用运行
    sleep(1000);
    
    return 0;
}
```

---

### 示例 2：使用 AI 分类结果

```cpp
player.registerClassificationCallback([](const auto& results) {
    if (results.empty()) return;
    
    const auto& top1 = results[0];
    
    if (top1.confidence > 0.8) {
        printf("高置信度分类: %s (%.2f%%)\n",
               top1.className.c_str(),
               top1.confidence * 100);
    }
});

player.play();
```

---

### 示例 3：Seek 操作

```cpp
// 获取视频总时长
int64_t durationUs = player.getDurationUs();

// 跳转到 50% 进度
int64_t targetUs = durationUs / 2;
if (player.seek(targetUs)) {
    printf("Seek 成功\n");
} else {
    printf("Seek 失败\n");
}
```

---

### 示例 4：直接使用解码器接口

```cpp
#include "core/decoder/FFmpegVideoDecoder.h"

// 创建解码器
auto decoder = std::make_unique<FFmpegVideoDecoder>();

// 初始化（需要 AVCodecParameters）
if (!decoder->initialize(codecParams)) {
    return false;
}

// 解码
VideoFrame frame;
while (demuxer.readPacket(packet)) {
    if (decoder->decode(packet, frame)) {
        // 处理 frame
        printf("解码帧: %ldx%ld @ %ld us\n",
               frame.width, frame.height, frame.pts);
    }
}

// Seek 时刷新
decoder->flush();
```

---

## 常见问题

**Q: API 是否线程安全？**
A: 否。所有 API 调用必须来自同一线程（通常是主线程）。内部的音视频线程由播放器管理。

**Q: 可以同时打开多个播放器吗？**
A: 可以，但需要为每个播放器分配独立的渲染窗口和资源。

**Q: 支持哪些视频格式？**
A: 取决于 FFmpeg 编译选项和硬件支持：
- **硬解（VideoToolbox）**：H.264, H.265
- **软解（FFmpeg）**：H.264, H.265, VP8, VP9, AV1 等

**Q: 时间戳精度是多少？**
A: 微秒级（±10ms 对于音频主时钟，±30ms 对于视频主时钟）

---

## 版本历史

| 版本 | 日期 | 变化 |
|------|------|------|
| 1.0 | 2026-02-27 | 初始版本 |

---

**文档维护**：如有疑问，请查阅源代码注释或提交 Issue。
