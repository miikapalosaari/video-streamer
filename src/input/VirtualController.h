#pragma once

#include <linux/uinput.h>
#include <string>

class VirtualController {
public:
    VirtualController();
    ~VirtualController();

    bool init();

    void setAxis(int axis, float value);
    void setTrigger(int axis, float value);
    void pressButton(int button, bool pressed);

    void sync();

private:
    int fd = -1;
    input_event m_buf[32] {};
    size_t m_bufCount = 0;
    void emit(int type, int code, int value);
};
