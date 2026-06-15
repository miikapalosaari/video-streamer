#include <rtc/rtc.h>
#include <nlohmann/json.hpp>

#include <chrono>
#include <csignal>
#include <iostream>
#include <string>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <queue>
#include <vector>

#include "encoder/IEncoder.h"
#include "encoder/VP8Encoder.h"

using json = nlohmann::json;

static int g_ws = -1;
static int g_pc = -1;
static int g_dc = -1;
static int g_videoTrack = -1;
static bool g_running = true;

static uint32_t rtpTimestamp = 0;
static const uint32_t RTP_CLOCK = 90000;
static const uint32_t FPS = 30;
static const uint32_t TIMESTAMP_STEP = RTP_CLOCK / FPS;

void generateFakeFrame(uint8_t* y, uint8_t* u, uint8_t* v, int width, int height, int frameIndex) {
    memset(y, 0, width * height);
    memset(u, 128, (width * height) / 4);
    memset(v, 128, (width * height) / 4);

    int boxW = width / 8;
    int boxH = height / 8;

    int x = (frameIndex % (width - boxW));
    int yPos = height / 3;

    for (int j = 0; j < boxH; j++) {
        for (int i = 0; i < boxW; i++) {
            int px = x + i;
            int py = yPos + j;
            y[py * width + px] = 255;
        }
    }
}

class FrameQueue {
public:
    void push(Frame f) {
        std::lock_guard<std::mutex> lock(m);
        q.push(std::move(f));
        cv.notify_one();
    }

    Frame pop() {
        std::unique_lock<std::mutex>  lock(m);
        cv.wait(lock, [&]{ return !q.empty(); });
        Frame f = std::move(q.front());
        q.pop();
        return f;
    }

private:
    std::mutex m;
    std::condition_variable cv;
    std::queue<Frame> q;
};

struct EncoderSystem {
    FrameQueue queue;
    std::thread worker;
    std::atomic<bool> running{false};

    std::unique_ptr<VP8Encoder> enc;

    int trackId = -1;

    void start(int w, int h, int fps, int track) {
        trackId = track;
        running = true;

        worker = std::thread([=]() mutable {
            enc = std::make_unique<VP8Encoder>();

            EncoderConfig cfg;
            cfg.width = w;
            cfg.height = h;
            cfg.fps = fps;
            cfg.bitrate = 4'000'000;

            enc->init(cfg);

            while (running) {
                Frame f = queue.pop();

                std::vector<uint8_t> vp8;
                if (!enc->encode(f, vp8))
                    continue;

                rtpTimestamp += TIMESTAMP_STEP;
                rtcSetTrackRtpTimestamp(trackId, rtpTimestamp);

                int r = rtcSendMessage(trackId, reinterpret_cast<const char*>(vp8.data()), static_cast<int>(vp8.size()));
            }
        });
    }

    void stop() {
        running = false;
        if (worker.joinable()) {
            worker.join();
        }
    }

    void requestKeyFrame() {
        if (enc) {
            enc->requestKeyFrame();
        }
    }
};

static EncoderSystem encoder;

void startFrameProducer() {
    const int W = 640;
    const int H = 360;
    int frameIndex = 0;

    while (true) {
        Frame f;
        f.y.resize(W * H);
        f.u.resize(W * H / 4);
        f.v.resize(W * H / 4);

        generateFakeFrame(f.y.data(), f.u.data(), f.v.data(), W, H, frameIndex++);

        encoder.queue.push(std::move(f));

        std::this_thread::sleep_for(std::chrono::milliseconds(33));
    }
}

void sendWS(const std::string &msg) {
    if (g_ws >= 0) {
        rtcSendMessage(g_ws, msg.c_str(), -1);
    }
}

void onLocalDescription(int pc, const char *sdp, const char *type, void *userPtr) {
    json j;
    j["type"] = type;
    j["sdp"]  = sdp;
    sendWS(j.dump());
}

void onLocalCandidate(int pc, const char *cand, const char *mid, void *userPtr) {
    json j;
    j["candidate"]      = cand;
    j["sdpMid"]         = mid ? mid : "";
    j["sdpMLineIndex"]  = 0;
    sendWS(j.dump());
}

void onStateChange(int pc, rtcState state, void *userPtr) {
    std::cout << "PeerConnection state: " << state << std::endl;
}

void onIceStateChange(int pc, rtcIceState state, void *userPtr) {
    std::cout << "ICE state: " << state << std::endl;

    if (state == RTC_ICE_COMPLETED) {
        static std::atomic<bool> started(false);
        if (started.exchange(true)) {
            return;
        }
        auto* sys = static_cast<EncoderSystem*>(rtcGetUserPointer(pc));
        sys->start(640, 360, FPS, g_videoTrack);
        std::thread(startFrameProducer).detach();
    }
}

void onDCOpen(int dc, void *userPtr) {
    std::cout << "DataChannel open (id=" << dc << ")\n";
    rtcSendMessage(dc, "hello from C++", -1);
}

void onDCClosed(int dc, void *userPtr) {
    std::cout << "DataChannel closed\n";
}

void onDCError(int dc, const char *err, void *userPtr) {
    std::cout << "DataChannel error: " << (err ? err : "(null)") << "\n";
}

void handleSignalingMessage(const std::string &data) {
    json j = json::parse(data);

    if (j.contains("sdp")) {
        std::string type = j["type"].get<std::string>();
        std::string sdp  = j["sdp"].get<std::string>();

        std::cout << "Received remote SDP type=" << type << "\n";
        rtcSetRemoteDescription(g_pc, sdp.c_str(), type.c_str());
    }

    if (j.contains("candidate")) {
        std::string cand = j["candidate"].get<std::string>();

        std::string mid;
        if (j.contains("mid") && !j["mid"].is_null()) {
            mid = j["mid"].get<std::string>();
        }
        else if (j.contains("sdpMid") && !j["sdpMid"].is_null()) {
            mid = j["sdpMid"].get<std::string>();
        }
        else {
            mid.clear();
        }

        std::cout << "Received remote candidate, mid='" << mid << "'\n";

        rtcAddRemoteCandidate(g_pc, cand.c_str(), mid.empty() ? nullptr : mid.c_str());
    }
}

void onWSMessage(int ws, const char *msg, int size, void *userPtr) {
    std::string data;

    if (size < 0) {
        data = std::string(msg);
    }
    else {
        data = std::string(msg, size);
    }

    try {
        handleSignalingMessage(data);
    }
    catch (const std::exception &e) {
        std::cout << "JSON parse/handle error: " << e.what() << "\n";
    }
}

void onWSOpen(int ws, void *userPtr) {
    std::cout << "WebSocket connected (id=" << ws << ")\n";
    g_ws = ws;

    rtcConfiguration cfg{};
    const char *iceServers[] = {"stun:stun.l.google.com:19302"};
    cfg.iceServers = iceServers;
    cfg.iceServersCount = 1;
    g_pc = rtcCreatePeerConnection(&cfg);

    rtcSetLocalDescriptionCallback(g_pc, onLocalDescription);
    rtcSetLocalCandidateCallback(g_pc, onLocalCandidate);
    rtcSetStateChangeCallback(g_pc, onStateChange);
    rtcSetIceStateChangeCallback(g_pc, onIceStateChange);

    const char* videoSdp =
        "m=video 9 UDP/TLS/RTP/SAVPF 96\r\n"
        "c=IN IP4 0.0.0.0\r\n"
        "a=mid:video\r\n"
        "a=sendonly\r\n"
        "a=rtpmap:96 VP8/90000\r\n"
        "a=rtcp-mux\r\n"
        "a=setup:actpass\r\n"
        "a=rtcp-fb:96 nack\r\n"
        "a=rtcp-fb:96 nack pli\r\n"
        "a=rtcp-fb:96 goog-remb\r\n";

    int videoTrack = rtcAddTrack(g_pc, videoSdp);
    g_videoTrack = videoTrack;

    if (videoTrack < 0) {
        std::cout << "Failed to add track: " << videoTrack << std::endl;
    }
    else {
        std::cout << "Video track added: " << videoTrack << std::endl;
    }

    rtcPacketizerInit pkt{};
    pkt.ssrc = 123456;
    pkt.cname = "gamestream";
    pkt.payloadType = 96;
    pkt.clockRate = 90000;
    pkt.sequenceNumber = 0;
    pkt.timestamp = 0;

    rtcSetVP8Packetizer(videoTrack, &pkt);

    rtcChainRtcpReceivingSession(videoTrack);
    rtcChainRtcpSrReporter(videoTrack);
    rtcChainRtcpNackResponder(videoTrack, 512);
    rtcChainPliHandler(videoTrack, [](int tr, void* user) {
        auto* sys = static_cast<EncoderSystem*>(user);
        sys->requestKeyFrame();
    });

    rtcSetUserPointer(g_pc, &encoder);
    rtcSetUserPointer(videoTrack, &encoder);

    g_dc = rtcCreateDataChannel(g_pc, "test");
    rtcSetOpenCallback(g_dc, onDCOpen);
    rtcSetClosedCallback(g_dc, onDCClosed);
    rtcSetErrorCallback(g_dc, onDCError);

    rtcSetLocalDescription(g_pc, nullptr);
}

void onWSClosed(int ws, void *userPtr) {
    std::cout << "WebSocket closed\n";
    g_ws = -1;
}

void onWSError(int ws, const char *err, void *userPtr) {
    std::cout << "WebSocket error: " << (err ? err : "(null)") << "\n";
}

void onWSServerClient(int server, int ws, void *userPtr) {
    std::cout << "Client connected (ws id=" << ws << ")\n";

    rtcSetOpenCallback(ws, onWSOpen);
    rtcSetClosedCallback(ws, onWSClosed);
    rtcSetErrorCallback(ws, onWSError);
    rtcSetMessageCallback(ws, onWSMessage);
}

void handleSigint(int) {
    g_running = false;
}

int main() {
    std::signal(SIGINT, handleSigint);

    rtcInitLogger(RTC_LOG_INFO, nullptr);

    rtcWsServerConfiguration wsCfg{};
    wsCfg.port = 25565;
    wsCfg.enableTls = false;

    int wsServer = rtcCreateWebSocketServer(&wsCfg, onWSServerClient);
    if (wsServer < 0) {
        std::cerr << "Failed to create WebSocket server, error=" << wsServer << "\n";
        return 1;
    }

    std::cout << "WebSocket signaling on ws://0.0.0.0:25565\n";
    std::cout << "Run: python3 -m http.server 7777 (on port 7777 for index.html)\n";
    std::cout << "Press Ctrl+C to quit\n";

    while (g_running) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    if (g_dc >= 0) rtcDelete(g_dc);
    if (g_pc >= 0) rtcDeletePeerConnection(g_pc);
    if (g_ws >= 0) rtcDelete(g_ws);
    if (wsServer >= 0) rtcDelete(wsServer);

    rtcCleanup();
    return 0;
}
