#include "drift_window_manager.h"

#include <miral/application_info.h>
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
auto constexpr dt = std::chrono::duration<double>(tick_period).count();

// Speed multiplier applied to the field, px/s per unit of field strength.
// The field magnitude is roughly 0..2, so windows top out around gentle
// walking pace. Becomes a command line option in C5.
auto constexpr drift_speed = 40.0;

// Screen px -> noise space. Smaller means broader, calmer currents; at
// 0.0015 one noise "hill" spans roughly 700 px, so a laptop screen holds
// a couple of swirls.
auto constexpr field_scale = 0.0015;

// How fast the field itself evolves. Deliberately slow: the currents
// should reroute over tens of seconds, not visibly churn.
auto constexpr field_time_scale = 0.03;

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

DriftWindowManager::DriftWindowManager(miral::WindowManagerTools const& tools) :
    FloatingWindowManager{tools},
    tools{tools},
    field{std::random_device{}(), field_scale, field_time_scale},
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
}

void DriftWindowManager::advise_delete_window(miral::WindowInfo const& window_info)
{
    particles.erase(window_info.window());
    FloatingWindowManager::advise_delete_window(window_info);
}

void DriftWindowManager::tick()
{
    auto const t = std::chrono::duration<double>(
        std::chrono::steady_clock::now() - start_time).count();
    auto const still = tools.active_window();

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

                particle.velocity = field.at(centre, t) * drift_speed;
                particle.position = particle.position + particle.velocity * dt;

                miral::WindowSpecification spec;
                spec.top_left() = as_point(particle.position);
                tools.modify_window(info, spec);
            }
        });
}
