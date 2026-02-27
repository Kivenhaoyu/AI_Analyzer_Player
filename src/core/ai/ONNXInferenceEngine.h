#pragma once

#include "player/types/ClassificationResult.h"
#include <onnxruntime_cxx_api.h>
#include <string>
#include <vector>
#include <memory>

namespace cv {
class Mat;
}

namespace player {

class ONNXInferenceEngine {
public:
    ONNXInferenceEngine();
    ~ONNXInferenceEngine();
    
    // 加载ONNX模型
    bool loadModel(const std::string& modelPath);
    
    // 加载分类标签
    bool loadLabels(const std::string& labelPath);
    
    // 推理（输入224x224 RGB图像）
    ClassificationResult infer(const cv::Mat& rgbFrame);
    
    // 设置Top-K数量
    void setTopK(int k) { topK_ = k; }
    
private:
    void preprocessImage(const cv::Mat& src, float* dst);
    std::vector<Classification> parseOutput(const float* output, int size);
    
    std::unique_ptr<Ort::Env> env_;
    std::unique_ptr<Ort::Session> session_;
    std::unique_ptr<Ort::MemoryInfo> memoryInfo_;
    
    std::vector<std::string> labels_;
    std::vector<float> inputTensor_;  // 预分配：224*224*3
    
    int topK_ = 5;
    const int inputWidth_ = 224;
    const int inputHeight_ = 224;
    const int inputChannels_ = 3;
};

} // namespace player
