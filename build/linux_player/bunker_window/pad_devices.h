#pragma once
// Shared by the game and its GTK pane. joydev also exposes motion sensors,
// wheels and virtual devices. Only map controls advertised by a gamepad.
#include "pad.h"
#include <errno.h>
#include <stdarg.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

enum { PAD_SLOTS = 16 };
typedef struct {
    int fd;
    bool sony;
    signed char axes[ABS_CNT], buttons[KEY_MAX - BTN_MISC + 1];
    unsigned blocked;
    Pad state;
    // For the pane's controller log: what the device is and what last used it.
    char name[128];
    unsigned char axis_count, button_count;
    signed char cause_axis, cause_button;
    int cause_value;
} PadDevice;

// note, when set, receives one line for each device accepted, skipped or
// gone and for each switch of the active controller, at most PAD_NOTES a
// second. The game leaves it unset; the Bunker pane writes the lines to a log.
enum { PAD_NOTES = 20 };
typedef struct {
    PadDevice devices[PAD_SLOTS];
    int active;
    double next_scan;
    bool started;
    void (*note)(const char *line);
    unsigned skipped;     // slots whose refusal was noted, until they change
    int budget, dropped;
} PadPool;

#ifdef __GNUC__
__attribute__((format(printf, 2, 3)))
#endif
static inline void pad_note(PadPool *pool, const char *format, ...) {
    if (!pool->note) return;
    if (pool->budget <= 0) { ++pool->dropped; return; }
    --pool->budget;
    char line[256];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof line, format, args);
    va_end(args);
    pool->note(line);
}

static inline bool pad_layout(PadDevice *d, const unsigned char *axes, unsigned n,
                              const unsigned short *buttons, unsigned m) {
    if (n > ABS_CNT || m > KEY_MAX - BTN_MISC + 1) return false;
    memset(d->axes, -1, sizeof d->axes);
    memset(d->buttons, -1, sizeof d->buttons);
    bool x = false, y = false, rx = false, ry = false, z = false, rz = false;
    for (unsigned i = 0; i < n; ++i) {
        switch (axes[i]) {
            case ABS_X: x = true; break;
            case ABS_Y: y = true; break;
            case ABS_RX: rx = true; break;
            case ABS_RY: ry = true; break;
            case ABS_Z: z = true; break;
            case ABS_RZ: rz = true; break;
        }
    }
    // Prefer RX/RY. On older controllers Z/RZ are the second stick only
    // when there is no RX/RY pair and they are not the analog triggers.
    const bool z_stick = z && rz && !rx && !ry && (n == 4 || d->sony);
    for (unsigned i = 0; i < n; ++i) {
        switch (axes[i]) {
            case ABS_X: d->axes[i] = 0; break;
            case ABS_Y: d->axes[i] = 1; break;
            case ABS_RX: if (ry) d->axes[i] = 3; break;
            case ABS_RY: if (rx) d->axes[i] = 4; break;
            case ABS_Z: d->axes[i] = z_stick ? 3 : 2; break;
            case ABS_RZ: d->axes[i] = z_stick ? 4 : 5; break;
            case ABS_BRAKE: if (!z || z_stick) d->axes[i] = 2; break;
            case ABS_GAS: if (!rz || z_stick) d->axes[i] = 5; break;
            case ABS_HAT0X: d->axes[i] = 6; break;
            case ABS_HAT0Y: d->axes[i] = 7; break;
        }
    }
    // Sony also reports trigger buttons. Preserve partial analog travel.
    const bool lt = memchr(d->axes, 2, n) != NULL;
    const bool rt = memchr(d->axes, 5, n) != NULL;
    bool south = false, east = false;
    for (unsigned i = 0; i < m; ++i) {
        // Normalise to Xbox slots for both consumers, including button D-pads.
        switch (buttons[i]) {
            case BTN_SOUTH: south = true; d->buttons[i] = 0; break;
            case BTN_EAST: east = true; d->buttons[i] = 1; break;
            case BTN_NORTH: d->buttons[i] = d->sony ? 3 : 2; break;
            case BTN_WEST: d->buttons[i] = d->sony ? 2 : 3; break;
            case BTN_TL: d->buttons[i] = 4; break;
            case BTN_TR: d->buttons[i] = 5; break;
            case BTN_SELECT: d->buttons[i] = d->sony ? 7 : 6; break;
            case BTN_START: d->buttons[i] = d->sony ? 6 : 7; break;
            case BTN_THUMBL: d->buttons[i] = 9; break;
            case BTN_THUMBR: d->buttons[i] = 10; break;
            case BTN_DPAD_LEFT: d->buttons[i] = 11; break;
            case BTN_DPAD_RIGHT: d->buttons[i] = 12; break;
            case BTN_DPAD_UP: d->buttons[i] = 13; break;
            case BTN_DPAD_DOWN: d->buttons[i] = 14; break;
            case BTN_TL2: if (!lt) d->buttons[i] = 8; break;
            case BTN_TR2: if (!rt) d->buttons[i] = 15; break;
        }
    }
    return x && y && south && east;
}

static inline bool pad_identify(PadDevice *d, int fd, const char *test_name) {
    unsigned char axes[ABS_CNT], n = 0, m = 0;
    unsigned short buttons[KEY_MAX - BTN_MISC + 1];
    char name[128] = "";
    memset(d, 0, sizeof *d);
    d->fd = fd;
    pad_open(&d->state, "");
    d->state.axis[2] = d->state.axis[5] = -32767;
    struct stat info;
    if (test_name && fstat(fd, &info) == 0 && S_ISFIFO(info.st_mode)) {
        // Only explicit test pipes lack kernel capability maps.
        d->sony = pad_bunker_button(test_name) == 9;
        snprintf(d->name, sizeof d->name, "%s", test_name);
        memset(d->axes, -1, sizeof d->axes);
        memset(d->buttons, -1, sizeof d->buttons);
        for (int i = 0; i < 8; ++i) d->axes[i] = i;
        const signed char sony[] = {0,1,3,2,4,5,8,15,7,6,-1,9,10};
        for (int i = 0; i < 13; ++i) d->buttons[i] = d->sony ? sony[i] : (i == 8 ? -1 : i);
        return true;
    }
    if (ioctl(fd, JSIOCGNAME(sizeof name - 1), name) < 0 ||
        ioctl(fd, JSIOCGAXES, &n) < 0 || ioctl(fd, JSIOCGBUTTONS, &m) < 0 ||
        ioctl(fd, JSIOCGAXMAP, axes) < 0 || ioctl(fd, JSIOCGBTNMAP, buttons) < 0) return false;
    snprintf(d->name, sizeof d->name, "%s", name);
    d->axis_count = n;
    d->button_count = m;
    d->sony = pad_bunker_button(name) == 9;
    return pad_layout(d, axes, n, buttons, m);
}

static inline bool pad_device_event(PadDevice *d, struct js_event e) {
    const unsigned kind = e.type & ~JS_EVENT_INIT;
    const bool initial = (e.type & JS_EVENT_INIT) != 0;
    if (kind == JS_EVENT_BUTTON) {
        int key = d->buttons[e.number];
        if (key < 0 || (initial && e.value)) return false;
        e.number = key;
        pad_event(&d->state, &e);
        if (e.value) { d->cause_button = (signed char)key; d->cause_axis = -1; }
        return e.value != 0;
    }
    if (kind != JS_EVENT_AXIS || e.number >= ABS_CNT) return false;
    int axis = d->axes[e.number];
    if (axis < 0) return false;
    // Opening a joystick supplies a snapshot, not a gesture. Quarantine
    // deflected axes until they return to rest, even across focus changes.
    bool trigger = axis == 2 || axis == 5;
    bool away = trigger ? e.value > 0 : axis >= 6 ? e.value != 0 : abs(e.value) > 5500;
    unsigned bit = 1u << axis;
    if (initial) {
        d->state.axis[axis] = trigger ? -32767 : 0;
        if (away) d->blocked |= bit;
    }
    if (!away) d->blocked &= ~bit;
    if ((d->blocked & bit) || initial) return false;
    e.number = axis;
    pad_event(&d->state, &e);
    bool used;
    if (trigger || axis >= 6) used = away;
    else {
        // Small fluctuations inside the stick dead zone must not switch pads.
        int base = axis < 2 ? 0 : 3;
        int zone = base ? 8689 : 7849;
        double x = d->state.axis[base], y = d->state.axis[base + 1];
        used = x*x + y*y > zone*zone;
    }
    if (used) { d->cause_axis = (signed char)axis; d->cause_value = e.value; d->cause_button = -1; }
    return used;
}

static inline void pad_pool_close(PadPool *pool) {
    if (!pool->started) return;
    for (int i = 0; i < PAD_SLOTS; ++i)
        if (pool->devices[i].fd >= 0) close(pool->devices[i].fd);
    pool->started = false;
}

// The last controller with deliberate activity owns the whole sample. Never
// combine one pad's stick with another's buttons or scroll more than once.
static inline PadDevice *pad_pool_read(PadPool *pool, double now, const char *folder,
                                     const char *single, const char *test_name) {
    if (!pool->started) {
        pool->started = true;
        pool->active = -1;
        pool->next_scan = 0;
        for (int i = 0; i < PAD_SLOTS; ++i) pool->devices[i].fd = -1;
    }
    bool scan = now >= pool->next_scan;
    if (scan) {
        pool->next_scan = now + 1;
        if (pool->dropped) {
            pool->budget = 1;
            pad_note(pool, "(%d more controller lines left out)", pool->dropped);
            pool->dropped = 0;
        }
        pool->budget = PAD_NOTES;
    }
    int first = -1;
    for (int i = 0; i < (single ? 1 : PAD_SLOTS); ++i) {
        PadDevice *d = &pool->devices[i];
        bool opened = false;
        if (d->fd < 0 && scan) {
            char path[4096];
            if (!single && snprintf(path, sizeof path, "%s/js%d", folder, i) >= (int)sizeof path) continue;
            int fd = open(single ? single : path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
            if (fd < 0) { pool->skipped &= ~(1u << i); continue; }
            if (!pad_identify(d, fd, test_name)) {
                if (!(pool->skipped & (1u << i)))
                    pad_note(pool, "js%d \"%s\" skipped: not a gamepad (%u axes, %u buttons; needs X/Y and A/B)",
                             i, d->name, d->axis_count, d->button_count);
                pool->skipped |= 1u << i;
                close(fd);
                d->fd = -1;
                continue;
            }
            pool->skipped &= ~(1u << i);
            opened = true;
            d->cause_axis = d->cause_button = -1;
            pad_note(pool, "js%d \"%s\" accepted (%u axes, %u buttons%s)", i, d->name,
                     d->axis_count, d->button_count, d->sony ? ", Sony layout" : "");
        }
        if (d->fd < 0) continue;
        struct js_event e;
        ssize_t count;
        bool used = false;
        while ((count = read(d->fd, &e, sizeof e)) == sizeof e)
            if (pad_device_event(d, e)) used = true;
        if (opened && d->blocked)
            pad_note(pool, "js%d starts with axes 0x%x off centre: ignored until they return", i, d->blocked);
        if (count >= 0 || (errno != EAGAIN && errno != EINTR)) {
            pad_note(pool, "js%d \"%s\" gone", i, d->name);
            close(d->fd);
            d->fd = -1;
            if (pool->active == i) pool->active = -1;
            continue;
        }
        if (first < 0) first = i;
        if (used && pool->active != i) {
            if (d->cause_axis >= 0)
                pad_note(pool, "js%d \"%s\" active: axis %d moved to %d", i, d->name, d->cause_axis, d->cause_value);
            else
                pad_note(pool, "js%d \"%s\" active: button %d pressed", i, d->name, d->cause_button);
        }
        if (used) pool->active = i;
    }
    if (pool->active < 0 && first >= 0) {
        pool->active = first;
        pad_note(pool, "js%d \"%s\" active: the first controller found", first, pool->devices[first].name);
    }
    return pool->active < 0 ? NULL : &pool->devices[pool->active];
}
