#include <rtc/rtc.h>
#include <iostream>
#include <thread>
#include <chrono>
#include <atomic>
#include <csignal>
#include <cstring>

#include "webrtc/WebRTCSession.h"
#include "encoder/EncoderFactory.h"

constexpr uint32_t WIDTH = 1920;
constexpr uint32_t HEIGHT = 1080;
constexpr uint32_t FPS = 144;
constexpr uint32_t BITRATE = 16'000'000;
EncoderType ENCODER = EncoderType::H264_NVENC;

static WebRTCSession session(WIDTH, HEIGHT, FPS, BITRATE, ENCODER);

static std::atomic<bool> running = true;

void handleSigint(int) {
    running = false;
}

void generateFakeFrame(uint8_t* y, uint8_t* u, uint8_t* v, int width, int height, int frameIndex) {
    memset(y, 0, width * height);
    memset(u, 128, width * height / 4);
    memset(v, 128, width * height / 4);

    int boxW = width / 8;
    int boxH = height / 8;

    int x = (frameIndex % (width - boxW));
    int yPos = height / 3;

    for (int j = 0; j < boxH; j++) {
        for (int i = 0; i < boxW; i++) {
            y[(yPos + j) * width + (x + i)] = 255;
        }
    }
}

void frameLoop() {
    int i = 0;

    while (true) {
        Frame f;
        f.y.resize(WIDTH * HEIGHT);
        f.u.resize(WIDTH * HEIGHT / 4);
        f.v.resize(WIDTH * HEIGHT / 4);

        generateFakeFrame(f.y.data(), f.u.data(), f.v.data(), WIDTH, HEIGHT, i++);
        session.pushFrame(std::move(f));

        std::this_thread::sleep_for(std::chrono::milliseconds(1000 / FPS));
    }
}

void onOpen(int ws, void*) {
    session.onWSOpen(ws);
}

void onMessage(int, const char* msg, int size, void*) {
    std::string s(msg, size < 0 ? strlen(msg) : size);
    session.onWSMessage(s);
}

int main() {
    rtcInitLogger(RTC_LOG_INFO, nullptr);

    std::signal(SIGINT, handleSigint);

    rtcWsServerConfiguration cfg{};
    cfg.port = 25565;

    rtcCreateWebSocketServer(&cfg, [](int, int ws, void*) {
        rtcSetOpenCallback(ws, onOpen);
        rtcSetMessageCallback(ws, onMessage);
    });

    std::thread(frameLoop).detach();

    while (running) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
}
