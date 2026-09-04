#pragma once

#include "particle.h"

#include <miral/floating_window_manager.h>
#include <miral/window_manager_tools.h>

#include <map>
#include <thread>

/// The dérive policy. Checkpoint 3: each drifting window is backed by a
/// pure Particle (float position, velocity) reconciled against the live
/// window list every tick. Motion is still a constant rightward current;
/// the flow field replaces it in the next checkpoint.
class DriftWindowManager : public miral::FloatingWindowManager
{
public:
    explicit DriftWindowManager(miral::WindowManagerTools const& tools);

    void advise_delete_window(miral::WindowInfo const& window_info) override;

private:
    // One animation frame. Called on the ticker thread, but always from
    // inside invoke_under_lock, so it is allowed to touch the window model.
    void tick();

    // The base class keeps its tools copy private, so we hold our own for
    // the ticker. Copying is cheap: WindowManagerTools is a thin handle
    // onto the real window manager.
    miral::WindowManagerTools tools;

    // Simulation state per window. Window works as a map key (it wraps a
    // surface reference and defines operator<). Entries are erased in
    // advise_delete_window.
    std::map<miral::Window, Particle> particles;

    // Declared last on purpose. Members are destroyed in reverse
    // declaration order, so the thread is stopped and joined before
    // anything its loop uses goes away.
    std::jthread ticker;
};
