#pragma once

// The pure simulation side of dérive. No Mir types in this file, so the
// math stays testable without a compositor.

struct Vec2
{
    double x = 0.0;
    double y = 0.0;
};

constexpr Vec2 operator+(Vec2 a, Vec2 b)
{
    return {a.x + b.x, a.y + b.y};
}

constexpr Vec2 operator-(Vec2 a, Vec2 b)
{
    return {a.x - b.x, a.y - b.y};
}

constexpr Vec2 operator*(Vec2 a, double s)
{
    return {a.x * s, a.y * s};
}

// One drifting window as the simulation sees it. Position is floating
// point on purpose: per-tick motion is around a pixel or less, and an
// integer position would round slow drift away to nothing.
struct Particle
{
    Vec2 position;
    Vec2 velocity;
};

// Ease a value toward a target at the given rate (per second): each tick
// it covers rate*dt of the remaining distance, capped at arriving
// immediately. This is what makes windows turn gracefully when the field
// changes direction instead of snapping.
constexpr Vec2 approach(Vec2 value, Vec2 target, double rate, double dt)
{
    auto f = rate * dt;
    if (f > 1.0)
        f = 1.0;
    return value + (target - value) * f;
}

// Keep a particle inside the box [lo, hi] (bounds for the window's
// top-left corner): clamp the position and flip the offending velocity
// component, losing some energy so windows do not ping-pong forever.
constexpr void reflect(Particle& p, Vec2 lo, Vec2 hi, double bounce)
{
    // A window larger than the screen collapses the box; pin to lo.
    if (hi.x < lo.x)
        hi.x = lo.x;
    if (hi.y < lo.y)
        hi.y = lo.y;

    if (p.position.x < lo.x)
    {
        p.position.x = lo.x;
        p.velocity.x = -p.velocity.x * bounce;
    }
    else if (p.position.x > hi.x)
    {
        p.position.x = hi.x;
        p.velocity.x = -p.velocity.x * bounce;
    }

    if (p.position.y < lo.y)
    {
        p.position.y = lo.y;
        p.velocity.y = -p.velocity.y * bounce;
    }
    else if (p.position.y > hi.y)
    {
        p.position.y = hi.y;
        p.velocity.y = -p.velocity.y * bounce;
    }
}
