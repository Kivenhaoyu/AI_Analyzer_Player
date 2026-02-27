#pragma once

#include <queue>
#include <mutex>
#include <condition_variable>
#include <optional>
#include <chrono>

namespace player {

template<typename T>
class BlockingQueue {
public:
    explicit BlockingQueue(size_t maxSize = 100) : maxSize_(maxSize), stopped_(false) {}
    
    // 入队（阻塞直到有空间）
    bool push(T&& item) {
        std::unique_lock<std::mutex> lock(mutex_);
        notFull_.wait(lock, [this] { return queue_.size() < maxSize_ || stopped_; });
        
        if (stopped_) return false;
        
        queue_.push(std::move(item));
        notEmpty_.notify_one();
        return true;
    }
    
    // 出队（阻塞直到有数据）
    std::optional<T> pop() {
        std::unique_lock<std::mutex> lock(mutex_);
        notEmpty_.wait(lock, [this] { return !queue_.empty() || stopped_; });
        
        if (stopped_ && queue_.empty()) {
            return std::nullopt;
        }
        
        T item = std::move(queue_.front());
        queue_.pop();
        notFull_.notify_one();
        return item;
    }
    
    // 带超时的出队
    std::optional<T> popWithTimeout(int milliseconds) {
        std::unique_lock<std::mutex> lock(mutex_);
        if (!notEmpty_.wait_for(lock, std::chrono::milliseconds(milliseconds),
                               [this] { return !queue_.empty() || stopped_; })) {
            return std::nullopt;
        }
        
        if (stopped_ && queue_.empty()) {
            return std::nullopt;
        }
        
        T item = std::move(queue_.front());
        queue_.pop();
        notFull_.notify_one();
        return item;
    }
    
    // 获取当前大小
    size_t size() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return queue_.size();
    }
    
    // 是否为空
    bool empty() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return queue_.empty();
    }
    
    // 清空队列
    void clear() {
        std::lock_guard<std::mutex> lock(mutex_);
        std::queue<T> empty;
        std::swap(queue_, empty);
        notFull_.notify_all();
    }
    
    // 停止队列（唤醒所有等待线程）
    void stop() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stopped_ = true;
        }
        notEmpty_.notify_all();
        notFull_.notify_all();
    }
    
    // 重启队列
    void restart() {
        std::lock_guard<std::mutex> lock(mutex_);
        stopped_ = false;
    }
    
private:
    std::queue<T> queue_;
    mutable std::mutex mutex_;
    std::condition_variable notEmpty_;
    std::condition_variable notFull_;
    size_t maxSize_;
    bool stopped_;
};

} // namespace player
