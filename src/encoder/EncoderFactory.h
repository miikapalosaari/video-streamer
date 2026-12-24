#pragma once

#include <memory>
#include "encoder/IEncoder.h"

enum class EncoderType {
    VP8,
    H264_NVENC,
    H264_VAAPI
};

class EncoderFactory {
public:
    static std::unique_ptr<IEncoder> create(EncoderType type);
};
