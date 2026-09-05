#pragma once

#include "flow_field.h"

#include <atomic>
#include <chrono>
#include <memory>

// One flow field, two readers: the policy integrates windows through it
// and the wallpaper draws it. The roadmap rule for E2 is that the
// wallpaper must show the same field the windows feel, never a second
// copy of the math, and sharing one object is how that is enforced.
//
// The policy creates the field during startup (the seed option must be
// parsed first) and publishes it here; the wallpaper thread polls until
// it appears. atomic<shared_ptr> makes the publish safe, and it orders
// `start` as well: start is written before the store, and only read
// after a successful load.
struct SharedField
{
    std::atomic<std::shared_ptr<FlowField const>> field;
    std::chrono::steady_clock::time_point start;

    // Seconds since the policy started the clock. Both sides use this,
    // so windows and wallpaper always see the same moment of the field.
    double t() const
    {
        return std::chrono::duration<double>(
            std::chrono::steady_clock::now() - start).count();
    }
};
