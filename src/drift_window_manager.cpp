#include "drift_window_manager.h"

DriftWindowManager::DriftWindowManager(miral::WindowManagerTools const& tools) :
    FloatingWindowManager{tools},
    tools{tools}
{
}
