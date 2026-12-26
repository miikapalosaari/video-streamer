#pragma once

#include <cstdint>
#include <string>

struct DmaBufFrame {
    int fd = -1;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t stride = 0;
    uint32_t format = 0;
    uint64_t modifier = 0;
};

class DRMCapture {
public:
    explicit DRMCapture(const std::string& device = "/dev/dri/card0");
    ~DRMCapture();

    bool init();
    bool grab(DmaBufFrame& out);
private:
    bool findActiveCrtc();

    std::string m_device;
    int m_drmFd = -1;
    uint32_t m_crtcId = 0;
};
