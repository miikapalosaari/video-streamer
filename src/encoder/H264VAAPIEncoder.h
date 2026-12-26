#pragma once

#include "encoder/IEncoder.h"
#include "encoder/EGLConverter.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
#include <libavutil/hwcontext_vaapi.h>
#include <libavutil/opt.h>
}

#include <va/va.h>
#include <va/va_drmcommon.h>
#include <atomic>

class H264VAAPIEncoder : public IEncoder {

public:
    H264VAAPIEncoder();
    ~H264VAAPIEncoder() override;

    bool init(const EncoderConfig& cfg) override;
    bool encode(const Frame& frame, std::vector<uint8_t>& out) override;
    bool encodeDmaBuf(const Nv12DmaBuf& frame, std::vector<uint8_t>& out) override;
    bool exportSurface(Nv12DmaBuf& out) override;
    bool encodeExportedSurface(std::vector<uint8_t>& out) override;
    void requestKeyFrame() override;
    std::string getSdp() const override;
    void setupPacketizer(int track, rtcPacketizerInit& packetizer) const override;
private:
    bool initHwContext(int width, int height);
    VASurfaceID importNv12Surface(const Nv12DmaBuf& in);

    AVCodecContext* m_ctx = nullptr;
    AVBufferRef* m_hwDeviceCtx = nullptr;
    AVBufferRef* m_hwFramesCtx = nullptr;
    AVFrame* m_swFrame = nullptr;
    AVFrame* m_hwFrame = nullptr;

    VADisplay m_vaDpy = nullptr;
    VASurfaceID m_importedSurface = VA_INVALID_SURFACE;
    VAConfigID m_vppConfig = VA_INVALID_ID;
    VAContextID m_vppCtx = VA_INVALID_ID;

    int m_width = 0;
    int m_height = 0;
    int64_t m_pts = 0;

    std::atomic<bool> m_forceKeyFrame{false};
};
