#pragma once
#include "core/Frame.h"
#include <vector>

struct EncoderConfig {
    int width = 0;
    int height = 0;
    int fps = 0;
    int bitrate = 2'000'000;
};

class IEncoder {
public:
    virtual ~IEncoder() = default;
    virtual bool init(const EncoderConfig& cfg) = 0;
    virtual bool encode(const Frame& frame, std::vector<uint8_t>& out) = 0;
    virtual void requestKeyFrame() = 0;
};
