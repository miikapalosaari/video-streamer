#include "encoder/H264VAAPIEncoder.h"
#include <drm/drm_fourcc.h>
#include <iostream>
#include <cstring>

extern "C" {
#include <libavutil/hwcontext_drm.h>
}

H264VAAPIEncoder::H264VAAPIEncoder() = default;

H264VAAPIEncoder::~H264VAAPIEncoder() {
    if (m_vaDpy && m_importedSurface != VA_INVALID_SURFACE) {
        vaDestroySurfaces(m_vaDpy, &m_importedSurface, 1);
        m_importedSurface = VA_INVALID_SURFACE;
    }

    if (m_vaDpy && m_vppCtx != VA_INVALID_ID) {
        vaDestroyContext(m_vaDpy, m_vppCtx);
        m_vppCtx = VA_INVALID_ID;
    }
    if (m_vaDpy && m_vppConfig != VA_INVALID_ID) {
        vaDestroyConfig(m_vaDpy, m_vppConfig);
        m_vppConfig = VA_INVALID_ID;
    }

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

    auto* deviceCtx = reinterpret_cast<AVHWDeviceContext*>(m_hwDeviceCtx->data);
    auto* vaapiCtx = static_cast<AVVAAPIDeviceContext*>(deviceCtx->hwctx);
    m_vaDpy = vaapiCtx->display;

    if (vaCreateConfig(m_vaDpy, VAProfileNone, VAEntrypointVideoProc,
                       nullptr, 0, &m_vppConfig) != VA_STATUS_SUCCESS) {
        std::cerr << "vaCreateConfig(VPP) failed" << std::endl;
        return false;
    }
    if (vaCreateContext(m_vaDpy, m_vppConfig, width, height,
                        VA_PROGRESSIVE, nullptr, 0, &m_vppCtx) != VA_STATUS_SUCCESS) {
        std::cerr << "vaCreateContext(VPP) failed" << std::endl;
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
    framesCtx->initial_pool_size = 16;

    err = av_hwframe_ctx_init(m_hwFramesCtx);
    if (err < 0) {
        std::cerr << "Failed to init VAAPI frames context" << std::endl;
        return false;
    }
    return true;
}

VASurfaceID H264VAAPIEncoder::importNv12Surface(const Nv12DmaBuf& in) {
    if (!m_vaDpy) return VA_INVALID_SURFACE;
    if (m_importedSurface != VA_INVALID_SURFACE) return m_importedSurface;

    VADRMPRIMESurfaceDescriptor desc{};
    desc.fourcc = VA_FOURCC_NV12;
    desc.width = in.width;
    desc.height = in.height;

    desc.num_objects = 1;
    desc.objects[0].fd = in.yFd;
    desc.objects[0].size = in.ySize + in.uvSize;
    desc.objects[0].drm_format_modifier = in.modifier;

    desc.num_layers = 1;
    desc.layers[0].drm_format = DRM_FORMAT_NV12;
    desc.layers[0].num_planes = 2;

    desc.layers[0].object_index[0] = 0;
    desc.layers[0].offset[0] = 0;
    desc.layers[0].pitch[0] = in.yStride;

    desc.layers[0].object_index[1] = 0;
    desc.layers[0].offset[1] = in.ySize;
    desc.layers[0].pitch[1] = in.uvStride;

    VASurfaceAttrib attribs[2]{};
    attribs[0].type = VASurfaceAttribMemoryType;
    attribs[0].flags = VA_SURFACE_ATTRIB_SETTABLE;
    attribs[0].value.type = VAGenericValueTypeInteger;
    attribs[0].value.value.i = VA_SURFACE_ATTRIB_MEM_TYPE_DRM_PRIME_2;

    attribs[1].type = VASurfaceAttribExternalBufferDescriptor;
    attribs[1].flags = VA_SURFACE_ATTRIB_SETTABLE;
    attribs[1].value.type = VAGenericValueTypePointer;
    attribs[1].value.value.p = &desc;

    std::cout << "[VAAPI] importNv12: " << in.width << "x" << in.height
              << " stride=" << in.yStride << " ySize=" << in.ySize
              << " uvSize=" << in.uvSize << " total=" << (in.ySize + in.uvSize)
              << std::endl;

    VASurfaceID surface = VA_INVALID_SURFACE;
    VAStatus st = vaCreateSurfaces(m_vaDpy, VA_RT_FORMAT_YUV420,
                                   in.width, in.height,
                                   &surface, 1,
                                   attribs, 2);
    if (st != VA_STATUS_SUCCESS) {
        std::cerr << "importNv12Surface failed: " << vaErrorStr(st) << std::endl;
        return VA_INVALID_SURFACE;
    }

    m_importedSurface = surface;
    return m_importedSurface;
}

bool H264VAAPIEncoder::encodeDmaBuf(const Nv12DmaBuf& in, std::vector<uint8_t>& out) {
    if (!m_ctx || !m_hwFrame) return false;

    VASurfaceID srcSurf = importNv12Surface(in);
    if (srcSurf == VA_INVALID_SURFACE) return false;

    av_frame_unref(m_hwFrame);
    if (av_hwframe_get_buffer(m_hwFramesCtx, m_hwFrame, 0) < 0) {
        std::cerr << "av_hwframe_get_buffer failed" << std::endl;
        return false;
    }

    auto dstSurf = static_cast<VASurfaceID>(reinterpret_cast<uintptr_t>(m_hwFrame->data[3]));

    VARectangle rect{0, 0, static_cast<uint16_t>(in.width), static_cast<uint16_t>(in.height)};
    VAProcPipelineParameterBuffer param{};
    param.surface = srcSurf;
    param.surface_region = &rect;
    param.output_region = &rect;
    param.surface_color_standard = VAProcColorStandardBT709;
    param.output_color_standard = VAProcColorStandardBT709;
    param.filter_flags = VA_FILTER_SCALING_FAST;

    VABufferID paramBuf = VA_INVALID_ID;
    VAStatus st = vaCreateBuffer(m_vaDpy, m_vppCtx,
                                 VAProcPipelineParameterBufferType,
                                 sizeof(param), 1, &param, &paramBuf);
    if (st == VA_STATUS_SUCCESS) {
        st = vaBeginPicture(m_vaDpy, m_vppCtx, dstSurf);
    }
    if (st == VA_STATUS_SUCCESS) {
        st = vaRenderPicture(m_vaDpy, m_vppCtx, &paramBuf, 1);
    }
    if (st == VA_STATUS_SUCCESS) {
        st = vaEndPicture(m_vaDpy, m_vppCtx);
    }
    if (st == VA_STATUS_SUCCESS) {
        st = vaSyncSurface(m_vaDpy, dstSurf); // Ensure VPP finishes reading srcSurf before next GL write
    }
    if (paramBuf != VA_INVALID_ID) {
        vaDestroyBuffer(m_vaDpy, paramBuf);
    }
    if (st != VA_STATUS_SUCCESS) {
        std::cerr << "VPP NV12 blit failed: " << vaErrorStr(st) << std::endl;
        return false;
    }

    m_hwFrame->pts = m_pts++;
    m_hwFrame->pict_type = m_forceKeyFrame.exchange(false)
        ? AV_PICTURE_TYPE_I
        : AV_PICTURE_TYPE_NONE;

    int ret = avcodec_send_frame(m_ctx, m_hwFrame);
    if (ret < 0) {
        char errbuf[AV_ERROR_MAX_STRING_SIZE]{};
        av_strerror(ret, errbuf, sizeof(errbuf));
        std::cerr << "avcodec_send_frame(DmaBuf) failed: " << errbuf << " (" << ret << ")" << std::endl;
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

bool H264VAAPIEncoder::encodeExportedSurface(std::vector<uint8_t>& out) {
    if (!m_ctx || !m_hwFrame) return false;

    m_hwFrame->pts = m_pts++;
    m_hwFrame->pict_type = m_forceKeyFrame.exchange(false)
        ? AV_PICTURE_TYPE_I
        : AV_PICTURE_TYPE_NONE;

    int ret = avcodec_send_frame(m_ctx, m_hwFrame);
    if (ret < 0) {
        char errbuf[AV_ERROR_MAX_STRING_SIZE]{};
        av_strerror(ret, errbuf, sizeof(errbuf));
        std::cerr << "avcodec_send_frame(exported) failed: " << errbuf << " (" << ret << ")" << std::endl;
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

   // av_opt_set(m_ctx->priv_data, "rc_mode", "CBR", 0);
    //av_opt_set_int(m_ctx->priv_data, "async_depth", 1, 0);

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

bool H264VAAPIEncoder::exportSurface(Nv12DmaBuf& out) {
    if (!m_vaDpy || !m_hwFramesCtx) return false;

    av_frame_unref(m_hwFrame);
    if (av_hwframe_get_buffer(m_hwFramesCtx, m_hwFrame, 0) < 0) {
        std::cerr << "av_hwframe_get_buffer failed" << std::endl;
        return false;
    }

    auto surf = static_cast<VASurfaceID>(reinterpret_cast<uintptr_t>(m_hwFrame->data[3]));

    VADRMPRIMESurfaceDescriptor desc{};
    VAStatus st = vaExportSurfaceHandle(
        m_vaDpy, surf,
        VA_SURFACE_ATTRIB_MEM_TYPE_DRM_PRIME_2,
        VA_EXPORT_SURFACE_WRITE_ONLY | VA_EXPORT_SURFACE_SEPARATE_LAYERS,
        &desc
    );
    if (st != VA_STATUS_SUCCESS) {
        std::cerr << "vaExportSurfaceHandle failed: " << vaErrorStr(st) << std::endl;
        return false;
    }

    // Separate layers: layer 0 = R8 (Y), layer 1 = GR88 (UV)
    out.width = desc.width;
    out.height = desc.height;
    out.yFd = desc.objects[desc.layers[0].object_index[0]].fd;
    out.yStride = desc.layers[0].pitch[0];
    out.ySize = desc.objects[desc.layers[0].object_index[0]].size;

    out.uvFd = desc.objects[desc.layers[1].object_index[0]].fd;
    out.uvStride = desc.layers[1].pitch[0];
    out.uvSize = desc.objects[desc.layers[1].object_index[0]].size;
    out.uvOffset = desc.layers[1].offset[0];
    out.modifier = desc.objects[0].drm_format_modifier;

    /*
    std::cout << "[VAAPI] exported: " << out.width << "x" << out.height
              << " yStride=" << out.yStride << " uvStride=" << out.uvStride
              << " uvOffset=" << out.uvOffset
              << " mod=0x" << std::hex << out.modifier << std::dec << std::endl;
    */
    return true;
}
