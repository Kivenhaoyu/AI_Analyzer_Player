cmake_minimum_required(VERSION 3.15)
project(AIAnalyzerPlayer)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 设置macOS最低版本
set(CMAKE_OSX_DEPLOYMENT_TARGET "14.0" CACHE STRING "Minimum macOS deployment version")

# 优化标志（2019 Intel Mac）
set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} -O3 -mavx2 -DNDEBUG")

# 包含路径
include_directories(
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/src/core
    ${CMAKE_SOURCE_DIR}/lib/ffmpeg_install/include
    ${CMAKE_SOURCE_DIR}/lib/onnxruntime/include
    ${CMAKE_SOURCE_DIR}/lib/opencv-install/include/opencv4
)

# 链接路径
link_directories(
    ${CMAKE_SOURCE_DIR}/lib/ffmpeg_install/lib/mac
    ${CMAKE_SOURCE_DIR}/lib/onnxruntime/lib/mac
    ${CMAKE_SOURCE_DIR}/lib/opencv-install/lib/mac
)

# 核心源文件
set(CORE_SOURCES
    src/core/demuxer/FFmpegDemuxer.cpp
    src/core/decoder/FFmpegVideoDecoder.cpp
    src/core/decoder/DecoderManager.cpp
    src/core/ai/ONNXInferenceEngine.cpp
    src/core/ai/FrameSampler.cpp
    src/core/decoder/FFmpegAudioDecoder.cpp
    src/core/MediaPlayer.cpp  # 新增MediaPlayer
)

# 平台源文件
set(PLATFORM_SOURCES
    src/platform/macos/VideoToolboxDecoder.mm
    src/platform/macos/MetalRenderer.mm
    src/platform/macos/CoreAudioOutput.mm
    src/platform/macos/MacOSPlatformFactory.mm
)

# UI源文件
set(UI_SOURCES
    src/app/macos/main.m
    src/app/macos/AppDelegate.m
    src/app/macos/PlayerWindow.m
    src/app/macos/MetalVideoView.mm
)

# 所有源文件
set(ALL_SOURCES
    ${CORE_SOURCES}
    ${PLATFORM_SOURCES}
    ${UI_SOURCES}
)

# 创建可执行文件
add_executable(AIAnalyzerPlayer MACOSX_BUNDLE ${ALL_SOURCES})

# 链接FFmpeg静态库
target_link_libraries(AIAnalyzerPlayer
    ${CMAKE_SOURCE_DIR}/lib/ffmpeg_install/lib/mac/libavformat.a
    ${CMAKE_SOURCE_DIR}/lib/ffmpeg_install/lib/mac/libavcodec.a
    ${CMAKE_SOURCE_DIR}/lib/ffmpeg_install/lib/mac/libavutil.a
    ${CMAKE_SOURCE_DIR}/lib/ffmpeg_install/lib/mac/libswscale.a
    ${CMAKE_SOURCE_DIR}/lib/ffmpeg_install/lib/mac/libavdevice.a
)

# 链接ONNX Runtime动态库
target_link_libraries(AIAnalyzerPlayer
    ${CMAKE_SOURCE_DIR}/lib/onnxruntime/lib/mac/libonnxruntime.dylib
)

# 链接OpenCV动态库
target_link_libraries(AIAnalyzerPlayer
    ${CMAKE_SOURCE_DIR}/lib/opencv-install/lib/mac/libopencv_core.dylib
    ${CMAKE_SOURCE_DIR}/lib/opencv-install/lib/mac/libopencv_imgproc.dylib
    ${CMAKE_SOURCE_DIR}/lib/opencv-install/lib/mac/libopencv_imgcodecs.dylib
)

# macOS系统框架
if(APPLE)
    find_library(COCOA_FRAMEWORK Cocoa)
    find_library(METAL_FRAMEWORK Metal)
    find_library(QUARTZCORE_FRAMEWORK QuartzCore)
    find_library(VIDEOTOOLBOX_FRAMEWORK VideoToolbox)
    find_library(COREMEDIA_FRAMEWORK CoreMedia)
    find_library(COREVIDEO_FRAMEWORK CoreVideo)
    find_library(AUDIOTOOLBOX_FRAMEWORK AudioToolbox)
    find_library(AVFOUNDATION_FRAMEWORK AVFoundation)
    find_library(COREFOUNDATION_FRAMEWORK CoreFoundation)
    find_library(SECURITY_FRAMEWORK Security)
    find_library(ICONV_LIBRARY iconv)
    
    target_link_libraries(AIAnalyzerPlayer
        ${COCOA_FRAMEWORK}
        ${METAL_FRAMEWORK}
        ${QUARTZCORE_FRAMEWORK}
        ${VIDEOTOOLBOX_FRAMEWORK}
        ${COREMEDIA_FRAMEWORK}
        ${COREVIDEO_FRAMEWORK}
        ${AUDIOTOOLBOX_FRAMEWORK}
        ${AVFOUNDATION_FRAMEWORK}
        ${COREFOUNDATION_FRAMEWORK}
        ${SECURITY_FRAMEWORK}
        ${ICONV_LIBRARY}
        "-framework CoreServices"
        bz2
        z
        lzma
    )
endif()

# 设置Bundle属性
set_target_properties(AIAnalyzerPlayer PROPERTIES
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.aianalyzer.player"
    MACOSX_BUNDLE_BUNDLE_NAME "AI Analyzer Player"
    MACOSX_BUNDLE_BUNDLE_VERSION "1.0.0"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "1.0"
    MACOSX_BUNDLE_INFO_PLIST ${CMAKE_SOURCE_DIR}/resources/Info.plist
)

# 目标级别禁用代码签名（避免Xcode要求开发团队）
if(APPLE)
    set_target_properties(AIAnalyzerPlayer PROPERTIES
        XCODE_ATTRIBUTE_CODE_SIGN_STYLE "Manual"
        XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY ""
        XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED "NO"
        XCODE_ATTRIBUTE_CODE_SIGNING_REQUIRED "NO"
        XCODE_ATTRIBUTE_DEVELOPMENT_TEAM ""
        XCODE_ATTRIBUTE_PROVISIONING_PROFILE_SPECIFIER ""
    )
endif()

# 添加代码签名相关配置
if(APPLE)
    # 完全禁用Xcode代码签名（避免第三方dylib签名错误）
    set(CMAKE_XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY "" CACHE STRING "Disable code signing")
    set(CMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_REQUIRED "NO" CACHE STRING "Disable code signing requirement")
    set(CMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED "NO" CACHE STRING "Disable code signing")
    set(CMAKE_XCODE_ATTRIBUTE_DEVELOPMENT_TEAM "" CACHE STRING "No development team")
    
    # 对于Debug构建，禁用Hardened Runtime
    set(CMAKE_XCODE_ATTRIBUTE_DEBUG_INFORMATION_FORMAT "dwarf")
    set(CMAKE_XCODE_ATTRIBUTE_ENABLE_HARDENED_RUNTIME "NO")
    set(CMAKE_XCODE_ATTRIBUTE_OTHER_CODE_SIGN_FLAGS "--deep --force --sign -")
endif()

# 复制动态库到Bundle
if(APPLE)
    add_custom_command(TARGET AIAnalyzerPlayer POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/lib/onnxruntime/lib/mac/libonnxruntime.1.23.1.dylib
        $<TARGET_FILE_DIR:AIAnalyzerPlayer>/../Frameworks/libonnxruntime.1.23.1.dylib
        
        COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_SOURCE_DIR}/lib/opencv-install/lib/mac
        $<TARGET_FILE_DIR:AIAnalyzerPlayer>/../Frameworks/
        
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/lib/models/mobilenetv2-12.onnx
        $<TARGET_FILE_DIR:AIAnalyzerPlayer>/../Resources/mobilenetv2-12.onnx
        
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/lib/imagenet_labels_chinese.txt
        $<TARGET_FILE_DIR:AIAnalyzerPlayer>/../Resources/imagenet_classes_zh.txt
    )
endif()

# 安装目标
install(TARGETS AIAnalyzerPlayer
    BUNDLE DESTINATION .
    RUNTIME DESTINATION bin
)

# 单元测试
if(APPLE)
    enable_testing()
    add_executable(AIAnalyzerPlayerTests
        tests/player_tests.cpp
        src/core/MediaPlayer.cpp
        src/core/demuxer/FFmpegDemuxer.cpp
        src/core/decoder/DecoderManager.cpp
        src/core/decoder/FFmpegVideoDecoder.cpp
        src/core/decoder/FFmpegAudioDecoder.cpp
        src/core/ai/FrameSampler.cpp
        src/core/ai/ONNXInferenceEngine.cpp
        src/platform/macos/MacOSPlatformFactory.mm
        src/platform/macos/VideoToolboxDecoder.mm
        src/platform/macos/CoreAudioOutput.mm
        src/platform/macos/MetalRenderer.mm
    )

    find_program(LLVM_PROFDATA_EXECUTABLE llvm-profdata)
    find_program(LLVM_COV_EXECUTABLE llvm-cov)

    if(NOT LLVM_PROFDATA_EXECUTABLE)
        execute_process(
            COMMAND xcrun --find llvm-profdata
            OUTPUT_VARIABLE LLVM_PROFDATA_EXECUTABLE
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET
        )
    endif()

    if(NOT LLVM_COV_EXECUTABLE)
        execute_process(
            COMMAND xcrun --find llvm-cov
            OUTPUT_VARIABLE LLVM_COV_EXECUTABLE
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET
        )
    endif()

    if(LLVM_PROFDATA_EXECUTABLE AND LLVM_COV_EXECUTABLE)
        target_compile_options(AIAnalyzerPlayerTests PRIVATE -fprofile-instr-generate -fcoverage-mapping)
        target_link_options(AIAnalyzerPlayerTests PRIVATE -fprofile-instr-generate -fcoverage-mapping)
    endif()

    target_include_directories(AIAnalyzerPlayerTests PRIVATE
        ${CMAKE_SOURCE_DIR}/include
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/lib/gtest/include
        ${CMAKE_SOURCE_DIR}/lib/onnxruntime/include
        ${CMAKE_SOURCE_DIR}/lib/opencv-install/include/opencv4
    )

    target_compile_definitions(AIAnalyzerPlayerTests PRIVATE
        TEST_ASSETS_DIR="${CMAKE_SOURCE_DIR}"
    )

    target_link_libraries(AIAnalyzerPlayerTests
        ${CMAKE_SOURCE_DIR}/lib/gtest/lib/mac/libgtest.a
        ${CMAKE_SOURCE_DIR}/lib/ffmpeg_install/lib/mac/libavcodec.a
        ${CMAKE_SOURCE_DIR}/lib/ffmpeg_install/lib/mac/libavformat.a
        ${CMAKE_SOURCE_DIR}/lib/ffmpeg_install/lib/mac/libavdevice.a
        ${CMAKE_SOURCE_DIR}/lib/ffmpeg_install/lib/mac/libavutil.a
        ${CMAKE_SOURCE_DIR}/lib/ffmpeg_install/lib/mac/libswscale.a
        ${CMAKE_SOURCE_DIR}/lib/onnxruntime/lib/mac/libonnxruntime.dylib
        ${CMAKE_SOURCE_DIR}/lib/opencv-install/lib/mac/libopencv_core.dylib
        ${CMAKE_SOURCE_DIR}/lib/opencv-install/lib/mac/libopencv_imgproc.dylib
        ${CMAKE_SOURCE_DIR}/lib/opencv-install/lib/mac/libopencv_imgcodecs.dylib
    )

    target_link_libraries(AIAnalyzerPlayerTests
        ${COREVIDEO_FRAMEWORK}
        ${COREFOUNDATION_FRAMEWORK}
        ${COREMEDIA_FRAMEWORK}
        ${VIDEOTOOLBOX_FRAMEWORK}
        ${AUDIOTOOLBOX_FRAMEWORK}
        ${COREAUDIO_FRAMEWORK}
        ${METAL_FRAMEWORK}
        ${QUARTZCORE_FRAMEWORK}
        ${ICONV_LIBRARY}
        z
    )

    set_target_properties(AIAnalyzerPlayerTests PROPERTIES
        XCODE_ATTRIBUTE_CODE_SIGN_STYLE "Manual"
        XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY ""
        XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED "NO"
        XCODE_ATTRIBUTE_CODE_SIGNING_REQUIRED "NO"
        XCODE_ATTRIBUTE_DEVELOPMENT_TEAM ""
        XCODE_ATTRIBUTE_PROVISIONING_PROFILE_SPECIFIER ""
    )

    add_test(NAME AIAnalyzerPlayerTests COMMAND AIAnalyzerPlayerTests)

        if(LLVM_PROFDATA_EXECUTABLE AND LLVM_COV_EXECUTABLE)
        add_custom_target(coverage
            COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/coverage
            COMMAND ${CMAKE_COMMAND} -E env LLVM_PROFILE_FILE=${CMAKE_BINARY_DIR}/coverage/AIAnalyzerPlayerTests.profraw
                $<TARGET_FILE:AIAnalyzerPlayerTests>
            COMMAND ${LLVM_PROFDATA_EXECUTABLE} merge -sparse
                ${CMAKE_BINARY_DIR}/coverage/AIAnalyzerPlayerTests.profraw
                -o ${CMAKE_BINARY_DIR}/coverage/AIAnalyzerPlayerTests.profdata
                COMMAND ${LLVM_COV_EXECUTABLE} report
                    $<TARGET_FILE:AIAnalyzerPlayerTests>
                    -instr-profile=${CMAKE_BINARY_DIR}/coverage/AIAnalyzerPlayerTests.profdata
                    -ignore-filename-regex=FFmpegAudioDecoder\\.cpp\\|FFmpegAudioDecoder\\.h
                    ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/include
                    > ${CMAKE_BINARY_DIR}/coverage/coverage_report.txt
            COMMAND ${LLVM_COV_EXECUTABLE} show
                $<TARGET_FILE:AIAnalyzerPlayerTests>
                -instr-profile=${CMAKE_BINARY_DIR}/coverage/AIAnalyzerPlayerTests.profdata
                    -ignore-filename-regex=FFmpegAudioDecoder\\.cpp\\|FFmpegAudioDecoder\\.h
                -format=html
                -output-dir=${CMAKE_BINARY_DIR}/coverage/html
                ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/include
            DEPENDS AIAnalyzerPlayerTests
            WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        )
        endif()
endif()
