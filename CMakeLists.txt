cmake_minimum_required(VERSION 3.20)
project(videoStreamer)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

find_package(PkgConfig REQUIRED)

pkg_check_modules(AVCODEC REQUIRED libavcodec)
pkg_check_modules(AVUTIL REQUIRED libavutil)
pkg_check_modules(AVFORMAT REQUIRED libavformat)
pkg_check_modules(SWSCALE REQUIRED libswscale)
pkg_check_modules(LIBDRM REQUIRED libdrm)
pkg_check_modules(LIBVA REQUIRED libva libva-drm)
pkg_check_modules(EGL REQUIRED egl)
pkg_check_modules(GLES REQUIRED glesv2)
pkg_check_modules(GBM REQUIRED gbm)
pkg_check_modules(PULSE REQUIRED libpulse-simple libpulse)
pkg_check_modules(OPUS REQUIRED opus)

find_package(X11 REQUIRED)
find_library(XEXT_LIBRARY Xext REQUIRED)

set(USE_GNUTLS ON CACHE BOOL "" FORCE)
set(USE_OPENSSL OFF CACHE BOOL "" FORCE)
set(USE_LIBWEBSOCKETS ON CACHE BOOL "" FORCE)
set(BUILD_WEBSOCKET ON CACHE BOOL "" FORCE)
set(RTC_ENABLE_MEDIA ON CACHE BOOL "" FORCE)

set(NO_EXAMPLES ON CACHE BOOL "" FORCE)
set(NO_TESTS ON CACHE BOOL "" FORCE)

add_subdirectory(ext/libdatachannel)

add_library(nlohmann INTERFACE)
target_include_directories(nlohmann INTERFACE ext/json)

add_library(encoders
    src/encoder/EncoderFactory.cpp
    src/encoder/VP8Encoder.cpp
    src/encoder/H264NVENCEncoder.cpp
    src/encoder/H264VAAPIEncoder.cpp
    src/encoder/EGLConverter.cpp
)

target_include_directories(encoders PUBLIC src)

target_link_libraries(encoders PUBLIC LibDataChannel::LibDataChannel)

add_executable(videoStreamer
    src/main.cpp
    src/webrtc/WebRTCSession.cpp
    src/pipeline/VideoPipeline.cpp
    src/pipeline/AudioPipeline.cpp
    src/capture/X11Capture.cpp
    src/capture/DRMCapture.cpp
    src/input/VirtualController.cpp
)

target_include_directories(videoStreamer PRIVATE
    ${AVCODEC_INCLUDE_DIRS}
    ${AVUTIL_INCLUDE_DIRS}
    ${AVFORMAT_INCLUDE_DIRS}
    ${SWSCALE_INCLUDE_DIRS}
    ${X11_INCLUDE_DIRS}
    ${LIBDRM_INCLUDE_DIRS}
    ${LIBVA_INCLUDE_DIRS}
    ${EGL_INCLUDE_DIRS}
    ${GLES_INCLUDE_DIRS}
    ${GBM_INCLUDE_DIRS}
    ${PULSE_INCLUDE_DIRS}
    ${OPUS_INCLUDE_DIRS}
    src
)

target_compile_options(videoStreamer PRIVATE
    ${AVCODEC_CFLAGS_OTHER}
    ${AVUTIL_CFLAGS_OTHER}
    ${AVFORMAT_CFLAGS_OTHER}
    ${SWSCALE_CFLAGS_OTHER}
)

target_link_libraries(videoStreamer PRIVATE
    LibDataChannel::LibDataChannel
    encoders
    nlohmann
    avcodec
    avformat
    avutil
    swscale
    ${X11_LIBRARIES}
    ${XEXT_LIBRARY}
    ${LIBDRM_LIBRARIES}
    ${LIBVA_LIBRARIES}
    ${EGL_LIBRARIES}
    ${GLES_LIBRARIES}
    ${GBM_LIBRARIES}
    ${PULSE_LIBRARIES}
    ${OPUS_LIBRARIES}
    pthread
)
