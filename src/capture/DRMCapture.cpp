#include "capture/DRMCapture.h"
#include <fcntl.h>
#include <iostream>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include <cerrno>
#include <cstring>

DRMCapture::DRMCapture(const std::string& device) : m_device(device) {}

DRMCapture::~DRMCapture() {
    if (m_drmFd >= 0) {
        close(m_drmFd);
    }
}

bool DRMCapture::init() {
    m_drmFd = open(m_device.c_str(), O_RDONLY | O_CLOEXEC);
    if (m_drmFd < 0) {
        std::cerr << "Failed to open " << m_device << ": " << std::strerror(errno) << std::endl;
        return false;
    }

    drmSetClientCap(m_drmFd, DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1);

    if (!findActiveCrtc()) {
        std::cerr << "No connected/active CRTC found on " << m_device << std::endl;
        return false;
    }

    return true;
}

bool DRMCapture::findActiveCrtc() {
    drmModeRes* res = drmModeGetResources(m_drmFd);
    if (!res) {
        std::cerr << "drmModeGetResources failed" << std::endl;
        return false;
    }

    for (int i = 0; i < res->count_connectors; ++i) {
        drmModeConnector* conn = drmModeGetConnector(m_drmFd, res->connectors[i]);
        if (!conn) continue;

        if (conn->connection == DRM_MODE_CONNECTED && conn->encoder_id != 0) {
            drmModeEncoder* enc = drmModeGetEncoder(m_drmFd, conn->encoder_id);
            if (enc) {
                if (enc->crtc_id != 0) {
                    m_crtcId = enc->crtc_id;
                    std::cout << "Found CRTC via connector: " << m_crtcId << std::endl;
                    drmModeFreeEncoder(enc);
                    drmModeFreeConnector(conn);
                    drmModeFreeResources(res);
                    return true;
                }
                drmModeFreeEncoder(enc);
            }
        }
        drmModeFreeConnector(conn);
    }

    for (int i = 0; i < res->count_crtcs; ++i) {
        drmModeCrtc* crtc = drmModeGetCrtc(m_drmFd, res->crtcs[i]);
        if (!crtc) continue;

        if (crtc->mode_valid && crtc->buffer_id != 0) {
            m_crtcId = crtc->crtc_id;
            std::cout << "Found active CRTC via fallback: " << m_crtcId
                      << " (" << crtc->width << "x" << crtc->height << ")"
                      << std::endl;
            drmModeFreeCrtc(crtc);
            drmModeFreeResources(res);
            return true;
        }
        drmModeFreeCrtc(crtc);
    }

    drmModeFreeResources(res);
    return false;
}

bool DRMCapture::grab(DmaBufFrame& out) {
    if (m_drmFd < 0 || m_crtcId == 0) {
        return false;
    }

    drmModeCrtc* crtc = drmModeGetCrtc(m_drmFd, m_crtcId);
    if (!crtc || crtc->buffer_id == 0) {
        if (crtc) drmModeFreeCrtc(crtc);
        return false;
    }

    drmModeFB2* fb = drmModeGetFB2(m_drmFd, crtc->buffer_id);
    drmModeFreeCrtc(crtc);
    if (!fb) {
        std::cerr << "drmModeGetFB2 failed (do you have CAP_SYS_ADMIN?)" << std::endl;
        return false;
    }

    int primeFd = -1;
    int ret = drmPrimeHandleToFD(m_drmFd, fb->handles[0], DRM_CLOEXEC | DRM_RDWR, &primeFd);
    if (ret != 0 || primeFd < 0) {
        std::cerr << "drmPrimeHandleToFD failed" << std::endl;
        drmModeFreeFB2(fb);
        return false;
    }

    out.fd = primeFd;
    out.width = fb->width;
    out.height = fb->height;
    out.stride = fb->pitches[0];
    out.format = fb->pixel_format;
    out.modifier = fb->modifier;

    drmModeFreeFB2(fb);
    return true;
}
