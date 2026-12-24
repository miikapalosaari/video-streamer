#include "encoder/H264VAAPIEncoder.h"
#include <iostream>
#include <cstring>

H264VAAPIEncoder::H264VAAPIEncoder() = default;

H264VAAPIEncoder::~H264VAAPIEncoder() {
    if (m_hwFrame) av_frame_free(&m_hwFrame);
    if (m_swFrame) av_frame_free(&m_swFrame);
    if (m_ctx) avcodec_free_context(&m_ctx);
    if (m_hwFramesCtx) av_buffer_unref(&m_hwFramesCtx);
    if (m_hwDeviceCtx) av_buffer_unref(&m_hwDeviceCtx);
}

bool H264VAAPIEncoder::initHwContext(int width, int height) {
    int err = av_hwdevice_ctx_create(&m_hwDeviceCtx, AV_HWDEVICE_TYPE_VAAPI, "/dev/dri/renderD128", nullptr, 0);
    if (err < 0) {
        std::cerr << "Failed to create VAAPI device context" << std::endl;
        return false;
    }

    m_hwFramesCtx = av_hwframe_ctx_alloc(m_hwDeviceCtx);
    if (!m_hwFramesCtx) {
        std::cerr << "Failed to alloc VAAPI frames context" << std::endl;
        return false;
    }

    auto* framesCtx = reinterpret_cast<AVHWFramesContext*>(m_hwFramesCtx->data);
    framesCtx->format = AV_PIX_FMT_VAAPI;
    framesCtx->sw_format = AV_PIX_FMT_NV12;
    framesCtx->width = width;
    framesCtx->height = height;
    framesCtx->initial_pool_size = 8;

    err = av_hwframe_ctx_init(m_hwFramesCtx);
    if (err < 0) {
        std::cerr << "Failed to init VAAPI frames context" << std::endl;
        return false;
    }
    return true;
}

bool H264VAAPIEncoder::init(const EncoderConfig& cfg) {
    m_width = cfg.width;
    m_height = cfg.height;

    const AVCodec* codec = avcodec_find_encoder_by_name("h264_vaapi");
    if (!codec) {
        std::cerr << "VAAPI H264 encoder (h264_vaapi) not found" << std::endl;
        return false;
    }

    if (!initHwContext(cfg.width, cfg.height)) {
        return false;
    }

    m_ctx = avcodec_alloc_context3(codec);
    if (!m_ctx) {
        std::cerr << "Context alloc failed" << std::endl;
        return false;
    }

    m_ctx->width = cfg.width;
    m_ctx->height = cfg.height;
    m_ctx->time_base = {1, cfg.fps};
    m_ctx->framerate = {cfg.fps, 1};
    m_ctx->pix_fmt = AV_PIX_FMT_VAAPI;
    m_ctx->bit_rate = cfg.bitrate;
    m_ctx->gop_size = cfg.fps;
    m_ctx->max_b_frames = 0;
    m_ctx->flags |= AV_CODEC_FLAG_LOW_DELAY;
    m_ctx->hw_frames_ctx = av_buffer_ref(m_hwFramesCtx);

    av_opt_set(m_ctx->priv_data, "rc_mode", "CBR", 0);
    av_opt_set_int(m_ctx->priv_data, "async_depth", 1, 0);

    if (avcodec_open2(m_ctx, codec, nullptr) < 0) {
        std::cerr << "Failed to open VAAPI H264 encoder" << std::endl;
        return false;
    }

    m_swFrame = av_frame_alloc();
    m_hwFrame = av_frame_alloc();
    if (!m_swFrame || !m_hwFrame) {
        std::cerr << "Failed to alloc frames" << std::endl;
        return false;
    }

    m_swFrame->format = AV_PIX_FMT_NV12;
    m_swFrame->width = cfg.width;
    m_swFrame->height = cfg.height;
    if (av_frame_get_buffer(m_swFrame, 32) < 0) {
        std::cerr << "av_frame_get_buffer failed for swFrame" << std::endl;
        return false;
    }
    return true;
}

bool H264VAAPIEncoder::encode(const Frame& in, std::vector<uint8_t>& out) {
    if (!m_ctx || !m_swFrame || !m_hwFrame) {
        return false;
    }

    if (av_frame_make_writable(m_swFrame) < 0) {
        return false;
    }

    // Copy Y plane
    for (int y = 0; y < m_height; ++y) {
        std::memcpy(m_swFrame->data[0] + y * m_swFrame->linesize[0], in.y.data() + y * m_width, m_width);
    }

    const int uvWidth = m_width / 2;
    const int uvHeight = m_height / 2;
    for (int y = 0; y < uvHeight; ++y) {
        uint8_t* dst = m_swFrame->data[1] + y * m_swFrame->linesize[1];
        const uint8_t* srcU = in.u.data() + y * uvWidth;
        const uint8_t* srcV = in.v.data() + y * uvWidth;
        for (int x = 0; x < uvWidth; ++x) {
            dst[2 * x] = srcU[x];
            dst[2 * x + 1] = srcV[x];
        }
    }

    av_frame_unref(m_hwFrame);
    if (av_hwframe_get_buffer(m_hwFramesCtx, m_hwFrame, 0) < 0) {
        std::cerr << "av_hwframe_get_buffer failed for hwFrame" << std::endl;
        return false;
    }

    if (av_hwframe_transfer_data(m_hwFrame, m_swFrame, 0) < 0) {
        std::cerr << "av_hwframe_transfer_data failed" << std::endl;
        return false;
    }

    m_hwFrame->pts = m_pts++;
    m_hwFrame->pict_type = m_forceKeyFrame.exchange(false)
        ? AV_PICTURE_TYPE_I
        : AV_PICTURE_TYPE_NONE;

    if (avcodec_send_frame(m_ctx, m_hwFrame) < 0) {
        std::cerr << "avcodec_send_frame failed" << std::endl;
        return false;
    }

    AVPacket* packet = av_packet_alloc();
    bool gotPacket = false;
    if (avcodec_receive_packet(m_ctx, packet) == 0) {
        out.assign(packet->data, packet->data + packet->size);
        av_packet_unref(packet);
        gotPacket = true;
    }
    av_packet_free(&packet);
    return gotPacket;
}

void H264VAAPIEncoder::requestKeyFrame() {
    m_forceKeyFrame.store(true, std::memory_order_relaxed);
}

std::string H264VAAPIEncoder::getSdp() const {
    return
        "a=rtpmap:96 H264/90000\r\n"
        "a=rtcp-fb:96 nack\r\n"
        "a=rtcp-fb:96 nack pli\r\n"
        "a=fmtp:96 profile-level-id=42e01f;packetization-mode=1\r\n";
}

void H264VAAPIEncoder::setupPacketizer(int track, rtcPacketizerInit& packetizer) const {
    packetizer.nalSeparator = RTC_NAL_SEPARATOR_LONG_START_SEQUENCE;
    rtcSetH264Packetizer(track, &packetizer);
}
