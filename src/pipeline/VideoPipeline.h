#pragma once

#include <functional>
#include <thread>
#include <atomic>
#include <memory>

#include "core/Frame.h"
#include "core/FrameQueue.h"
#include "encoder/IEncoder.h"

class VideoPipeline {
public:
    using EncodedCallback = std::function<void(std::vector<uint8_t>&)>;

    void start(int width, int height, int fps, int bitrate);
    void stop();

    void pushFrame(Frame f);
    void pushDmaBuf(const Nv12DmaBuf& frame);

    bool exportSurface(Nv12DmaBuf& out);
    void encodeExportedSurface();

    void setEncoder(std::unique_ptr<IEncoder> encoder);
    void setOutputCallback(EncodedCallback cb);

    void requestKeyFrame();

    IEncoder* getEncoder() const;

private:
    void workerLoop();

    FrameQueue<Frame> m_queue;
    std::thread m_worker;
    std::atomic<bool> m_running{false};

    std::unique_ptr<IEncoder> m_encoder;
    EncodedCallback m_output;
};
