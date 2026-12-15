// robrun_internal/features/aim_combat.hpp
// C++23 / robrun_internal / user-mode / x64 / Windows 10-11
#pragma once

#include "../game/robrun_sdk.hpp"
#include <deque>
#include <string>
#include <vector>

namespace rr {
    struct tracer_beam {
        il2::vec3 start{};
        il2::vec3 end{};
        std::uint64_t spawn_ms = 0;
        float duration_s = 1.4f;
        float thickness = 2.0f;
        float color[ 4 ] = { 0.35f, 0.85f, 1.0f, 0.9f };
    };

    struct hit_log_entry {
        std::string text;
        std::uint64_t spawn_ms = 0;
        bool is_head = false;
    };

    struct aim_runtime_state {
        bool has_target = false;
        bool target_on_screen = false;
        bool pred_on_screen = false;
        std::uint64_t target_id = 0;
        il2::vec3 aim_point{};
        il2::vec3 predicted_point{};
        float target_sx = 0.0f;
        float target_sy = 0.0f;
        float pred_sx = 0.0f;
        float pred_sy = 0.0f;
        int chosen_bone = B_HEAD;
        bool silent_active_now = false;
        std::deque<tracer_beam> tracers;
        std::deque<hit_log_entry> hitlogs;
        int cur_ammo = -1;
        int max_ammo = -1;
        bool is_reloading = false;
    };

    inline aim_runtime_state g_aim_state{};

    void aim_combat_tick( float dt );
    void aim_combat_restore_all( );
}
