#pragma once

#include <miral/floating_window_manager.h>
#include <miral/window_manager_tools.h>

#include <thread>

/// The dérive policy. Checkpoint 2: a heartbeat thread nudges every
/// unfocused window one pixel right per tick. Crude on purpose; it proves
/// the threading and locking path that all later motion runs through.
class DriftWindowManager : public miral::FloatingWindowManager
{
public:
    explicit DriftWindowManager(miral::WindowManagerTools const& tools);

private:
    // One animation frame. Called on the ticker thread, but always from
    // inside invoke_under_lock, so it is allowed to touch the window model.
    void tick();

    // The base class keeps its tools copy private, so we hold our own for
    // the ticker. Copying is cheap: WindowManagerTools is a thin handle
    // onto the real window manager.
    miral::WindowManagerTools tools;

    // Declared last on purpose. Members are destroyed in reverse
    // declaration order, so the thread is stopped and joined before
    // anything its loop uses goes away.
    std::jthread ticker;
};
