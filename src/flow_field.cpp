#include "flow_field.h"

FlowField::FlowField(std::uint32_t seed, double spatial_scale, double time_scale) :
    noise{seed},
    spatial_scale{spatial_scale},
    time_scale{time_scale}
{
}

Vec2 FlowField::at(Vec2 const position, double const t) const
{
    // Advect the sample coordinates with time (different rates per axis,
    // so the evolution never looks like a simple slide).
    auto const x = position.x * spatial_scale + time_scale * t;
    auto const y = position.y * spatial_scale - 0.7 * time_scale * t;

    // Central finite differences: measure the slope of the potential by
    // sampling either side, like a surveyor with two altimeter readings.
    auto constexpr e = 1e-3;
    auto const dx = (noise.at(x + e, y) - noise.at(x - e, y)) / (2 * e);
    auto const dy = (noise.at(x, y + e) - noise.at(x, y - e)) / (2 * e);

    // Rotate the gradient 90 degrees: follow the contour line, not the
    // slope.
    return {dy, -dx};
}
