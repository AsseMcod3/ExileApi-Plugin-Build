// robrun_internal/features/visuals_esp.hpp
// C++23 / robrun_internal / user-mode / x64 / Windows 10-11
#pragma once

#include "../game/robrun_sdk.hpp"

namespace rr {
    void visuals_esp_render( float dt );
    void visuals_chams_tick( float dt );
    void visuals_chams_restore_all( );
}
