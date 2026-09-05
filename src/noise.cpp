#include "noise.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <random>

namespace
{
// Quintic smoothstep, 6t^5 - 15t^4 + 10t^3. Zero first and second
// derivative at cell edges, so the field has no visible grid seams.
double fade(double t)
{
    return t * t * t * (t * (t * 6 - 15) + 10);
}

double lerp(double a, double b, double t)
{
    return a + t * (b - a);
}

// Hash a lattice corner to one of 8 gradient directions and return the
// dot product with the offset (x, y) from that corner.
double grad(std::uint8_t hash, double x, double y)
{
    switch (hash & 7)
    {
    case 0: return  x + y;
    case 1: return  x - y;
    case 2: return -x + y;
    case 3: return -x - y;
    case 4: return  x;
    case 5: return -x;
    case 6: return  y;
    default: return -y;
    }
}
}

Noise::Noise(std::uint32_t seed)
{
    std::array<std::uint8_t, 256> p;
    std::iota(p.begin(), p.end(), 0);
    std::shuffle(p.begin(), p.end(), std::mt19937{seed});
    std::copy(p.begin(), p.end(), perm.begin());
    std::copy(p.begin(), p.end(), perm.begin() + 256);
}

double Noise::at(double x, double y) const
{
    auto const xi = static_cast<int>(std::floor(x)) & 255;
    auto const yi = static_cast<int>(std::floor(y)) & 255;
    auto const xf = x - std::floor(x);
    auto const yf = y - std::floor(y);

    auto const u = fade(xf);
    auto const v = fade(yf);

    auto const aa = perm[perm[xi] + yi];
    auto const ba = perm[perm[xi + 1] + yi];
    auto const ab = perm[perm[xi] + yi + 1];
    auto const bb = perm[perm[xi + 1] + yi + 1];

    auto const bottom = lerp(grad(aa, xf, yf), grad(ba, xf - 1, yf), u);
    auto const top = lerp(grad(ab, xf, yf - 1), grad(bb, xf - 1, yf - 1), u);
    return lerp(bottom, top, v);
}
