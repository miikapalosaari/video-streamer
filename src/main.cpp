#include <rtc/rtc.h>
#include <iostream>
#include <thread>
#include <chrono>
#include <atomic>
#include <csignal>
#include <cstring>
#include <cstdint>

#include "webrtc/WebRTCSession.h"
#include "encoder/EncoderFactory.h"
#include "capture/X11Capture.h"
#include "logging/Logger.h"

constexpr uint32_t WIDTH = 1920;
constexpr uint32_t HEIGHT = 1080;
constexpr uint32_t FPS = 60;
constexpr uint32_t BITRATE = 16'000'000;
EncoderType ENCODER = EncoderType::H264_VAAPI;

static WebRTCSession session(WIDTH, HEIGHT, FPS, BITRATE, ENCODER);

static std::atomic<bool> running = true;

void handleSigint(int) {
    running = false;
}

void frameLoop() {
    X11Capture cap(WIDTH, HEIGHT);

    using clock = std::chrono::steady_clock;
    const auto frameInterval = std::chrono::nanoseconds(1'000'000'000 / FPS);
    auto nextFrameTime = clock::now();

    static int frames = 0;
    static auto last = clock::now();

    while (true) {
        Frame f;
        if (cap.grab(f)) {
            session.pushFrame(std::move(f));        
            frames++;
        }

        auto now = clock::now();
        if (now - last >= std::chrono::seconds(1)) {
            std::cout << "Capture FPS: " << frames << std::endl;
            frames = 0;
            last = now;
        }

        nextFrameTime += frameInterval;
        if (nextFrameTime < now) {
            nextFrameTime = now + frameInterval;
        }
        std::this_thread::sleep_until(nextFrameTime);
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
    Logger logger;
    logger.setLevel(LogLevel::Debug);
    logger.enableConsole();
    logger.enableFile("logs/log.log");

    logger.info("Starting server");
    rtcInitLogger(RTC_LOG_INFO, nullptr);

    std::signal(SIGINT, handleSigint);

    rtcWsServerConfiguration cfg{};
    cfg.port = 25565;

    rtcCreateWebSocketServer(&cfg, [](int, int ws, void*) {
        rtcSetOpenCallback(ws, onOpen);
        rtcSetMessageCallback(ws, onMessage);
    });
    logger.info("Server started");

    std::thread(frameLoop).detach();

    while (running) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
}
