/* Forward touches from the phone's map viewport into Navit's private X screen. */
#include <stdio.h>
#include <X11/Xlib.h>
#include <X11/extensions/XTest.h>

int main(void) {
    Display *display = XOpenDisplay(NULL);
    if (!display) return 1;
    char line[64], action;
    int x, y;
    while (fgets(line, sizeof(line), stdin)) {
        if (sscanf(line, "%c %d %d", &action, &x, &y) != 3) continue;
        XTestFakeMotionEvent(display, DefaultScreen(display), x, y, CurrentTime);
        if (action == 'D' || action == 'U')
            XTestFakeButtonEvent(display, 1, action == 'D', CurrentTime);
        XFlush(display);
    }
    XCloseDisplay(display);
    return 0;
}
