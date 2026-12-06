#pragma once
// A Unity internal call as the game code reaches it: the binding chosen when
// Unity registers the call, read without a lock on every call. The game calls
// Unity about 8,000 times a frame; a mutex and a std::function copy per call
// were a large share of the Linux player's frame on a Steam Deck.
// A binding is published once per registration (at startup, or if Unity
// registers the call again) and is never freed, so a call already running
// keeps a valid target.
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

template <class Argument> class EngineSlot {
public:
    using Call = std::function<void(Argument &)>;
    // Callers serialise publishing (the registration lock).
    void publish(Call call) {
        if (!call) { current.store(nullptr, std::memory_order_release); return; }
        kept.push_back(std::make_unique<const Call>(std::move(call)));
        current.store(kept.back().get(), std::memory_order_release);
    }
    // The binding in force, or null when Unity registered none.
    const Call *get() const noexcept { return current.load(std::memory_order_acquire); }
private:
    std::atomic<const Call *> current{nullptr};
    std::vector<std::unique_ptr<const Call>> kept;
};
