#include "noise.h"

#include <gtest/gtest.h>

// The field must be reproducible: same seed, same landscape.
TEST(Noise, deterministic_for_a_seed)
{
    Noise const a{42};
    Noise const b{42};
    for (auto x = -3.0; x < 3.0; x += 0.37)
        for (auto y = -3.0; y < 3.0; y += 0.29)
            EXPECT_EQ(a.at(x, y), b.at(x, y));
}

TEST(Noise, different_seeds_differ)
{
    Noise const a{1};
    Noise const b{2};
    auto differs = false;
    for (auto x = 0.1; x < 5.0 && !differs; x += 0.51)
        differs = a.at(x, 0.13) != b.at(x, 0.13);
    EXPECT_TRUE(differs);
}

// Gradient noise is exactly zero at every lattice corner: the offset from
// the corner is zero there, so every dot product is zero.
TEST(Noise, zero_on_lattice_points)
{
    Noise const noise{7};
    EXPECT_EQ(noise.at(0.0, 0.0), 0.0);
    EXPECT_EQ(noise.at(3.0, -5.0), 0.0);
    EXPECT_EQ(noise.at(-17.0, 200.0), 0.0);
}

TEST(Noise, bounded)
{
    Noise const noise{7};
    for (auto x = -10.0; x < 10.0; x += 0.173)
        for (auto y = -10.0; y < 10.0; y += 0.211)
        {
            auto const v = noise.at(x, y);
            EXPECT_GE(v, -1.5);
            EXPECT_LE(v, 1.5);
        }
}

// Smoothness is the property everything else depends on: a tiny step in
// space may only move the value a little, or windows would jitter.
TEST(Noise, continuous)
{
    Noise const noise{7};
    auto constexpr eps = 1e-4;
    for (auto x = -5.0; x < 5.0; x += 0.31)
        for (auto y = -5.0; y < 5.0; y += 0.47)
            EXPECT_NEAR(noise.at(x, y), noise.at(x + eps, y + eps), 0.01);
}
