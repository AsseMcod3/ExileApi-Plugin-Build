// robrun_internal/core/config.hpp
// C++23 / robrun_internal / user-mode / x64 / Windows 10-11
#pragma once

#include <Windows.h>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace rr {
    struct friend_entry {
        std::string id;
        std::string name;
    };

    struct config_t {
        // --- Localization & UI (84-91) ---
        int language = 1; // 0=RU, 1=EN
        bool menu_open = true;
        int menu_key_1 = VK_INSERT;
        int menu_key_2 = VK_DELETE;
        bool block_game_input = false; // only subclass WndProc if enabled
        bool sdk_tick_enabled = true;
        bool watermark = true;
        bool show_ammo_hud = true;
        bool show_hitlog = true;
        int active_slot = 0;

        // --- Aimbot & Combat (3-25) ---
        bool vector_aim = false;
        int vector_aim_key = VK_RBUTTON;
        bool silent_aim = false;
        bool safe_mode = false; // Silent <= 30m, Vector > 30m
        float hit_chance = 100.0f; // %
        bool random_bone = false;
        float random_bone_head_chance = 45.0f; // %
        float random_bone_interval_ms = 650.0f;
        bool prediction = true;
        float proj_speed_override = 0.0f; // 0 = auto per weapon (~550 m/s)
        int bone_mode = 0; // 0=Head, 1=Neck, 2=Chest, 3=Pelvis, 4=Closest
        int target_priority = 3; // 0=Crosshair, 1=Distance, 2=MinHP, 3=Smart
        float aim_fov = 140.0f; // px
        float switch_delay_ms = 120.0f;
        float aim_smooth = 6.0f;
        bool humanization = false;
        float humanize_strength = 0.35f;
        bool draw_fov_circle = true;
        float col_fov[ 4 ] = { 0.38f, 0.72f, 1.0f, 0.85f };
        bool draw_target_line = false;
        float col_target_line[ 4 ] = { 1.0f, 0.32f, 0.32f, 0.9f };
        bool prediction_crosshair = true;
        bool no_recoil = false;
        float no_recoil_strength = 100.0f; // 0..100%
        bool no_spread = false;
        float no_spread_strength = 100.0f; // 0..100%
        bool aim_vischeck = true;
        bool aim_ignore_knocked = true;
        bool aim_ignore_vehicle = false;
        bool aim_ignore_friends = true;
        bool aim_tgt_players = true;
        bool aim_tgt_bandits = true;
        bool aim_tgt_cops = true;
        bool aim_tgt_civilians = false;
        bool aim_tgt_npcs = true;

        // --- Anti-Aim (25, 80) ---
        bool anti_aim = false;
        int aa_key = 0;
        int aa_yaw_mode = 1; // 0=Back, 1=Spinbot, 2=Jitter, 3=Left, 4=Right
        int aa_pitch_mode = 0; // 0=Down, 1=Up, 2=Straight, 3=Jitter
        float aa_spin_speed = 720.0f;

        // --- Shot Timing (sub-tick offset, clamped to [0, 49] ms for 50ms/20Hz tick) ---
        bool shot_offset_enabled = false;
        int shot_time_offset = 0; // 0..49 ms (client/server clamp: [0, tickDurationMs - 1])
        int shot_offset_key = 0;

        // --- Player & NPC ESP (26-38) ---
        bool esp_enabled = true;
        bool esp_players = true;
        bool esp_bandits = true;
        bool esp_cops = true;
        bool esp_civilians = true;
        bool esp_npcs = true;
        float esp_max_dist = 350.0f;
        int box_style = 2; // 0=Off, 1=Full, 2=Corner, 3=Filled
        bool skeleton_esp = true;
        float skeleton_thickness = 1.4f;
        bool skeleton_head_circle = true;
        bool skeleton_fade = true;
        float col_skeleton[ 4 ] = { 1.0f, 1.0f, 1.0f, 0.9f };
        bool chams_enabled = false;
        bool chams_xqz = true;
        bool chams_self = false;
        int chams_vis_mat = 0;   // 0..9: Flat, Glow, Ghost, Pulse, Matte, Glossy, Metallic, Chrome, Pearl, Galaxy
        float col_chams_vis[ 4 ] = { 0.15f, 0.95f, 0.45f, 1.0f };
        float col_chams_xqz[ 4 ] = { 1.0f, 0.2f, 0.3f, 1.0f };
        bool esp_vischeck = true;
        float col_esp_vis[ 4 ] = { 0.25f, 0.95f, 0.45f, 1.0f };
        float col_esp_occ[ 4 ] = { 1.0f, 0.30f, 0.25f, 1.0f };
        bool esp_name_dist = true;
        int esp_weapon_mode = 1; // 0=Off, 1=Text, 2=Icon
        bool esp_health_bar = true;
        bool esp_armor_bar = true;
        bool esp_knocked_status = true;
        bool esp_hide_knocked = false;
        int snapline_mode = 0; // 0=Off, 1=Bottom, 2=Center, 3=Top
        bool oof_arrows = true;
        int oof_style = 0; // 0..6 (7 styles)
        float oof_radius = 220.0f;
        float oof_size = 14.0f;
        bool radar_enabled = true;
        bool radar_players_only = false;
        bool radar_axes = true;
        float radar_alpha = 0.72f;
        float radar_size = 180.0f;
        float radar_range_m = 160.0f;
        float radar_pos_x = -1.0f; // < 0 = auto top-right
        float radar_pos_y = 20.0f;

        // --- World & Loot ESP (39-51) ---
        bool world_loot = true;
        int world_loot_mode = 2; // 1=Text, 2=Icon+Text
        bool world_cash = true;
        bool world_cargo = true;
        bool world_bags_trunks = true;
        int loot_min_price = 0;
        bool world_weapon_crates = true;
        bool world_safes = true;
        bool world_locked_safes = true;
        bool rarity_white = true;
        bool rarity_green = true;
        bool rarity_purple = true;
        bool rarity_gold = true;
        bool rarity_red = true;
        bool world_vehicles = true;
        bool world_doors = false;
        bool world_traders = true;
        bool world_cameras = true;
        bool world_hide_broken_cam = true;
        bool combat_mode = false;
        int combat_mode_key = 0;
        float world_max_dist = 250.0f;
        float col_world_loot[ 4 ] = { 0.90f, 0.88f, 0.82f, 1.0f };
        float col_world_cash[ 4 ] = { 0.25f, 0.95f, 0.35f, 1.0f };
        float col_world_cargo[ 4 ] = { 1.0f, 0.55f, 0.15f, 1.0f };
        float col_world_bag[ 4 ] = { 0.65f, 0.85f, 1.0f, 1.0f };
        float col_world_crate[ 4 ] = { 0.95f, 0.35f, 0.85f, 1.0f };
        float col_world_safe[ 4 ] = { 1.0f, 0.82f, 0.18f, 1.0f };
        float col_world_veh[ 4 ] = { 0.28f, 0.75f, 1.0f, 1.0f };
        float col_world_door[ 4 ] = { 0.72f, 0.72f, 0.78f, 1.0f };
        float col_world_trader[ 4 ] = { 0.45f, 1.0f, 0.78f, 1.0f };
        float col_world_cam_ok[ 4 ] = { 0.20f, 0.95f, 0.85f, 1.0f };
        float col_world_cam_broken[ 4 ] = { 0.50f, 0.50f, 0.55f, 0.7f };

        // --- Cosmetics & Skins (52-55, 70-71) ---
        int cos_suit_idx = -1;
        int cos_mask_idx = -1;
        int cos_bag_idx = -1;
        bool cos_show_mask = true;
        int cos_weapon_idx = 0;
        int cos_weapon_skin_idx = -1;
        int cos_car_idx = -1; // CarDescription index; every newly built car uses this skin's model (local view only)
        float char_scale = 1.0f;

        // --- Custom 3D MKPK Model (69) ---
        int pak_model_idx = -1;       // -1 = none/original (local player)
        int pak_enemy_model_idx = -1; // -1 = none/original (enemies)
        float pak_scale = 1.0f;
        float pak_height_off = 0.0f;
        float pak_yaw_deg = 0.0f;
        bool pak_animate = true;
        bool pak_first_person = true;
        bool pak_apply_enemies = false;

        // --- Atmosphere, Lighting, Camera, FX (56-68) ---
        int atmo_preset = 0; // 0=Original, 1=Night, 2=Cyberpunk, 3=Eclipse, 4=Sunset, 5=Sakura, 6=Chroma, 7=CleanFPS, 8=Custom
        bool custom_sky = false;
        float sky_tint[ 4 ] = { 0.5f, 0.6f, 0.85f, 1.0f };
        float sky_brightness = 1.0f;
        float sky_rotation = 0.0f;
        float sky_spin_speed = 0.0f;
        bool sky_sync_light = true;
        int fog_mode = 0; // 0=Default, 1=None, 2=Custom, 3=MatchSky
        float fog_color[ 4 ] = { 0.4f, 0.45f, 0.55f, 1.0f };
        float fog_density = 0.012f;
        bool fullbright = false;
        bool disable_shadows = false;
        bool custom_world_light = false;
        float world_light_col[ 4 ] = { 1.0f, 1.0f, 1.0f, 1.0f };
        float world_light_int = 1.2f;
        bool custom_sun = false;
        float sun_col[ 4 ] = { 1.0f, 0.94f, 0.82f, 1.0f };
        float sun_int = 1.5f;
        float sun_pitch = 45.0f;
        float sun_yaw = 135.0f;
        bool override_fov = false;
        float camera_fov = 90.0f;
        int stretch_mode = 0; // 0=Native, 1=4:3, 2=5:4, 3=16:10, 4=21:9, 5=Custom
        float stretch_custom = 1.333f;
        bool custom_crosshair = false;
        int crosshair_style = 0; // 0..3 (4 styles)
        float crosshair_size = 7.0f;
        float crosshair_gap = 3.0f;
        float crosshair_thick = 1.6f;
        float col_crosshair[ 4 ] = { 0.25f, 1.0f, 0.45f, 1.0f };
        bool particles_enabled = false;
        int particles_type = 0; // 0=Rain, 1=Snow, 2=Sparks, 3=Matrix, 4=Sakura, 5=Fireflies
        bool tracers_enabled = true;
        float tracer_duration = 1.4f;
        float tracer_thickness = 2.0f;
        float col_tracer[ 4 ] = { 0.35f, 0.85f, 1.0f, 0.9f };

        // --- Fast Loot & Freecam (76-77, 81-82) ---
        bool fast_loot = false;
        float fast_loot_mult = 4.0f;
        int fast_loot_key = 0;
        bool freecam = false;
        float freecam_speed = 18.0f;
        int freecam_key = 0;

        // --- Friends (78) ---
        std::vector<friend_entry> friends;
    };

    inline config_t g_cfg{};

    void reset_config_defaults( );
    bool save_config( int slot );
    bool load_config( int slot );
}
