#pragma once

#include "capture/DRMCapture.h"
#include <cstdint>
#include <string>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <gbm.h>

struct Nv12DmaBuf {
    int yFd = -1;
    int uvFd = -1;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t yStride = 0;
    uint32_t uvStride = 0;
    uint32_t ySize = 0;
    uint32_t uvSize = 0;
    uint32_t uvOffset = 0;
    uint64_t modifier = 0;
};

class EGLConverter {
public:
    explicit EGLConverter(uint32_t width, uint32_t height, const std::string& renderNode = "/dev/dri/renderD128");
    ~EGLConverter();

    bool init();
    bool convert(const DmaBufFrame& in, Nv12DmaBuf& out);
    bool convertInto(const DmaBufFrame& in, const Nv12DmaBuf& dst);

private:
    bool initEGL();
    bool initShaders();
    bool initOutputBuffers();

    uint32_t m_width;
    uint32_t m_height;
    std::string m_renderNode;

    int m_drmFd = -1;
    gbm_device* m_gbm = nullptr;
    EGLDisplay m_eglDpy = EGL_NO_DISPLAY;
    EGLContext m_eglCtx = EGL_NO_CONTEXT;

    PFNEGLCREATEIMAGEKHRPROC m_eglCreateImageKHR = nullptr;
    PFNEGLDESTROYIMAGEKHRPROC m_eglDestroyImageKHR = nullptr;
    PFNGLEGLIMAGETARGETTEXTURE2DOESPROC m_glEGLImageTargetTexture2DOES = nullptr;

    GLuint m_progY = 0;
    GLuint m_progUV = 0;
    GLuint m_srcTex = 0;
    GLuint m_fboY = 0;
    GLuint m_fboUV = 0;
    GLuint m_texY = 0;
    GLuint m_texUV = 0;

    gbm_bo* m_boY = nullptr;
    EGLImageKHR m_imgY = EGL_NO_IMAGE_KHR;
    EGLImageKHR m_imgUV = EGL_NO_IMAGE_KHR;
    int m_fdY = -1;
    int m_fdUV = -1;
};
