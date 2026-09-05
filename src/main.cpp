#include "drift_window_manager.h"

#include <miral/configuration_option.h>
#include <miral/runner.h>
#include <miral/set_window_management_policy.h>

int main(int argc, char const* argv[])
{
    miral::MirRunner runner{argc, argv};

    // Parsed by Mir during startup, before the window manager (and so the
    // policy) is constructed; set_window_management_policy forwards the
    // struct into the policy constructor by reference.
    DriftOptions options;

    return runner.run_with({
        miral::ConfigurationOption{
            [&options](double v) { options.speed = v; },
            "drift-speed", "Drift speed in px/s", options.speed},
        miral::ConfigurationOption{
            [&options](double v) { options.field_scale = v; },
            "drift-scale", "Field scale; smaller means broader currents", options.field_scale},
        miral::ConfigurationOption{
            [&options](double v) { options.time_scale = v; },
            "drift-evolve", "How fast the field itself changes", options.time_scale},
        miral::ConfigurationOption{
            [&options](double v) { options.stir = v; },
            "drift-stir", "Peak speed of the pointer vortex; 0 disables", options.stir},
        miral::ConfigurationOption{
            [&options](int v) { options.seed = v; },
            "drift-seed", "Field seed; 0 picks a random one", options.seed},
        miral::set_window_management_policy<DriftWindowManager>(options),
    });
}
