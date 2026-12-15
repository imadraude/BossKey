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
#include <string>
#include <thread>
#include <unordered_set>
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
        if (FAILED(device->GetState(&state)) || state != DEVICE_STATE_ACTIVE) {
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
    int mute() {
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

        std::unordered_set<std::wstring> already_saved;
        already_saved.reserve(saved_.size());
        for (const auto& entry : saved_) {
            if (!entry.device_id.empty()) {
                already_saved.insert(entry.device_id);
            }
        }

        int failures = 0;
        for (UINT i = 0; i < count; ++i) {
            Microsoft::WRL::ComPtr<IMMDevice> device;
            if (FAILED(collection->Item(i, device.GetAddressOf())) || !device) {
                ++failures;
                continue;
            }

            std::wstring device_id = detail::get_endpoint_id(device.Get());
            if (!device_id.empty() && already_saved.contains(device_id)) {
                continue;
            }

            Microsoft::WRL::ComPtr<IAudioEndpointVolume> volume;
            if (FAILED(device->Activate(detail::kIidIAudioEndpointVolume, CLSCTX_ALL, nullptr,
                                        reinterpret_cast<void**>(volume.GetAddressOf()))) ||
                !volume) {
                ++failures;
                continue;
            }

            BOOL original_mute = FALSE;
            if (FAILED(volume->GetMute(&original_mute))) {
                ++failures;
                continue;
            }
            if (original_mute) {
                continue;
            }

            if (FAILED(volume->SetMute(TRUE, nullptr))) {
                ++failures;
                continue;
            }
            if (!device_id.empty()) {
                already_saved.insert(device_id);
            }
            saved_.push_back(SavedEndpoint{std::move(device), std::move(volume), std::move(device_id), false});
        }
        return failures;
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
    static int unmute_device_ids(const std::vector<std::wstring>& ids) {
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

        int failures = 0;
        for (const auto& id : ids) {
            if (id.empty()) continue;
            Microsoft::WRL::ComPtr<IMMDevice> device;
            const HRESULT get_hr = enumerator->GetDevice(id.c_str(), device.GetAddressOf());
            if (FAILED(get_hr) || !device) {
                if (!detail::is_endpoint_gone(nullptr, get_hr)) ++failures;
                continue;
            }
            DWORD state = 0;
            if (FAILED(device->GetState(&state)) || state != DEVICE_STATE_ACTIVE) {
                continue;
            }
            Microsoft::WRL::ComPtr<IAudioEndpointVolume> volume;
            const HRESULT act_hr = device->Activate(detail::kIidIAudioEndpointVolume, CLSCTX_ALL, nullptr,
                                                    reinterpret_cast<void**>(volume.GetAddressOf()));
            if (FAILED(act_hr) || !volume) {
                if (!detail::is_endpoint_gone(device.Get(), act_hr)) ++failures;
                continue;
            }
            const HRESULT unmute_hr = volume->SetMute(FALSE, nullptr);
            if (FAILED(unmute_hr) && !detail::is_endpoint_gone(device.Get(), unmute_hr)) {
                ++failures;
            }
        }
        return failures;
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
class BossAsyncAudioController {
public:
    BossAsyncAudioController() = default;
    ~BossAsyncAudioController() { stop_without_restore(); }

    BossAsyncAudioController(const BossAsyncAudioController&) = delete;
    BossAsyncAudioController& operator=(const BossAsyncAudioController&) = delete;

    void set_notify_window(HWND hwnd, UINT msg) noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        notify_hwnd_ = hwnd;
        notify_msg_ = msg;
    }

    [[nodiscard]] bool has_saved() const noexcept {
        return has_saved_.load(std::memory_order_acquire) ||
               in_flight_.load(std::memory_order_acquire);
    }

    [[nodiscard]] std::vector<std::wstring> saved_device_ids() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return saved_ids_snapshot_;
    }

    void mute_async() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            ensure_worker_locked();
            // Coalesce redundant consecutive mute commands.
            if (queue_.empty() || queue_.back().kind != CommandKind::mute) {
                queue_.push_back(Command{CommandKind::mute, 0});
                in_flight_.store(true, std::memory_order_release);
            }
        }
        cv_.notify_one();
    }

    void restore_async() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!worker_.joinable()) {
                return;
            }
            if (queue_.empty() || queue_.back().kind != CommandKind::restore) {
                queue_.push_back(Command{CommandKind::restore, 0});
                in_flight_.store(true, std::memory_order_release);
            }
        }
        cv_.notify_one();
    }

    int restore_sync(DWORD max_wait_ms = 1500) noexcept {
        std::uint64_t target_seq = 0;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            if (!worker_.joinable()) {
                return 0;
            }
            target_seq = ++next_seq_;
            queue_.push_back(Command{CommandKind::restore, target_seq});
            in_flight_.store(true, std::memory_order_release);
            cv_.notify_one();
            (void)done_cv_.wait_for(lock, std::chrono::milliseconds(max_wait_ms), [&] {
                return completed_seq_ >= target_seq || !worker_running_;
            });
            return last_restore_failures_;
        }
    }

    void stop_without_restore() noexcept {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!worker_.joinable()) {
                has_saved_.store(false, std::memory_order_release);
                in_flight_.store(false, std::memory_order_release);
                saved_ids_snapshot_.clear();
                return;
            }
            queue_.clear();
            queue_.push_back(Command{CommandKind::stop, 0});
        }
        cv_.notify_one();
        if (worker_.joinable()) {
            worker_.join();
        }
        std::lock_guard<std::mutex> lock(mutex_);
        has_saved_.store(false, std::memory_order_release);
        in_flight_.store(false, std::memory_order_release);
        saved_ids_snapshot_.clear();
    }

private:
    enum class CommandKind { mute, restore, stop };
    struct Command {
        CommandKind kind = CommandKind::stop;
        std::uint64_t seq = 0;
    };

    void ensure_worker_locked() {
        if (!worker_.joinable()) {
            worker_running_ = true;
            worker_ = std::thread([this] { worker_loop(); });
        }
    }

    void worker_loop() noexcept {
        const HRESULT com_hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED | COINIT_DISABLE_OLE1DDE);
        const bool should_uninit = (com_hr == S_OK || com_hr == S_FALSE);

        BossAudioController audio;
        for (;;) {
            Command cmd{};
            HWND notify_hwnd = nullptr;
            UINT notify_msg = 0;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                cv_.wait(lock, [&] { return !queue_.empty(); });
                cmd = queue_.front();
                queue_.pop_front();
                notify_hwnd = notify_hwnd_;
                notify_msg = notify_msg_;
            }

            if (cmd.kind == CommandKind::stop) {
                break;
            }

            const double t0 = qpc_now_ms();
            int failures = 0;
            if (cmd.kind == CommandKind::mute) {
                failures = audio.mute();
                const double dt = qpc_now_ms() - t0;
                BossPerfLogger::instance().logf("AUDIO_MUTE_DONE dt=%.1fms saved=%zu fail=%d",
                                                dt, audio.saved_count(), failures);
            } else if (cmd.kind == CommandKind::restore) {
                failures = audio.restore();
                const double dt = qpc_now_ms() - t0;
                BossPerfLogger::instance().logf("AUDIO_RESTORE_DONE dt=%.1fms remaining=%zu fail=%d",
                                                dt, audio.saved_count(), failures);
            }

            auto ids = audio.saved_device_ids();
            const bool saved_now = audio.has_saved();
            {
                std::lock_guard<std::mutex> lock(mutex_);
                saved_ids_snapshot_ = std::move(ids);
                has_saved_.store(saved_now, std::memory_order_release);
                if (cmd.kind == CommandKind::restore) {
                    last_restore_failures_ = failures;
                }
                if (cmd.seq != 0 && cmd.seq > completed_seq_) {
                    completed_seq_ = cmd.seq;
                }
                in_flight_.store(!queue_.empty(), std::memory_order_release);
            }
            done_cv_.notify_all();

            if (notify_hwnd && notify_msg != 0 && IsWindow(notify_hwnd)) {
                (void)PostMessageW(notify_hwnd, notify_msg,
                                   static_cast<WPARAM>(cmd.kind == CommandKind::restore ? 1 : 0),
                                   static_cast<LPARAM>(failures));
            }
        }

        // Release COM endpoints on the MTA worker thread before CoUninitialize.
        audio.reset();
        if (should_uninit) {
            CoUninitialize();
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            worker_running_ = false;
            in_flight_.store(false, std::memory_order_release);
        }
        done_cv_.notify_all();
    }

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::condition_variable done_cv_;
    std::deque<Command> queue_;
    std::vector<std::wstring> saved_ids_snapshot_;
    std::thread worker_;
    HWND notify_hwnd_ = nullptr;
    UINT notify_msg_ = 0;
    std::uint64_t next_seq_ = 0;
    std::uint64_t completed_seq_ = 0;
    int last_restore_failures_ = 0;
    bool worker_running_ = false;
    std::atomic<bool> has_saved_{false};
    std::atomic<bool> in_flight_{false};
};

} // namespace bosskey::win
