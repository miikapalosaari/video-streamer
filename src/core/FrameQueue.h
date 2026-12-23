#pragma once

#include <queue>
#include <mutex>
#include <condition_variable>
#include <utility>
#include <cstddef>

template <typename T>
class FrameQueue {
public:
    explicit FrameQueue(std::size_t maxSize = 3) : m_maxSize(maxSize) {}

    void push(T item) {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_queue.size() >= m_maxSize) { 
                m_queue.pop();
            }
            m_queue.push(std::move(item));
        }
        m_cv.notify_one();
    }

    bool pop(T& item) {
        std::unique_lock<std::mutex> lock(m_mutex);
        m_cv.wait(lock, [&] { return !m_queue.empty() || m_stopped; });

        if (m_stopped && m_queue.empty()) {
            return false;
        }
        item = std::move(m_queue.front());
        m_queue.pop();
        return true;
    }

    void stop() {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_stopped = true;
        }
        m_cv.notify_all();
    }

    bool empty() {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_queue.empty();
    }

private:
    std::queue<T> m_queue;
    std::mutex m_mutex;
    std::condition_variable m_cv;
    std::size_t m_maxSize;
    bool m_stopped = false;
};
