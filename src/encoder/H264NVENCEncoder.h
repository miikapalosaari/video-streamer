#pragma once

#include "encoder/IEncoder.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/frame.h>
#include <libavutil/opt.h>
}

#include <atomic>

class H264NVENCEncoder : public IEncoder {
public:
    H264NVENCEncoder();
    ~H264NVENCEncoder();

    bool init(const EncoderConfig& cfg) override;
    bool encode(const Frame& frame, std::vector<uint8_t>& out) override;
    void requestKeyFrame() override;
    std::string getSdp() const override;
    void setupPacketizer(int track, rtcPacketizerInit& packetizer) const override;

private:
    AVCodecContext* m_ctx = nullptr;
    AVFrame* m_frame = nullptr;

    int m_width = 0;
    int m_height = 0;
    int64_t m_pts = 0;

    std::atomic<bool> m_forceKeyFrame{false};
};
