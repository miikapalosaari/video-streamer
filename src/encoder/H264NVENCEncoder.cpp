#include "encoder/H264NVENCEncoder.h"
#include <cstring>
#include <iostream>


H264NVENCEncoder::H264NVENCEncoder() = default;

H264NVENCEncoder::~H264NVENCEncoder() {
    if (m_ctx) {
        avcodec_free_context(&m_ctx);
    }

    if (m_frame) {
        av_frame_free(&m_frame);
    }
}

bool H264NVENCEncoder::init(const EncoderConfig& cfg) {
    m_width = cfg.width;
    m_height = cfg.height;

    const AVCodec* codec = avcodec_find_encoder_by_name("h264_nvenc");
    if (!codec) {
        std::cerr << "NVENC H264 encoder not found" << std::endl;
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
    m_ctx->pix_fmt = AV_PIX_FMT_YUV420P;
    m_ctx->bit_rate = cfg.bitrate;
    m_ctx->gop_size = cfg.fps;
    m_ctx->max_b_frames = 0;

    av_opt_set(m_ctx->priv_data, "preset", "p4", 0);
    av_opt_set(m_ctx->priv_data, "annexb", "1", 0);

    m_ctx->flags |= AV_CODEC_FLAG_LOW_DELAY;

    if (avcodec_open2(m_ctx, codec, nullptr) < 0) {
        std::cerr << "Failed to open NVENC encoder" << std::endl;
        return false;
    }

    m_frame = av_frame_alloc();
    if (!m_frame) {
        std::cerr << "Failed to alloc frame" << std::endl;
        return false;
    }

    m_frame->format = m_ctx->pix_fmt;
    m_frame->width = cfg.width;
    m_frame->height = cfg.height;

    if (av_frame_get_buffer(m_frame, 32) < 0) {
        std::cerr << "av_frame_get_buffer failed" << std::endl;
        return false;
    }
    return true;
}

bool H264NVENCEncoder::encode(const Frame& in, std::vector<uint8_t>& out) {
    if (!m_ctx || !m_frame) {
        std::cerr << "m_ctx or m_frame is nullptr" << std::endl;
        return false;
    }

    if (av_frame_make_writable(m_frame) < 0) {
        std::cerr << "av_frame_make_writable failed" << std::endl;
        return false;
    }

    if (m_forceKeyFrame.exchange(false)) {
        m_frame->pict_type = AV_PICTURE_TYPE_I;
    }
    else {
        m_frame->pict_type = AV_PICTURE_TYPE_NONE;
    }

    const int ySize = m_width * m_height;
    const int uvSize = ySize / 4;

    std::memcpy(m_frame->data[0], in.y.data(), ySize);
    std::memcpy(m_frame->data[1], in.u.data(), uvSize);
    std::memcpy(m_frame->data[2], in.v.data(), uvSize);

    m_frame->pts = m_pts++;

    if (avcodec_send_frame(m_ctx, m_frame) < 0) {
        std::cerr << "avcodec_send_frame failed" << std::endl;
        return false;
    }

    AVPacket packet;
    av_init_packet(&packet);

    while (avcodec_receive_packet(m_ctx, &packet) == 0) {
        out.assign(packet.data, packet.data + packet.size);

        av_packet_unref(&packet);
        return true;
    }
    return false;
}

void H264NVENCEncoder::requestKeyFrame() {
    m_forceKeyFrame.store(true, std::memory_order_relaxed);
}

std::string H264NVENCEncoder::getSdp() const {
    return
        "a=rtpmap:96 H264/90000\r\n"
        "a=rtcp-fb:96 nack\r\n"
        "a=rtcp-fb:96 nack pli\r\n"
        "a=fmtp:96 profile-level-id=42e01f;packetization-mode=1\r\n";
}

void H264NVENCEncoder::setupPacketizer(int track, rtcPacketizerInit& packetizer) const {
    packetizer.nalSeparator = RTC_NAL_SEPARATOR_LONG_START_SEQUENCE;
    rtcSetH264Packetizer(track, &packetizer);
}
