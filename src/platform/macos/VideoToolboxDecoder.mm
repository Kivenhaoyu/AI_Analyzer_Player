#import "VideoToolboxDecoder.h"
#include "player/common/Logger.h"

#include <vector>
#include <cstdint>
#include <cstring>

extern "C" {
#include <libavcodec/avcodec.h>
}

namespace player {

namespace {

size_t findStartCode(const uint8_t* data, size_t size, size_t offset, size_t& scSize) {
    for (size_t i = offset; i + 3 < size; ++i) {
        if (data[i] == 0 && data[i + 1] == 0) {
            if (data[i + 2] == 1) {
                scSize = 3;
                return i;
            }
            if (i + 3 < size && data[i + 2] == 0 && data[i + 3] == 1) {
                scSize = 4;
                return i;
            }
        }
    }
    scSize = 0;
    return static_cast<size_t>(-1);
}

bool looksLikeAnnexB(const uint8_t* data, size_t size) {
    size_t scSize = 0;
    size_t pos = findStartCode(data, size, 0, scSize);
    return pos == 0 && scSize > 0;
}

void appendLength(std::vector<uint8_t>& out, size_t length, int lengthSize) {
    for (int i = lengthSize - 1; i >= 0; --i) {
        out.push_back(static_cast<uint8_t>((length >> (8 * i)) & 0xFF));
    }
}

bool convertAnnexBToAvcc(const uint8_t* data, size_t size, int lengthSize, std::vector<uint8_t>& out) {
    size_t scSize = 0;
    size_t nalStart = findStartCode(data, size, 0, scSize);
    if (nalStart == static_cast<size_t>(-1)) {
        return false;
    }
    while (nalStart < size) {
        nalStart += scSize;
        size_t nextScSize = 0;
        size_t nextStart = findStartCode(data, size, nalStart, nextScSize);
        size_t nalEnd = (nextStart == static_cast<size_t>(-1)) ? size : nextStart;
        if (nalEnd > nalStart) {
            size_t nalSize = nalEnd - nalStart;
            appendLength(out, nalSize, lengthSize);
            out.insert(out.end(), data + nalStart, data + nalEnd);
        }
        if (nextStart == static_cast<size_t>(-1)) {
            break;
        }
        nalStart = nextStart;
        scSize = nextScSize;
    }
    return !out.empty();
}

bool parseAnnexBParameterSets(const uint8_t* data, size_t size,
                              std::vector<std::vector<uint8_t>>& vps,
                              std::vector<std::vector<uint8_t>>& sps,
                              std::vector<std::vector<uint8_t>>& pps,
                              bool isHEVC) {
    size_t scSize = 0;
    size_t nalStart = findStartCode(data, size, 0, scSize);
    if (nalStart == static_cast<size_t>(-1)) {
        return false;
    }
    while (nalStart < size) {
        nalStart += scSize;
        size_t nextScSize = 0;
        size_t nextStart = findStartCode(data, size, nalStart, nextScSize);
        size_t nalEnd = (nextStart == static_cast<size_t>(-1)) ? size : nextStart;
        if (nalEnd > nalStart) {
            const uint8_t* nal = data + nalStart;
            size_t nalSize = nalEnd - nalStart;
            if (nalSize > 0) {
                if (isHEVC) {
                    uint8_t nalType = (nal[0] >> 1) & 0x3F;
                    if (nalType == 32) {
                        vps.emplace_back(nal, nal + nalSize);
                    } else if (nalType == 33) {
                        sps.emplace_back(nal, nal + nalSize);
                    } else if (nalType == 34) {
                        pps.emplace_back(nal, nal + nalSize);
                    }
                } else {
                    uint8_t nalType = nal[0] & 0x1F;
                    if (nalType == 7) {
                        sps.emplace_back(nal, nal + nalSize);
                    } else if (nalType == 8) {
                        pps.emplace_back(nal, nal + nalSize);
                    }
                }
            }
        }
        if (nextStart == static_cast<size_t>(-1)) {
            break;
        }
        nalStart = nextStart;
        scSize = nextScSize;
    }
    if (isHEVC) {
        return !vps.empty() && !sps.empty() && !pps.empty();
    }
    return !sps.empty() && !pps.empty();
}

bool parseAvcC(const uint8_t* data, size_t size,
               std::vector<std::vector<uint8_t>>& sps,
               std::vector<std::vector<uint8_t>>& pps,
               int& nalLengthSize) {
    if (size < 7 || data[0] != 1) {
        return false;
    }
    nalLengthSize = (data[4] & 0x03) + 1;
    size_t offset = 5;
    uint8_t numSps = data[offset] & 0x1F;
    offset += 1;
    for (uint8_t i = 0; i < numSps; ++i) {
        if (offset + 2 > size) return false;
        uint16_t spsLen = (data[offset] << 8) | data[offset + 1];
        offset += 2;
        if (offset + spsLen > size) return false;
        sps.emplace_back(data + offset, data + offset + spsLen);
        offset += spsLen;
    }
    if (offset + 1 > size) return false;
    uint8_t numPps = data[offset];
    offset += 1;
    for (uint8_t i = 0; i < numPps; ++i) {
        if (offset + 2 > size) return false;
        uint16_t ppsLen = (data[offset] << 8) | data[offset + 1];
        offset += 2;
        if (offset + ppsLen > size) return false;
        pps.emplace_back(data + offset, data + offset + ppsLen);
        offset += ppsLen;
    }
    return !sps.empty() && !pps.empty();
}

bool parseHvcC(const uint8_t* data, size_t size,
               std::vector<std::vector<uint8_t>>& vps,
               std::vector<std::vector<uint8_t>>& sps,
               std::vector<std::vector<uint8_t>>& pps,
               int& nalLengthSize) {
    if (size < 23 || data[0] != 1) {
        return false;
    }
    nalLengthSize = (data[21] & 0x03) + 1;
    uint8_t numArrays = data[22];
    size_t offset = 23;
    for (uint8_t i = 0; i < numArrays; ++i) {
        if (offset + 3 > size) return false;
        uint8_t nalType = data[offset] & 0x3F;
        offset += 1;
        uint16_t numNalus = (data[offset] << 8) | data[offset + 1];
        offset += 2;
        for (uint16_t j = 0; j < numNalus; ++j) {
            if (offset + 2 > size) return false;
            uint16_t nalLen = (data[offset] << 8) | data[offset + 1];
            offset += 2;
            if (offset + nalLen > size) return false;
            const uint8_t* nal = data + offset;
            if (nalType == 32) {
                vps.emplace_back(nal, nal + nalLen);
            } else if (nalType == 33) {
                sps.emplace_back(nal, nal + nalLen);
            } else if (nalType == 34) {
                pps.emplace_back(nal, nal + nalLen);
            }
            offset += nalLen;
        }
    }
    return !vps.empty() && !sps.empty() && !pps.empty();
}

} // namespace

VideoToolboxDecoder::VideoToolboxDecoder() {
}

VideoToolboxDecoder::~VideoToolboxDecoder() {
    cleanupSession();
}

bool VideoToolboxDecoder::checkHardwareSupport(CodecType codec) {
    CMVideoCodecType vtCodecType;
    
    switch (codec) {
        case CodecType::H264:
            vtCodecType = kCMVideoCodecType_H264;
            break;
        case CodecType::H265:
            vtCodecType = kCMVideoCodecType_HEVC;
            break;
        default:
            return false;
    }
    
    return VTIsHardwareDecodeSupported(vtCodecType);
}

bool VideoToolboxDecoder::initialize(const CodecParams& params) {
    if (!params.codecpar) {
        LOG_ERROR("无效的编码器参数");
        return false;
    }
    
    // 检查硬件支持
    CodecType codecType = CodecType::Unknown;
    if (params.codecpar->codec_id == AV_CODEC_ID_H264) {
        codecType = CodecType::H264;
    } else if (params.codecpar->codec_id == AV_CODEC_ID_HEVC) {
        codecType = CodecType::H265;
    }
    
    if (!checkHardwareSupport(codecType)) {
        LOG_WARN("VideoToolbox不支持该编码器: ", avcodec_get_name(params.codecpar->codec_id));
        return false;
    }
    
    width_ = params.width;
    height_ = params.height;
    timeBase_ = params.timeBase;
    if (timeBase_.num == 0 || timeBase_.den == 0) {
        timeBase_.num = 1;
        timeBase_.den = AV_TIME_BASE;
    }
    
    if (!createDecompressionSession(params)) {
        LOG_ERROR("创建VideoToolbox解压缩会话失败");
        return false;
    }
    
    LOG_INFO("VideoToolbox硬解初始化成功: ", avcodec_get_name(params.codecpar->codec_id),
            ", ", width_, "x", height_);
    
    return true;
}

bool VideoToolboxDecoder::createDecompressionSession(const CodecParams& params) {
    OSStatus status = noErr;
    
    // 创建格式描述
    const uint8_t* extradata = params.codecpar->extradata;
    int extradata_size = params.codecpar->extradata_size;
    
    if (!extradata || extradata_size == 0) {
        LOG_ERROR("缺少extradata");
        return false;
    }
    
    CMVideoCodecType codecType = (params.codecpar->codec_id == AV_CODEC_ID_H264) ?
                                 kCMVideoCodecType_H264 : kCMVideoCodecType_HEVC;

    std::vector<std::vector<uint8_t>> vps;
    std::vector<std::vector<uint8_t>> sps;
    std::vector<std::vector<uint8_t>> pps;
    bool isHEVC = params.codecpar->codec_id == AV_CODEC_ID_HEVC;
    bool parsed = false;

    if (isHEVC) {
        parsed = parseHvcC(extradata, static_cast<size_t>(extradata_size), vps, sps, pps, nalLengthSize_);
        if (!parsed) {
            parsed = parseAnnexBParameterSets(extradata, static_cast<size_t>(extradata_size), vps, sps, pps, true);
            if (parsed) {
                nalLengthSize_ = 4;
            }
        }
        if (parsed) {
            std::vector<const uint8_t*> paramPtrs;
            std::vector<size_t> paramSizes;
            for (const auto& v : vps) { paramPtrs.push_back(v.data()); paramSizes.push_back(v.size()); }
            for (const auto& s : sps) { paramPtrs.push_back(s.data()); paramSizes.push_back(s.size()); }
            for (const auto& p : pps) { paramPtrs.push_back(p.data()); paramSizes.push_back(p.size()); }
            status = CMVideoFormatDescriptionCreateFromHEVCParameterSets(
                kCFAllocatorDefault,
                static_cast<int>(paramPtrs.size()),
                paramPtrs.data(),
                paramSizes.data(),
                nalLengthSize_,
                nullptr,
                &formatDesc_);
        }
    } else {
        parsed = parseAvcC(extradata, static_cast<size_t>(extradata_size), sps, pps, nalLengthSize_);
        if (!parsed) {
            parsed = parseAnnexBParameterSets(extradata, static_cast<size_t>(extradata_size), vps, sps, pps, false);
            if (parsed) {
                nalLengthSize_ = 4;
            }
        }
        if (parsed) {
            const uint8_t* paramPtrs[2] = { sps[0].data(), pps[0].data() };
            size_t paramSizes[2] = { sps[0].size(), pps[0].size() };
            status = CMVideoFormatDescriptionCreateFromH264ParameterSets(
                kCFAllocatorDefault,
                2,
                paramPtrs,
                paramSizes,
                nalLengthSize_,
                &formatDesc_);
        }
    }

    if (!parsed || status != noErr) {
        if (!parsed) {
            status = -1;
        }
        LOG_ERROR("创建格式描述失败: ", status);
        return false;
    }
    
    // 配置解压缩会话参数
    CFMutableDictionaryRef destinationPixelBufferAttributes = CFDictionaryCreateMutable(
        kCFAllocatorDefault,
        0,
        &kCFTypeDictionaryKeyCallBacks,
        &kCFTypeDictionaryValueCallBacks);
    
    // 输出格式：BGRA（便于Metal渲染）
    int pixelFormat = kCVPixelFormatType_32BGRA;
    CFNumberRef pixelFormatNumber = CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &pixelFormat);
    CFDictionarySetValue(destinationPixelBufferAttributes,
                        kCVPixelBufferPixelFormatTypeKey,
                        pixelFormatNumber);
    CFRelease(pixelFormatNumber);
    
    // 创建解压缩会话
    VTDecompressionOutputCallbackRecord callbackRecord;
    callbackRecord.decompressionOutputCallback = decompressionOutputCallback;
    callbackRecord.decompressionOutputRefCon = this;
    
    status = VTDecompressionSessionCreate(
        kCFAllocatorDefault,
        formatDesc_,
        nullptr,
        destinationPixelBufferAttributes,
        &callbackRecord,
        &session_);
    
    CFRelease(destinationPixelBufferAttributes);
    
    if (status != noErr) {
        LOG_ERROR("创建解压缩会话失败: ", status);
        return false;
    }
    
    return true;
}

DecodeResult VideoToolboxDecoder::decode(const AVPacket* packet, VideoFrame& outFrame) {
    if (!session_) {
        return DecodeResult::failure(DecodeStatus::HardwareError, "会话未初始化");
    }

    lastStatus_.store(noErr);

    const uint8_t* packetData = packet->data;
    size_t packetSize = static_cast<size_t>(packet->size);
    std::vector<uint8_t> converted;
    if (looksLikeAnnexB(packetData, packetSize)) {
        if (!convertAnnexBToAvcc(packetData, packetSize, nalLengthSize_, converted)) {
            return DecodeResult::failure(DecodeStatus::HardwareError, "AnnexB转换失败");
        }
        packetData = converted.data();
        packetSize = converted.size();
    }
    
    // 创建CMBlockBuffer
    CMBlockBufferRef blockBuffer = nullptr;
    OSStatus status = CMBlockBufferCreateWithMemoryBlock(
        kCFAllocatorDefault,
        nullptr,
        packetSize,
        kCFAllocatorDefault,
        nullptr,
        0,
        packetSize,
        0,
        &blockBuffer);
    
    if (status != noErr) {
        return DecodeResult::failure(DecodeStatus::HardwareError, "创建块缓冲区失败");
    }
    
    status = CMBlockBufferReplaceDataBytes(packetData, blockBuffer, 0, packetSize);
    if (status != noErr) {
        CFRelease(blockBuffer);
        return DecodeResult::failure(DecodeStatus::HardwareError, "复制数据失败");
    }
    
    // 创建CMSampleBuffer
    CMSampleBufferRef sampleBuffer = nullptr;
    size_t sampleSize = packetSize;
    CMTime presentationTime = kCMTimeInvalid;
    CMTime decodeTime = kCMTimeInvalid;
    if (packet->pts != AV_NOPTS_VALUE) {
        int64_t value = packet->pts * (int64_t)timeBase_.num;
        presentationTime = CMTimeMake(value, timeBase_.den);
    }
    if (packet->dts != AV_NOPTS_VALUE) {
        int64_t value = packet->dts * (int64_t)timeBase_.num;
        decodeTime = CMTimeMake(value, timeBase_.den);
    }
    CMSampleTimingInfo timingInfo;
    timingInfo.duration = kCMTimeInvalid;
    timingInfo.presentationTimeStamp = presentationTime;
    timingInfo.decodeTimeStamp = decodeTime;
    status = CMSampleBufferCreate(
        kCFAllocatorDefault,
        blockBuffer,
        TRUE,
        nullptr,
        nullptr,
        formatDesc_,
        1,
        1,
        &timingInfo,
        1,
        &sampleSize,
        &sampleBuffer);
    
    CFRelease(blockBuffer);
    
    if (status != noErr) {
        return DecodeResult::failure(DecodeStatus::HardwareError, "创建样本缓冲区失败");
    }
    
    // 解码
    VTDecodeFrameFlags flags = kVTDecodeFrame_EnableAsynchronousDecompression;
    VTDecodeInfoFlags infoFlags;
    
    status = VTDecompressionSessionDecodeFrame(
        session_,
        sampleBuffer,
        flags,
        nullptr,
        &infoFlags);
    
    CFRelease(sampleBuffer);
    
    if (status != noErr) {
        LOG_ERROR("解码帧失败: ", status);
        return DecodeResult::failure(DecodeStatus::HardwareError, "VideoToolbox解码失败");
    }
    
    // 等待解码完成
    VTDecompressionSessionWaitForAsynchronousFrames(session_);

    OSStatus callbackStatus = lastStatus_.load();
    if (callbackStatus != noErr) {
        return DecodeResult::failure(DecodeStatus::HardwareError, "解码回调错误");
    }
    
    // 从队列中获取解码后的帧
    std::lock_guard<std::mutex> lock(queueMutex_);
    if (frameQueue_.empty()) {
        return {DecodeStatus::NeedMoreData, ""};
    }
    
    outFrame = std::move(frameQueue_.front());
    frameQueue_.pop();
    
    return DecodeResult::success();
}

void VideoToolboxDecoder::decompressionOutputCallback(
    void* decompressionOutputRefCon,
    void* sourceFrameRefCon,
    OSStatus status,
    VTDecodeInfoFlags infoFlags,
    CVImageBufferRef imageBuffer,
    CMTime presentationTimeStamp,
    CMTime presentationDuration) {
    
    if (status != noErr) {
        VideoToolboxDecoder* decoder = static_cast<VideoToolboxDecoder*>(decompressionOutputRefCon);
        if (decoder) {
            decoder->lastStatus_.store(status);
        }
        LOG_ERROR("解码回调错误: ", status);
        return;
    }
    
    if (!imageBuffer) {
        return;
    }
    
    VideoToolboxDecoder* decoder = static_cast<VideoToolboxDecoder*>(decompressionOutputRefCon);
    
    // 创建VideoFrame
    VideoFrame frame;
    frame.width = (int)CVPixelBufferGetWidth(imageBuffer);
    frame.height = (int)CVPixelBufferGetHeight(imageBuffer);
    frame.format = PixelFormat::BGRA;
    
    // 保留CVPixelBuffer（零拷贝，直接用于Metal渲染）
    frame.cvPixelBuffer = CVPixelBufferRetain(imageBuffer);
    
    // 设置时间戳
    if (CMTIME_IS_VALID(presentationTimeStamp)) {
        frame.pts = CMTimeGetSeconds(presentationTimeStamp) * 1000000;
    }
    
    // 添加到队列
    std::lock_guard<std::mutex> lock(decoder->queueMutex_);
    decoder->frameQueue_.push(std::move(frame));
}

bool VideoToolboxDecoder::flush() {
    if (session_) {
        VTDecompressionSessionWaitForAsynchronousFrames(session_);
    }
    
    std::lock_guard<std::mutex> lock(queueMutex_);
    while (!frameQueue_.empty()) {
        frameQueue_.pop();
    }
    
    return true;
}

void VideoToolboxDecoder::cleanupSession() {
    if (session_) {
        VTDecompressionSessionInvalidate(session_);
        CFRelease(session_);
        session_ = nullptr;
    }
    
    if (formatDesc_) {
        CFRelease(formatDesc_);
        formatDesc_ = nullptr;
    }
}

} // namespace player
