// The controller's mapping (../pad.h) without a device: events as a Linux
// joystick sends them, and what the pane is to do with each frame.
//   gcc tests/test_pad.c -o test_pad -lm && ./test_pad
#include "../pad.h"
#include <stdio.h>

static int failed;
#define CHECK(what) do { if (!(what)) { printf("FAIL %s (line %d)\n", #what, __LINE__); ++failed; } } while (0)

static void button(Pad *pad, int number, int value, int init) {
    const struct js_event e = {0, (short)value, (unsigned char)(JS_EVENT_BUTTON | (init ? JS_EVENT_INIT : 0)), (unsigned char)number};
    pad_event(pad, &e);
}
static void axis(Pad *pad, int number, int value) {
    const struct js_event e = {0, (short)value, JS_EVENT_AXIS, (unsigned char)number};
    pad_event(pad, &e);
}

// What the kernel sends when the device is opened: where every button is.
static void opened(Pad *pad, const char *name, int held) {
    pad_open(pad, name);
    for (int number = 0; number < 13; ++number) button(pad, number, number == held, 1);
}

int main(void) {
    CHECK(pad_bunker_button("Microsoft X-Box One pad") == 6);
    CHECK(pad_bunker_button("") == 6);
    CHECK(pad_bunker_button("Sony Interactive Entertainment DualSense Wireless Controller") == 9);
    CHECK(pad_bunker_button("Wireless Controller") == 9);
    CHECK(pad_bunker_button("DualShock 4") == 9);

    Pad pad;
    PadCursor cursor = {0};
    PadStep step;
    const double w = 960, h = 540, dt = 1 / 60.;
    // The button that opened the pane is still down when the device is opened.
    opened(&pad, "Xbox", 6);
    step = pad_step(&pad, &cursor, dt, w, h, -1, -1);
    CHECK(!step.close && !step.press && !step.ring && !step.scroll);
    button(&pad, 6, 0, 0);
    step = pad_step(&pad, &cursor, dt, w, h, -1, -1);
    CHECK(!step.close);
    // A stick at rest inside its dead zone does nothing.
    axis(&pad, PAD_RIGHT_X, 8000);
    step = pad_step(&pad, &cursor, dt, w, h, -1, -1);
    CHECK(!cursor.placed && !step.ring);
    // The right stick moves the cursor from the centre: the view's height in a second, both ways.
    axis(&pad, PAD_RIGHT_X, 32767);
    step = pad_step(&pad, &cursor, dt, w, h, -1, -1);
    CHECK(cursor.placed && step.ring && fabs(step.x - (480 + 540 * dt)) <= 1 && step.y == 270);
    axis(&pad, PAD_RIGHT_X, 0);
    axis(&pad, PAD_RIGHT_Y, -32767);  // up
    for (int i = 0; i < 30; ++i) step = pad_step(&pad, &cursor, dt, w, h, -1, -1);
    CHECK(fabs(step.y - (270 - 540 * .5)) <= 2);
    for (int i = 0; i < 120; ++i) step = pad_step(&pad, &cursor, dt, w, h, -1, -1);
    CHECK(step.y == 0);  // kept inside the view
    axis(&pad, PAD_RIGHT_Y, 0);
    // A is a press, a drag while the stick moves, and a release.
    button(&pad, PAD_A, 1, 0);
    step = pad_step(&pad, &cursor, dt, w, h, -1, -1);
    CHECK(step.press && !step.release && !step.move);
    step = pad_step(&pad, &cursor, dt, w, h, -1, -1);
    CHECK(!step.press && !step.move);
    axis(&pad, PAD_RIGHT_Y, 32767);
    step = pad_step(&pad, &cursor, dt, w, h, -1, -1);
    CHECK(step.move && step.y > 0);
    axis(&pad, PAD_RIGHT_Y, 0);
    button(&pad, PAD_A, 0, 0);
    step = pad_step(&pad, &cursor, dt, w, h, -1, -1);
    CHECK(step.release && !step.press);
    // The ring goes a second after the last use.
    for (int i = 0; i < 70; ++i) step = pad_step(&pad, &cursor, dt, w, h, -1, -1);
    CHECK(!step.ring);
    // The left stick scrolls 900 pixels a second, down for down; the d-pad does the same.
    int scrolled = 0;
    axis(&pad, PAD_LEFT_Y, 32767);
    for (int i = 0; i < 60; ++i) scrolled += pad_step(&pad, &cursor, dt, w, h, -1, -1).scroll;
    CHECK(scrolled >= 890 && scrolled <= 900);
    axis(&pad, PAD_LEFT_Y, 0);
    axis(&pad, PAD_HAT_Y, -32767);
    scrolled = 0;
    for (int i = 0; i < 60; ++i) scrolled += pad_step(&pad, &cursor, dt, w, h, -1, -1).scroll;
    CHECK(scrolled <= -890 && scrolled >= -900);
    axis(&pad, PAD_HAT_Y, 0);
    // B closes the pane once for each press; so does the Bunker button.
    button(&pad, PAD_B, 1, 0);
    CHECK(pad_step(&pad, &cursor, dt, w, h, -1, -1).close);
    CHECK(!pad_step(&pad, &cursor, dt, w, h, -1, -1).close);
    button(&pad, PAD_B, 0, 0);
    button(&pad, 6, 1, 0);
    CHECK(pad_step(&pad, &cursor, dt, w, h, -1, -1).close);
    button(&pad, 6, 0, 0);
    button(&pad, 9, 1, 0);
    CHECK(!pad_step(&pad, &cursor, dt, w, h, -1, -1).close);  // the left stick's click on this pad
    // On a Sony pad it is Options, and Share does nothing.
    opened(&pad, "Sony Computer Entertainment Wireless Controller", -1);
    button(&pad, 9, 1, 0);
    CHECK(pad_step(&pad, &cursor, dt, w, h, -1, -1).close);
    button(&pad, 6, 1, 0);
    CHECK(!pad_step(&pad, &cursor, dt, w, h, -1, -1).close);
    // A cursor not used yet starts where the pointer is, when that is in the view.
    cursor = (PadCursor){0};
    opened(&pad, "", -1);
    button(&pad, PAD_A, 1, 0);
    step = pad_step(&pad, &cursor, dt, w, h, .25, .5);
    CHECK(step.press && step.x == 240 && step.y == 270);
    printf(failed ? "%d checks failed\n" : "pad mapping: all checks passed\n", failed);
    return failed != 0;
}
