#pragma once
#ifndef _WIN32
#error "bosskey/windows/boss_media.hpp is Windows-only"
#endif

#include <windows.h>
#include <windows.media.control.h>
#include <unknwn.h>
#include <wrl/client.h>
#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <memory>
#include <thread>
#include <vector>

namespace bosskey::win {

namespace media_detail {

inline constexpr IID kIidSessionManagerStatics = {
    0x2050c4ee, 0x11a0, 0x57de, {0xae, 0xd7, 0xc9, 0x7c, 0x70, 0x33, 0x82, 0x45}
};

struct CombaseApi {
    using HStringHandle = void*;
    using RoInitializeFn = HRESULT(WINAPI*)(int);
    using RoUninitializeFn = void(WINAPI*)();
    using RoGetActivationFactoryFn = HRESULT(WINAPI*)(HStringHandle, REFIID, void**);
    using WindowsCreateStringFn = HRESULT(WINAPI*)(LPCWSTR, UINT32, HStringHandle*);
    using WindowsDeleteStringFn = HRESULT(WINAPI*)(HStringHandle);

    HMODULE module = nullptr;
    RoInitializeFn ro_initialize = nullptr;
    RoUninitializeFn ro_uninitialize = nullptr;
    RoGetActivationFactoryFn ro_get_activation_factory = nullptr;
    WindowsCreateStringFn create_string = nullptr;
    WindowsDeleteStringFn delete_string = nullptr;

    [[nodiscard]] static const CombaseApi& get() noexcept {
        static const CombaseApi api = [] {
            CombaseApi out;
            out.module = LoadLibraryW(L"combase.dll");
            if (out.module) {
                out.ro_initialize = std::bit_cast<RoInitializeFn>(
                    GetProcAddress(out.module, "RoInitialize"));
                out.ro_uninitialize = std::bit_cast<RoUninitializeFn>(
                    GetProcAddress(out.module, "RoUninitialize"));
                out.ro_get_activation_factory = std::bit_cast<RoGetActivationFactoryFn>(
                    GetProcAddress(out.module, "RoGetActivationFactory"));
                out.create_string = std::bit_cast<WindowsCreateStringFn>(
                    GetProcAddress(out.module, "WindowsCreateString"));
                out.delete_string = std::bit_cast<WindowsDeleteStringFn>(
                    GetProcAddress(out.module, "WindowsDeleteString"));
            }
            return out;
        }();
        return api;
    }

    [[nodiscard]] bool ready() const noexcept {
        return ro_get_activation_factory != nullptr &&
               create_string != nullptr &&
               delete_string != nullptr;
    }
};

class ScopedWinRtMtaInit {
public:
    ScopedWinRtMtaInit() noexcept {
        const auto& api = CombaseApi::get();
        if (api.ro_initialize && api.ro_uninitialize) {
            constexpr int kRoInitMultithreaded = 1;
            const HRESULT hr = api.ro_initialize(kRoInitMultithreaded);
            if (hr == S_OK || hr == S_FALSE) {
                should_ro_uninit_ = true;
                ok_ = true;
                return;
            }
            if (hr == RPC_E_CHANGED_MODE) {
                ok_ = true;
                return;
            }
        }
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED | COINIT_DISABLE_OLE1DDE);
        if (hr == S_OK || hr == S_FALSE) {
            should_co_uninit_ = true;
            ok_ = true;
        } else if (hr == RPC_E_CHANGED_MODE) {
            ok_ = true;
        }
    }
    ~ScopedWinRtMtaInit() {
        if (should_ro_uninit_) {
            if (const auto uninit = CombaseApi::get().ro_uninitialize) {
                uninit();
            }
        } else if (should_co_uninit_) {
            CoUninitialize();
        }
    }
    ScopedWinRtMtaInit(const ScopedWinRtMtaInit&) = delete;
    ScopedWinRtMtaInit& operator=(const ScopedWinRtMtaInit&) = delete;

    [[nodiscard]] bool ok() const noexcept { return ok_; }

private:
    bool ok_ = false;
    bool should_ro_uninit_ = false;
    bool should_co_uninit_ = false;
};

[[nodiscard]] inline bool same_com_object(IUnknown* a, IUnknown* b) noexcept {
    if (a == b) return true;
    if (!a || !b) return false;
    Microsoft::WRL::ComPtr<IUnknown> unk_a;
    Microsoft::WRL::ComPtr<IUnknown> unk_b;
    if (FAILED(a->QueryInterface(IID_PPV_ARGS(unk_a.GetAddressOf()))) ||
        FAILED(b->QueryInterface(IID_PPV_ARGS(unk_b.GetAddressOf())))) {
        return false;
    }
    return unk_a.Get() == unk_b.Get();
}

[[nodiscard]] inline bool await_async_op(IUnknown* async_op,
                                         DWORD max_wait_ms,
                                         const std::atomic<bool>& stop_requested) noexcept {
    if (!async_op) return false;

    Microsoft::WRL::ComPtr<IAsyncInfo> async_info;
    if (FAILED(async_op->QueryInterface(IID_PPV_ARGS(async_info.GetAddressOf()))) || !async_info) {
        return false;
    }

    const ULONGLONG start = GetTickCount64();
    while (!stop_requested.load(std::memory_order_acquire) &&
           (GetTickCount64() - start < max_wait_ms)) {
        ABI::Windows::Foundation::AsyncStatus status = ABI::Windows::Foundation::AsyncStatus::Error;
        if (FAILED(async_info->get_Status(&status))) {
            return false;
        }
        if (status == ABI::Windows::Foundation::AsyncStatus::Completed) {
            return true;
        }
        if (status != ABI::Windows::Foundation::AsyncStatus::Started) {
            return false;
        }
        Sleep(2);
    }
    return false;
}

using MediaManager = ABI::Windows::Media::Control::IGlobalSystemMediaTransportControlsSessionManager;
using MediaManagerStatics = ABI::Windows::Media::Control::IGlobalSystemMediaTransportControlsSessionManagerStatics;
using MediaManagerOp = ABI::Windows::Foundation::IAsyncOperation<
    ABI::Windows::Media::Control::GlobalSystemMediaTransportControlsSessionManager*>;
using MediaSessionList = ABI::Windows::Foundation::Collections::IVectorView<
    ABI::Windows::Media::Control::GlobalSystemMediaTransportControlsSession*>;
using MediaSession = ABI::Windows::Media::Control::IGlobalSystemMediaTransportControlsSession;
using MediaOperation = ABI::Windows::Foundation::IAsyncOperation<bool>;

struct TrackedMediaSession {
    enum class State { pausing, paused, resuming, finished };

    Microsoft::WRL::ComPtr<MediaSession> session;
    Microsoft::WRL::ComPtr<MediaOperation> operation;
    State state = State::pausing;
    int resume_failures = 0;

    void request_pause() noexcept {
        if (session && SUCCEEDED(session->TryPauseAsync(operation.ReleaseAndGetAddressOf())) && operation) {
            state = State::pausing;
        } else {
            operation.Reset();
            state = State::finished;
        }
    }

    void request_resume() noexcept {
        if (session && SUCCEEDED(session->TryPlayAsync(operation.ReleaseAndGetAddressOf())) && operation) {
            state = State::resuming;
        } else {
            operation.Reset();
            state = State::finished;
        }
    }

    void poll() noexcept {
        if (!operation) return;
        using ABI::Windows::Foundation::AsyncStatus;
        Microsoft::WRL::ComPtr<IAsyncInfo> info;
        AsyncStatus status = AsyncStatus::Error;
        const bool has_status = SUCCEEDED(operation.As(&info)) && SUCCEEDED(info->get_Status(&status));
        if (has_status && status == AsyncStatus::Started) return;

        boolean result = false;
        const bool completed = has_status && status == AsyncStatus::Completed;
        const bool success = completed && SUCCEEDED(operation->GetResults(&result)) && result;
        if (state == State::pausing) {
            state = success ? State::paused : State::finished;
        } else if (success) {
            state = State::finished;
            resume_failures = 0;
        } else if (!completed || ++resume_failures >= 2) {
            state = State::finished;
        } else {
            state = State::paused;
        }
        operation.Reset();
    }
};

} // namespace media_detail

// Inspects active Windows Runtime GSMTC media sessions (Edge, Chrome, Spotify,
// media players) and pauses only sessions currently playing. All WinRT calls run
// on a dedicated MTA worker thread so the UI/WH_KEYBOARD_LL thread never blocks.
class BossMediaWorker final : public std::enable_shared_from_this<BossMediaWorker> {
public:
    [[nodiscard]] std::size_t paused_count() const noexcept {
        return paused_count_.load(std::memory_order_acquire);
    }

    int pause_active_media() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stop_requested_.store(false, std::memory_order_release);
            ensure_worker_locked();
            if (queue_.empty() || queue_.back() != Command::pause) {
                queue_.push_back(Command::pause);
            }
        }
        cv_.notify_one();
        return 0;
    }

    int restore_media() {
        int approx = 0;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!worker_.joinable()) {
                return 0;
            }
            approx = static_cast<int>(paused_count_.load(std::memory_order_acquire));
            if (queue_.empty() || queue_.back() != Command::restore) {
                queue_.push_back(Command::restore);
            }
        }
        cv_.notify_one();
        return approx;
    }

    void stop(bool drain) noexcept {
        {
            std::lock_guard lock(mutex_);
            if (!worker_.joinable()) return;
            if (!drain) {
                stop_requested_.store(true, std::memory_order_release);
                queue_.clear();
            }
            queue_.push_back(drain ? Command::drain : Command::stop);
        }
        cv_.notify_one();
        std::unique_lock lock(mutex_);
        const bool done = cv_.wait_for(lock, std::chrono::milliseconds(drain ? 1800 : 250),
                                       [this] { return stopped_; });
        lock.unlock();
        if (done) worker_.join();
        else worker_.detach();
    }

private:
    enum class Command { pause, restore, poll, drain, stop };

    void ensure_worker_locked() {
        if (!worker_.joinable()) {
            stopped_ = false;
            worker_ = std::thread([self = shared_from_this()] {
                self->worker_loop();
                std::lock_guard lock(self->mutex_);
                self->stopped_ = true;
                self->cv_.notify_all();
            });
        }
    }

    void worker_loop() noexcept {
        media_detail::ScopedWinRtMtaInit winrt;
        bool restoring = false;
        bool in_flight = false;
        unsigned fast_polls_left = 0;
        for (;;) {
            Command cmd = Command::poll;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                const auto has_command = [this] { return !queue_.empty(); };
                if (in_flight) {
                    // A stalled player can stay in Started indefinitely. Keep checking
                    // for late completion, but let new commands wake us immediately.
                    const auto delay = std::chrono::milliseconds(fast_polls_left ? 40 : 1000);
                    if (fast_polls_left) --fast_polls_left;
                    cv_.wait_for(lock, delay, has_command);
                } else {
                    cv_.wait(lock, has_command);
                }
                if (!queue_.empty()) {
                    cmd = queue_.front();
                    queue_.pop_front();
                }
            }

            if (cmd == Command::stop) break;
            if (cmd == Command::drain) {
                if (winrt.ok()) {
                    const ULONGLONG start = GetTickCount64();
                    in_flight = update_transport(true, true);
                    while (in_flight && GetTickCount64() - start < 1500) {
                        Sleep(20);
                        in_flight = update_transport(true, false);
                    }
                }
                break;
            }
            if (!winrt.ok()) {
                continue;
            }
            if (cmd == Command::pause) {
                restoring = false;
                execute_pause();
            } else if (cmd == Command::restore) {
                restoring = true;
            }
            if (cmd == Command::pause || cmd == Command::restore) fast_polls_left = 50;
            in_flight = update_transport(restoring, cmd == Command::restore);
        }

        // Release all WinRT/COM objects on the MTA thread before uninitializing WinRT/COM.
        tracked_sessions_.clear();
        manager_.Reset();
        paused_count_.store(0, std::memory_order_release);
    }

    void execute_pause() noexcept {
        media_detail::MediaManager* manager = ensure_manager();
        if (!manager) return;

        Microsoft::WRL::ComPtr<media_detail::MediaSessionList> session_list;
        if (FAILED(manager->GetSessions(session_list.GetAddressOf())) || !session_list) {
            return;
        }

        UINT32 count = 0;
        if (FAILED(session_list->get_Size(&count))) {
            return;
        }

        using namespace ABI::Windows::Media::Control;
        using media_detail::TrackedMediaSession;
        for (UINT32 i = 0; i < count; ++i) {
            Microsoft::WRL::ComPtr<media_detail::MediaSession> session;
            if (FAILED(session_list->GetAt(i, session.GetAddressOf())) || !session) continue;
            if (std::ranges::any_of(tracked_sessions_, [&](const TrackedMediaSession& tracked) {
                    return media_detail::same_com_object(tracked.session.Get(), session.Get());
                })) continue;

            Microsoft::WRL::ComPtr<IGlobalSystemMediaTransportControlsSessionPlaybackInfo> playback_info;
            if (FAILED(session->GetPlaybackInfo(playback_info.GetAddressOf())) || !playback_info) continue;

            GlobalSystemMediaTransportControlsSessionPlaybackStatus status{};
            if (SUCCEEDED(playback_info->get_PlaybackStatus(&status)) &&
                status == GlobalSystemMediaTransportControlsSessionPlaybackStatus_Playing) {
                auto& tracked = tracked_sessions_.emplace_back();
                tracked.session = std::move(session);
                tracked.request_pause();
            }
        }
    }

    bool update_transport(bool restoring, bool retry_paused) noexcept {
        using State = media_detail::TrackedMediaSession::State;
        bool in_flight = false;
        std::size_t paused = 0;
        for (auto& tracked : tracked_sessions_) {
            const State before = tracked.state;
            tracked.poll();
            if (restoring && tracked.state == State::paused &&
                (retry_paused || before == State::pausing || before == State::resuming)) {
                tracked.request_resume();
            } else if (!restoring && before == State::resuming && tracked.state == State::finished) {
                tracked.request_pause();
            }
            in_flight |= static_cast<bool>(tracked.operation);
            if (tracked.state == State::paused || tracked.state == State::resuming) ++paused;
        }
        std::erase_if(tracked_sessions_, [](const auto& tracked) { return tracked.state == State::finished; });
        paused_count_.store(paused, std::memory_order_release);
        return in_flight;
    }

    media_detail::MediaManager* ensure_manager() noexcept {
        if (manager_) {
            Microsoft::WRL::ComPtr<media_detail::MediaSessionList> test_list;
            if (SUCCEEDED(manager_->GetSessions(test_list.GetAddressOf())) && test_list) {
                return manager_.Get();
            }
            manager_.Reset();
        }

        const auto& api = media_detail::CombaseApi::get();
        if (!api.ready()) return nullptr;

        constexpr wchar_t kClassName[] =
            L"Windows.Media.Control.GlobalSystemMediaTransportControlsSessionManager";
        media_detail::CombaseApi::HStringHandle hclass = nullptr;
        if (FAILED(api.create_string(kClassName, static_cast<UINT32>(std::size(kClassName) - 1), &hclass)) ||
            !hclass) {
            return nullptr;
        }

        Microsoft::WRL::ComPtr<media_detail::MediaManagerStatics> statics;
        const HRESULT hr_factory = api.ro_get_activation_factory(
            hclass, media_detail::kIidSessionManagerStatics,
            reinterpret_cast<void**>(statics.GetAddressOf()));
        api.delete_string(hclass);
        if (FAILED(hr_factory) || !statics) {
            return nullptr;
        }

        Microsoft::WRL::ComPtr<media_detail::MediaManagerOp> async_op;
        if (FAILED(statics->RequestAsync(async_op.GetAddressOf())) || !async_op) {
            return nullptr;
        }

        if (media_detail::await_async_op(async_op.Get(), 1200, stop_requested_)) {
            (void)async_op->GetResults(manager_.GetAddressOf());
        }
        return manager_.Get();
    }

    // Owned exclusively by the MTA worker thread.
    Microsoft::WRL::ComPtr<media_detail::MediaManager> manager_;
    std::vector<media_detail::TrackedMediaSession> tracked_sessions_;

    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<Command> queue_;
    std::thread worker_;
    bool stopped_ = false;
    std::atomic<std::size_t> paused_count_{0};
    std::atomic<bool> stop_requested_{false};
};

// A blocked WinRT call can outlive shutdown. The worker owns its COM objects
// until it has returned and released them on its own apartment.
class BossMediaController {
    std::shared_ptr<BossMediaWorker> worker_ = std::make_shared<BossMediaWorker>();
public:
    BossMediaController() = default;
    BossMediaController(const BossMediaController&) = delete;
    BossMediaController& operator=(const BossMediaController&) = delete;
    ~BossMediaController() { reset(); }
    std::size_t paused_count() const noexcept { return worker_->paused_count(); }
    int pause_active_media() { return worker_->pause_active_media(); }
    int restore_media() { return worker_->restore_media(); }
    void drain_and_stop() noexcept { worker_->stop(true); }
    void reset() noexcept { worker_->stop(false); }
};

} // namespace bosskey::win
