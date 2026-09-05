#include "flow_field.h"

#include <gtest/gtest.h>

#include <cmath>

namespace
{
FlowField make_field(std::uint32_t seed)
{
    return FlowField{seed, 0.0015, 0.03};
}
}

TEST(FlowField, deterministic_for_a_seed)
{
    auto const a = make_field(42);
    auto const b = make_field(42);
    for (auto x = 0.0; x < 2000.0; x += 137.0)
        for (auto y = 0.0; y < 1200.0; y += 91.0)
        {
            auto const va = a.at({x, y}, 5.0);
            auto const vb = b.at({x, y}, 5.0);
            EXPECT_EQ(va.x, vb.x);
            EXPECT_EQ(va.y, vb.y);
        }
}

TEST(FlowField, evolves_with_time)
{
    auto const field = make_field(42);
    auto changed = false;
    for (auto x = 100.0; x < 2000.0 && !changed; x += 333.0)
    {
        auto const now = field.at({x, 400.0}, 0.0);
        auto const later = field.at({x, 400.0}, 60.0);
        changed = now.x != later.x || now.y != later.y;
    }
    EXPECT_TRUE(changed);
}

// A window one pixel over must feel almost the same current, or motion
// would be jittery rather than smooth.
TEST(FlowField, continuous_in_space)
{
    auto const field = make_field(7);
    for (auto x = 0.0; x < 2000.0; x += 111.0)
        for (auto y = 0.0; y < 1200.0; y += 77.0)
        {
            auto const here = field.at({x, y}, 3.0);
            auto const there = field.at({x + 1.0, y + 1.0}, 3.0);
            EXPECT_NEAR(here.x, there.x, 0.05);
            EXPECT_NEAR(here.y, there.y, 0.05);
        }
}

// The gradient of bounded, smooth noise is itself bounded; the drift
// speed multiplier relies on that.
TEST(FlowField, bounded)
{
    auto const field = make_field(123);
    for (auto x = 0.0; x < 3000.0; x += 61.0)
        for (auto y = 0.0; y < 2000.0; y += 53.0)
        {
            auto const v = field.at({x, y}, 11.0);
            EXPECT_LT(std::abs(v.x), 10.0);
            EXPECT_LT(std::abs(v.y), 10.0);
        }
}
