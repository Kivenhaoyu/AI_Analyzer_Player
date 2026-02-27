# 项目架构文档

## 设计理念

AI Analyzer Player 采用**低耦合跨平台架构**设计，将平台无关的业务逻辑与平台特定的实现完全分离。

## 核心原则

### 1. 依赖倒置原则

高层模块不依赖低层模块，两者都依赖抽象接口。

```cpp
// ❌ 错误：直接依赖具体实现
class MediaPlayer {
    VideoToolboxDecoder decoder;  // 绑定到macOS
};

// ✅ 正确：依赖抽象接口
class MediaPlayer {
    std::unique_ptr<IVideoDecoder> decoder;  // 平台无关
};
```

### 2. 接口隔离原则

每个接口只包含必要的方法，避免上帝接口。

```cpp
// 分离的接口
class IVideoDecoder { ... };
class IAudioOutput { ... };
class IVideoRenderer { ... };

// 而非一个大而全的IMediaPlatform接口
```

### 3. 工厂模式

通过工厂创建平台特定对象，隐藏实现细节。

```cpp
// 平台工厂
auto factory = createPlatformFactory();  // 自动选择平台

// 创建对象（调用者不关心具体类型）
auto decoder = factory->createHardwareDecoder();
auto renderer = factory->createRenderer(view);
```

## 模块详解

### 核心层 (src/core/)

#### 1. FFmpegDemuxer - 解封装器

**职责**：
- 打开视频文件
- 解析容器格式
- 分离音视频流
- 提取元数据（时长、分辨率、帧率）

**接口**：
```cpp
bool open(const std::string& filePath);
bool readPacket(AVPacket* packet);
bool seek(int64_t timestampUs);
```

**跨平台**：✅ 100%跨平台（基于FFmpeg）

#### 2. DecoderManager - 解码管理器

**职责**：
- 管理硬件和软件解码器
- 硬解失败自动切换软解
- 统一解码接口

**策略**：
1. 尝试硬件解码器
2. 失败时打印日志
3. 切换到软件解码器
4. 重试当前数据包

**跨平台**：✅ 100%跨平台（逻辑）

#### 3. ONNXInferenceEngine - AI推理引擎

**职责**：
- 加载ONNX模型
- 图像预处理（resize + 归一化）
- 执行推理
- 解析Top-K结果

**性能优化**：
- 预分配输入tensor缓冲区
- 多线程推理（ONNX Runtime配置）
- 批处理支持（可选）

**跨平台**：✅ 100%跨平台（ONNX Runtime + OpenCV）

#### 4. FrameSampler - 跳帧采样器

**职责**：
- 控制AI推理频率
- 根据CPU占用动态调整
- 统计推理率

**算法**：
```
if CPU > 75%:
    skipInterval += 1  (最大8)
elif CPU < 50%:
    skipInterval -= 1  (最小1)
```

**跨平台**：✅ 100%跨平台

### 平台层 (src/platform/macos/)

#### 1. VideoToolboxDecoder - 硬件解码器

**职责**：
- H.264/H.265硬件解码
- 输出CVPixelBuffer（零拷贝）
- 异步解码

**优势**：
- CPU占用降低60-80%
- 直接输出GPU可用格式
- Apple芯片优化

**局限**：
- 仅支持特定编码格式
- macOS专属

#### 2. MetalRenderer - GPU渲染器

**职责**：
- 接收CVPixelBuffer
- Metal纹理转换（零拷贝）
- 渲染视频帧
- 叠加AI结果

**管道**：
```
CVPixelBuffer → CVMetalTexture → MTLTexture → 渲染
```

**性能**：
- VSync同步（60fps）
- 三缓冲机制
- GPU加速

#### 3. CoreAudioOutput - 音频输出

**职责**：
- 低延迟音频输出
- 缓冲队列管理
- 音量控制

**延迟**：
- 典型延迟：5-10ms
- 可查询实际延迟

### UI层 (src/app/macos/)

#### 1. PlayerWindow - 主窗口

**组成**：
- MetalVideoView（视频显示）
- 控制面板（按钮、进度条）

**交互**：
- 文件选择 → NSOpenPanel
- 播放控制 → MediaPlayer
- 进度跳转 → seek操作

#### 2. MetalVideoView - 视频视图

**职责**：
- 承载Metal渲染层
- 接收用户交互
- 桥接C++播放器和Objective-C UI

## 数据流详解

### 视频播放流程

```
1. 用户选择文件
   ↓
2. FFmpegDemuxer打开文件
   ↓
3. 创建解码器（VideoToolbox或FFmpeg）
   ↓
4. 循环读取数据包
   ↓
5. 解码器解码 → VideoFrame
   ↓
6. FrameSampler判断是否推理
   ↓
7a. 需要推理 → ONNXEngine → 分类结果
7b. 跳过推理 → 复用上次结果
   ↓
8. Metal渲染（视频帧 + AI结果）
   ↓
9. 呈现到屏幕
```

### 线程模型

| 线程 | 职责 | 优先级 |
|------|------|--------|
| 主线程 | UI交互、Metal渲染 | 高 |
| 解封装线程 | 读取文件、分离流 | 中 |
| 视频解码线程 | VideoToolbox/FFmpeg解码 | 高 |
| 音频解码线程 | 音频解码 | 中 |
| AI推理线程池 | ONNX推理（2个线程） | 低 |

### 同步机制

**音画同步策略**：
- 以音频PTS为基准
- 视频根据音频时钟调整
- 允许误差：±50ms

**AI结果同步**：
- AI结果附带帧时间戳
- 渲染时匹配最近的结果
- 匹配窗口：±2帧

#### 时间戳与主时钟

**时间戳单位与载体**：
- 时间戳统一使用微秒（$AV\_TIME\_BASE$）。
- 音频时间戳来自 `AudioBuffer::pts`，视频时间戳来自 `VideoFrame::pts`。
- 参见 [include/player/types/AudioBuffer.h](include/player/types/AudioBuffer.h) 与 [include/player/types/VideoFrame.h](include/player/types/VideoFrame.h)。

**解码侧时间戳生成**：
- 软解视频：优先使用 `best_effort_timestamp`，按 `time_base` 换算为微秒，保证单调递增。
    - 实现在 [src/core/decoder/FFmpegVideoDecoder.cpp](src/core/decoder/FFmpegVideoDecoder.cpp) 的 `FFmpegVideoDecoder::decode()`。
- 软解音频：按 `time_base` 将 `AVFrame::pts` 换算为微秒写入 `AudioBuffer::pts`。
    - 实现在 [src/core/decoder/FFmpegAudioDecoder.cpp](src/core/decoder/FFmpegAudioDecoder.cpp) 的 `FFmpegAudioDecoder::decode()`。
- 硬解视频：`VideoToolboxDecoder` 以包的 `pts/dts` 与 `timeBase_` 生成 `CMTime`，回调中转为微秒写入 `VideoFrame::pts`。
    - 实现在 [src/platform/macos/VideoToolboxDecoder.mm](src/platform/macos/VideoToolboxDecoder.mm) 的 `VideoToolboxDecoder::decode()` 与 `decompressionOutputCallback()`。

**主时钟选择**：
- 有音频且输出活跃：使用音频播放时钟 `getPlaybackTimestampUs() - getOutputLatency()`，并提供短暂保持窗口以减少主时钟抖动。
- 无可用音频：退回视频时钟，首帧 `pts` 作为基准，后续用单调时钟推进。
- 实现在 [src/core/MediaPlayer.cpp](src/core/MediaPlayer.cpp) 的 `MediaPlayer::getMainClockUs()`。

**三种文件类型策略**：
- 单音频：主时钟 = 音频播放时钟；进度回调基于主时钟。
- 单视频：主时钟 = 视频时钟；渲染依据 `VideoFrame::pts` 对齐。
- 音视频：主时钟 = 音频播放时钟；视频按主时钟对齐并执行丢帧/等待策略。

**渲染对齐与丢帧**：
- 对齐窗口、最大等待与丢帧阈值集中在渲染线程中控制。
- 逻辑实现在 [src/core/MediaPlayer.cpp](src/core/MediaPlayer.cpp) 的 `MediaPlayer::renderThread()`。

**Seek 时间戳换算**：
- 进度 → 微秒 → 流时间基由 `FFmpegDemuxer::seek()` 处理。
- 调用路径在 [src/core/MediaPlayer.cpp](src/core/MediaPlayer.cpp) 的 `MediaPlayer::seek()`。

## 内存管理

### 零拷贝技术

**VideoToolbox → Metal**：
```
CVPixelBuffer（共享内存）
    ↓
CVMetalTexture（GPU映射）
    ↓
Metal渲染（无CPU拷贝）
```

### 对象池

**FramePool**：
- 预分配VideoFrame对象
- 避免频繁malloc/free
- 减少内存碎片

### 智能指针

- `std::unique_ptr` - 独占所有权
- `std::shared_ptr` - 共享所有权（帧数据）
- `std::weak_ptr` - 观察者模式

## 错误处理

### 分层错误处理

1. **平台层**：返回详细错误码和消息
2. **核心层**：记录日志 + 尝试恢复
3. **UI层**：显示用户友好提示

### 错误恢复策略

| 错误 | 策略 |
|------|------|
| 硬解失败 | 自动切换软解 |
| 文件损坏 | 跳过损坏帧 |
| AI推理失败 | 跳过该帧，继续播放 |
| 内存不足 | 清理缓存，降低缓冲 |

## 扩展指南

### 添加新平台

1. **实现平台接口**：
```cpp
class WindowsPlatformFactory : public IPlatformFactory {
    std::unique_ptr<IVideoDecoder> createHardwareDecoder() override {
        return std::make_unique<D3D11VADecoder>();
    }
    // ...
};
```

2. **实现平台特定类**：
- `D3D11VADecoder` - DirectX硬解
- `D3D11Renderer` - DirectX渲染
- `WASAPIAudioOutput` - Windows音频

3. **更新CMake**：
```cmake
if(WIN32)
    set(PLATFORM_SOURCES
        src/platform/windows/D3D11VADecoder.cpp
        src/platform/windows/D3D11Renderer.cpp
        src/platform/windows/WASAPIAudioOutput.cpp
    )
endif()
```

### 添加新AI模型

1. **转换为ONNX格式**
2. **实现预处理逻辑**
3. **实现后处理逻辑**
4. **更新ONNXInferenceEngine**

## 性能调优

### CPU占用分析

| 模块 | CPU占用 | 优化方法 |
|------|---------|---------|
| 解封装 | 2-5% | 异步读取 |
| 硬解 | 5-15% | VideoToolbox |
| 软解 | 40-70% | 多线程 + SIMD |
| AI推理 | 15-30% | 跳帧 + 批处理 |
| 渲染 | 5-10% | GPU加速 |

### 内存占用优化

- 视频缓冲：限制20帧
- 音频缓冲：限制3秒
- AI结果缓存：限制50帧
- 总内存：< 200MB

## 测试策略

### 单元测试

- 每个核心模块独立测试
- Mock平台接口
- 覆盖率 > 80%

#### 时间戳与同步测试（建议）
- 软解视频时间戳单调性：验证 `VideoFrame::pts` 单调递增（覆盖 `FFmpegVideoDecoder::decode()`）。
- 软解音频时间戳换算：验证 `AudioBuffer::pts` 的微秒换算与连续性（覆盖 `FFmpegAudioDecoder::decode()`）。
- 主时钟选择：音频活跃时优先音频时钟，无音频时退回视频时钟（覆盖 `MediaPlayer::getMainClockUs()`）。
- 单音频进度单调性：仅音频流时 `progressCallback_` 单调递增。
- 单视频对齐策略：仅视频流时按 `VideoFrame::pts` 对齐，过晚触发丢帧。
- 音视频同步：$|videoPts - audioClock|$ 在对齐窗口内，超出阈值触发丢帧。

### 集成测试

- 完整播放流程
- 错误恢复测试
- 内存泄漏检测

### 性能测试

- 不同分辨率基准
- CPU/内存监控
- 帧率稳定性

---

**本文档持续更新中...**
