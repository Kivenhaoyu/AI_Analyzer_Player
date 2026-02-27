#pragma once

#include <queue>
#include <vector>
#include <mutex>
#include <condition_variable>
#include <optional>
#include <chrono>
#include <functional>

namespace player {

// 按PTS排序的优先级阻塞队列（用于视频帧重排序）
template<typename T>
class PriorityBlockingQueue {
public:
    // comparator: 返回true表示a的优先级高于b（a应排在前面）
    // 默认按PTS升序排列（小PTS先出队）
    explicit PriorityBlockingQueue(size_t maxSize = 100,
                                   std::function<bool(const T&, const T&)> comparator = nullptr)
        : maxSize_(maxSize), 
          stopped_(false),
          comparator_(comparator ? comparator : [](const T& a, const T& b) { return a.pts > b.pts; }),
          queue_(comparator_) {
        // 比较器在初始化列表中设置，确保priority_queue正确构造
    }
    
    // 入队（阻塞直到有空间）
    bool push(T&& item) {
        std::unique_lock<std::mutex> lock(mutex_);
        notFull_.wait(lock, [this] { return queue_.size() < maxSize_ || stopped_; });
        
        if (stopped_) return false;
        
        queue_.push(std::move(item));
        notEmpty_.notify_one();
        return true;
    }
    
    // 出队（阻塞直到有数据）- 返回PTS最小的帧
    std::optional<T> pop() {
        std::unique_lock<std::mutex> lock(mutex_);
        notEmpty_.wait(lock, [this] { return !queue_.empty() || stopped_; });
        
        if (stopped_ && queue_.empty()) {
            return std::nullopt;
        }
        
        T item = std::move(const_cast<T&>(queue_.top()));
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
        
        T item = std::move(const_cast<T&>(queue_.top()));
        queue_.pop();
        notFull_.notify_one();
        return item;
    }
    
    // 查看队首元素（不移除）
    std::optional<T> peek() const {
        std::lock_guard<std::mutex> lock(mutex_);
        if (queue_.empty()) {
            return std::nullopt;
        }
        return queue_.top();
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
        // 创建新的空队列并交换
        decltype(queue_) empty(comparator_);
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
    size_t maxSize_;
    bool stopped_;
    std::function<bool(const T&, const T&)> comparator_;
    std::priority_queue<T, std::vector<T>, std::function<bool(const T&, const T&)>> queue_;
    mutable std::mutex mutex_;
    std::condition_variable notEmpty_;
    std::condition_variable notFull_;
};

} // namespace player
