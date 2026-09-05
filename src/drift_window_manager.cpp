#include "drift_window_manager.h"
#include "vortex.h"
#include "wallpaper.h"

#include <miral/application_info.h>
#include <miral/toolkit_event.h>
#include <miral/window_info.h>
#include <miral/window_specification.h>

#include <mir/geometry/point.h>

#include <chrono>
#include <cmath>
#include <random>

using namespace std::chrono_literals;

namespace
{
auto constexpr tick_period = 33ms; // ~30 fps, plenty for slow drift

// One delayed tick must not teleport windows: however late the timer
// fires, the simulation advances by at most this much.
auto constexpr max_dt = 0.1;

// How quickly velocity eases toward the field's target, per second.
// Higher snaps, lower feels heavy.
auto constexpr velocity_response = 2.0;

// Energy kept when bouncing off a screen edge.
auto constexpr bounce = 0.5;

// Distance from the cursor at which the pointer vortex is strongest.
auto constexpr stir_radius = 300.0;

// Which windows take part in the drift. Regular top-level windows only:
// no menus or tooltips, nothing with a parent (dialogs ride along with
// their parent through Mir's own handling), and only the free-floating
// "restored" state. A drifting maximized window would just be broken.
bool drifts(miral::WindowInfo const& info)
{
    if (!info.is_visible() || info.parent())
        return false;

    if (info.state() != mir_window_state_restored)
        return false;

    switch (info.type())
    {
    case mir_window_type_normal:
    case mir_window_type_freestyle:
    case mir_window_type_utility:
        return true;

    default:
        return false;
    }
}

Vec2 as_vec(mir::geometry::Point p)
{
    return {static_cast<double>(p.x.as_int()), static_cast<double>(p.y.as_int())};
}

mir::geometry::Point as_point(Vec2 v)
{
    return {static_cast<int>(std::lround(v.x)), static_cast<int>(std::lround(v.y))};
}
}

DriftWindowManager::DriftWindowManager(
    miral::WindowManagerTools const& tools,
    DriftOptions const& options,
    std::shared_ptr<SharedField> const& shared) :
    FloatingWindowManager{tools},
    tools{tools},
    options{options},
    shared{shared},
    ticker{[this](std::stop_token stop)
    {
        // sleep_until against a steady clock keeps the cadence fixed.
        // sleep_for would add each tick's scheduling error to the next.
        auto next = std::chrono::steady_clock::now();
        while (!stop.stop_requested())
        {
            next += tick_period;
            std::this_thread::sleep_until(next);
            this->tools.invoke_under_lock([this] { tick(); });
        }
    }}
{
    // The ticker is already running by the time this body executes, so
    // publish in dependency order: start the clock, then store the
    // field. Until the store lands, tick sees no field and does nothing.
    shared->start = std::chrono::steady_clock::now();
    shared->field.store(std::make_shared<FlowField const>(
        options.seed != 0 ? static_cast<std::uint32_t>(options.seed)
                          : std::random_device{}(),
        options.field_scale,
        options.time_scale));
}

auto DriftWindowManager::place_new_window(
    miral::ApplicationInfo const& app_info,
    miral::WindowSpecification const& requested_specification)
    -> miral::WindowSpecification
{
    auto spec = FloatingWindowManager::place_new_window(app_info, requested_specification);

    if (requested_specification.name().is_set() &&
        requested_specification.name().value() == wallpaper_name)
    {
        spec.state() = mir_window_state_fullscreen;
        spec.depth_layer() = mir_depth_layer_background;
        spec.focus_mode() = mir_focus_mode_disabled;
    }
    return spec;
}

bool DriftWindowManager::handle_pointer_event(MirPointerEvent const* event)
{
    using namespace miral::toolkit;
    pointer = Vec2{
        mir_pointer_event_axis_value(event, mir_pointer_axis_x),
        mir_pointer_event_axis_value(event, mir_pointer_axis_y)};

    // Forward, do not swallow: the base class implements Alt-drag and
    // click-to-focus in this same hook.
    return FloatingWindowManager::handle_pointer_event(event);
}

void DriftWindowManager::advise_delete_window(miral::WindowInfo const& window_info)
{
    particles.erase(window_info.window());
    FloatingWindowManager::advise_delete_window(window_info);
}

void DriftWindowManager::tick()
{
    // Load before reading the clock: the field is published after
    // `start` is set, so a non-null field guarantees a valid start.
    auto const field = shared->field.load();
    if (!field)
        return;

    auto const t = shared->t();
    auto const dt = std::min(t - last_t, max_dt);
    last_t = t;

    auto const still = tools.active_window();
    auto const out = tools.active_output();
    Vec2 const out_lo{static_cast<double>(out.top_left.x.as_int()),
                      static_cast<double>(out.top_left.y.as_int())};

    tools.for_each_application(
        [&](miral::ApplicationInfo& app)
        {
            // Iterate a copy: moving windows can reorder the live list.
            auto const windows = app.windows();
            for (auto const& window : windows)
            {
                if (!window || window == still)
                    continue;

                auto& info = tools.info_for(window);
                if (!drifts(info))
                    continue;

                auto const actual = window.top_left();
                auto [it, inserted] = particles.try_emplace(window);
                auto& particle = it->second;

                if (inserted)
                {
                    particle.position = as_vec(actual);
                }
                else if (as_point(particle.position) != actual)
                {
                    // The window is not where the simulation last put it,
                    // so someone else moved it (a drag, or the base
                    // policy). Reality wins; the particle adopts it.
                    particle.position = as_vec(actual);
                }

                // Sample the current at the window's centre, not its
                // corner: the centre is what visually rides the field.
                auto const size = window.size();
                auto const centre = particle.position +
                    Vec2{size.width.as_int() / 2.0, size.height.as_int() / 2.0};

                auto target = field->at(centre, t) * options.speed;
                if (pointer && options.stir != 0.0)
                    target = target + vortex(centre, *pointer, stir_radius, options.stir);

                particle.velocity = approach(
                    particle.velocity, target, velocity_response, dt);
                particle.position = particle.position + particle.velocity * dt;

                // Bounce off the edges of the output; the whole window
                // stays on screen.
                Vec2 const hi{
                    out_lo.x + out.size.width.as_int() - size.width.as_int(),
                    out_lo.y + out.size.height.as_int() - size.height.as_int()};
                reflect(particle, out_lo, hi, bounce);

                miral::WindowSpecification spec;
                spec.top_left() = as_point(particle.position);
                tools.modify_window(info, spec);
            }
        });
}
