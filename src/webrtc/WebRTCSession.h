#pragma once

#include <rtc/rtc.h>

#include <string>
#include <cstdint>

#include "core/Frame.h"
#include "pipeline/VideoPipeline.h"
#include "pipeline/AudioPipeline.h"
#include "encoder/EncoderFactory.h"
#include "input/VirtualController.h"
#include <nlohmann/json.hpp>

class WebRTCSession {
public:
    WebRTCSession(int w, int h, int fps, int br, EncoderType encoderType);
    ~WebRTCSession();

    void onWSOpen(int ws);
    void onWSMessage(const std::string& msg);

    void pushFrame(Frame f);
    void pushDmaBuf(const Nv12DmaBuf& frame);

    bool exportSurface(Nv12DmaBuf& out);
    void encodeExportedSurface();

    void initPeerConnection();
    void createVideoTrack();
    void createAudioTrack();

    void sendWS(const std::string& msg);
    void handleSignaling(const std::string& msg);

    void onLocalDescription(const char* sdp, const char* type);
    void onLocalCandidate(const char* candidate, const char* mid);
    void onStateChange(rtcState state);
    void onIceStateChange(rtcIceState state);

    void onAxes(float lx, float ly, float rx, float ry);
    void onButton(const std::string& button, bool pressed);
    void onButtonArray(const nlohmann::json& arr);
    void onTriggers(float lt, float rt);

private:
    int m_ws = -1;
    int m_pc = -1;
    int m_dc = -1;
    int m_videoTrack = -1;
    int m_audioTrack = -1;

    uint32_t m_rtpTimestamp = 0;
    uint32_t m_rtpTimestampStep = 0;
    uint32_t m_audioRtpTimestamp = 0;
    uint32_t m_fps;

    IEncoder* m_encoder = nullptr;
    VideoPipeline m_pipeline;
    AudioPipeline m_audioPipeline;
    VirtualController m_controller;
};
