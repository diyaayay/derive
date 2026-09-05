#pragma once

#include "noise.h"
#include "particle.h"

#include <cstdint>

// The current that carries the windows: a time-evolving 2D vector field
// derived from a scalar noise potential.
//
// Treat the noise value as altitude, a landscape of hills and valleys.
// The gradient points uphill; rotating it 90 degrees gives a vector along
// the contour line instead. Following contours means swirling around
// hills and valleys without ever piling up anywhere, which is why windows
// drift in currents rather than collecting in a corner. Sampling
// coordinates slide with time so the landscape itself slowly morphs.
class FlowField
{
public:
    // spatial_scale: screen px -> noise space (smaller = broader currents).
    // time_scale: how fast the field itself evolves.
    FlowField(std::uint32_t seed, double spatial_scale, double time_scale);

    // Field direction at a screen position and time. Magnitude varies with
    // the local steepness of the potential, so some currents run faster
    // than others.
    Vec2 at(Vec2 position, double t) const;

private:
    Noise noise;
    double spatial_scale;
    double time_scale;
};
