#pragma once
#ifndef _WIN32
#error "bosskey/windows/boss_perf.hpp is Windows-only"
#endif

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>

namespace bosskey::win {

[[nodiscard]] inline double qpc_now_ms() noexcept {
    static const double kInvFreqMs = []() noexcept {
        LARGE_INTEGER freq{};
        QueryPerformanceFrequency(&freq);
        return freq.QuadPart > 0 ? (1000.0 / static_cast<double>(freq.QuadPart)) : 0.0;
    }();
    LARGE_INTEGER counter{};
    QueryPerformanceCounter(&counter);
    return static_cast<double>(counter.QuadPart) * kInvFreqMs;
}

// Lightweight thread-safe opt-in timing logger (enabled via [General] DebugTiming=1).
// Zero allocations and zero file I/O when disabled.
class BossPerfLogger {
public:
    static BossPerfLogger& instance() noexcept {
        static BossPerfLogger logger;
        return logger;
    }

    void configure(bool enabled, const std::filesystem::path& path) {
        std::lock_guard<std::mutex> lock(mutex_);
        path_ = path;
        enabled_.store(enabled && !path_.empty(), std::memory_order_release);
    }

    [[nodiscard]] bool enabled() const noexcept {
        return enabled_.load(std::memory_order_acquire);
    }

    void mark_activation_start() noexcept {
        activation_start_ms_.store(qpc_now_ms(), std::memory_order_release);
    }

    [[nodiscard]] double ms_since_activation() const noexcept {
        const double start = activation_start_ms_.load(std::memory_order_acquire);
        if (start <= 0.0) return 0.0;
        const double now = qpc_now_ms();
        return now >= start ? (now - start) : 0.0;
    }

    void logf(const char* fmt, ...) noexcept {
        if (!enabled_.load(std::memory_order_acquire)) return;
        char body[512]{};
        va_list args;
        va_start(args, fmt);
        const int n = std::vsnprintf(body, sizeof(body), fmt, args);
        va_end(args);
        if (n <= 0) return;

        SYSTEMTIME st{};
        GetLocalTime(&st);
        char line[600]{};
        std::snprintf(line, sizeof(line), "%02u:%02u:%02u.%03u [+%6.1fms] %s\n",
                      st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
                      ms_since_activation(), body);

        try {
            std::lock_guard<std::mutex> lock(mutex_);
            if (path_.empty()) return;
            std::error_code ec;
            const auto sz = std::filesystem::file_size(path_, ec);
            const std::ios::openmode mode = (!ec && sz > 262144u)
                ? (std::ios::binary | std::ios::trunc)
                : (std::ios::binary | std::ios::app);
            std::ofstream out(path_, mode);
            if (out) {
                out << line;
            }
        } catch (...) {
        }
    }

private:
    BossPerfLogger() = default;

    std::atomic<bool> enabled_{false};
    std::atomic<double> activation_start_ms_{0.0};
    std::mutex mutex_;
    std::filesystem::path path_;
};

} // namespace bosskey::win
