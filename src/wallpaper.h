#pragma once

#include "shared_field.h"

#include <atomic>
#include <memory>

struct wl_display;

// The window title the wallpaper sets and the policy watches for: the
// one string that ties the two sides together.
auto constexpr wallpaper_name = "derive-wallpaper";

// The visible field: an internal Wayland client that draws the shared
// flow field as faint streamlines behind the windows. It talks to our
// own compositor through the ordinary client API, as if it were a
// separate program that happens to live in the same process.
//
// StartupInternalClient runs operator() on its own thread; stop() is
// called by the runner at shutdown and must make that thread return.
class Wallpaper
{
public:
    explicit Wallpaper(std::shared_ptr<SharedField> shared);
    ~Wallpaper();

    void operator()(struct wl_display* display);
    void stop();

private:
    std::shared_ptr<SharedField> const shared;
    std::atomic<bool> stopping{false};

    // Self-pipe: stop() writes a byte, the event loop polls the read
    // end, so shutdown interrupts a sleeping poll() instead of waiting
    // for its timeout.
    int wake_fd[2] = {-1, -1};
};
