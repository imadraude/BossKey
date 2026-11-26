#pragma once
#ifndef _WIN32
#error "bosskey/windows/boss_media.hpp is Windows-only"
#endif

#include <windows.h>
#include <unknwn.h>
#include <wrl/client.h>
#include <atomic>
#include <bit>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

namespace bosskey::win {

namespace media_detail {

inline constexpr IID kIidIAsyncInfo = {
    0x00000036, 0x0000, 0x0000, {0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}
};
inline constexpr IID kIidSessionManagerStatics = {
    0x2050c4ee, 0x11a0, 0x57de, {0xae, 0xd7, 0xc9, 0x7c, 0x70, 0x33, 0x82, 0x45}
};

// WinRT ABI vtable slot indices (IInspectable occupies slots 0..5).
inline constexpr std::size_t kVtableAsyncInfoStatus               = 7;  // IAsyncInfo::get_Status
inline constexpr std::size_t kVtableAsyncOpGetResults              = 8;  // IAsyncOperation<T>::GetResults
inline constexpr std::size_t kVtableSessionManagerStaticsReqAsync  = 6;  // IGlobalSystemMediaTransportControlsSessionManagerStatics::RequestAsync
inline constexpr std::size_t kVtableSessionManagerGetSessions      = 7;  // IGlobalSystemMediaTransportControlsSessionManager::GetSessions
inline constexpr std::size_t kVtableVectorViewGetAt                = 6;  // IVectorView<T>::GetAt
inline constexpr std::size_t kVtableVectorViewSize                 = 7;  // IVectorView<T>::get_Size
inline constexpr std::size_t kVtableSessionGetPlaybackInfo         = 9;  // IGlobalSystemMediaTransportControlsSession::GetPlaybackInfo
inline constexpr std::size_t kVtableSessionTryPlayAsync            = 10; // IGlobalSystemMediaTransportControlsSession::TryPlayAsync
inline constexpr std::size_t kVtableSessionTryPauseAsync           = 11; // IGlobalSystemMediaTransportControlsSession::TryPauseAsync
inline constexpr std::size_t kVtablePlaybackInfoPlaybackStatus     = 7;  // IGlobalSystemMediaTransportControlsSessionPlaybackInfo::get_PlaybackStatus

class ScopedMtaComInit {
public:
    ScopedMtaComInit() noexcept {
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED | COINIT_DISABLE_OLE1DDE);
        if (hr == S_OK || hr == S_FALSE) {
            should_uninit_ = true;
            ok_ = true;
        } else if (hr == RPC_E_CHANGED_MODE) {
            ok_ = true;
        }
    }
    ~ScopedMtaComInit() {
        if (should_uninit_) {
            CoUninitialize();
        }
    }
    ScopedMtaComInit(const ScopedMtaComInit&) = delete;
    ScopedMtaComInit& operator=(const ScopedMtaComInit&) = delete;

    [[nodiscard]] bool ok() const noexcept { return ok_; }

private:
    bool ok_ = false;
    bool should_uninit_ = false;
};

struct CombaseApi {
    using HStringHandle = void*;
    using RoGetActivationFactoryFn = HRESULT(WINAPI*)(HStringHandle, REFIID, void**);
    using WindowsCreateStringFn = HRESULT(WINAPI*)(LPCWSTR, UINT32, HStringHandle*);
    using WindowsDeleteStringFn = HRESULT(WINAPI*)(HStringHandle);

    HMODULE module = nullptr;
    RoGetActivationFactoryFn ro_get_activation_factory = nullptr;
    WindowsCreateStringFn create_string = nullptr;
    WindowsDeleteStringFn delete_string = nullptr;

    [[nodiscard]] static const CombaseApi& get() noexcept {
        static const CombaseApi api = [] {
            CombaseApi out;
            out.module = LoadLibraryW(L"combase.dll");
            if (out.module) {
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

template <typename Fn>
[[nodiscard]] inline Fn vtable_fn(IUnknown* obj, std::size_t slot) noexcept {
    auto* vtable = *reinterpret_cast<void***>(obj);
    return std::bit_cast<Fn>(vtable[slot]);
}

[[nodiscard]] inline bool await_async_op(IUnknown* async_op, DWORD max_wait_ms) noexcept {
    if (!async_op) return false;

    Microsoft::WRL::ComPtr<IUnknown> async_info;
    if (FAILED(async_op->QueryInterface(kIidIAsyncInfo, reinterpret_cast<void**>(async_info.GetAddressOf()))) ||
        !async_info) {
        return false;
    }

    using GetStatusFn = HRESULT(STDMETHODCALLTYPE*)(IUnknown*, int*);
    const auto get_status = vtable_fn<GetStatusFn>(async_info.Get(), kVtableAsyncInfoStatus);

    const ULONGLONG start = GetTickCount64();
    while (GetTickCount64() - start < max_wait_ms) {
        int status = 0;
        if (FAILED(get_status(async_info.Get(), &status))) {
            return false;
        }
        if (status == 1) { // AsyncStatus::Completed
            return true;
        }
        if (status > 1) { // Canceled=2, Error=3
            return false;
        }
        Sleep(2);
    }
    return false;
}

} // namespace media_detail

// Inspects active Windows Runtime GSMTC media sessions (Edge, Chrome, Spotify,
// media players) and pauses only sessions currently playing. All WinRT calls run
// on a dedicated MTA worker thread so the UI/WH_KEYBOARD_LL thread never blocks.
class BossMediaController {
public:
    BossMediaController() = default;
    ~BossMediaController() { reset(); }

    BossMediaController(const BossMediaController&) = delete;
    BossMediaController& operator=(const BossMediaController&) = delete;

    [[nodiscard]] std::size_t paused_count() const noexcept {
        return paused_count_.load(std::memory_order_acquire);
    }

    int pause_active_media() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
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

    void drain_and_stop() noexcept {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!worker_.joinable()) {
                paused_count_.store(0, std::memory_order_release);
                return;
            }
            queue_.push_back(Command::stop);
        }
        cv_.notify_one();
        if (worker_.joinable()) {
            worker_.join();
        }
        paused_count_.store(0, std::memory_order_release);
    }

    void reset() noexcept {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!worker_.joinable()) {
                paused_count_.store(0, std::memory_order_release);
                return;
            }
            queue_.clear();
            queue_.push_back(Command::stop);
        }
        cv_.notify_one();
        if (worker_.joinable()) {
            worker_.join();
        }
        paused_count_.store(0, std::memory_order_release);
    }

private:
    enum class Command { pause, restore, stop };

    void ensure_worker_locked() {
        if (!worker_.joinable()) {
            worker_ = std::thread([this] { worker_loop(); });
        }
    }

    void worker_loop() noexcept {
        media_detail::ScopedMtaComInit com;
        for (;;) {
            Command cmd = Command::stop;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                cv_.wait(lock, [this] { return !queue_.empty(); });
                cmd = queue_.front();
                queue_.pop_front();
            }

            if (cmd == Command::stop) {
                break;
            }
            if (!com.ok()) {
                continue;
            }
            if (cmd == Command::pause) {
                execute_pause();
            } else if (cmd == Command::restore) {
                execute_restore();
            }
        }

        // Release all WinRT/COM objects on the MTA thread before CoUninitialize().
        paused_sessions_.clear();
        manager_.Reset();
        paused_count_.store(0, std::memory_order_release);
    }

    void execute_pause() noexcept {
        if (!paused_sessions_.empty()) {
            return;
        }

        IUnknown* manager = ensure_manager();
        if (!manager) return;

        using GetSessionsFn = HRESULT(STDMETHODCALLTYPE*)(IUnknown*, IUnknown**);
        const auto get_sessions = media_detail::vtable_fn<GetSessionsFn>(
            manager, media_detail::kVtableSessionManagerGetSessions);
        Microsoft::WRL::ComPtr<IUnknown> session_list;
        if (FAILED(get_sessions(manager, session_list.GetAddressOf())) || !session_list) {
            return;
        }

        using GetSizeFn = HRESULT(STDMETHODCALLTYPE*)(IUnknown*, UINT32*);
        using GetAtFn = HRESULT(STDMETHODCALLTYPE*)(IUnknown*, UINT32, IUnknown**);
        const auto get_size = media_detail::vtable_fn<GetSizeFn>(
            session_list.Get(), media_detail::kVtableVectorViewSize);
        const auto get_at = media_detail::vtable_fn<GetAtFn>(
            session_list.Get(), media_detail::kVtableVectorViewGetAt);

        UINT32 count = 0;
        if (FAILED(get_size(session_list.Get(), &count))) {
            return;
        }

        for (UINT32 i = 0; i < count; ++i) {
            Microsoft::WRL::ComPtr<IUnknown> session;
            if (FAILED(get_at(session_list.Get(), i, session.GetAddressOf())) || !session) {
                continue;
            }

            using GetPlaybackInfoFn = HRESULT(STDMETHODCALLTYPE*)(IUnknown*, IUnknown**);
            const auto get_playback_info = media_detail::vtable_fn<GetPlaybackInfoFn>(
                session.Get(), media_detail::kVtableSessionGetPlaybackInfo);
            Microsoft::WRL::ComPtr<IUnknown> playback_info;
            if (FAILED(get_playback_info(session.Get(), playback_info.GetAddressOf())) || !playback_info) {
                continue;
            }

            using GetPlaybackStatusFn = HRESULT(STDMETHODCALLTYPE*)(IUnknown*, int*);
            const auto get_playback_status = media_detail::vtable_fn<GetPlaybackStatusFn>(
                playback_info.Get(), media_detail::kVtablePlaybackInfoPlaybackStatus);
            int status = 0;
            if (FAILED(get_playback_status(playback_info.Get(), &status))) {
                continue;
            }

            // GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing == 4
            if (status == 4) {
                using TryPauseAsyncFn = HRESULT(STDMETHODCALLTYPE*)(IUnknown*, IUnknown**);
                const auto try_pause = media_detail::vtable_fn<TryPauseAsyncFn>(
                    session.Get(), media_detail::kVtableSessionTryPauseAsync);
                Microsoft::WRL::ComPtr<IUnknown> pause_op;
                if (SUCCEEDED(try_pause(session.Get(), pause_op.GetAddressOf())) && pause_op) {
                    (void)media_detail::await_async_op(pause_op.Get(), 150);
                }
                paused_sessions_.push_back(std::move(session));
            }
        }
        paused_count_.store(paused_sessions_.size(), std::memory_order_release);
    }

    void execute_restore() noexcept {
        if (paused_sessions_.empty()) {
            paused_count_.store(0, std::memory_order_release);
            return;
        }

        for (auto& session : paused_sessions_) {
            if (!session) continue;
            using TryPlayAsyncFn = HRESULT(STDMETHODCALLTYPE*)(IUnknown*, IUnknown**);
            const auto try_play = media_detail::vtable_fn<TryPlayAsyncFn>(
                session.Get(), media_detail::kVtableSessionTryPlayAsync);
            Microsoft::WRL::ComPtr<IUnknown> play_op;
            if (SUCCEEDED(try_play(session.Get(), play_op.GetAddressOf())) && play_op) {
                (void)media_detail::await_async_op(play_op.Get(), 150);
            }
        }
        paused_sessions_.clear();
        paused_count_.store(0, std::memory_order_release);
    }

    IUnknown* ensure_manager() noexcept {
        if (manager_) {
            using GetSessionsFn = HRESULT(STDMETHODCALLTYPE*)(IUnknown*, IUnknown**);
            const auto get_sessions = media_detail::vtable_fn<GetSessionsFn>(
                manager_.Get(), media_detail::kVtableSessionManagerGetSessions);
            Microsoft::WRL::ComPtr<IUnknown> test_list;
            if (SUCCEEDED(get_sessions(manager_.Get(), test_list.GetAddressOf())) && test_list) {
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

        Microsoft::WRL::ComPtr<IUnknown> statics;
        const HRESULT hr_factory = api.ro_get_activation_factory(
            hclass, media_detail::kIidSessionManagerStatics,
            reinterpret_cast<void**>(statics.GetAddressOf()));
        api.delete_string(hclass);
        if (FAILED(hr_factory) || !statics) {
            return nullptr;
        }

        using RequestAsyncFn = HRESULT(STDMETHODCALLTYPE*)(IUnknown*, IUnknown**);
        const auto request_async = media_detail::vtable_fn<RequestAsyncFn>(
            statics.Get(), media_detail::kVtableSessionManagerStaticsReqAsync);
        Microsoft::WRL::ComPtr<IUnknown> async_op;
        if (FAILED(request_async(statics.Get(), async_op.GetAddressOf())) || !async_op) {
            return nullptr;
        }

        if (media_detail::await_async_op(async_op.Get(), 300)) {
            using GetResultsFn = HRESULT(STDMETHODCALLTYPE*)(IUnknown*, IUnknown**);
            const auto get_results = media_detail::vtable_fn<GetResultsFn>(
                async_op.Get(), media_detail::kVtableAsyncOpGetResults);
            (void)get_results(async_op.Get(), manager_.GetAddressOf());
        }
        return manager_.Get();
    }

    // Owned exclusively by the MTA worker thread.
    Microsoft::WRL::ComPtr<IUnknown> manager_;
    std::vector<Microsoft::WRL::ComPtr<IUnknown>> paused_sessions_;

    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<Command> queue_;
    std::thread worker_;
    std::atomic<std::size_t> paused_count_{0};
};

} // namespace bosskey::win
