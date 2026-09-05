#pragma once

#include "flow_field.h"
#include "particle.h"

#include <miral/floating_window_manager.h>
#include <miral/window_manager_tools.h>

#include <chrono>
#include <map>
#include <optional>
#include <thread>

/// Tuning knobs, wired to command line options in main().
struct DriftOptions
{
    double speed = 40.0;         ///< px/s per unit of field strength
    double field_scale = 0.0015; ///< screen px -> noise space
    double time_scale = 0.03;    ///< how fast the field itself evolves
    double stir = 120.0;         ///< peak px/s of the pointer vortex; 0 disables
    int seed = 0;                ///< field seed; 0 means random each run
};

/// The dérive policy. Windows are backed by pure Particles; each tick the
/// flow field sets a target velocity at the window's centre, the particle
/// eases toward it, and screen edges reflect. The focused window holds
/// still.
class DriftWindowManager : public miral::FloatingWindowManager
{
public:
    DriftWindowManager(miral::WindowManagerTools const& tools, DriftOptions const& options);

    void advise_delete_window(miral::WindowInfo const& window_info) override;

    bool handle_pointer_event(MirPointerEvent const* event) override;

private:
    // One animation frame. Called on the ticker thread, but always from
    // inside invoke_under_lock, so it is allowed to touch the window model.
    void tick();

    // The base class keeps its tools copy private, so we hold our own for
    // the ticker. Copying is cheap: WindowManagerTools is a thin handle
    // onto the real window manager.
    miral::WindowManagerTools tools;

    DriftOptions const options;

    // Simulation state per window. Window works as a map key (it wraps a
    // surface reference and defines operator<). Entries are erased in
    // advise_delete_window.
    std::map<miral::Window, Particle> particles;

    FlowField field;

    // Last known cursor position, recorded in handle_pointer_event and
    // read in tick. Both run under the model lock, so no atomics needed.
    // Empty until the first pointer event: no cursor, no vortex.
    std::optional<Vec2> pointer;
    std::chrono::steady_clock::time_point const start_time =
        std::chrono::steady_clock::now();
    double last_t = 0.0;

    // Declared last on purpose. Members are destroyed in reverse
    // declaration order, so the thread is stopped and joined before
    // anything its loop uses goes away.
    std::jthread ticker;
};
