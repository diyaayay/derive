#pragma once

#include "particle.h"

// The pointer stirs the current: a vortex centred on the cursor, added on
// top of the flow field. The velocity is the offset from the centre
// rotated 90 degrees (the same move that turned the noise gradient into
// the field), with magnitude
//
//     2 * radius * strength * r / (r^2 + radius^2)
//
// which is zero at the centre, peaks at exactly `strength` where r equals
// `radius`, and fades smoothly beyond. Zero at the centre matters: the
// cursor spends most of its time over the focused window, and a window
// right under it should be stirred gently, not flung. Written without a
// square root or a division by r, so r = 0 needs no special case.
constexpr Vec2 vortex(Vec2 position, Vec2 centre, double radius, double strength)
{
    auto const d = position - centre;
    auto const k =
        2.0 * radius * strength / (d.x * d.x + d.y * d.y + radius * radius);
    return Vec2{-d.y, d.x} * k;
}
