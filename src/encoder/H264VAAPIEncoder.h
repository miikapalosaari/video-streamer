#pragma once

#include "encoder/IEncoder.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
#include <libavutil/opt.h>
}

#include <atomic>

class H264VAAPIEncoder : public IEncoder {

public:
    H264VAAPIEncoder();
    ~H264VAAPIEncoder() override;

    bool init(const EncoderConfig& cfg) override;
    bool encode(const Frame& frame, std::vector<uint8_t>& out) override;
    void requestKeyFrame() override;
    std::string getSdp() const override;
    void setupPacketizer(int track, rtcPacketizerInit& packetizer) const override;
private:
    bool initHwContext(int width, int height);

    AVCodecContext* m_ctx = nullptr;
    AVBufferRef* m_hwDeviceCtx = nullptr;
    AVBufferRef* m_hwFramesCtx = nullptr;
    AVFrame* m_swFrame = nullptr;
    AVFrame* m_hwFrame = nullptr;

    int m_width = 0;
    int m_height = 0;
    int64_t m_pts = 0;

    std::atomic<bool> m_forceKeyFrame{false};
};
