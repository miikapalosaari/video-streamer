#include "input/VirtualController.h"

#include <fcntl.h>
#include <unistd.h>
#include <cstring>
#include <iostream>
#include <cmath>
#include <chrono>
#include <thread>

VirtualController::VirtualController() {}

VirtualController::~VirtualController() {
    if (fd >= 0) {
        ioctl(fd, UI_DEV_DESTROY);
        close(fd);
    }
}

bool VirtualController::init() {
    fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
    if (fd < 0) {
        std::cerr << "Failed to open uinput\n";
        return false;
    }

    ioctl(fd, UI_SET_EVBIT, EV_KEY);
    ioctl(fd, UI_SET_EVBIT, EV_ABS);

    ioctl(fd, UI_SET_KEYBIT, BTN_SOUTH);
    ioctl(fd, UI_SET_KEYBIT, BTN_EAST);
    ioctl(fd, UI_SET_KEYBIT, BTN_NORTH);
    ioctl(fd, UI_SET_KEYBIT, BTN_WEST);

    ioctl(fd, UI_SET_KEYBIT, BTN_TL);
    ioctl(fd, UI_SET_KEYBIT, BTN_TR);

    ioctl(fd, UI_SET_KEYBIT, BTN_SELECT);
    ioctl(fd, UI_SET_KEYBIT, BTN_START);

    ioctl(fd, UI_SET_KEYBIT, BTN_THUMBL);
    ioctl(fd, UI_SET_KEYBIT, BTN_THUMBR);

    ioctl(fd, UI_SET_KEYBIT, BTN_DPAD_UP);
    ioctl(fd, UI_SET_KEYBIT, BTN_DPAD_DOWN);
    ioctl(fd, UI_SET_KEYBIT, BTN_DPAD_LEFT);
    ioctl(fd, UI_SET_KEYBIT, BTN_DPAD_RIGHT);


    ioctl(fd, UI_SET_KEYBIT, KEY_HOME);

    ioctl(fd, UI_SET_ABSBIT, ABS_X);
    ioctl(fd, UI_SET_ABSBIT, ABS_Y);
    ioctl(fd, UI_SET_ABSBIT, ABS_RX);
    ioctl(fd, UI_SET_ABSBIT, ABS_RY);

    ioctl(fd, UI_SET_ABSBIT, ABS_Z);
    ioctl(fd, UI_SET_ABSBIT, ABS_RZ);

    // Axes
    uinput_user_dev uidev{};
    std::strcpy(uidev.name, "WebRTC Virtual Gamepad");

    uidev.id.bustype = BUS_USB;
    uidev.id.vendor = 0x1234;
    uidev.id.product = 0x5678;

    uidev.absmin[ABS_X] = -32768;
    uidev.absmax[ABS_X] = 32767;

    uidev.absmin[ABS_Y] = -32768;
    uidev.absmax[ABS_Y] = 32767;

    uidev.absmin[ABS_RX] = -32768;
    uidev.absmax[ABS_RX] = 32767;

    uidev.absmin[ABS_RY] = -32768;
    uidev.absmax[ABS_RY] = 32767;

    uidev.absmin[ABS_Z] = 0;
    uidev.absmax[ABS_Z] = 255;

    uidev.absmin[ABS_RZ] = 0;
    uidev.absmax[ABS_RZ] = 255;

    write(fd, &uidev, sizeof(uidev));
    ioctl(fd, UI_DEV_CREATE);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    std::cout << "Virtual controller created\n";
    return true;
}

void VirtualController::emit(int type, int code, int value) {
    if (m_bufCount >= 31) {
        sync();
    }

    input_event& ie = m_buf[m_bufCount++];
    ie.type = type;
    ie.code = code;
    ie.value = value;
}

void VirtualController::setAxis(int axis, float value) {
    if (value > 1.0f) value = 1.0f;
    if (value < -1.0f) value = -1.0f;

    int v = (int)(value * 32767.0f);
    emit(EV_ABS, axis, v);
}

void VirtualController::setTrigger(int axis, float value) {
    if (value > 1.0f) value = 1.0f;
    if (value < 0.0f) value = 0.0f;

    int v = (int)(value * 255.0f);
    emit(EV_ABS, axis, v);
}

void VirtualController::pressButton(int button, bool pressed) {
    emit(EV_KEY, button, pressed);
}

void VirtualController::sync() {
    if (m_bufCount == 0) return;

    input_event& ie = m_buf[m_bufCount++];
    ie.type = EV_SYN;
    ie.code = SYN_REPORT;
    ie.value = 0;

    write(fd, m_buf, m_bufCount * sizeof(input_event));
    m_bufCount = 0;
}
