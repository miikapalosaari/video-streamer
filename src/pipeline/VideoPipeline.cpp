#include "pipeline/VideoPipeline.h"

void VideoPipeline::setEncoder(std::unique_ptr<IEncoder> encoder) {
    m_encoder = std::move(encoder);
}

void VideoPipeline::setOutputCallback(EncodedCallback cb) {
    m_output = std::move(cb);
}

void VideoPipeline::start(int width, int height, int fps, int bitrate) {
    m_running = true;

    m_worker = std::thread([=] {
        EncoderConfig cfg;
        cfg.width = width;
        cfg.height = height;
        cfg.fps = fps;
        cfg.bitrate = bitrate;

        m_encoder->init(cfg);

        workerLoop();
    });
}

void VideoPipeline::workerLoop() {
    while (m_running) {
        Frame f;
        if (!m_queue.pop(f)) {
            break;
        }

        std::vector<uint8_t> encoded;
        if (!m_encoder->encode(f, encoded)) {
            continue;
        }

        if (m_output) {
            m_output(encoded);
        }
    }
}

void VideoPipeline::pushFrame(Frame f) {
    m_queue.push(std::move(f));
}

void VideoPipeline::pushDmaBuf(const Nv12DmaBuf& frame) {
    if (!m_running || !m_encoder) return;

    std::vector<uint8_t> encoded;
    if (!m_encoder->encodeDmaBuf(frame, encoded)) {
        return;
    }

    if (m_output) {
        m_output(encoded);
    }
}

bool VideoPipeline::exportSurface(Nv12DmaBuf& out) {
    if (!m_running || !m_encoder) return false;
    return m_encoder->exportSurface(out);
}

void VideoPipeline::encodeExportedSurface() {
    if (!m_running || !m_encoder) return;

    std::vector<uint8_t> encoded;
    if (!m_encoder->encodeExportedSurface(encoded)) {
        return;
    }

    if (m_output) {
        m_output(encoded);
    }
}

void VideoPipeline::stop() {
    m_running = false;
    m_queue.stop();
    if (m_worker.joinable()) {
        m_worker.join();
    }
}

void VideoPipeline::requestKeyFrame() {
    if (m_encoder) {
        m_encoder->requestKeyFrame();
    }
}

IEncoder* VideoPipeline::getEncoder() const {
    return m_encoder.get();
}
