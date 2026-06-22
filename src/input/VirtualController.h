#pragma once

#include <linux/uinput.h>
#include <string>

class VirtualController {
public:
    VirtualController();
    ~VirtualController();

    bool init();

    void setAxis(int axis, float value);
    void pressButton(int button, bool pressed);

    void sync();

private:
    int fd = -1;

    void emit(int type, int code, int value);
};
