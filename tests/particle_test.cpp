#include "particle.h"

#include <gtest/gtest.h>

TEST(Approach, moves_toward_target_without_overshooting)
{
    Vec2 v{0.0, 0.0};
    Vec2 const target{10.0, -10.0};
    for (auto i = 0; i < 200; ++i)
    {
        auto const before = v;
        v = approach(v, target, 2.0, 0.033);
        // Monotone approach on each axis, never past the target.
        EXPECT_GE(v.x, before.x);
        EXPECT_LE(v.x, target.x);
        EXPECT_LE(v.y, before.y);
        EXPECT_GE(v.y, target.y);
    }
    EXPECT_NEAR(v.x, target.x, 0.01);
    EXPECT_NEAR(v.y, target.y, 0.01);
}

TEST(Approach, arrives_immediately_at_high_rate)
{
    auto const v = approach({0.0, 0.0}, {5.0, 5.0}, 1000.0, 1.0);
    EXPECT_EQ(v.x, 5.0);
    EXPECT_EQ(v.y, 5.0);
}

TEST(Reflect, clamps_position_and_flips_velocity)
{
    Particle p{{-20.0, 500.0}, {-30.0, 4.0}};
    reflect(p, {0.0, 0.0}, {1000.0, 900.0}, 0.5);
    EXPECT_EQ(p.position.x, 0.0);
    EXPECT_EQ(p.velocity.x, 15.0); // flipped and damped
    EXPECT_EQ(p.position.y, 500.0);
    EXPECT_EQ(p.velocity.y, 4.0); // untouched axis stays
}

TEST(Reflect, handles_far_edge)
{
    Particle p{{1200.0, 950.0}, {30.0, 40.0}};
    reflect(p, {0.0, 0.0}, {1000.0, 900.0}, 0.5);
    EXPECT_EQ(p.position.x, 1000.0);
    EXPECT_EQ(p.velocity.x, -15.0);
    EXPECT_EQ(p.position.y, 900.0);
    EXPECT_EQ(p.velocity.y, -20.0);
}

// A window larger than the screen collapses the box; the particle must
// pin to the near edge instead of exploding.
TEST(Reflect, survives_window_larger_than_screen)
{
    Particle p{{50.0, 50.0}, {10.0, 10.0}};
    reflect(p, {0.0, 0.0}, {-200.0, -100.0}, 0.5);
    EXPECT_EQ(p.position.x, 0.0);
    EXPECT_EQ(p.position.y, 0.0);
}

TEST(Reflect, leaves_interior_particles_alone)
{
    Particle p{{400.0, 300.0}, {5.0, -7.0}};
    reflect(p, {0.0, 0.0}, {1000.0, 900.0}, 0.5);
    EXPECT_EQ(p.position.x, 400.0);
    EXPECT_EQ(p.position.y, 300.0);
    EXPECT_EQ(p.velocity.x, 5.0);
    EXPECT_EQ(p.velocity.y, -7.0);
}
