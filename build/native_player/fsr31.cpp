#include "fsr31.h"
#include "dlss-bridge.h"
#include "fsr31-gpu.h"
#include <ffx_api/ffx_upscale.h>
#include <ffx_api/vk/ffx_api_vk.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <stdexcept>
#include <string>

namespace fsr31 {
namespace {
void check(uint32_t result, const char *operation) {
    if (result != FFX_API_RETURN_OK)
        throw std::runtime_error(std::string(operation) + " returned " + std::to_string(result));
}
std::filesystem::path gameFolder() {
    const auto root = _wgetenv(L"REINCOMP_INSTALL_ROOT");
    if (!root || !*root) throw std::runtime_error("REINCOMP_INSTALL_ROOT is not set");
    return std::filesystem::path(root) / L"game";
}
HMODULE load(const std::filesystem::path& path) {
    return LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
}
template<class F> F symbol(HMODULE library, const char *name) {
    auto fn = reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(library, name)));
    if (!fn) throw std::runtime_error(std::string("missing ") + name);
    return fn;
}

// The bridge stays loaded for the process: NGX keeps state per device and
// the extension list it returns must outlive the interop instance.
struct Bridge {
    HMODULE library{};
    PFN_DlssBridgeExtensions extensions{};
    PFN_DlssBridgeOpen open{};
    PFN_DlssBridgeEvaluate evaluate{};
    PFN_DlssBridgeClose close{};
    std::string error;
};
Bridge& bridge() {
    static Bridge b = [] {
        Bridge b;
        try {
            b.library = load(gameFolder() / L"DlssBridge.dll");
            if (!b.library) throw std::runtime_error("DlssBridge.dll could not be loaded");
            b.extensions = symbol<PFN_DlssBridgeExtensions>(b.library, "DlssBridgeExtensions");
            b.open = symbol<PFN_DlssBridgeOpen>(b.library, "DlssBridgeOpen");
            b.evaluate = symbol<PFN_DlssBridgeEvaluate>(b.library, "DlssBridgeEvaluate");
            b.close = symbol<PFN_DlssBridgeClose>(b.library, "DlssBridgeClose");
        } catch (const std::exception& e) {
            b.error = e.what();
            b.library = nullptr;
        }
        return b;
    }();
    return b;
}
DlssBridgeImage bridged(const Image& image) {
    return {image.handle, image.view, image.description.format, image.description.extent.width, image.description.extent.height};
}
}

Choice requestedChoice() {
    const char *value = std::getenv("REINCOMP_UPSCALER");
    if (value && !std::strcmp(value, "fsr4")) return Choice::Fsr4;
    if (value && !std::strcmp(value, "dlss")) return Choice::Dlss;
    return Choice::Fsr3;
}

void Upscaler::renderSize(unsigned quality, uint32_t width, uint32_t height, uint32_t& x, uint32_t& y) {
    // FSR and DLSS share these ratios: native, quality, balanced, performance, ultra performance.
    static constexpr float ratios[] = {1.f, 1.5f, 1.7f, 2.f, 3.f};
    if (quality >= 5 || !width || !height) throw std::invalid_argument("invalid upscaler quality or output size");
    x = std::max(1u, uint32_t(width / ratios[quality]));
    y = std::max(1u, uint32_t(height / ratios[quality]));
}

Upscaler::~Upscaler() { close(); }
void Upscaler::close() {
    if (context_) reinterpret_cast<PfnFfxDestroyContext>(destroy_)(&context_, nullptr);
    if (library_) FreeLibrary(library_);
    if (dlss_ && bridge().close) bridge().close(dlssDevice_);
    context_ = nullptr;
    library_ = nullptr;
    dlss_ = false;
    dlssDevice_ = nullptr;
}

void Upscaler::extensions(Choice choice, std::vector<std::string>& instance, std::vector<std::string>& device) {
    if (choice != Choice::Dlss) return;
    auto& b = bridge();
    if (!b.library) return;
    uint32_t ic = 0, dc = 0;
    const char *const *ie = nullptr, *const *de = nullptr;
    char message[256]{};
    if (b.extensions(&ic, &ie, &dc, &de, message, sizeof(message))) {
        status("DLSS extensions unavailable: %s", message);
        return;
    }
    instance.assign(ie, ie + ic);
    device.assign(de, de + dc);
}

void Upscaler::open(Choice choice, const Device& device, VkCommandBuffer commands,
                    uint32_t w, uint32_t h, uint32_t outW, uint32_t outH, bool reversed) {
    if (library_ || dlss_) throw std::logic_error("upscaler already opened");
    status("Upscaler asked for: %s", choice == Choice::Dlss ? "DLSS" : choice == Choice::Fsr4 ? "FSR 4" : "FSR 3");
    if (choice == Choice::Dlss) {
        try {
            openDlss(device, commands, w, h, outW, outH, reversed);
            return;
        } catch (const std::exception& e) {
            status("NVIDIA DLSS unavailable, using AMD FSR: %s", e.what());
        }
    }
    openFfx(choice == Choice::Fsr4, device, w, h, outW, outH, reversed);
}

void Upscaler::openDlss(const Device& device, VkCommandBuffer commands,
                        uint32_t w, uint32_t h, uint32_t outW, uint32_t outH, bool reversed) {
    auto& b = bridge();
    if (!b.library) throw std::runtime_error(b.error);
    const auto runtime = gameFolder();
    const auto data = _wgetenv(L"REINCOMP_PLAYER_DATA");
    const std::wstring dataPath = data && *data ? data : runtime.wstring();
    DlssBridgeOpenDesc desc{};
    desc.version = DLSS_BRIDGE_VERSION;
    desc.dataPath = dataPath.c_str();
    const std::wstring runtimePath = runtime.wstring();
    desc.runtimePath = runtimePath.c_str();
    desc.instance = device.instance;
    desc.gpu = device.gpu;
    desc.device = device.device;
    desc.getInstanceProc = device.getInstanceProc;
    desc.getDeviceProc = device.getProc;
    desc.commands = commands;
    desc.renderWidth = w; desc.renderHeight = h; desc.outputWidth = outW; desc.outputHeight = outH;
    desc.depthInverted = reversed;
    char version[64]{}, message[256]{};
    if (b.open(&desc, version, sizeof(version), message, sizeof(message))) throw std::runtime_error(message);
    dlss_ = true;
    dlssDevice_ = device.device;
    name_ = std::string("NVIDIA DLSS ") + version;
}

void Upscaler::openFfx(bool preferFsr4, const Device& device, uint32_t w, uint32_t h, uint32_t outW, uint32_t outH, bool reversed) {
    library_ = load(gameFolder() / L"amd_fidelityfx_loader_vk.dll");
    if (!library_) throw std::runtime_error("could not load the AMD FidelityFX Vulkan loader");
    const auto create = symbol<PfnFfxCreateContext>(library_, "ffxCreateContext");
    const auto query = symbol<PfnFfxQuery>(library_, "ffxQuery");
    dispatch_ = reinterpret_cast<void*>(symbol<PfnFfxDispatch>(library_, "ffxDispatch"));
    destroy_ = reinterpret_cast<void*>(symbol<PfnFfxDestroyContext>(library_, "ffxDestroyContext"));
    VkDeviceContext vk{device.device, device.gpu, device.getProc};

    // Pick the version: FSR 4 where the GPU runs it and the player asked for
    // it, otherwise the newest FSR 3. The loader lists only what this device
    // supports, and only when it is given the Vulkan device context.
    uint64_t count = 0;
    ffxQueryDescGetVersions versions{};
    versions.header.type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS;
    versions.createDescType = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
    versions.device = &vk;
    versions.outputCount = &count;
    check(query(nullptr, &versions.header), "FSR version count");
    std::vector<uint64_t> ids(count);
    std::vector<const char*> names(count);
    versions.versionIds = ids.data();
    versions.versionNames = names.data();
    check(query(nullptr, &versions.header), "FSR versions");
    int chosen = -1, best4 = -1, best3 = -1;
    std::string offered;
    for (uint64_t i = 0; i < count; ++i) {
        const char *n = names[i] ? names[i] : "";
        offered += (offered.empty() ? "" : ", ") + std::string(n);
        if (n[0] == '4' && best4 < 0) best4 = int(i);
        if (n[0] == '3' && best3 < 0) best3 = int(i);
    }
    status("FSR versions on this GPU: %s", offered.empty() ? "none" : offered.c_str());
    // The loader's list is not enough for FSR 4: see fsr31-gpu.h.
    VkPhysicalDeviceProperties gpu{};
    reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(device.getInstanceProc(device.instance, "vkGetPhysicalDeviceProperties"))(device.gpu, &gpu);
    if (preferFsr4 && best4 >= 0 && !fsr4Hardware(gpu.vendorID, gpu.deviceName)) {
        status("AMD FSR 4 needs a Radeon RX 7000 or 9000 series GPU, not %s", gpu.deviceName);
        best4 = -1;
    }
    if (preferFsr4 && best4 >= 0) chosen = best4;
    else if (best3 >= 0) chosen = best3;
    else if (count) chosen = 0;
    if (chosen < 0) throw std::runtime_error("no FSR upscaler runs on this GPU");
    if (preferFsr4 && best4 < 0) status("AMD FSR 4 does not run on this GPU; using FSR %s", names[chosen]);

    ffxOverrideVersion override{};
    override.header.type = FFX_API_DESC_TYPE_OVERRIDE_VERSION;
    override.versionId = ids[chosen];
    ffxCreateBackendVKDesc backend{};
    backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK;
    backend.header.pNext = &override.header;
    backend.deviceContext = vk;
    ffxCreateContextDescUpscale description{};
    description.header = {FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE, &backend.header};
    description.flags = FFX_UPSCALE_ENABLE_AUTO_EXPOSURE;
    if (reversed) description.flags |= FFX_UPSCALE_ENABLE_DEPTH_INVERTED;
    description.maxRenderSize = {w, h};
    description.maxUpscaleSize = {outW, outH};
    status("Creating AMD FSR %s: %ux%u -> %ux%u", names[chosen], w, h, outW, outH);
    check(create(&context_, &description.header, nullptr), "ffxCreateContext");
    name_ = std::string("AMD FSR ") + names[chosen];
}

void Upscaler::record(VkCommandBuffer commands, const Frame& frame) {
    const auto input = frame.color.description.extent;
    const auto output = frame.output.description.extent;
    // FSR and DLSS take the jitter as the shift of the rendered picture, in
    // render pixels. The camera adds Frame's jitter to the projection's third
    // column, and with OpenGL's projection (w = -z) that moves the picture the
    // other way (fsr31-camera.cpp; its motion vectors already allow for it).
    const float jitterX = -frame.jitterX, jitterY = -frame.jitterY;
    if (dlss_) {
        DlssBridgeFrame f{bridged(frame.color), bridged(frame.depth), bridged(frame.motion), bridged(frame.output),
                          jitterX, jitterY, float(input.width), float(input.height), frame.elapsedMs, frame.reset};
        char message[256]{};
        if (bridge().evaluate(commands, &f, message, sizeof(message))) throw std::runtime_error(message);
        return;
    }
    auto resource = [](const Image& image, uint32_t state) {
        return ffxApiGetResourceVK(image.handle, ffxApiGetImageResourceDescriptionVK(image.handle, image.description, 0), state);
    };
    ffxDispatchDescUpscale pass{};
    pass.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
    pass.commandList = commands;
    pass.color = resource(frame.color, FFX_API_RESOURCE_STATE_COMPUTE_READ);
    pass.depth = resource(frame.depth, FFX_API_RESOURCE_STATE_COMPUTE_READ);
    pass.motionVectors = resource(frame.motion, FFX_API_RESOURCE_STATE_COMPUTE_READ);
    pass.output = resource(frame.output, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
    pass.renderSize = {input.width, input.height};
    pass.upscaleSize = {output.width, output.height};
    pass.motionVectorScale = {float(input.width), float(input.height)};
    pass.jitterOffset = {jitterX, jitterY};
    pass.sharpness = std::clamp(frame.sharpness, 0.f, 1.f);
    pass.enableSharpening = pass.sharpness > 0;
    pass.frameTimeDelta = frame.elapsedMs;
    pass.preExposure = 1.f;
    pass.reset = frame.reset;
    pass.cameraNear = frame.nearClip;
    pass.cameraFar = frame.farClip;
    pass.cameraFovAngleVertical = frame.verticalFov;
    pass.viewSpaceToMetersFactor = 1.f;
    check(reinterpret_cast<PfnFfxDispatch>(dispatch_)(&context_, &pass.header), "ffxDispatch");
}
}
