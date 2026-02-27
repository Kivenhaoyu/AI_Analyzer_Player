#!/bin/bash

# AI Analyzer Player 构建脚本

echo "=================================="
echo "AI Analyzer Player - 构建脚本"
echo "=================================="

# 检查系统
if [[ "$OSTYPE" != "darwin"* ]]; then
    echo "错误: 此脚本仅支持macOS"
    exit 1
fi

# 检查CMake
if ! command -v cmake &> /dev/null; then
    echo "错误: 未安装CMake"
    echo "请使用 brew install cmake 安装"
    exit 1
fi

# 创建构建目录
if [ -d "build" ]; then
    echo "清理旧的构建目录..."
    rm -rf build
fi

mkdir -p build
cd build

echo "配置项目..."
cmake -DCMAKE_BUILD_TYPE=Release ..

if [ $? -ne 0 ]; then
    echo "CMake配置失败"
    exit 1
fi

echo "编译项目..."
make -j$(sysctl -n hw.ncpu)

if [ $? -ne 0 ]; then
    echo "编译失败"
    exit 1
fi

echo "=================================="
echo "✅ 构建成功!"
echo "=================================="
echo "运行应用: open build/AIAnalyzerPlayer.app"
echo ""
echo "或者直接运行:"
echo "  cd build"
echo "  open AIAnalyzerPlayer.app"
