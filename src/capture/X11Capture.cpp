#include "capture/X11Capture.h"
#include <iostream>

X11Capture::X11Capture(int w, int h) : m_width(w), m_height(h) {
    m_display = XOpenDisplay(nullptr);
    if (!m_display) {
        throw std::runtime_error("Failed to open X display");
    }

    m_root = DefaultRootWindow(m_display);

    m_sws = sws_getContext(
        m_width, m_height, AV_PIX_FMT_BGRA,
        m_width, m_height, AV_PIX_FMT_YUV420P,
        SWS_FAST_BILINEAR, nullptr, nullptr, nullptr
    );

    if (!m_sws) {
        throw std::runtime_error("Failed to create swscale context");
    }

    m_yuvFrame.resize(m_width * m_height * 3 / 2);
}

X11Capture::~X11Capture() {
    if (m_sws) sws_freeContext(m_sws);
    if (m_display) XCloseDisplay(m_display);
}

bool X11Capture::grab(Frame& out) {
    XImage* img = XGetImage(m_display, m_root, 0, 0, m_width, m_height, AllPlanes, ZPixmap);
    if (!img) {
        std::cerr << "XGetImage failed" << std::endl;
        return false;
    }

    uint8_t* srcSlice[1] = { (uint8_t*)img->data };
    int srcStride[1] = { img->bytes_per_line };

    uint8_t* dstY  = m_yuvFrame.data();
    uint8_t* dstU  = dstY + m_width * m_height;
    uint8_t* dstV  = dstU + (m_width * m_height) / 4;

    uint8_t* dstSlices[3] = { dstY, dstU, dstV };
    int dstStride[3] = { m_width, m_width / 2, m_width / 2 };

    sws_scale(m_sws, srcSlice, srcStride, 0, m_height, dstSlices, dstStride);

    XDestroyImage(img);

    out.y.assign(dstY, dstY + m_width * m_height);
    out.u.assign(dstU, dstU + (m_width * m_height) / 4);
    out.v.assign(dstV, dstV + (m_width * m_height) / 4);

    return true;
}
