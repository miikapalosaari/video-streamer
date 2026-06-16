#pragma once
#include "core/Frame.h"
#include <vector>
#include <string>
#include <rtc/rtc.h>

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
    virtual std::string getSdp() const = 0;
    virtual void setupPacketizer(int track, rtcPacketizerInit& packetizer) const = 0;
};
