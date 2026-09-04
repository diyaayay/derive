#include "drift_window_manager.h"

#include <miral/application_info.h>
#include <miral/window_info.h>
#include <miral/window_specification.h>

#include <mir/geometry/displacement.h>

#include <chrono>

using namespace std::chrono_literals;

namespace
{
auto constexpr tick_period = 33ms; // ~30 fps, plenty for slow drift
}

DriftWindowManager::DriftWindowManager(miral::WindowManagerTools const& tools) :
    FloatingWindowManager{tools},
    tools{tools},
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

void DriftWindowManager::tick()
{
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

                miral::WindowSpecification spec;
                spec.top_left() = window.top_left() + mir::geometry::Displacement{1, 0};
                tools.modify_window(tools.info_for(window), spec);
            }
        });
}
