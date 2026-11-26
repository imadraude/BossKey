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

#include <windows.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <wrl/client.h>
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

    // Mutes all active, currently-unmuted render and capture endpoints.
    // Returns the number of endpoints that could not be inspected or muted.
    int mute() {
        if (!saved_.empty()) {
            return 0;
        }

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
            saved_.push_back(SavedEndpoint{std::move(volume), false});
        }
        return failures;
    }

    // Restores mute state on endpoints muted by this controller.
    // Returns the number of endpoints that failed to restore.
    int restore() {
        if (saved_.empty()) {
            return 0;
        }

        detail::ScopedComInit com;
        std::vector<SavedEndpoint> pending;
        for (auto& entry : saved_) {
            if (!entry.volume) continue;
            if (FAILED(entry.volume->SetMute(entry.original_mute ? TRUE : FALSE, nullptr))) {
                pending.push_back(std::move(entry));
            }
        }
        saved_ = std::move(pending);
        return static_cast<int>(saved_.size());
    }

    void reset() noexcept {
        saved_.clear();
    }

private:
    struct SavedEndpoint {
        Microsoft::WRL::ComPtr<IAudioEndpointVolume> volume;
        bool original_mute = false;
    };

    std::vector<SavedEndpoint> saved_;
};

} // namespace bosskey::win
