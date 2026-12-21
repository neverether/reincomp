// The pane's controller log (../pad_devices.h, PadPool.note) with named pipes
// for joysticks: a device accepted, a stick off centre at the start, a switch
// to another controller, a device gone, and the limit of lines a second.
//   gcc -Wall -Wextra tests/test_pad_log.c -o test_pad_log -lm && ./test_pad_log
#include "../pad_devices.h"
#include <stdio.h>
#include <sys/stat.h>

static int failed;
#define CHECK(what) do { if (!(what)) { printf("FAIL %s (line %d)\n", #what, __LINE__); ++failed; } } while (0)

static char lines[64][256];
static int count;
static void note(const char *line) {
    if (count < 64) snprintf(lines[count], sizeof lines[count], "%s", line);
    ++count;
}
static bool logged(const char *text) {
    for (int i = 0; i < count && i < 64; ++i)
        if (strstr(lines[i], text)) return true;
    return false;
}

static void send(int fd, int type, int number, int value) {
    const struct js_event e = {0, (short)value, (unsigned char)type, (unsigned char)number};
    CHECK(write(fd, &e, sizeof e) == sizeof e);
}

int main(void) {
    char folder[] = "/tmp/padlogXXXXXX", path[64];
    CHECK(mkdtemp(folder) != NULL);
    int writer[2];
    for (int i = 0; i < 2; ++i) {
        snprintf(path, sizeof path, "%s/js%d", folder, i);
        CHECK(mkfifo(path, 0600) == 0);
        // Read and write: the pipe has a writer from the start, so the pool sees no end.
        writer[i] = open(path, O_RDWR | O_NONBLOCK);
        CHECK(writer[i] >= 0);
    }
    // js0 opens with its left stick held to the left: a snapshot, not a gesture.
    send(writer[0], JS_EVENT_AXIS | JS_EVENT_INIT, 0, -20000);
    PadPool pool = {0};
    pool.note = note;
    const char *name = "Microsoft Xbox Series S|X Controller";
    pad_pool_read(&pool, 0, folder, NULL, name);
    CHECK(logged("js0 \"Microsoft Xbox Series S|X Controller\" accepted"));
    CHECK(logged("js1 \"Microsoft Xbox Series S|X Controller\" accepted"));
    CHECK(logged("js0 starts with axes 0x1 off centre"));
    // With no controller used yet, the first one found is the active one.
    CHECK(pool.active == 0);
    CHECK(logged("js0 \"Microsoft Xbox Series S|X Controller\" active: the first controller found"));

    // A press on js1 makes it the active controller, and the log says why.
    send(writer[1], JS_EVENT_BUTTON, 0, 1);
    pad_pool_read(&pool, .1, folder, NULL, name);
    CHECK(pool.active == 1);
    CHECK(logged("js1 \"Microsoft Xbox Series S|X Controller\" active: button 0 pressed"));
    // Once js0's stick is back at rest, a full tilt switches back.
    send(writer[0], JS_EVENT_AXIS, 0, 0);
    send(writer[0], JS_EVENT_AXIS, 1, -30000);
    pad_pool_read(&pool, .2, folder, NULL, name);
    CHECK(pool.active == 0);
    CHECK(logged("js0 \"Microsoft Xbox Series S|X Controller\" active: axis 1 moved to -30000"));
    // Staying on the same controller writes nothing more.
    int before = count;
    send(writer[0], JS_EVENT_AXIS, 1, -31000);
    pad_pool_read(&pool, .3, folder, NULL, name);
    CHECK(count == before);

    // Two pads taking turns many times a second fill the second's lines, and
    // the next second says how many were left out.
    for (int i = 0; i < 40; ++i) {
        send(writer[i % 2], JS_EVENT_BUTTON, 1, 1);
        send(writer[i % 2], JS_EVENT_BUTTON, 1, 0);
        pad_pool_read(&pool, .4 + i * .01, folder, NULL, name);
    }
    CHECK(count <= before + PAD_NOTES);
    count = 0;
    pad_pool_read(&pool, 1.5, folder, NULL, name);
    CHECK(logged("more controller lines left out"));

    // A device that goes away is noted, and the one left takes over.
    CHECK(pool.active == 1);
    close(writer[1]);
    count = 0;
    pad_pool_read(&pool, 1.6, folder, NULL, name);
    CHECK(logged("js1 \"Microsoft Xbox Series S|X Controller\" gone"));
    CHECK(logged("js0 \"Microsoft Xbox Series S|X Controller\" active: the first controller found"));
    CHECK(count == 2);

    // Without note the pool writes nothing, as in the game.
    PadPool quiet = {0};
    count = 0;
    pad_pool_read(&quiet, 0, folder, NULL, name);
    CHECK(count == 0);
    pad_pool_close(&quiet);
    pad_pool_close(&pool);
    close(writer[0]);
    for (int i = 0; i < 2; ++i) {
        snprintf(path, sizeof path, "%s/js%d", folder, i);
        unlink(path);
    }
    rmdir(folder);
    printf(failed ? "%d checks failed\n" : "pad log: all checks passed\n", failed);
    return failed != 0;
}
