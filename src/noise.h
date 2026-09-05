#pragma once

#include <array>
#include <cstdint>

// Classic 2D gradient (Perlin) noise. Smooth, deterministic for a given
// seed, roughly in [-1, 1]. Nearby inputs give nearby outputs, which is
// what makes a flow field built on it feel like water instead of static.
class Noise
{
public:
    explicit Noise(std::uint32_t seed);

    double at(double x, double y) const;

private:
    // Permutation table, duplicated so perm[perm[xi] + yi + 1] never needs
    // a wrap-around bounds check.
    std::array<std::uint8_t, 512> perm;
};
