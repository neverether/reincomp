// Draws on each graphics card of this PC through gpu-choice.h and checks that
// the picture reaches the window, whichever card its monitor is plugged into.
// A process keeps its first OpenGL driver, so each card gets its own.
#include "../gpu-choice.h"
#include <GL/gl.h>
#include <string>

namespace {
struct Named { std::string id, name; };

std::string narrow(const wchar_t *text) {
    std::string out;
    for (; *text; ++text) out += *text < 128 ? char(*text) : '?';
    return out;
}

// The cards with an OpenGL driver, as desktop_display.py lists them.
std::vector<Named> cards() {
    const auto gdi = LoadLibraryW(L"gdi32.dll");
    const auto get = [gdi](auto &function, const char *name) {
        function = reinterpret_cast<std::decay_t<decltype(function)>>(reinterpret_cast<void *>(GetProcAddress(gdi, name)));
    };
    get(gpu_choice::enumerate, "D3DKMTEnumAdapters2");
    get(gpu_choice::ask, "D3DKMTQueryAdapterInfo");
    get(gpu_choice::close, "D3DKMTCloseAdapter");
    std::vector<gpu_choice::Adapter> list(64);
    gpu_choice::Adapters all{ULONG(list.size()), list.data()};
    std::vector<Named> found;
    if (gpu_choice::enumerate(&all) < 0) return found;
    for (ULONG i = 0; i < all.count; ++i) {
        wchar_t driver[264]{}, names[1040]{};
        gpu_choice::DeviceIds ids{};
        gpu_choice::Question questions[] = {{list[i].adapter, 2, driver, sizeof driver}, {list[i].adapter, 8, names, sizeof names},
                                            {list[i].adapter, gpu_choice::deviceIds, &ids, sizeof ids}};
        bool answered = true;
        for (auto &question : questions) answered = answered && gpu_choice::ask(&question) >= 0;
        char id[16];
        std::snprintf(id, sizeof id, "%04x:%04x", ids.vendor, ids.device);
        if (answered && *driver) found.push_back({id, narrow(names)});
        gpu_choice::Handle done{list[i].adapter};
        gpu_choice::close(&done);
    }
    return found;
}

int draw(const char *id) {
    DWORD nvidia = 1, amd = 1;
    if (!gpu_choice::install(id, nvidia, amd)) return 1;
    WNDCLASSW type{};
    type.lpfnWndProc = DefWindowProcW;
    type.hInstance = GetModuleHandleW(nullptr);
    type.lpszClassName = L"gpu-choice";
    type.style = CS_OWNDC;
    RegisterClassW(&type);
    const auto window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"gpu-choice", L"", WS_POPUP, 0, 0, 64, 64,
                                        nullptr, nullptr, type.hInstance, nullptr);
    SetWindowPos(window, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    const auto dc = GetDC(window);
    PIXELFORMATDESCRIPTOR format{};
    format.nSize = sizeof format;
    format.nVersion = 1;
    format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    format.cColorBits = 32;
    if (!SetPixelFormat(dc, ChoosePixelFormat(dc, &format), &format) || !wglMakeCurrent(dc, wglCreateContext(dc))) {
        std::fprintf(stderr, "no OpenGL context (Windows error %lu)\n", GetLastError());
        return 1;
    }
    const std::string vendor = reinterpret_cast<const char *>(glGetString(GL_VENDOR));
    std::fprintf(stderr, "  draws on %s\n", glGetString(GL_RENDERER));
    const std::string pci(id, 4);
    if (vendor.find(pci == "10de" ? "NVIDIA" : pci == "1002" ? "ATI" : pci == "8086" ? "Intel" : "") == std::string::npos) {
        std::fprintf(stderr, "  but its vendor is %s\n", vendor.c_str());
        return 1;
    }
    for (int frame = 0; frame < 60; ++frame) {
        glClearColor(0.2f, 0.6f, 1.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        SwapBuffers(dc);
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
        Sleep(5);
    }
    const auto screen = GetDC(nullptr), memory = CreateCompatibleDC(screen);
    SelectObject(memory, CreateCompatibleBitmap(screen, 64, 64));
    PrintWindow(window, memory, 2);  // PW_RENDERFULLCONTENT: what the desktop shows of this window
    const COLORREF seen = GetPixel(memory, 32, 32);
    std::fprintf(stderr, "  the window shows %u %u %u\n", GetRValue(seen), GetGValue(seen), GetBValue(seen));
    return abs(GetRValue(seen) - 51) < 4 && abs(GetGValue(seen) - 153) < 4 && GetBValue(seen) > 251 ? 0 : 1;
}
}  // namespace

int main(int count, char **arguments) {
    if (count > 1) return draw(arguments[1]);
    char self[MAX_PATH];
    GetModuleFileNameA(nullptr, self, sizeof self);
    int failed = 0;
    const auto found = cards();
    for (const auto &card : found) {
        std::fprintf(stderr, "%s %s\n", card.id.c_str(), card.name.c_str());
        std::string command = '"' + std::string(self) + "\" " + card.id;
        STARTUPINFOA start{};
        start.cb = sizeof start;
        PROCESS_INFORMATION process{};
        DWORD status = 1;
        if (CreateProcessA(self, command.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &start, &process)) {
            WaitForSingleObject(process.hProcess, 60000);
            GetExitCodeProcess(process.hProcess, &status);
        }
        if (status) std::fprintf(stderr, "FAIL %s\n", card.id.c_str());
        failed += status != 0;
    }
    DWORD on = 1;
    if (gpu_choice::install("ffff:0001", on, on) || !on) {
        std::fprintf(stderr, "FAIL a card that is not there\n");
        ++failed;
    }
    std::fprintf(stderr, "%zu card(s), %d failure(s)\n", found.size(), failed);
    return failed;
}
