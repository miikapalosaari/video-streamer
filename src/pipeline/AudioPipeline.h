#pragma once
#include <atomic>
#include <functional>
#include <thread>
#include <cstdint>
#include <cstddef>

class AudioPipeline {
public:
    using OutputCallback = std::function<void(const uint8_t* data, size_t size)>;

    ~AudioPipeline() { stop(); }

    void setOutputCallback(OutputCallback cb) { m_cb = std::move(cb); }
    bool start();
    void stop();

private:
    void run();

    std::atomic<bool> m_running{false};
    std::thread m_thread;
    OutputCallback m_cb;
};
