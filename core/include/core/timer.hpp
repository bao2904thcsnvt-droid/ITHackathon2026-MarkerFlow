#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>

namespace nesting {

// Global signal-safe interrupt flag (set by SIGINT/SIGTERM in main.cpp for clean graceful stop).
inline std::atomic<bool>& global_interrupt_flag() {
    static std::atomic<bool> flag{false};
    return flag;
}

class SolveTimer {
public:
    using Clock = std::chrono::steady_clock;

    explicit SolveTimer(double time_limit_sec)
        : start_(Clock::now()), time_limit_sec_(std::max(0.05, time_limit_sec)) {
        // Reserve a strict safety buffer before the external time limit so we never overrun.
        double safety = 2.5;
        if (time_limit_sec_ < 20.0) {
            safety = std::min(1.8, std::max(0.45, time_limit_sec_ * 0.14));
        }
        if (time_limit_sec_ < 2.0) {
            safety = std::min(0.25, time_limit_sec_ * 0.15);
        }
        hard_limit_sec_.store(std::max(0.02, time_limit_sec_ - safety), std::memory_order_relaxed);
    }

    double elapsed_sec() const {
        return std::chrono::duration<double>(Clock::now() - start_).count();
    }

    int64_t elapsed_ms() const {
        return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start_).count();
    }

    double remaining_sec() const {
        return std::max(0.0, hard_limit_sec() - elapsed_sec());
    }

    double hard_limit_sec() const { return hard_limit_sec_.load(std::memory_order_relaxed); }

    // Pull the internal deadline earlier so a final commit/verify/write of `landing_sec`
    // still finishes inside the external --time-limit (huge outputs: 100k+ placed pieces).
    void reserve_landing(double landing_sec) {
        const double target = std::max(0.02, time_limit_sec_ - 0.1 - landing_sec);
        double cur = hard_limit_sec_.load(std::memory_order_relaxed);
        while (target < cur &&
               !hard_limit_sec_.compare_exchange_weak(cur, target, std::memory_order_relaxed)) {
        }
    }
    double time_limit_sec() const { return time_limit_sec_; }

    bool expired() const {
        return stop_requested_.load(std::memory_order_relaxed) ||
               global_interrupt_flag().load(std::memory_order_relaxed) ||
               elapsed_sec() >= hard_limit_sec();
    }

    bool past_fraction(double frac) const {
        return expired() || elapsed_sec() >= hard_limit_sec() * frac;
    }

    void request_stop() {
        stop_requested_.store(true, std::memory_order_relaxed);
    }

private:
    Clock::time_point start_;
    double time_limit_sec_ = 110.0;
    std::atomic<double> hard_limit_sec_{107.5};
    std::atomic<bool> stop_requested_{false};
};

} // namespace nesting
