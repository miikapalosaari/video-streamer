#pragma once

#include <rtc/rtc.h>

#include <string>
#include <cstdint>

#include "core/Frame.h"
#include "pipeline/VideoPipeline.h"

class WebRTCSession {
public:
    WebRTCSession();
    ~WebRTCSession();

    void onWSOpen(int ws);
    void onWSMessage(const std::string& msg);

    void pushFrame(Frame f);

    void initPeerConnection();
    void createVideoTrack();

    void sendWS(const std::string& msg);
    void handleSignaling(const std::string& msg);

    void onLocalDescription(const char* sdp, const char* type);
    void onLocalCandidate(const char* candidate, const char* mid);
    void onStateChange(rtcState state);
    void onIceStateChange(rtcIceState state);

private:
    int m_ws = -1;
    int m_pc = -1;
    int m_dc = -1;
    int m_videoTrack = -1;

    uint32_t m_rtpTimestamp = 0;

    VideoPipeline m_pipeline;
};
