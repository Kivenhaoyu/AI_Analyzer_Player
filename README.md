# AI Analyzer Player

一个集成AI分析的跨平台视频播放器，支持实时目标检测和分类。

## 项目特性

✅ **跨平台架构设计** - 核心代码100%平台无关，便于扩展到Windows/Linux  
✅ **硬件加速** - macOS使用VideoToolbox硬解码 + Metal渲染  
✅ **AI实时分析** - 集成ONNX Runtime，支持MobileNetV2分类  
✅ **智能跳帧** - 动态调整AI推理频率，保证流畅播放  
✅ **原生UI** - macOS使用AppKit原生界面  

## 技术栈

### 核心（跨平台）
- **C++ 17** - 核心业务逻辑
- **FFmpeg 60.3.100** - 解封装和软解码
- **ONNX Runtime 1.23.1** - AI推理引擎
- **OpenCV 4.6.0** - 图像预处理

### macOS平台
- **VideoToolbox** - H.264/H.265硬件解码
- **Metal** - GPU加速渲染
- **CoreAudio** - 低延迟音频输出
- **AppKit/Cocoa** - 原生UI

## 项目结构

```
AI_Analyzer_Player/
├── lib/                    # 第三方依赖库
│   ├── ffmpeg/            # FFmpeg静态库
│   ├── onnxruntime/       # ONNX Runtime
│   ├── opencv/            # OpenCV
│   └── models/            # AI模型文件
│       └── mobilenetv2-12.onnx
├── src/
│   ├── core/              # 跨平台核心代码
│   │   ├── interfaces/    # 抽象接口
│   │   ├── demuxer/       # FFmpeg解封装
│   │   ├── decoder/       # 解码器管理
│   │   ├── ai/            # ONNX AI引擎
│   │   └── pipeline/      # 数据流管道
│   ├── platform/
│   │   └── macos/         # macOS平台实现
│   │       ├── VideoToolboxDecoder.mm
│   │       ├── MetalRenderer.mm
│   │       ├── CoreAudioOutput.mm
│   │       └── MacOSPlatformFactory.mm
│   └── app/
│       └── macos/         # macOS UI
│           ├── AppDelegate.m
│           ├── PlayerWindow.m
│           └── MetalVideoView.mm
├── include/               # 公共头文件
├── CMakeLists.txt
└── README.md
```

## 构建说明

### 系统要求

- macOS 10.14 Mojave 或更高版本
- Xcode 11+ 或 CMake 3.15+
- 2019款MacBook Pro（Intel芯片）或更高配置

### 使用CMake构建

```bash
# 1. 创建构建目录
mkdir build && cd build

# 2. 生成构建文件
cmake ..

# 3. 编译
make -j8

# 4. 运行
open AIAnalyzerPlayer.app
```

### 使用Xcode构建

```bash
# 生成Xcode项目
mkdir xcode && cd xcode
cmake -G Xcode ..

# 在Xcode中打开
open AIAnalyzerPlayer.xcodeproj
```

## 使用方法

1. **打开文件** - 点击"打开文件"按钮选择视频文件（支持MP4/MOV/AVI/MKV）
2. **播放控制** - 使用播放/暂停按钮控制播放
3. **进度跳转** - 拖动进度条跳转到指定位置
4. **AI分析** - 视频播放时自动进行分类识别，结果显示在画面上

## 性能优化

### 针对2019 MacBook Pro优化

- ✅ VideoToolbox硬件解码（降低CPU占用60-80%）
- ✅ Metal GPU渲染（零拷贝CVPixelBuffer管道）
- ✅ 多线程解码（FFmpeg 4线程）
- ✅ AI动态跳帧（根据分辨率自动调整）
  - 720p: 每2-3帧推理一次
  - 1080p: 每3-4帧推理一次
  - 4K: 每6-8帧推理一次

### 硬解失败自动切换

硬件解码失败时自动切换到软解码，并打印日志：

```
[WARN] 硬件解码失败: 不支持的编码格式
[INFO] 切换到软件解码器
```

## 扩展到其他平台

### Windows（预留）
- **解码**: Media Foundation / D3D11VA
- **渲染**: DirectX 11/12
- **音频**: WASAPI
- **AI**: DirectML / ONNX Runtime

### Linux（预留）
- **解码**: VAAPI / VDPAU
- **渲染**: OpenGL / Vulkan
- **音频**: ALSA / PulseAudio
- **AI**: ONNX Runtime (CPU/CUDA)

只需实现对应平台的`IPlatformFactory`接口即可。

## 核心接口

所有平台特定代码都通过接口抽象：

```cpp
class IVideoDecoder;     // 视频解码器
class IAudioOutput;      // 音频输出
class IVideoRenderer;    // 视频渲染器
class IPlatformFactory;  // 平台工厂
```

AI引擎在core层，完全跨平台：

```cpp
class ONNXInferenceEngine;  // ONNX推理引擎
class FrameSampler;         // 跳帧采样器
```

## 依赖库版本

- **FFmpeg**: 60.3.100
- **ONNX Runtime**: 1.23.1
- **OpenCV**: 4.6.0
- **MobileNetV2**: ImageNet 1000类预训练模型
## 文档

| 文档 | 说明 |
|------|------|
| [QUICKSTART.md](QUICKSTART.md) | 快速开始指南 |
| [ARCHITECTURE.md](ARCHITECTURE.md) | 详细架构设计（包含时间戳与主时钟策略） |
| [API_REFERENCE.md](API_REFERENCE.md) | 完整 API 参考文档 |
| [PERFORMANCE_GUIDE.md](PERFORMANCE_GUIDE.md) | 性能优化指南与基准测试 |
| [TESTING_GUIDE.md](TESTING_GUIDE.md) | 测试框架与用例编写指南 |
| [IMPLEMENTATION_SUMMARY.md](IMPLEMENTATION_SUMMARY.md) | 实现总结与最近更改 |
## 许可证

本项目仅用于学习和研究目的。

## 作者

AI Analyzer Player Team

---

**注意**: 本项目使用的lib目录包含预编译的第三方库，确保路径正确配置。
