// tools/shader-builder: builds the game's shaders before it starts
// (shader-build.h, run by launcher/shaders.go). It can be a program of its own
// here: Mesa keeps what it has built by the shaders themselves, and NVIDIA's
// driver by a name that the launcher gives this program and the game.
#include <GL/glx.h>
#include <GL/glxext.h>
#include "../native_player/shader-build.h"

int main() {
    Display *display = XOpenDisplay(nullptr);
    if (!display) return std::fputs("Shaders: no X display\n", stderr), 1;
    const int screen = DefaultScreen(display);
    const Window root = RootWindow(display, screen);
    const int format[] = {GLX_X_RENDERABLE, True, GLX_X_VISUAL_TYPE, GLX_TRUE_COLOR, GLX_DOUBLEBUFFER, True, GLX_RED_SIZE, 8,
                          GLX_GREEN_SIZE, 8, GLX_BLUE_SIZE, 8, GLX_DEPTH_SIZE, 24, GLX_STENCIL_SIZE, 8, None};
    int count = 0;
    GLXFBConfig *formats = glXChooseFBConfig(display, screen, format, &count);
    XVisualInfo *visual = count ? glXGetVisualFromFBConfig(display, formats[0]) : nullptr;
    const auto create = reinterpret_cast<PFNGLXCREATECONTEXTATTRIBSARBPROC>(
        glXGetProcAddressARB(reinterpret_cast<const GLubyte *>("glXCreateContextAttribsARB")));
    GLXContext context = nullptr;
    // The driver refuses a context it cannot make with an X error, which would end the program.
    XSetErrorHandler([](Display *, XErrorEvent *) { return 0; });
    if (visual && create) {
        // Unity's kind of context, on a window that is never shown.
        const int core[] = {GLX_CONTEXT_MAJOR_VERSION_ARB, 4, GLX_CONTEXT_MINOR_VERSION_ARB, 5,
                            GLX_CONTEXT_PROFILE_MASK_ARB, GLX_CONTEXT_CORE_PROFILE_BIT_ARB, None};
        context = create(display, formats[0], nullptr, True, core);
        XSetWindowAttributes settings{};
        settings.colormap = XCreateColormap(display, root, visual->visual, AllocNone);
        const Window window = XCreateWindow(display, root, 0, 0, 16, 16, 0, visual->depth, InputOutput, visual->visual,
                                            CWColormap | CWBorderPixel, &settings);
        XSync(display, False);
        if (context && !glXMakeCurrent(display, window, context)) context = nullptr;
    }
    if (!context) return std::fputs("Shaders: no OpenGL 4.5\n", stderr), 1;
    const char *library = std::getenv("REINCOMP_BUILD_SHADERS");
    const int result = shader_build::run(library ? std::fopen(library, "rb") : nullptr, [](const char *name) {
        return reinterpret_cast<void *>(glXGetProcAddressARB(reinterpret_cast<const GLubyte *>(name)));
    });
    // Mesa writes the last programs to its store while these close.
    glXMakeCurrent(display, None, nullptr);
    glXDestroyContext(display, context);
    XCloseDisplay(display);
    return result;
}
