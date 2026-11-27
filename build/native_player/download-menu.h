// The bulk download button checks every localized bundle before it can show
// the size. Octo's cache supports worker reads (its own warmup uses them).
// Keep the selection, size calculation, download and dialogs on the UI thread.
extern "C" Memory *sub_82bc85b8(State &,addr_t,Memory *);
extern "C" Memory *sub_8328d8f8(State &,addr_t,Memory *);
extern "C" Memory *sub_8328e50c(State &,addr_t,Memory *);
static native_gc::Thread &enterPlayerCallback(const char *);

namespace download_menu {
static HANDLE worker, request;
static uint32_t menuHandle, downloaderHandle;
static addr_t queryMethod, domain;
static std::atomic<uint32_t> resultHandle{};
static std::atomic<bool> cancel{};
static std::atomic<bool> ready{};
static std::atomic<DWORD> workerId{};
static bool resuming;

static addr_t api(const char *name,std::initializer_list<addr_t> args={}) {
    return threads->Run(modules->Symbol(handle,name),args);
}
static addr_t target(uint32_t ref) {
    return ref ? api("il2cpp_gchandle_get_target",{ref}) : 0;
}
static void release(uint32_t ref) {
    if(ref)api("il2cpp_gchandle_free",{ref});
}
static void releaseHandles() {
    release(resultHandle.exchange(0));
    release(menuHandle);
    release(downloaderHandle);
    menuHandle=downloaderHandle=0;
}
static void showConnecting(bool visible) {
    // HeadUpDisplayRequestParameter.GetConnecting[In/Out]Parameter and
    // HeadUpDisplayRequester.Send are the game's normal modal input blocker.
    auto request=threads->Run(visible?0x82c49420:0x82c49484,{0});
    if(request)threads->Run(0x82f94c74,{request,0});
}
static void scan() {
    native_gc::GuestScope scope(enterPlayerCallback("Download Data cache check"));
    if(!workerId.load(std::memory_order_relaxed)) {
        api("il2cpp_thread_attach",{domain});
        workerId.store(GetCurrentThreadId(),std::memory_order_relaxed);
    }
    addr_t exception=0;
    const auto result=api("il2cpp_runtime_invoke",{queryMethod,target(downloaderHandle),0,addr_t(&exception)});
    if(result && !exception && !cancel.load())
        resultHandle.store(uint32_t(api("il2cpp_gchandle_new",{result,0})));
}
static DWORD WINAPI run(void *) {
    // A registered native thread owns a GC slot until the process exits.
    // Reuse it across checks, waiting outside guest code between requests.
    while(WaitForSingleObject(request,INFINITE)==WAIT_OBJECT_0 && !cancel.load()) {
        scan();
        ready.store(true,std::memory_order_release);
    }
    return 0;
}
static bool queueScan() {
    if(!worker) {
        cancel.store(false);
        request=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        if(!request)return false;
        worker=CreateThread(nullptr,0,run,nullptr,0,nullptr);
        if(!worker) {
            CloseHandle(request);
            request=nullptr;
            return false;
        }
    }
    return SetEvent(request)!=0;
}
static bool start(addr_t menu) {
    domain=api("il2cpp_domain_get");
    size_t count=0;
    auto assemblies=reinterpret_cast<const addr_t *>(api("il2cpp_domain_get_assemblies",{domain,addr_t(&count)}));
    addr_t type=0;
    for(size_t i=0;!type && i<count;++i) {
        auto image=api("il2cpp_assembly_get_image",{assemblies[i]});
        type=api("il2cpp_class_from_name",{image,addr_t("Framework.Network.Download"),addr_t("AssetDownloader")});
    }
    if(!type)return false;
    queryMethod=api("il2cpp_class_get_method_from_name",{type,addr_t("GetAllAssetBundleNamesToDownload"),0});
    if(!queryMethod)return false;
    auto downloader=api("il2cpp_object_new",{type});
    if(!downloader)return false;
    downloaderHandle=uint32_t(api("il2cpp_gchandle_new",{downloader,0}));
    menuHandle=uint32_t(api("il2cpp_gchandle_new_weakref",{menu,0}));
    if(downloaderHandle && menuHandle) {
        threads->Run(0x8328ea80,{downloader,0}); // AssetDownloader constructor
        if(queueScan()) {
            showConnecting(true);
            return true;
        }
    }
    releaseHandles();
    return false;
}
static Memory *tap(State &s,addr_t pc,Memory *memory) {
    if(GetCurrentThreadId()!=owner || resuming || (!menuHandle && !start(s.gpr.x0.qword)))
        return sub_82bc85b8(s,pc,memory);
    s.gpr.pc.qword=s.gpr.x30.qword;
    return memory;
}
static Memory *bundleNames(State &s,addr_t pc,Memory *memory) {
    if(GetCurrentThreadId()==owner && resuming) {
        if(auto list=target(resultHandle.load())) {
            s.gpr.x0.qword=list;
            s.gpr.pc.qword=s.gpr.x30.qword;
            return memory;
        }
    }
    return sub_8328d8f8(s,pc,memory);
}
static Memory *localizedAsset(State &s,addr_t pc,Memory *memory) {
    // On shutdown let the private, discarded query leave its catalog loop
    // without starting more disk operations. Other callers keep their filter.
    if(cancel.load(std::memory_order_relaxed) && workerId.load(std::memory_order_relaxed)==GetCurrentThreadId()) {
        s.gpr.x0.qword=0;
        s.gpr.pc.qword=s.gpr.x30.qword;
        return memory;
    }
    return sub_8328e50c(s,pc,memory);
}
static void poll() {
    if(GetCurrentThreadId()!=owner || !menuHandle || resuming || !ready.load(std::memory_order_acquire))return;
    ready.store(false,std::memory_order_relaxed);
    native_gc::GuestScope scope(enterPlayerCallback("Download Data completion"));
    resuming=true;
    showConnecting(false);
    auto menu=target(menuHandle);
    if(nativeUnityObjectAlive(reinterpret_cast<void *>(menu))) {
        // The original button runs its usual Yes/No flow with the completed
        // list. A failed worker query follows the original synchronous path.
        threads->Run(0x82bc85b8,{menu,0});
    }
    resuming=false;
    releaseHandles();
}
static void shutdown() {
    if(GetCurrentThreadId()!=owner || !worker)return;
    cancel.store(true);
    SetEvent(request);
    WaitForSingleObject(worker,INFINITE);
    CloseHandle(worker);
    CloseHandle(request);
    worker=request=nullptr;
    workerId.store(0,std::memory_order_relaxed);
    ready.store(false,std::memory_order_relaxed);
    native_gc::GuestScope scope(enterPlayerCallback("Download Data shutdown"));
    releaseHandles();
}
}
