#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include "core/Frame.h"

extern "C" {
#include <libswscale/swscale.h>
}

class X11Capture {
public:
    X11Capture(int w, int h);
    ~X11Capture();
    bool grab(Frame& out);

private:
    Display* m_display = nullptr;
    Window m_root;
    SwsContext* m_sws = nullptr;

    int m_width;
    int m_height;
    int m_srcWidth;
    int m_srcHeight;
    std::vector<uint8_t> m_yuvFrame;
};
