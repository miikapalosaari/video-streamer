#include "EncoderFactory.h"

#include "encoder/VP8Encoder.h"
#include "encoder/H264NVENCEncoder.h"

std::unique_ptr<IEncoder>
EncoderFactory::create(EncoderType type) {
    switch(type) {
        case EncoderType::VP8:
            return std::make_unique<VP8Encoder>();

        //case EncoderType::H264_NVENC:
            //return std::make_unique<H264NVENCEncoder>();
    }
    return nullptr;
}
