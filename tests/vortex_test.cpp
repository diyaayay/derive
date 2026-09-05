#include "vortex.h"

#include <gtest/gtest.h>

#include <cmath>

namespace
{
auto constexpr radius = 300.0;
auto constexpr strength = 120.0;

double magnitude(Vec2 v)
{
    return std::hypot(v.x, v.y);
}
}

// The stir must circulate, not attract or repel: the velocity is always
// perpendicular to the offset from the cursor. Algebraically the dot
// product is exactly zero, but the two products round independently, so
// in doubles it lands within a few ulps of zero rather than on it.
// Comparing against the product of the magnitudes makes the tolerance
// scale-free.
TEST(Vortex, tangential)
{
    Vec2 const centre{500.0, 400.0};
    for (auto x = 0.0; x < 2000.0; x += 137.0)
        for (auto y = 0.0; y < 1200.0; y += 91.0)
        {
            auto const d = Vec2{x, y} - centre;
            auto const v = vortex({x, y}, centre, radius, strength);
            auto const scale = magnitude(v) * magnitude(d);
            EXPECT_NEAR(v.x * d.x + v.y * d.y, 0.0, 1e-12 * scale + 1e-12);
        }
}

TEST(Vortex, calm_at_the_centre)
{
    auto const v = vortex({500.0, 400.0}, {500.0, 400.0}, radius, strength);
    EXPECT_DOUBLE_EQ(v.x, 0.0);
    EXPECT_DOUBLE_EQ(v.y, 0.0);
}

// `strength` is the peak speed, reached exactly at `radius`; nearer and
// farther are both slower, and far away it is negligible.
TEST(Vortex, peaks_at_radius_then_fades)
{
    Vec2 const centre{0.0, 0.0};
    auto const at = [&](double r)
    {
        return magnitude(vortex({r, 0.0}, centre, radius, strength));
    };

    EXPECT_DOUBLE_EQ(at(radius), strength);
    EXPECT_LT(at(radius / 4.0), strength);
    EXPECT_LT(at(radius * 4.0), strength);
    EXPECT_LT(at(radius * 20.0), 0.1 * strength);
}

TEST(Vortex, strength_scales_linearly)
{
    auto const v1 = vortex({700.0, 300.0}, {500.0, 400.0}, radius, strength);
    auto const v2 = vortex({700.0, 300.0}, {500.0, 400.0}, radius, 2.0 * strength);
    EXPECT_DOUBLE_EQ(v2.x, 2.0 * v1.x);
    EXPECT_DOUBLE_EQ(v2.y, 2.0 * v1.y);
}
