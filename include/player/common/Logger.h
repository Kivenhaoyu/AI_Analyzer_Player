#pragma once

#include <string>
#include <iostream>
#include <sstream>
#include <chrono>
#include <iomanip>
#include <fstream>
#include <mutex>

namespace player {

enum class LogLevel {
    Debug,
    Info,
    Warning,
    Error
};

class Logger {
public:
    static Logger& getInstance() {
        static Logger instance;
        return instance;
    }
    
    void setLevel(LogLevel level) {
        minLevel_ = level;
    }

    bool setLogFile(const std::string& path, bool overwrite = true) {
        std::lock_guard<std::mutex> lock(mutex_);
        logFilePath_ = path;
        std::ios::openmode mode = std::ios::out;
        if (overwrite) {
            mode |= std::ios::trunc;
        } else {
            mode |= std::ios::app;
        }
        logFile_.open(path, mode);
        return logFile_.is_open();
    }
    
    template<typename... Args>
    void log(LogLevel level, const char* file, int line, Args&&... args) {
        if (level < minLevel_) return;
        
        std::ostringstream oss;
        oss << "[" << getCurrentTime() << "] ";
        oss << "[" << levelToString(level) << "] ";
        oss << "[" << file << ":" << line << "] ";
        
        logArgs(oss, std::forward<Args>(args)...);
        
        const std::string lineStr = oss.str();
        {
            std::lock_guard<std::mutex> lock(mutex_);
            std::cout << lineStr << std::endl;
            if (logFile_.is_open()) {
                logFile_ << lineStr << std::endl;
                logFile_.flush();
            }
        }
    }
    
private:
    LogLevel minLevel_ = LogLevel::Info;
    std::mutex mutex_;
    std::ofstream logFile_;
    std::string logFilePath_;
    
    std::string getCurrentTime() {
        auto now = std::chrono::system_clock::now();
        auto time = std::chrono::system_clock::to_time_t(now);
        std::ostringstream oss;
        oss << std::put_time(std::localtime(&time), "%H:%M:%S");
        return oss.str();
    }
    
    const char* levelToString(LogLevel level) {
        switch (level) {
            case LogLevel::Debug: return "DEBUG";
            case LogLevel::Info: return "INFO";
            case LogLevel::Warning: return "WARN";
            case LogLevel::Error: return "ERROR";
            default: return "UNKNOWN";
        }
    }
    
    template<typename T>
    void logArgs(std::ostringstream& oss, T&& arg) {
        oss << arg;
    }
    
    template<typename T, typename... Args>
    void logArgs(std::ostringstream& oss, T&& arg, Args&&... args) {
        oss << arg;
        logArgs(oss, std::forward<Args>(args)...);
    }
};

} // namespace player

// 便捷宏定义
#define LOG_DEBUG(...) player::Logger::getInstance().log(player::LogLevel::Debug, __FILE__, __LINE__, __VA_ARGS__)
#define LOG_INFO(...) player::Logger::getInstance().log(player::LogLevel::Info, __FILE__, __LINE__, __VA_ARGS__)
#define LOG_WARN(...) player::Logger::getInstance().log(player::LogLevel::Warning, __FILE__, __LINE__, __VA_ARGS__)
#define LOG_ERROR(...) player::Logger::getInstance().log(player::LogLevel::Error, __FILE__, __LINE__, __VA_ARGS__)
