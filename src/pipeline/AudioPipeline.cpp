#include "pipeline/AudioPipeline.h"
#include <pulse/simple.h>
#include <pulse/error.h>
#include <opus/opus.h>
#include <iostream>
#include <vector>

bool AudioPipeline::start() {
    if (m_running) return true;
    m_running = true;
    m_thread = std::thread(&AudioPipeline::run, this);
    return true;
}

void AudioPipeline::stop() {
    m_running = false;
    if (m_thread.joinable()) m_thread.join();
}

void AudioPipeline::run() {
    constexpr int SAMPLE_RATE = 48000;
    constexpr int CHANNELS = 2;
    constexpr int FRAME_SAMPLES = 480;

    pa_sample_spec ss{};
    ss.format = PA_SAMPLE_S16LE;
    ss.rate = SAMPLE_RATE;
    ss.channels = CHANNELS;

    pa_buffer_attr attr{};
    attr.maxlength = static_cast<uint32_t>(-1);
    attr.fragsize = FRAME_SAMPLES * CHANNELS * sizeof(int16_t);

    int paErr = 0;
    pa_simple* pa = pa_simple_new(
        nullptr,
        "WebRTC GameStream",
        PA_STREAM_RECORD,
        "@DEFAULT_MONITOR@",
        "Audio Capture",
        &ss,
        nullptr,
        &attr,
        &paErr
    );

    if (!pa) {
        std::cerr << "pa_simple_new failed: " << pa_strerror(paErr) << std::endl;
        m_running = false;
        return;
    }

    int opusErr = 0;
    OpusEncoder* enc = opus_encoder_create(SAMPLE_RATE, CHANNELS, OPUS_APPLICATION_RESTRICTED_LOWDELAY, &opusErr);
    if (opusErr != OPUS_OK || !enc) {
        std::cerr << "opus_encoder_create failed: " << opus_strerror(opusErr) << std::endl;
        pa_simple_free(pa);
        m_running = false;
        return;
    }

    opus_encoder_ctl(enc, OPUS_SET_BITRATE(96000));
    opus_encoder_ctl(enc, OPUS_SET_COMPLEXITY(5));
    opus_encoder_ctl(enc, OPUS_SET_INBAND_FEC(1));

    int16_t pcm[FRAME_SAMPLES * CHANNELS];
    uint8_t packet[4000];

    while (m_running) {
        if (pa_simple_read(pa, pcm, sizeof(pcm), &paErr) < 0) {
            std::cerr << "pa_simple_read failed: " << pa_strerror(paErr) << std::endl;
            break;
        }

        int bytes = opus_encode(enc, pcm, FRAME_SAMPLES, packet, sizeof(packet));
        if (bytes > 0 && m_cb) {
            m_cb(packet, static_cast<size_t>(bytes));
        }
    }

    opus_encoder_destroy(enc);
    pa_simple_free(pa);
}
