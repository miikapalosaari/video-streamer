cmake_minimum_required(VERSION 3.20)
project(videoStreamer)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

find_package(PkgConfig REQUIRED)

pkg_check_modules(AVCODEC REQUIRED libavcodec)
pkg_check_modules(AVUTIL REQUIRED libavutil)
pkg_check_modules(AVFORMAT REQUIRED libavformat)
pkg_check_modules(SWSCALE REQUIRED libswscale)

set(USE_GNUTLS ON CACHE BOOL "" FORCE)
set(USE_OPENSSL OFF CACHE BOOL "" FORCE)
set(USE_LIBWEBSOCKETS ON CACHE BOOL "" FORCE)
set(BUILD_WEBSOCKET ON CACHE BOOL "" FORCE)
set(RTC_ENABLE_MEDIA ON CACHE BOOL "" FORCE)

set(DATA_CHANNEL_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(DATA_CHANNEL_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(DATA_CHANNEL_BUILD_TOOLS OFF CACHE BOOL "" FORCE)

add_subdirectory(ext/libdatachannel)

find_package(nlohmann_json REQUIRED)

add_executable(videoStreamer src/main.cpp)

target_include_directories(videoStreamer PRIVATE
    ${AVCODEC_INCLUDE_DIRS}
    ${AVUTIL_INCLUDE_DIRS}
    ${AVFORMAT_INCLUDE_DIRS}
    ${SWSCALE_INCLUDE_DIRS}
)

target_compile_options(videoStreamer PRIVATE
    ${AVCODEC_CFLAGS_OTHER}
    ${AVUTIL_CFLAGS_OTHER}
    ${AVFORMAT_CFLAGS_OTHER}
    ${SWSCALE_CFLAGS_OTHER}
)

target_link_libraries(videoStreamer PRIVATE
    LibDataChannel::LibDataChannel
    nlohmann_json::nlohmann_json
    ${AVCODEC_LIBRARIES}
    ${AVUTIL_LIBRARIES}
    ${AVFORMAT_LIBRARIES}
    ${SWSCALE_LIBRARIES}
    pthread
)
