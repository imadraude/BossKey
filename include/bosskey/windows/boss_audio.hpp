#pragma once
#ifndef _WIN32
#error "bosskey/windows/boss_audio.hpp is Windows-only"
#endif

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "bosskey/windows/boss_perf.hpp"
#include <windows.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <wrl/client.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace bosskey::win {

namespace detail {

inline constexpr CLSID kClsidMmDeviceEnumerator = {
    0xBCDE0395, 0xE52F, 0x467C, {0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E}
};
inline constexpr IID kIidImmDeviceEnumerator = {
    0xA95664D2, 0x9614, 0x4F35, {0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6}
};
inline constexpr IID kIidIAudioEndpointVolume = {
    0x5CDF2C82, 0x841E, 0x4546, {0x97, 0x22, 0x0C, 0xF7, 0x40, 0x78, 0x22, 0x9A}
};
inline constexpr HRESULT kAudclntEDeviceInvalidated = static_cast<HRESULT>(0x88890004L);

[[nodiscard]] inline std::wstring get_endpoint_id(IMMDevice* device) {
    if (!device) return {};
    LPWSTR raw_id = nullptr;
    if (FAILED(device->GetId(&raw_id)) || !raw_id) {
        return {};
    }
    std::wstring id(raw_id);
    CoTaskMemFree(raw_id);
    return id;
}

[[nodiscard]] inline bool is_endpoint_gone(IMMDevice* device, HRESULT hr) noexcept {
    if (hr == kAudclntEDeviceInvalidated ||
        hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND) ||
        hr == HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_CONNECTED) ||
        hr == E_HANDLE) {
        return true;
    }
    if (device) {
        DWORD state = 0;
        if (SUCCEEDED(device->GetState(&state)) && state != DEVICE_STATE_ACTIVE) {
            return true;
        }
    }
    return false;
}

class ScopedComInit {
public:
    ScopedComInit() noexcept {
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        if (hr == S_OK || hr == S_FALSE) {
            should_uninit_ = true;
            ok_ = true;
        } else if (hr == RPC_E_CHANGED_MODE) {
            // Thread already initialized COM in another apartment model; still usable.
            ok_ = true;
        }
    }
    ~ScopedComInit() {
        if (should_uninit_) {
            CoUninitialize();
        }
    }
    ScopedComInit(const ScopedComInit&) = delete;
    ScopedComInit& operator=(const ScopedComInit&) = delete;

    [[nodiscard]] bool ok() const noexcept { return ok_; }

private:
    bool ok_ = false;
    bool should_uninit_ = false;
};

} // namespace detail

// Owns each endpoint volume interface for the duration of a panic hide/restore
// transaction. Already-muted devices (e.g. hardware-muted mic) are left untouched.
class BossAudioController {
public:
    BossAudioController() = default;
    ~BossAudioController() { reset(); }

    BossAudioController(const BossAudioController&) = delete;
    BossAudioController& operator=(const BossAudioController&) = delete;

    [[nodiscard]] bool has_saved() const noexcept { return !saved_.empty(); }
    [[nodiscard]] std::size_t saved_count() const noexcept { return saved_.size(); }

    [[nodiscard]] std::vector<std::wstring> saved_device_ids() const {
        std::vector<std::wstring> ids;
        ids.reserve(saved_.size());
        for (const auto& entry : saved_) {
            if (!entry.device_id.empty()) {
                ids.push_back(entry.device_id);
            }
        }
        return ids;
    }

    // Mutes all active, currently-unmuted render and capture endpoints that are not already tracked.
    // Returns the number of endpoints that could not be inspected or muted.
    template<class Progress>
    int mute(Progress report) {
        detail::ScopedComInit com;
        if (!com.ok()) {
            return 1;
        }

        Microsoft::WRL::ComPtr<IMMDeviceEnumerator> enumerator;
        if (FAILED(CoCreateInstance(detail::kClsidMmDeviceEnumerator, nullptr, CLSCTX_ALL,
                                    detail::kIidImmDeviceEnumerator,
                                    reinterpret_cast<void**>(enumerator.GetAddressOf()))) ||
            !enumerator) {
            return 1;
        }

        Microsoft::WRL::ComPtr<IMMDeviceCollection> collection;
        // eAll + DEVICE_STATE_ACTIVE: covers speakers/headphones & microphones, skips unplugged devices.
        if (FAILED(enumerator->EnumAudioEndpoints(eAll, DEVICE_STATE_ACTIVE, collection.GetAddressOf())) ||
            !collection) {
            return 1;
        }

        UINT count = 0;
        if (FAILED(collection->GetCount(&count))) {
            return 1;
        }

        int failures = 0;
        for (UINT i = 0; i < count; ++i) {
            Microsoft::WRL::ComPtr<IMMDevice> device;
            if (FAILED(collection->Item(i, device.GetAddressOf())) || !device) {
                ++failures;
                continue;
            }

            std::wstring device_id = detail::get_endpoint_id(device.Get());
            if (device_id.empty()) {
                ++failures;
                continue;
            }

            Microsoft::WRL::ComPtr<IAudioEndpointVolume> volume;
            if (FAILED(device->Activate(detail::kIidIAudioEndpointVolume, CLSCTX_ALL, nullptr,
                                        reinterpret_cast<void**>(volume.GetAddressOf()))) ||
                !volume) {
                ++failures;
                continue;
            }

            const auto count_before = saved_.size();
            if (!mute_endpoint(std::move(device), std::move(volume), std::move(device_id))) ++failures;
            // Publish each success before another device can block in its driver.
            if (saved_.size() != count_before) report(saved_device_ids());
        }
        return failures;
    }

    int mute() { return mute([](const auto&) {}); }

    bool mute_endpoint(Microsoft::WRL::ComPtr<IMMDevice> device,
                       Microsoft::WRL::ComPtr<IAudioEndpointVolume> volume, std::wstring id) {
        if (!volume || id.empty()) return false;
        auto prior = std::ranges::find(saved_, id, &SavedEndpoint::device_id);
        BOOL muted = FALSE;
        if (FAILED(volume->GetMute(&muted))) return false;
        if (!muted && FAILED(volume->SetMute(TRUE, nullptr))) return false;
        if (prior != saved_.end()) {
            // A reconnected endpoint can reuse its ID but invalidate both COM interfaces.
            prior->device = std::move(device);
            prior->volume = std::move(volume);
        } else if (!muted) {
            track_endpoint(std::move(device), std::move(volume), std::move(id));
        }
        return true;
    }

    // Restores mute state on endpoints muted by this controller.
    // Disconnected or invalidated endpoints are evicted so they cannot block future activations.
    // Returns the number of still-active endpoints that failed to restore.
    int restore() {
        if (saved_.empty()) {
            return 0;
        }

        detail::ScopedComInit com;
        std::vector<SavedEndpoint> pending;
        for (auto& entry : saved_) {
            if (!entry.volume) continue;
            const HRESULT hr = entry.volume->SetMute(entry.original_mute ? TRUE : FALSE, nullptr);
            if (FAILED(hr) && !detail::is_endpoint_gone(entry.device.Get(), hr)) {
                pending.push_back(std::move(entry));
            }
        }
        saved_ = std::move(pending);
        return static_cast<int>(saved_.size());
    }

    // Best-effort crash recovery: unmutes active endpoints previously persisted by device ID.
    static int unmute_device_ids(std::vector<std::wstring>& ids) {
        if (ids.empty()) return 0;
        detail::ScopedComInit com;
        if (!com.ok()) return static_cast<int>(ids.size());

        Microsoft::WRL::ComPtr<IMMDeviceEnumerator> enumerator;
        if (FAILED(CoCreateInstance(detail::kClsidMmDeviceEnumerator, nullptr, CLSCTX_ALL,
                                    detail::kIidImmDeviceEnumerator,
                                    reinterpret_cast<void**>(enumerator.GetAddressOf()))) ||
            !enumerator) {
            return static_cast<int>(ids.size());
        }

        std::erase_if(ids, [&](const auto& id) {
            Microsoft::WRL::ComPtr<IMMDevice> device;
            const HRESULT get_hr = enumerator->GetDevice(id.c_str(), device.GetAddressOf());
            if (FAILED(get_hr) || !device) return detail::is_endpoint_gone(nullptr, get_hr);
            DWORD state = 0;
            if (FAILED(device->GetState(&state))) return false;
            if (state != DEVICE_STATE_ACTIVE) return true;
            Microsoft::WRL::ComPtr<IAudioEndpointVolume> volume;
            const HRESULT act_hr = device->Activate(detail::kIidIAudioEndpointVolume, CLSCTX_ALL, nullptr,
                                                    reinterpret_cast<void**>(volume.GetAddressOf()));
            if (FAILED(act_hr) || !volume) return detail::is_endpoint_gone(device.Get(), act_hr);
            const HRESULT unmute_hr = volume->SetMute(FALSE, nullptr);
            return SUCCEEDED(unmute_hr) || detail::is_endpoint_gone(device.Get(), unmute_hr);
        });
        return static_cast<int>(ids.size());
    }

    void track_endpoint(Microsoft::WRL::ComPtr<IMMDevice> device,
                        Microsoft::WRL::ComPtr<IAudioEndpointVolume> volume,
                        std::wstring device_id,
                        bool original_mute = false) {
        saved_.push_back(SavedEndpoint{std::move(device), std::move(volume), std::move(device_id), original_mute});
    }

    void reset() noexcept {
        saved_.clear();
    }

private:
    struct SavedEndpoint {
        Microsoft::WRL::ComPtr<IMMDevice> device;
        Microsoft::WRL::ComPtr<IAudioEndpointVolume> volume;
        std::wstring device_id;
        bool original_mute = false;
    };

    std::vector<SavedEndpoint> saved_;
};

// Runs BossAudioController mute/restore on a dedicated MTA worker thread so COM RPCs
// to AudioSrv / virtual audio drivers (Voicemod, NVIDIA HDMI, Steam Streaming) can
// never stall BossKey's UI thread during panic activation or restore.
template<class Backend>
class AsyncAudioWorker {
    using Ids = std::vector<std::wstring>;
    enum class Command { mute, restore, stop };
    struct State {
        std::mutex mutex;
        std::condition_variable wake;
        std::condition_variable done;
        std::deque<Command> queue;
        Ids saved;
        Ids recovered;
        Ids restoring;
        HWND hwnd = nullptr;
        UINT message = 0;
        bool running = false;
        bool busy = false;
        bool closing = false;
    };
    std::shared_ptr<State> state_ = std::make_shared<State>();
    std::thread worker_;

public:
    AsyncAudioWorker() = default;
    ~AsyncAudioWorker() { stop_without_restore(); }
    AsyncAudioWorker(const AsyncAudioWorker&) = delete;
    AsyncAudioWorker& operator=(const AsyncAudioWorker&) = delete;

    void set_notify_window(HWND hwnd, UINT msg) noexcept {
        std::lock_guard lock(state_->mutex);
        state_->hwnd = hwnd;
        state_->message = msg;
    }

    [[nodiscard]] bool has_saved() const noexcept {
        std::lock_guard lock(state_->mutex);
        return state_->busy || !state_->saved.empty() || !state_->recovered.empty() || !state_->restoring.empty();
    }

    [[nodiscard]] Ids saved_device_ids() const {
        std::lock_guard lock(state_->mutex);
        Ids ids = state_->saved;
        for (const auto* list : {&state_->recovered, &state_->restoring})
            for (const auto& id : *list)
                if (std::ranges::find(ids, id) == ids.end()) ids.push_back(id);
        return ids;
    }

    void mute_async() { enqueue(Command::mute, {}); }
    void restore_async(Ids recovered = {}) { enqueue(Command::restore, std::move(recovered)); }

    bool finish_pending(DWORD timeout_ms = 1500) noexcept { return stop(true, timeout_ms); }
    void stop_without_restore() noexcept { (void)stop(false, 250); }

private:
    void enqueue(Command cmd, Ids recovered) {
        auto& s = *state_;
        std::lock_guard lock(s.mutex);
        if (s.closing) return;
        if (!worker_.joinable()) {
            if (cmd == Command::restore && recovered.empty()) return;
            worker_ = std::thread([state = state_] { run(*state); });
            s.running = true;
        }
        for (auto& id : recovered)
            if (std::ranges::find(s.recovered, id) == s.recovered.end()) s.recovered.push_back(std::move(id));
        if (s.queue.empty() || s.queue.back() != cmd) s.queue.push_back(cmd);
        s.busy = true;
        s.wake.notify_one();
    }

    bool stop(bool drain, DWORD timeout_ms) noexcept {
        if (!worker_.joinable()) return true;
        auto& s = *state_;
        std::unique_lock lock(s.mutex);
        s.closing = true;
        s.hwnd = nullptr;
        if (!drain) s.queue.clear();
        s.queue.push_back(Command::stop);
        s.wake.notify_one();
        const bool done = s.done.wait_for(lock, std::chrono::milliseconds(timeout_ms),
                                          [&] { return !s.running; });
        lock.unlock();
        // The thread owns its state and all COM objects. A stalled driver must not
        // keep the UI alive or reference a destroyed application on a late return.
        if (done) worker_.join();
        else worker_.detach();
        return done;
    }

    static void run(State& s) noexcept {
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED | COINIT_DISABLE_OLE1DDE);
        {
            Backend audio;
            bool monitoring = false;
            int previous_failures = 0;
            for (;;) {
                Command cmd = Command::mute;
                Ids retry;
                bool refresh = false;
                {
                    std::unique_lock lock(s.mutex);
                    const auto ready = [&] { return !s.queue.empty(); };
                    // The timed scan also handles Bluetooth profile changes without WM_DEVICECHANGE.
                    if (monitoring) refresh = !s.wake.wait_for(lock, std::chrono::seconds(2), ready);
                    else s.wake.wait(lock, ready);
                    if (!refresh) {
                        cmd = s.queue.front();
                        s.queue.pop_front();
                    }
                    if (cmd == Command::stop) break;
                    if (cmd == Command::restore) {
                        s.restoring.swap(s.recovered);
                        retry = s.restoring;
                    }
                    s.busy = true;
                }
                monitoring = cmd == Command::mute;
                const double start = qpc_now_ms();
                if (!monitoring && !retry.empty()) {
                    // If both sources refer to one endpoint, let its live restore own it.
                    const auto live = audio.saved_device_ids();
                    std::erase_if(retry, [&](const auto& id) { return std::ranges::find(live, id) != live.end(); });
                }
                const auto progress = [&s](Ids ids) {
                    std::lock_guard lock(s.mutex);
                    s.saved = std::move(ids);
                    if (!s.closing && s.hwnd && s.message)
                        (void)PostMessageW(s.hwnd, s.message, 0, 0);
                };
                int failures = monitoring ? audio.mute(progress) : audio.restore();
                if (!retry.empty()) failures += Backend::unmute_device_ids(retry);
                auto ids = audio.saved_device_ids();
                const double elapsed = qpc_now_ms() - start;
                std::lock_guard lock(s.mutex);
                const bool changed = ids != s.saved || previous_failures != failures;
                previous_failures = failures;
                s.saved = std::move(ids);
                if (!monitoring) {
                    s.restoring.clear();
                    for (auto& id : retry)
                        if (std::ranges::find(s.recovered, id) == s.recovered.end())
                            s.recovered.push_back(std::move(id));
                }
                s.busy = !s.queue.empty();
                if (s.closing || (refresh && !changed)) continue;
                if (!refresh) BossPerfLogger::instance().logf(
                    "AUDIO_%s_DONE dt=%.1fms saved=%zu fail=%d", monitoring ? "MUTE" : "RESTORE",
                    elapsed, s.saved.size(), failures);
                if (s.hwnd && s.message)
                    (void)PostMessageW(s.hwnd, s.message, monitoring ? 0 : 1, static_cast<LPARAM>(failures));
            }
        }
        if (SUCCEEDED(hr)) CoUninitialize();
        std::lock_guard lock(s.mutex);
        s.running = false;
        s.busy = false;
        s.done.notify_all();
    }
};

using BossAsyncAudioController = AsyncAudioWorker<BossAudioController>;

} // namespace bosskey::win
