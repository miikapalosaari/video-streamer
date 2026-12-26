#include "encoder/EGLConverter.h"

#include <drm/drm_fourcc.h>
#include <fcntl.h>
#include <iostream>
#include <unistd.h>

static const char* kVertSrc = R"(
attribute vec2 aPos;
varying vec2 vUv;
void main() {
    vUv = aPos * 0.5 + 0.5;
    gl_Position = vec4(aPos, 0.0, 1.0);
}
)";

static const char* kFragYSrc = R"(
precision mediump float;
uniform sampler2D uTex;
varying vec2 vUv;
void main() {
    vec3 rgb = texture2D(uTex, vUv).rgb;
    float y = 0.1826 * rgb.r + 0.6142 * rgb.g + 0.0620 * rgb.b + 0.0625;
    gl_FragColor = vec4(y, 0.0, 0.0, 1.0);
}
)";

static const char* kFragUVSrc = R"(
precision mediump float;
uniform sampler2D uTex;
varying vec2 vUv;
void main() {
    vec3 rgb = texture2D(uTex, vUv).rgb;
    float u = -0.1006 * rgb.r - 0.3386 * rgb.g + 0.4392 * rgb.b + 0.5;
    float v =  0.4392 * rgb.r - 0.3989 * rgb.g - 0.0403 * rgb.b + 0.5;
    gl_FragColor = vec4(u, v, 0.0, 1.0);
}
)";

static GLuint compileShader(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetShaderInfoLog(s, sizeof(log), nullptr, log);
        std::cerr << "Shader compile error: " << log << std::endl;
        glDeleteShader(s);
        return 0;
    }
    return s;
}

static GLuint linkProgram(const char* vsSrc, const char* fsSrc) {
    GLuint vs = compileShader(GL_VERTEX_SHADER, vsSrc);
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, fsSrc);
    if (!vs || !fs) return 0;

    GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glBindAttribLocation(p, 0, "aPos");
    glLinkProgram(p);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetProgramInfoLog(p, sizeof(log), nullptr, log);
        std::cerr << "Program link error: " << log << std::endl;
        glDeleteProgram(p);
        return 0;
    }
    return p;
}

EGLConverter::EGLConverter(uint32_t width, uint32_t height, const std::string& renderNode)
    : m_width(width), m_height(height), m_renderNode(renderNode) {}

EGLConverter::~EGLConverter() {
    if (m_eglDpy != EGL_NO_DISPLAY) {
        eglMakeCurrent(m_eglDpy, EGL_NO_SURFACE, EGL_NO_SURFACE, m_eglCtx);
        if (m_fboY) glDeleteFramebuffers(1, &m_fboY);
        if (m_fboUV) glDeleteFramebuffers(1, &m_fboUV);
        if (m_texY) glDeleteTextures(1, &m_texY);
        if (m_texUV) glDeleteTextures(1, &m_texUV);
        if (m_srcTex) glDeleteTextures(1, &m_srcTex);
        if (m_progY) glDeleteProgram(m_progY);
        if (m_progUV) glDeleteProgram(m_progUV);
        if (m_imgY != EGL_NO_IMAGE_KHR && m_eglDestroyImageKHR) m_eglDestroyImageKHR(m_eglDpy, m_imgY);
        if (m_imgUV != EGL_NO_IMAGE_KHR && m_eglDestroyImageKHR) m_eglDestroyImageKHR(m_eglDpy, m_imgUV);
        eglDestroyContext(m_eglDpy, m_eglCtx);
        eglTerminate(m_eglDpy);
    }
    if (m_fdY >= 0) close(m_fdY);
    if (m_boY) gbm_bo_destroy(m_boY);
    if (m_gbm) gbm_device_destroy(m_gbm);
    if (m_drmFd >= 0) close(m_drmFd);
}

bool EGLConverter::init() {
    if (!initEGL()) return false;
    if (!initShaders()) return false;
    if (!initOutputBuffers()) return false;
    std::cout << "EGLConverter initialized (" << m_width << "x" << m_height << ")" << std::endl;
    return true;
}

bool EGLConverter::initEGL() {
    m_drmFd = open(m_renderNode.c_str(), O_RDWR | O_CLOEXEC);
    if (m_drmFd < 0) {
        std::cerr << "Failed to open " << m_renderNode << std::endl;
        return false;
    }

    m_gbm = gbm_create_device(m_drmFd);
    if (!m_gbm) {
        std::cerr << "gbm_create_device failed" << std::endl;
        return false;
    }

    m_eglDpy = eglGetDisplay(reinterpret_cast<EGLNativeDisplayType>(m_gbm));
    if (m_eglDpy == EGL_NO_DISPLAY || !eglInitialize(m_eglDpy, nullptr, nullptr)) {
        std::cerr << "eglInitialize failed" << std::endl;
        return false;
    }

    eglBindAPI(EGL_OPENGL_ES_API);
    const EGLint cfgAttribs[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_NONE
    };
    EGLConfig cfg;
    EGLint numCfg = 0;
    if (!eglChooseConfig(m_eglDpy, cfgAttribs, &cfg, 1, &numCfg) || numCfg < 1) {
        std::cerr << "eglChooseConfig failed" << std::endl;
        return false;
    }

    const EGLint ctxAttribs[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    m_eglCtx = eglCreateContext(m_eglDpy, cfg, EGL_NO_CONTEXT, ctxAttribs);
    if (m_eglCtx == EGL_NO_CONTEXT || !eglMakeCurrent(m_eglDpy, EGL_NO_SURFACE, EGL_NO_SURFACE, m_eglCtx)) {
        std::cerr << "eglCreateContext/MakeCurrent failed" << std::endl;
        return false;
    }

    m_eglCreateImageKHR = reinterpret_cast<PFNEGLCREATEIMAGEKHRPROC>(eglGetProcAddress("eglCreateImageKHR"));
    m_eglDestroyImageKHR = reinterpret_cast<PFNEGLDESTROYIMAGEKHRPROC>(eglGetProcAddress("eglDestroyImageKHR"));
    m_glEGLImageTargetTexture2DOES = reinterpret_cast<PFNGLEGLIMAGETARGETTEXTURE2DOESPROC>(eglGetProcAddress("glEGLImageTargetTexture2DOES"));
    if (!m_eglCreateImageKHR || !m_eglDestroyImageKHR || !m_glEGLImageTargetTexture2DOES) {
        std::cerr << "Missing EGL_EXT_image_dma_buf_import / OES_EGL_image extensions" << std::endl;
        return false;
    }

    glGenTextures(1, &m_srcTex);
    glBindTexture(GL_TEXTURE_2D, m_srcTex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return true;
}

bool EGLConverter::initShaders() {
    m_progY = linkProgram(kVertSrc, kFragYSrc);
    m_progUV = linkProgram(kVertSrc, kFragUVSrc);
    return m_progY && m_progUV;
}

bool EGLConverter::initOutputBuffers() {
    uint32_t uvOffsetHeight = m_height;
    uint32_t totalHeight = m_height + m_height / 2;
    m_boY = gbm_bo_create(m_gbm, m_width, totalHeight, GBM_FORMAT_R8, GBM_BO_USE_RENDERING | GBM_BO_USE_LINEAR);
    if (!m_boY) {
        std::cerr << "gbm_bo_create failed for single NV12 BO" << std::endl;
        return false;
    }

    m_fdY = gbm_bo_get_fd(m_boY);
    m_fdUV = m_fdY;

    uint32_t stride = gbm_bo_get_stride(m_boY);
    uint32_t uvOffset = stride * uvOffsetHeight;

    EGLint attY[] = {
        EGL_WIDTH, static_cast<EGLint>(m_width),
        EGL_HEIGHT, static_cast<EGLint>(m_height),
        EGL_LINUX_DRM_FOURCC_EXT, DRM_FORMAT_R8,
        EGL_DMA_BUF_PLANE0_FD_EXT, m_fdY,
        EGL_DMA_BUF_PLANE0_OFFSET_EXT, 0,
        EGL_DMA_BUF_PLANE0_PITCH_EXT, static_cast<EGLint>(stride),
        EGL_NONE
    };
    EGLint attUV[] = {
        EGL_WIDTH, static_cast<EGLint>(m_width / 2),
        EGL_HEIGHT, static_cast<EGLint>(m_height / 2),
        EGL_LINUX_DRM_FOURCC_EXT, DRM_FORMAT_GR88,
        EGL_DMA_BUF_PLANE0_FD_EXT, m_fdY,
        EGL_DMA_BUF_PLANE0_OFFSET_EXT, static_cast<EGLint>(uvOffset),
        EGL_DMA_BUF_PLANE0_PITCH_EXT, static_cast<EGLint>(stride),
        EGL_NONE
    };

    m_imgY = m_eglCreateImageKHR(m_eglDpy, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, nullptr, attY);
    m_imgUV = m_eglCreateImageKHR(m_eglDpy, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, nullptr, attUV);
    if (m_imgY == EGL_NO_IMAGE_KHR || m_imgUV == EGL_NO_IMAGE_KHR) {
        std::cerr << "Failed to create EGLImage for Y/UV output buffers" << std::endl;
        return false;
    }

    glGenTextures(1, &m_texY);
    glBindTexture(GL_TEXTURE_2D, m_texY);
    m_glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, m_imgY);
    glGenFramebuffers(1, &m_fboY);
    glBindFramebuffer(GL_FRAMEBUFFER, m_fboY);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_texY, 0);

    glGenTextures(1, &m_texUV);
    glBindTexture(GL_TEXTURE_2D, m_texUV);
    m_glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, m_imgUV);
    glGenFramebuffers(1, &m_fboUV);
    glBindFramebuffer(GL_FRAMEBUFFER, m_fboUV);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_texUV, 0);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return true;
}

bool EGLConverter::convert(const DmaBufFrame& in, Nv12DmaBuf& out) {
    EGLint attribs[] = {
        EGL_WIDTH, static_cast<EGLint>(in.width),
        EGL_HEIGHT, static_cast<EGLint>(in.height),
        EGL_LINUX_DRM_FOURCC_EXT, static_cast<EGLint>(in.format),
        EGL_DMA_BUF_PLANE0_FD_EXT, in.fd,
        EGL_DMA_BUF_PLANE0_OFFSET_EXT, 0,
        EGL_DMA_BUF_PLANE0_PITCH_EXT, static_cast<EGLint>(in.stride),
        EGL_NONE
    };

    EGLImageKHR srcImg = m_eglCreateImageKHR(m_eglDpy, EGL_NO_CONTEXT,
                                             EGL_LINUX_DMA_BUF_EXT, nullptr, attribs);
    if (srcImg == EGL_NO_IMAGE_KHR) {
        std::cerr << "eglCreateImageKHR(src) failed" << std::endl;
        return false;
    }

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_srcTex);
    m_glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, srcImg);

    static const GLfloat quad[] = { -1, -1, 1, -1, -1, 1, 1, 1 };
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, quad);
    glEnableVertexAttribArray(0);

    glBindFramebuffer(GL_FRAMEBUFFER, m_fboY);
    glViewport(0, 0, m_width, m_height);
    glUseProgram(m_progY);
    glUniform1i(glGetUniformLocation(m_progY, "uTex"), 0);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    glBindFramebuffer(GL_FRAMEBUFFER, m_fboUV);
    glViewport(0, 0, m_width / 2, m_height / 2);
    glUseProgram(m_progUV);
    glUniform1i(glGetUniformLocation(m_progUV, "uTex"), 0);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    glFinish();
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    m_eglDestroyImageKHR(m_eglDpy, srcImg);

    uint32_t stride = gbm_bo_get_stride(m_boY);
    out.yFd = m_fdY;
    out.uvFd = m_fdY;
    out.width = m_width;
    out.height = m_height;
    out.yStride = stride;
    out.uvStride = stride;
    out.ySize = stride * m_height;
    out.uvSize = stride * (m_height / 2);
    out.modifier = DRM_FORMAT_MOD_LINEAR;
    return true;
}

bool EGLConverter::convertInto(const DmaBufFrame& in, const Nv12DmaBuf& dst) {
    EGLint srcAttribs[] = {
        EGL_WIDTH, static_cast<EGLint>(in.width),
        EGL_HEIGHT, static_cast<EGLint>(in.height),
        EGL_LINUX_DRM_FOURCC_EXT, static_cast<EGLint>(in.format),
        EGL_DMA_BUF_PLANE0_FD_EXT, in.fd,
        EGL_DMA_BUF_PLANE0_OFFSET_EXT, 0,
        EGL_DMA_BUF_PLANE0_PITCH_EXT, static_cast<EGLint>(in.stride),
        EGL_NONE
    };

    EGLint yAttribs[] = {
        EGL_WIDTH, static_cast<EGLint>(dst.width),
        EGL_HEIGHT, static_cast<EGLint>(dst.height),
        EGL_LINUX_DRM_FOURCC_EXT, DRM_FORMAT_R8,
        EGL_DMA_BUF_PLANE0_FD_EXT, dst.yFd,
        EGL_DMA_BUF_PLANE0_OFFSET_EXT, 0,
        EGL_DMA_BUF_PLANE0_PITCH_EXT, static_cast<EGLint>(dst.yStride),
        EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT, static_cast<EGLint>(dst.modifier & 0xffffffff),
        EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT, static_cast<EGLint>(dst.modifier >> 32),
        EGL_NONE
    };

    EGLint uvAttribs[] = {
        EGL_WIDTH, static_cast<EGLint>(dst.width / 2),
        EGL_HEIGHT, static_cast<EGLint>(dst.height / 2),
        EGL_LINUX_DRM_FOURCC_EXT, DRM_FORMAT_GR88,
        EGL_DMA_BUF_PLANE0_FD_EXT, dst.uvFd,
        EGL_DMA_BUF_PLANE0_OFFSET_EXT, static_cast<EGLint>(dst.uvOffset),
        EGL_DMA_BUF_PLANE0_PITCH_EXT, static_cast<EGLint>(dst.uvStride),
        EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT, static_cast<EGLint>(dst.modifier & 0xffffffff),
        EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT, static_cast<EGLint>(dst.modifier >> 32),
        EGL_NONE
    };

    EGLImageKHR srcImg = m_eglCreateImageKHR(m_eglDpy, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, nullptr, srcAttribs);
    EGLImageKHR dstYImg = m_eglCreateImageKHR(m_eglDpy, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, nullptr, yAttribs);
    EGLImageKHR dstUVImg = m_eglCreateImageKHR(m_eglDpy, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, nullptr, uvAttribs);
    if (srcImg == EGL_NO_IMAGE_KHR || dstYImg == EGL_NO_IMAGE_KHR || dstUVImg == EGL_NO_IMAGE_KHR) {
        if (srcImg != EGL_NO_IMAGE_KHR) m_eglDestroyImageKHR(m_eglDpy, srcImg);
        if (dstYImg != EGL_NO_IMAGE_KHR) m_eglDestroyImageKHR(m_eglDpy, dstYImg);
        if (dstUVImg != EGL_NO_IMAGE_KHR) m_eglDestroyImageKHR(m_eglDpy, dstUVImg);
        std::cerr << "EGLConverter::convertInto eglCreateImageKHR failed" << std::endl;
        return false;
    }

    GLuint texY = 0, texUV = 0, fboY = 0, fboUV = 0;
    glGenTextures(1, &texY);
    glBindTexture(GL_TEXTURE_2D, texY);
    m_glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, dstYImg);
    glGenFramebuffers(1, &fboY);
    glBindFramebuffer(GL_FRAMEBUFFER, fboY);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texY, 0);

    glGenTextures(1, &texUV);
    glBindTexture(GL_TEXTURE_2D, texUV);
    m_glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, dstUVImg);
    glGenFramebuffers(1, &fboUV);
    glBindFramebuffer(GL_FRAMEBUFFER, fboUV);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texUV, 0);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_srcTex);
    m_glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, srcImg);

    static const GLfloat quad[] = { -1, -1, 1, -1, -1, 1, 1, 1 };
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, quad);
    glEnableVertexAttribArray(0);

    glBindFramebuffer(GL_FRAMEBUFFER, fboY);
    glViewport(0, 0, dst.width, dst.height);
    glUseProgram(m_progY);
    glUniform1i(glGetUniformLocation(m_progY, "uTex"), 0);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    glBindFramebuffer(GL_FRAMEBUFFER, fboUV);
    glViewport(0, 0, dst.width / 2, dst.height / 2);
    glUseProgram(m_progUV);
    glUniform1i(glGetUniformLocation(m_progUV, "uTex"), 0);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    glFinish();
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    glDeleteFramebuffers(1, &fboY);
    glDeleteFramebuffers(1, &fboUV);
    glDeleteTextures(1, &texY);
    glDeleteTextures(1, &texUV);
    m_eglDestroyImageKHR(m_eglDpy, srcImg);
    m_eglDestroyImageKHR(m_eglDpy, dstYImg);
    m_eglDestroyImageKHR(m_eglDpy, dstUVImg);
    return true;
}
