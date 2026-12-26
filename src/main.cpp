#include <rtc/rtc.h>
#include <iostream>
#include <thread>
#include <chrono>
#include <atomic>
#include <csignal>
#include <cstring>
#include <cstdint>
#include <unistd.h>

#include "webrtc/WebRTCSession.h"
#include "encoder/EncoderFactory.h"
#include "encoder/EGLConverter.h"
#include "capture/X11Capture.h"
#include "capture/DRMCapture.h"
#include "logging/Logger.h"

constexpr uint32_t WIDTH = 1920;
constexpr uint32_t HEIGHT = 1080;
constexpr uint32_t FPS = 144;
constexpr uint32_t BITRATE = 20'000'000;
EncoderType ENCODER = EncoderType::H264_VAAPI;

static WebRTCSession session(WIDTH, HEIGHT, FPS, BITRATE, ENCODER);

static std::atomic<bool> running = true;

void handleSigint(int) {
    running = false;
}

void frameLoop() {
    DRMCapture cap("/dev/dri/card0");
    if (!cap.init()) {
        std::cerr << "DRMCapture init failed" << std::endl;
        return;
    }

    using clock = std::chrono::steady_clock;
    const auto frameInterval = std::chrono::nanoseconds(1'000'000'000 / FPS);
    auto nextFrameTime = clock::now();

    static int frames = 0;
    static auto last = clock::now();

    EGLConverter eglConv(WIDTH, HEIGHT);
    if (!eglConv.init()) {
        std::cerr << "EGLConverter init failed" << std::endl;
        return;
    }

    while (running) {
        DmaBufFrame f;
        if (cap.grab(f)) {
            Nv12DmaBuf nv12;
            if (session.exportSurface(nv12)) {
                if (eglConv.convertInto(f, nv12)) {
                    session.encodeExportedSurface();
                    frames++;
                }
                if (nv12.yFd >= 0) close(nv12.yFd);
                if (nv12.uvFd >= 0 && nv12.uvFd != nv12.yFd) close(nv12.uvFd);
            }
            close(f.fd);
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
