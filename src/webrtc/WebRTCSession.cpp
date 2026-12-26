#include "webrtc/WebRTCSession.h"
#include <rtc/rtc.h>
#include <nlohmann/json.hpp>
#include <iostream>
#include <memory>
#include "encoder/EncoderFactory.h"
#include <exception>

using json = nlohmann::json;

constexpr uint32_t RTP_CLOCK = 90000;

WebRTCSession::WebRTCSession(int w, int h, int fps, int br, EncoderType encoderType) {
    auto encoder = EncoderFactory::create(encoderType);
    m_encoder = encoder.get();
    m_pipeline.setEncoder(std::move(encoder));
    m_fps = fps;
    m_pipeline.start(w, h, fps, br);

    m_rtpTimestampStep = RTP_CLOCK / m_fps;
}

WebRTCSession::~WebRTCSession() {
    m_pipeline.stop();

    if (m_dc >= 0) {
        rtcDelete(m_dc);
    }

    if (m_pc >= 0) {
        rtcDeletePeerConnection(m_pc);
    }

    if (m_ws >= 0) {
        rtcDelete(m_ws);
    }
}

void WebRTCSession::onWSOpen(int ws) {
    std::cout << "WebSocket connected (id=" << ws << ")\n";

    m_ws = ws;

    initPeerConnection();
    createVideoTrack();

    if (!m_controller.init()) {
        std::cout << "Failed to init Virtual Controller!\n";
    } else {
        std::cout << "Virtual Controller ready\n";
    }

    m_dc = rtcCreateDataChannel(m_pc, "test");

    rtcSetOpenCallback(m_dc, [](int dc, void*) {
        std::cout << "DataChannel open" << std::endl;
        rtcSendMessage(dc, "hello from C++", -1);
    });

    rtcSetMessageCallback(m_dc, [](int, const char* msg, int size, void* ptr) {
        auto* self = static_cast<WebRTCSession*>(ptr);
        std::string text(msg, size < 0 ? strlen(msg) : size);

        try {
            json j = json::parse(text);

            if (j.contains("type") && j["type"] == "input") {
                self->onAxes(
                    j.value("lx", 0.0f),
                    j.value("ly", 0.0f),
                    j.value("rx", 0.0f),
                    j.value("ry", 0.0f)
                );

                self->onTriggers(
                    j.value("lt", 0.0f),
                    j.value("rt", 0.0f)
                );
            }
            else if (j.contains("type") && j["type"] == "buttons") {
                auto arr = j["state"];
                self->onButtonArray(arr);
            }
        }
        catch (const std::exception& e) {
            std::cout << "Exception: " << e.what() << std::endl;
            std::cout << "Invalid input: " << text << std::endl;
        }
    });

    rtcSetLocalDescription(m_pc, nullptr);
}

void WebRTCSession::onWSMessage(const std::string& msg) {
    try {
        handleSignaling(msg);
    }
    catch (const std::exception& e) {
        std::cout << "Signaling error: " << e.what() << std::endl;
    }
}

void WebRTCSession::pushFrame(Frame f) {
    m_pipeline.pushFrame(std::move(f));
}

void WebRTCSession::pushDmaBuf(const Nv12DmaBuf& frame) {
    m_pipeline.pushDmaBuf(frame);
}

bool WebRTCSession::exportSurface(Nv12DmaBuf& out) {
    return m_pipeline.exportSurface(out);
}

void WebRTCSession::encodeExportedSurface() {
    m_pipeline.encodeExportedSurface();
}

void WebRTCSession::initPeerConnection() {
    rtcConfiguration cfg{};
    const char* iceServers[] = { "stun:stun.l.google.com:19302" };
    cfg.iceServers = iceServers;
    cfg.iceServersCount = 1;

    m_pc = rtcCreatePeerConnection(&cfg);

    rtcSetUserPointer(m_pc, this);

    rtcSetLocalDescriptionCallback(m_pc, [](int, const char* sdp, const char* type, void* ptr) {
        static_cast<WebRTCSession*>(ptr)->onLocalDescription(sdp, type);
    });

    rtcSetLocalCandidateCallback(m_pc, [](int, const char* candidate, const char* mid, void* ptr) {
        static_cast<WebRTCSession*>(ptr)->onLocalCandidate(candidate, mid);
    });

    rtcSetStateChangeCallback(m_pc, [](int, rtcState state, void* ptr) {
        static_cast<WebRTCSession*>(ptr)->onStateChange(state);
    });

    rtcSetIceStateChangeCallback(m_pc, [](int, rtcIceState state, void* ptr) {
        static_cast<WebRTCSession*>(ptr)->onIceStateChange(state);
    });
}

void WebRTCSession::createVideoTrack() {
    std::string videoSdp =
        "m=video 9 UDP/TLS/RTP/SAVPF 96\r\n"
        "c=IN IP4 0.0.0.0\r\n"
        "a=mid:video\r\n"
        "a=sendonly\r\n";

    videoSdp += m_encoder->getSdp();

    videoSdp +=
        "a=rtcp-mux\r\n"
        "a=setup:actpass\r\n";

    m_videoTrack = rtcAddTrack(m_pc, videoSdp.c_str());
    if (m_videoTrack < 0) {
        std::cout << "Failed to add track: " << m_videoTrack << std::endl;
        return;
    }
    std::cout << "Video track added: " << m_videoTrack << std::endl;

    rtcPacketizerInit packet{};
    packet.ssrc = 123456;
    packet.cname = "gamestream";
    packet.payloadType = 96;
    packet.clockRate = 90000;
    packet.sequenceNumber = 0;
    packet.timestamp = 0;

    m_encoder->setupPacketizer(m_videoTrack, packet);

    rtcChainRtcpReceivingSession(m_videoTrack);
    rtcChainRtcpSrReporter(m_videoTrack);
    rtcChainRtcpNackResponder(m_videoTrack, 512);
    rtcChainPliHandler(m_videoTrack, [](int, void* user) {
        auto* self = static_cast<WebRTCSession*>(user);
        self->m_pipeline.requestKeyFrame();
    });

    rtcSetUserPointer(m_videoTrack, this);
}

void WebRTCSession::sendWS(const std::string& msg) {
    if (m_ws < 0) {
        return;
    }
    rtcSendMessage(m_ws, msg.c_str(), -1);
}

void WebRTCSession::handleSignaling(const std::string& msg) {
    json j = json::parse(msg);
    if (j.contains("sdp")) {

        std::string type = j["type"].get<std::string>();
        std::string sdp = j["sdp"].get<std::string>();

        std::cout << "Received remote SDP: " << type << std::endl;

        rtcSetRemoteDescription(m_pc, sdp.c_str(), type.c_str());
    }

    if (j.contains("candidate")) {
        std::string candidate = j["candidate"].get<std::string>();
        std::string mid;

        if (j.contains("mid") && !j["mid"].is_null()) {
            mid = j["mid"].get<std::string>();
        }
        else if (j.contains("sdpMid") && !j["sdpMid"].is_null()) {
            mid = j["sdpMid"].get<std::string>();
        }

        rtcAddRemoteCandidate(m_pc, candidate.c_str(),  mid.empty() ? nullptr : mid.c_str());
    }
}

void WebRTCSession::onLocalDescription(const char* sdp, const char* type) {
    json j;
    j["type"] = type;
    j["sdp"] = sdp;
    sendWS(j.dump());
}

void WebRTCSession::onLocalCandidate(const char* candidate, const char* mid) {
    json j;
    j["candidate"] = candidate;
    j["sdpMid"] = mid ? mid : "";
    j["sdpMLineIndex"] = 0;
    sendWS(j.dump());
}

void WebRTCSession::onStateChange(rtcState state) {
    std::cout << "PeerConnection state: " << state << std::endl;
}

void WebRTCSession::onIceStateChange(rtcIceState state) {
    std::cout << "ICE state: " << state << std::endl;

    if (state != RTC_ICE_COMPLETED) {
        return;
    }

    static bool started = false;

    if (started) {
        return;
    }

    started = true;

    m_pipeline.setOutputCallback([this](std::vector<uint8_t>& frame) {
        m_rtpTimestamp += m_rtpTimestampStep;
        rtcSetTrackRtpTimestamp(m_videoTrack, m_rtpTimestamp);
        rtcSendMessage(m_videoTrack, reinterpret_cast< const char*>( frame.data()), static_cast<int>(frame.size()));
    });

    std::cout << "Streaming enabled" << std::endl;
}

void WebRTCSession::onAxes(float lx, float ly, float rx, float ry) {
    m_controller.setAxis(ABS_X, lx);
    m_controller.setAxis(ABS_Y, ly);
    m_controller.setAxis(ABS_RX, rx);
    m_controller.setAxis(ABS_RY, ry);
    m_controller.sync();
}

void WebRTCSession::onButton(const std::string& button, bool pressed) {
    int code = -1;

    if (button == "A") code = BTN_SOUTH;
    else if (button == "B") code = BTN_EAST;
    else if (button == "X") code = BTN_NORTH;
    else if (button == "Y") code = BTN_WEST;

    else if (button == "LB") code = BTN_TL;
    else if (button == "RB") code = BTN_TR;

    else if (button == "BACK") code = BTN_SELECT;
    else if (button == "START") code = BTN_START;

    else if (button == "LS") code = BTN_THUMBL;
    else if (button == "RS") code = BTN_THUMBR;

    else if (button == "DPAD_UP") code = BTN_DPAD_UP;
    else if (button == "DPAD_DOWN") code = BTN_DPAD_DOWN;
    else if (button == "DPAD_LEFT") code = BTN_DPAD_LEFT;
    else if (button == "DPAD_RIGHT") code = BTN_DPAD_RIGHT;

    else if (button == "HOME") code = KEY_HOME;

    if (code == -1) return;

    m_controller.pressButton(code, pressed);
    m_controller.sync();
}

void WebRTCSession::onButtonArray(const nlohmann::json& arr) {
    auto mapButton = [](int i) -> int {
        switch (i) {
            case 0: return BTN_SOUTH;
            case 1: return BTN_EAST;
            case 2: return BTN_NORTH;
            case 3: return BTN_WEST;
            case 4: return BTN_TL;
            case 5: return BTN_TR;
            case 8: return BTN_SELECT;
            case 9: return BTN_START;
            case 10: return BTN_THUMBL;
            case 11: return BTN_THUMBR;
            case 12: return BTN_DPAD_UP;
            case 13: return BTN_DPAD_DOWN;
            case 14: return BTN_DPAD_LEFT;
            case 15: return BTN_DPAD_RIGHT;
            case 16: return KEY_HOME;
        }
        return -1;
    };

    static std::vector<bool> last(32, false);

    for (int i = 0; i < arr.size(); i++) {
        int code = mapButton(i);
        if (code == -1) continue;

        bool pressed = arr[i];

        if (last[i] != pressed) {
            m_controller.pressButton(code, pressed);
            last[i] = pressed;
        }
    }

    m_controller.sync();
}

void WebRTCSession::onTriggers(float lt, float rt) {
    m_controller.setAxis(ABS_Z,  lt * 255.0f);
    m_controller.setAxis(ABS_RZ, rt * 255.0f);
    m_controller.sync();
}
