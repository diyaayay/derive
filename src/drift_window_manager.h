#pragma once

#include <miral/floating_window_manager.h>
#include <miral/window_manager_tools.h>

/// The dérive policy. Checkpoint 1: subclass the stock floating window
/// manager and change nothing, so every behavior is inherited. The drift
/// arrives in later checkpoints as overrides on this class.
class DriftWindowManager : public miral::FloatingWindowManager
{
public:
    explicit DriftWindowManager(miral::WindowManagerTools const& tools);

private:
    // The base class keeps its tools copy private, so we hold our own for
    // the upcoming timer thread. Copying is cheap: WindowManagerTools is a
    // thin handle onto the real window manager.
    miral::WindowManagerTools tools;
};
