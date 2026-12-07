// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <array>
#include <chrono>  // NOLINT(build/c++11)
#include <cstdint>
#include <cstdio>
#include <string>

namespace rcspp {

/// @brief High-resolution stopwatch based on `std::chrono::steady_clock`.
///
/// The timer can be started, stopped, and restarted.  Accumulated time is
/// preserved across start/stop cycles, enabling use as a pausing stopwatch.
/// All public methods are `noexcept`.
class Timer {
    public:
        /// @brief Underlying clock type.
        using clock = std::chrono::steady_clock;
        /// @brief Tick representation type.
        using rep = clock::rep;
        /// @brief Duration type (nanosecond resolution on most platforms).
        using duration = clock::duration;
        /// @brief Time-point type.
        using time_point = clock::time_point;

        /// @brief Constructs a Timer, optionally starting it immediately.
        ///
        /// @param start_timer  When true the timer starts running at construction
        ///                     (default: false).
        explicit Timer(bool start_timer = false) noexcept;

        /// @brief Starts or resumes the timer.
        ///
        /// If the timer is already running, this call is a no-op.
        void start() noexcept;

        /// @brief Stops the timer and adds the current interval to the accumulator.
        ///
        /// If the timer is not running, this call is a no-op.
        void stop() noexcept;

        /// @brief Resets accumulated time to zero and stops the timer.
        void reset() noexcept;

        /// @brief Resets accumulated time and starts the timer immediately.
        void restart() noexcept;

        /// @brief Returns whether the timer is currently running.
        ///
        /// @return True when the timer is running, false when stopped.
        [[nodiscard]] bool running() const noexcept;

        /// @brief Returns the elapsed time cast to the requested duration type.
        ///
        /// When @p only_current is false the returned value includes all
        /// previously accumulated intervals plus any currently-running interval.
        /// When @p only_current is true only the time since the last @ref start()
        /// call is returned (0 if not running).
        ///
        /// @tparam Duration  `std::chrono` duration type to return
        ///                   (default: `std::chrono::nanoseconds`).
        /// @param  only_current  When true, exclude previously accumulated time.
        /// @return Elapsed duration cast to @p Duration.
        template <typename Duration = std::chrono::nanoseconds>
        [[nodiscard]] Duration elapsed(bool only_current) const noexcept {
            duration total{};
            if (!only_current) {
                total = accumulated_;
            }
            if (running_) {
                total += clock::now() - start_time_;
            }
            return std::chrono::duration_cast<Duration>(total);
        }

        /// @brief Returns elapsed time as a floating-point number of seconds.
        ///
        /// @param only_current  When true, exclude previously accumulated time
        ///                      (default: false).
        /// @return Elapsed seconds as a `double`.
        [[nodiscard]] double elapsed_seconds(bool only_current = false) const noexcept;

        /// @brief Returns elapsed time in whole milliseconds.
        ///
        /// @param only_current  When true, exclude previously accumulated time
        ///                      (default: false).
        /// @return Elapsed milliseconds as `int64_t`.
        [[nodiscard]] int64_t elapsed_milliseconds(bool only_current = false) const noexcept;

        /// @brief Returns elapsed time in whole microseconds.
        ///
        /// @param only_current  When true, exclude previously accumulated time
        ///                      (default: false).
        /// @return Elapsed microseconds as `int64_t`.
        [[nodiscard]] int64_t elapsed_microseconds(bool only_current = false) const noexcept;

        /// @brief Returns elapsed time formatted as `HH:MM:SS.ss`.
        ///
        /// @param only_current  When true, exclude previously accumulated time
        ///                      (default: false).
        /// @return Formatted time string.
        [[nodiscard]] std::string elapsed_to_hms(bool only_current = false) const noexcept;

        /// @brief Accumulates the elapsed time of @p other into this timer.
        ///
        /// The full accumulated duration of @p other (including any running
        /// interval) is added to this timer's accumulator.  Non-finite values
        /// are ignored.
        ///
        /// @param other  Timer whose elapsed time to add.
        /// @return Reference to @c *this.
        Timer& operator+=(const Timer& other) noexcept;

    private:
        bool running_{false};
        time_point start_time_;
        duration accumulated_;
};

// MARK: Definitions

inline Timer::Timer(bool start_timer) noexcept : accumulated_(duration::zero()) {
    if (start_timer) {
        start();
    }
}

// Start or resume the timer. If already running, does nothing.
inline void Timer::start() noexcept {
    if (!running_) {
        start_time_ = clock::now();
        running_ = true;
    }
}

// Stop/pause the timer and accumulate elapsed time.
inline void Timer::stop() noexcept {
    if (running_) {
        accumulated_ += clock::now() - start_time_;
        running_ = false;
    }
}

// Reset accumulated time and stop the timer.
inline void Timer::reset() noexcept {
    running_ = false;
    accumulated_ = duration::zero();
}

// Reset and start immediately.
inline void Timer::restart() noexcept {
    accumulated_ = duration::zero();
    start_time_ = clock::now();
    running_ = true;
}

// Query whether the timer is currently running.
inline bool Timer::running() const noexcept {
    return running_;
}

// Convenience helpers
inline double Timer::elapsed_seconds(bool only_current) const noexcept {
    // Use the finest common resolution (nanoseconds) then convert to double seconds
    return std::chrono::duration_cast<std::chrono::duration<double>>(elapsed(only_current)).count();
}

inline int64_t Timer::elapsed_milliseconds(bool only_current) const noexcept {
    return elapsed<std::chrono::milliseconds>(only_current).count();
}

inline int64_t Timer::elapsed_microseconds(bool only_current) const noexcept {
    return elapsed<std::chrono::microseconds>(only_current).count();
}

inline std::string Timer::elapsed_to_hms(bool only_current) const noexcept {
    constexpr int HOURS_IN_SECONDS = 3600;
    constexpr int MINUTES_IN_SECONDS = 60;
    constexpr int MAX_LENGTH_HMS = 32;  // "HH:MM:SS.ss"

    const double sec = elapsed_seconds(only_current);
    const int h = static_cast<int>(sec) / HOURS_IN_SECONDS;
    const int m = (static_cast<int>(sec) % HOURS_IN_SECONDS) / MINUTES_IN_SECONDS;
    double s = sec - (h * HOURS_IN_SECONDS + m * MINUTES_IN_SECONDS);

    std::array<char, MAX_LENGTH_HMS> buf;
    std::snprintf(buf.data(), buf.size(), "%02d:%02d:%05.2f", h, m, s);
    return {buf.data()};
}

// accumulate another Timer into this (ignores non-finite elapsed values)
inline Timer& Timer::operator+=(const Timer& other) noexcept {
    // add accumulated of this other timer
    accumulated_ += other.elapsed(false);
    return *this;
}

}  // namespace rcspp
