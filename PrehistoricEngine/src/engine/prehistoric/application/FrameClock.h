#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <optional>
#include <stdexcept>

namespace Prehistoric {
    class UpdateClock {
    public:
        using TimePoint = std::chrono::steady_clock::time_point;

        UpdateClock(unsigned rate, TimePoint now) : rate(rate), previous(now) {
            if (!rate) throw std::invalid_argument("maxFPS must be positive");
        }

        float StepSeconds() const {
            return 1.f / rate;
        }

        unsigned Poll(TimePoint now) {
            using namespace std::chrono;
            const auto elapsed = duration_cast<nanoseconds>(now - previous);
            previous = now;
            const auto bounded = std::clamp<nanoseconds>(elapsed, nanoseconds::zero(), milliseconds(100));
            // Scale elapsed nanoseconds by the rate so a 120 Hz tick never rounds to 8,333,333 ns.
            constexpr auto second = nanoseconds::period::den;
            remainder += bounded.count() * rate;
            const auto ticks = remainder / second;
            remainder %= second;
            return static_cast<unsigned>(ticks);
        }

        void Reset(TimePoint now) {
            previous = now;
            remainder = 0;
        }

    private:
        const unsigned rate;
        TimePoint previous;
        std::int64_t remainder = 0;
    };

    struct FrameStatistics {
        int fps = 0;
        double milliseconds = 0;

        // A sample starts at the first completed frame. Only subsequent frames close intervals.
        bool Record(std::chrono::steady_clock::time_point now) {
            if (!previous) {
                previous = sampleStart = now;
                return false;
            }

            milliseconds = std::chrono::duration<double, std::milli>(now - *previous).count();
            previous = now;
            ++intervals;
            const double seconds = std::chrono::duration<double>(now - sampleStart).count();
            if (seconds < 1) return false;
            fps = static_cast<int>(std::lround(intervals / seconds));
            intervals = 0;
            sampleStart = now;
            return true;
        }

    private:
        std::optional<std::chrono::steady_clock::time_point> previous;
        std::chrono::steady_clock::time_point sampleStart{};
        unsigned intervals = 0;
    };
}