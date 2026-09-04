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
    Vec2 velocity; // px/s
};
