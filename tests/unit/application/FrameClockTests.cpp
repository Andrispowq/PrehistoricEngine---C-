#include <catch2/catch_test_macros.hpp>
#include "prehistoric/application/FrameClock.h"
#include <stdexcept>

using namespace Prehistoric;
using namespace std::chrono_literals;

namespace {
    constexpr auto startTime = std::chrono::steady_clock::time_point{};
}

TEST_CASE (
"A tick delivers the entire interval accumulated across short polls"
,
"[clock]"
)
{
    CHECK_THROWS_AS(UpdateClock(0, startTime), std::invalid_argument);
    UpdateClock clock(120, startTime);
    for (int i = 1; i <= 8; ++i)
    {
        CHECK(clock.Poll(startTime + i * 1ms) == 0);
    }
    REQUIRE(clock.Poll(startTime + 9ms) == 1);
    CHECK(clock.StepSeconds() == 1.f / 120);
    CHECK(clock.Poll(startTime + 16666666ns) == 0);
    CHECK(clock.Poll(startTime + 16666667ns) == 1);
    CHECK(clock.Poll(startTime + 25ms) == 1);
}

TEST_CASE (
"Poll batching and layer frequency preserve one second of simulation"
,
"[clock]"
)
{
    for (unsigned rate : {30u, 60u, 120u})
    {
        for (int polls : {30, 60, 120, 1000})
        {
            CAPTURE(rate, polls);
            UpdateClock clock(rate, startTime);
            unsigned ticks = 0;
            for (int i = 1; i <= polls; ++i)
            {
                ticks += clock.Poll(startTime + 1000000000ns * i / polls);
            }
            CHECK(ticks == rate);
            CHECK(clock.StepSeconds() * ticks == 1.f);
        }
    }
}

TEST_CASE (
"Catch-up is capped once per poll and iconification clears the backlog"
,
"[clock]"
)
{
    UpdateClock clock(120, startTime);
    CHECK(clock.Poll(startTime + 8ms) == 0);
    CHECK(clock.Poll(startTime + 2s) == 12);
    CHECK(clock.Poll(startTime + 2s) == 0);
    CHECK(clock.Poll(startTime + 2001ms) == 1);
    clock.Reset(startTime + 10s);
    CHECK(clock.Poll(startTime + 10008ms) == 0);
    CHECK(clock.Poll(startTime + 10009ms) == 1);
}

TEST_CASE (
"Frame statistics measure completed frames independently of simulation catch-up"
,
"[clock]"
)
{
    FrameStatistics stats;
    CHECK(stats.fps == 0);
    CHECK(stats.milliseconds == 0);
    CHECK_FALSE(stats.Record(startTime));
    CHECK(stats.milliseconds == 0);
    CHECK_FALSE(stats.Record(startTime + 20ms));
    CHECK(stats.milliseconds == 20);
    CHECK_FALSE(stats.Record(startTime + 50ms));
    CHECK(stats.milliseconds == 30);
    for (int i = 3; i < 40; ++i)
    {
        CHECK_FALSE(stats.Record(startTime + i * 25ms));
    }
    CHECK(stats.Record(startTime + 1s));
    CHECK(stats.fps == 40);
    CHECK(stats.milliseconds == 25);
    CHECK_FALSE(stats.Record(startTime + 1250ms));
    CHECK(stats.milliseconds == 250);
    stats = {};
    CHECK_FALSE(stats.Record(startTime + 20s));
    CHECK(stats.milliseconds == 0);
}