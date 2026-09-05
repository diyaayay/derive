#pragma once

#include "particle.h"
#include "shared_field.h"

#include <miral/floating_window_manager.h>
#include <miral/window_manager_tools.h>

#include <chrono>
#include <map>
#include <memory>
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
    DriftWindowManager(
        miral::WindowManagerTools const& tools,
        DriftOptions const& options,
        std::shared_ptr<SharedField> const& shared);

    void advise_delete_window(miral::WindowInfo const& window_info) override;

    bool handle_pointer_event(MirPointerEvent const* event) override;

    // The wallpaper announces itself by title; this pins it fullscreen
    // on the background layer where it can never take focus.
    auto place_new_window(
        miral::ApplicationInfo const& app_info,
        miral::WindowSpecification const& requested_specification)
        -> miral::WindowSpecification override;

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

    // Owns the clock and the published FlowField; the wallpaper reads
    // the same object, which is how "one field, drawn and felt" holds.
    std::shared_ptr<SharedField> const shared;

    // Last known cursor position, recorded in handle_pointer_event and
    // read in tick. Both run under the model lock, so no atomics needed.
    // Empty until the first pointer event: no cursor, no vortex.
    std::optional<Vec2> pointer;
    double last_t = 0.0;

    // Declared last on purpose. Members are destroyed in reverse
    // declaration order, so the thread is stopped and joined before
    // anything its loop uses goes away.
    std::jthread ticker;
};
