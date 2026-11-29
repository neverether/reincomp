// A stand-in for the game's window: one X11 window named like Unity's, which
// prints the keys and clicks it is given. tests/test_window.py reads them.
//   fake_game <width> <height> [--no-pid]
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char **argv) {
    const int width = argc > 1 ? atoi(argv[1]) : 800, height = argc > 2 ? atoi(argv[2]) : 450;
    Display *d = XOpenDisplay(NULL);
    if (!d) return 1;
    const Window w = XCreateSimpleWindow(d, DefaultRootWindow(d), 100, 100, width, height, 0, 0, 0x203060);
    XStoreName(d, w, "NieR Reincarnation");
    XClassHint class = {"Reincarnation", "Reincarnation"};
    XSetClassHint(d, w, &class);
    if (argc < 4 || strcmp(argv[3], "--no-pid")) {
        long pid = getpid();
        XChangeProperty(d, w, XInternAtom(d, "_NET_WM_PID", False), XA_CARDINAL, 32, PropModeReplace, (unsigned char *)&pid, 1);
    }
    Atom closing = XInternAtom(d, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(d, w, &closing, 1);
    XSelectInput(d, w, KeyPressMask | ButtonPressMask | FocusChangeMask | StructureNotifyMask);
    XMapWindow(d, w);
    setvbuf(stdout, NULL, _IOLBF, 0);
    printf("window %lu\n", (unsigned long)w);
    for (;;) {
        XEvent e;
        XNextEvent(d, &e);
        if (e.type == KeyPress) printf("key %s\n", XKeysymToString(XLookupKeysym(&e.xkey, 0)));
        else if (e.type == ButtonPress) printf("button %d %d\n", e.xbutton.x, e.xbutton.y);
        else if (e.type == FocusIn && e.xfocus.mode == NotifyNormal) printf("focus in\n");
        else if (e.type == FocusOut && e.xfocus.mode == NotifyNormal) printf("focus out\n");
        else if (e.type == ClientMessage && (Atom)e.xclient.data.l[0] == closing) return 0;
    }
}
