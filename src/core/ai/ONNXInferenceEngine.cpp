#include "ONNXInferenceEngine.h"
#include "player/common/Logger.h"
#include <opencv2/opencv.hpp>
#include <fstream>
#include <algorithm>
#include <chrono>

namespace player {

ONNXInferenceEngine::ONNXInferenceEngine() {
    // 初始化ONNX Runtime
    env_ = std::make_unique<Ort::Env>(ORT_LOGGING_LEVEL_WARNING, "ONNXInferenceEngine");
    memoryInfo_ = std::make_unique<Ort::MemoryInfo>(
        Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault));
    
    // 预分配输入tensor
    inputTensor_.resize(inputWidth_ * inputHeight_ * inputChannels_);
}

ONNXInferenceEngine::~ONNXInferenceEngine() {
}

bool ONNXInferenceEngine::loadModel(const std::string& modelPath) {
    try {
        Ort::SessionOptions sessionOptions;
        sessionOptions.SetIntraOpNumThreads(4);  // 2019 MBP适配
        sessionOptions.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
        
        // 加载模型
        session_ = std::make_unique<Ort::Session>(*env_, modelPath.c_str(), sessionOptions);
        
        // 打印模型信息
        size_t numInputNodes = session_->GetInputCount();
        size_t numOutputNodes = session_->GetOutputCount();
        
        LOG_INFO("ONNX模型加载成功: ", modelPath);
        LOG_INFO("输入节点数: ", numInputNodes, ", 输出节点数: ", numOutputNodes);
        
        return true;
    }
    catch (const Ort::Exception& e) {
        LOG_ERROR("加载ONNX模型失败: ", e.what());
        return false;
    }
}

bool ONNXInferenceEngine::loadLabels(const std::string& labelPath) {
    std::ifstream file(labelPath);
    if (!file.is_open()) {
        LOG_ERROR("无法打开标签文件: ", labelPath);
        return false;
    }
    
    labels_.clear();
    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty()) {
            labels_.push_back(line);
        }
    }
    
    LOG_INFO("加载了 ", labels_.size(), " 个分类标签");
    return !labels_.empty();
}

ClassificationResult ONNXInferenceEngine::infer(const cv::Mat& rgbFrame) {
    ClassificationResult result;
    auto startTime = std::chrono::high_resolution_clock::now();
    
    try {
        // 1. 预处理：resize + 归一化
        preprocessImage(rgbFrame, inputTensor_.data());
        
        // 2. 创建输入tensor
        std::vector<int64_t> inputShape = {1, inputChannels_, inputHeight_, inputWidth_};
        Ort::Value inputTensorOrt = Ort::Value::CreateTensor<float>(
            *memoryInfo_, inputTensor_.data(), inputTensor_.size(),
            inputShape.data(), inputShape.size());
        
        // 3. 设置输入输出名称
        const char* inputNames[] = {"input"};
        const char* outputNames[] = {"output"};
        
        // 4. 执行推理
        auto outputTensors = session_->Run(
            Ort::RunOptions{nullptr},
            inputNames, &inputTensorOrt, 1,
            outputNames, 1);
        
        // 5. 解析输出
        float* outputData = outputTensors[0].GetTensorMutableData<float>();
        auto outputShape = outputTensors[0].GetTensorTypeAndShapeInfo().GetShape();
        int outputSize = outputShape[1];  // [1, num_classes]
        
        result.topK = parseOutput(outputData, outputSize);
        
        // 计算推理时间
        auto endTime = std::chrono::high_resolution_clock::now();
        result.inferenceTime = std::chrono::duration_cast<std::chrono::microseconds>(
            endTime - startTime).count();
        
    }
    catch (const Ort::Exception& e) {
        LOG_ERROR("ONNX推理失败: ", e.what());
    }
    
    return result;
}

void ONNXInferenceEngine::preprocessImage(const cv::Mat& src, float* dst) {
    // 1. Resize到224x224
    cv::Mat resized;
    if (src.size() != cv::Size(inputWidth_, inputHeight_)) {
        cv::resize(src, resized, cv::Size(inputWidth_, inputHeight_), 0, 0, cv::INTER_LINEAR);
    } else {
        resized = src;
    }

    // 2. 转换为float并归一化 [0, 255] -> [0, 1]
    cv::Mat floatImg;
    resized.convertTo(floatImg, CV_32FC3, 1.0 / 255.0);

    // 3. 转为CHW（使用OpenCV split，利用SIMD优化）
    std::vector<cv::Mat> channels;
    cv::split(floatImg, channels);
    const int planeSize = inputWidth_ * inputHeight_;

    for (int c = 0; c < inputChannels_; ++c) {
        const cv::Mat& ch = channels[c];
        float* dstPlane = dst + c * planeSize;
        if (ch.isContinuous()) {
            std::memcpy(dstPlane, ch.ptr<float>(), planeSize * sizeof(float));
        } else {
            for (int h = 0; h < inputHeight_; ++h) {
                const float* row = ch.ptr<float>(h);
                std::memcpy(dstPlane + h * inputWidth_, row, inputWidth_ * sizeof(float));
            }
        }
    }
}

std::vector<Classification> ONNXInferenceEngine::parseOutput(const float* output, int size) {
    // 创建索引-概率对
    std::vector<std::pair<int, float>> indexedScores;
    indexedScores.reserve(size);
    
    for (int i = 0; i < size; i++) {
        indexedScores.push_back({i, output[i]});
    }
    
    // 按概率降序排序
    std::partial_sort(indexedScores.begin(), 
                     indexedScores.begin() + std::min(topK_, size),
                     indexedScores.end(),
                     [](const auto& a, const auto& b) { return a.second > b.second; });
    
    // 提取Top-K结果
    std::vector<Classification> topK;
    for (int i = 0; i < std::min(topK_, size); i++) {
        Classification cls;
        cls.classId = indexedScores[i].first;
        cls.confidence = indexedScores[i].second;
        
        // 设置类别名称
        if (cls.classId < labels_.size()) {
            cls.className = labels_[cls.classId];
        } else {
            cls.className = "Class " + std::to_string(cls.classId);
        }
        
        topK.push_back(cls);
    }
    
    return topK;
}

} // namespace player
