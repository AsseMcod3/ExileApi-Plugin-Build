// robrun_internal/core/config.cpp
// C++23 / robrun_internal / user-mode / x64 / Windows 10-11
#include "config.hpp"

#include <Windows.h>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string_view>

namespace rr {
    namespace {
        std::string g_mem_slots[ 4 ];

        // Slots persist as %APPDATA%\volsnap\slotN.cfg so they survive game restarts and reinjects.
        std::wstring slot_file_path( int slot, bool create_dir ) {
            wchar_t appdata[ MAX_PATH ]{};
            const DWORD n = GetEnvironmentVariableW( L"APPDATA", appdata, MAX_PATH );
            if ( n == 0 || n >= MAX_PATH ) return {};
            std::wstring dir = std::wstring( appdata ) + L"\\volsnap";
            if ( create_dir ) CreateDirectoryW( dir.c_str( ), nullptr );
            return dir + L"\\slot" + std::to_wstring( slot + 1 ) + L".cfg";
        }

        bool write_slot_file( int slot, const std::string& data ) {
            const std::wstring path = slot_file_path( slot, true );
            if ( path.empty( ) ) return false;
            HANDLE h = CreateFileW( path.c_str( ), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr );
            if ( h == INVALID_HANDLE_VALUE ) return false;
            DWORD wr = 0;
            const bool ok = WriteFile( h, data.data( ), static_cast<DWORD>( data.size( ) ), &wr, nullptr ) && wr == data.size( );
            CloseHandle( h );
            return ok;
        }

        std::string read_slot_file( int slot ) {
            const std::wstring path = slot_file_path( slot, false );
            if ( path.empty( ) ) return {};
            HANDLE h = CreateFileW( path.c_str( ), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr );
            if ( h == INVALID_HANDLE_VALUE ) return {};
            std::string out;
            LARGE_INTEGER sz{};
            if ( GetFileSizeEx( h, &sz ) && sz.QuadPart > 0 && sz.QuadPart < ( 1 << 20 ) ) {
                out.resize( static_cast<std::size_t>( sz.QuadPart ) );
                DWORD rd = 0;
                if ( !ReadFile( h, out.data( ), static_cast<DWORD>( out.size( ) ), &rd, nullptr ) ) out.clear( );
                else out.resize( rd );
            }
            CloseHandle( h );
            return out;
        }

        void append_fmt( std::string& os, const char* k, const char* fmt, ... ) {
            os.append( k );
            os.push_back( '=' );
            char buf[ 96 ];
            va_list ap;
            va_start( ap, fmt );
            const int n = std::vsnprintf( buf, sizeof( buf ), fmt, ap );
            va_end( ap );
            if ( n > 0 ) {
                const std::size_t len = static_cast< std::size_t >( n );
                os.append( buf, len < sizeof( buf ) ? len : sizeof( buf ) - 1 );
            }
            os.push_back( '\n' );
        }

        void write_kv( std::string& os, const char* k, bool v ) { append_fmt( os, k, "%d", v ? 1 : 0 ); }
        void write_kv( std::string& os, const char* k, int v ) { append_fmt( os, k, "%d", v ); }
        void write_kv( std::string& os, const char* k, float v ) { append_fmt( os, k, "%g", static_cast< double >( v ) ); }
        void write_col( std::string& os, const char* k, const float c[ 4 ] ) {
            append_fmt( os, k, "%g,%g,%g,%g",
                        static_cast< double >( c[ 0 ] ), static_cast< double >( c[ 1 ] ),
                        static_cast< double >( c[ 2 ] ), static_cast< double >( c[ 3 ] ) );
        }

        int parse_int( std::string_view sv, int def = 0 ) {
            int out = def;
            auto [ptr, ec] = std::from_chars( sv.data( ), sv.data( ) + sv.size( ), out );
            return ( ec == std::errc{} ) ? out : def;
        }

        float parse_float( std::string_view sv, float def = 0.0f ) {
            float out = def;
            auto [ptr, ec] = std::from_chars( sv.data( ), sv.data( ) + sv.size( ), out );
            return ( ec == std::errc{} && std::isfinite( out ) ) ? out : def;
        }

        void parse_col( std::string_view val, float out[ 4 ] ) {
            float tmp[ 4 ] = { out[ 0 ], out[ 1 ], out[ 2 ], out[ 3 ] };
            std::size_t pos = 0;
            for ( int i = 0; i < 4; ++i ) {
                const std::size_t comma = val.find( ',', pos );
                std::string_view part = ( comma == std::string_view::npos )
                    ? val.substr( pos )
                    : val.substr( pos, comma - pos );
                float f = tmp[ i ];
                auto [ptr, ec] = std::from_chars( part.data( ), part.data( ) + part.size( ), f );
                if ( ec != std::errc{} || !std::isfinite( f ) ) return;
                tmp[ i ] = std::clamp( f, 0.0f, 1.0f );
                if ( comma == std::string_view::npos ) {
                    if ( i != 3 ) return;
                    break;
                }
                pos = comma + 1;
            }
            for ( int i = 0; i < 4; ++i ) out[ i ] = tmp[ i ];
        }
    }

    void reset_config_defaults( ) {
        int keep_slot = g_cfg.active_slot;
        int keep_lang = g_cfg.language;
        bool keep_open = g_cfg.menu_open;
        g_cfg = config_t{};
        g_cfg.active_slot = keep_slot;
        g_cfg.language = keep_lang;
        g_cfg.menu_open = keep_open;
    }

    bool save_config( int slot ) {
        if ( slot < 0 ) slot = 0;
        if ( slot > 3 ) slot = 3;
        std::string os;
        os.reserve( 4096 );

        const auto& c = g_cfg;
        write_kv( os, "language", c.language );
        write_kv( os, "menu_key_1", c.menu_key_1 );
        write_kv( os, "menu_key_2", c.menu_key_2 );
        write_kv( os, "block_game_input", c.block_game_input );
        write_kv( os, "watermark", c.watermark );
        write_kv( os, "show_ammo_hud", c.show_ammo_hud );
        write_kv( os, "show_hitlog", c.show_hitlog );

        write_kv( os, "vector_aim", c.vector_aim );
        write_kv( os, "vector_aim_key", c.vector_aim_key );
        write_kv( os, "silent_aim", c.silent_aim );
        write_kv( os, "safe_mode", c.safe_mode );
        write_kv( os, "hit_chance", c.hit_chance );
        write_kv( os, "random_bone", c.random_bone );
        write_kv( os, "random_bone_head_chance", c.random_bone_head_chance );
        write_kv( os, "random_bone_interval_ms", c.random_bone_interval_ms );
        write_kv( os, "prediction", c.prediction );
        write_kv( os, "proj_speed_override", c.proj_speed_override );
        write_kv( os, "bone_mode", c.bone_mode );
        write_kv( os, "target_priority", c.target_priority );
        write_kv( os, "aim_fov", c.aim_fov );
        write_kv( os, "switch_delay_ms", c.switch_delay_ms );
        write_kv( os, "aim_smooth", c.aim_smooth );
        write_kv( os, "humanization", c.humanization );
        write_kv( os, "humanize_strength", c.humanize_strength );
        write_kv( os, "draw_fov_circle", c.draw_fov_circle );
        write_col( os, "col_fov", c.col_fov );
        write_kv( os, "draw_target_line", c.draw_target_line );
        write_col( os, "col_target_line", c.col_target_line );
        write_kv( os, "prediction_crosshair", c.prediction_crosshair );
        write_kv( os, "no_recoil", c.no_recoil );
        write_kv( os, "no_recoil_strength", c.no_recoil_strength );
        write_kv( os, "no_spread", c.no_spread );
        write_kv( os, "no_spread_strength", c.no_spread_strength );
        write_kv( os, "aim_vischeck", c.aim_vischeck );
        write_kv( os, "aim_ignore_knocked", c.aim_ignore_knocked );
        write_kv( os, "aim_ignore_vehicle", c.aim_ignore_vehicle );
        write_kv( os, "aim_ignore_friends", c.aim_ignore_friends );
        write_kv( os, "aim_tgt_players", c.aim_tgt_players );
        write_kv( os, "aim_tgt_bandits", c.aim_tgt_bandits );
        write_kv( os, "aim_tgt_cops", c.aim_tgt_cops );
        write_kv( os, "aim_tgt_civilians", c.aim_tgt_civilians );
        write_kv( os, "aim_tgt_npcs", c.aim_tgt_npcs );

        write_kv( os, "anti_aim", c.anti_aim );
        write_kv( os, "aa_key", c.aa_key );
        write_kv( os, "aa_yaw_mode", c.aa_yaw_mode );
        write_kv( os, "aa_pitch_mode", c.aa_pitch_mode );
        write_kv( os, "aa_spin_speed", c.aa_spin_speed );
        write_kv( os, "shot_offset_enabled", c.shot_offset_enabled );
        write_kv( os, "shot_time_offset", c.shot_time_offset );
        write_kv( os, "shot_offset_key", c.shot_offset_key );

        write_kv( os, "esp_enabled", c.esp_enabled );
        write_kv( os, "esp_players", c.esp_players );
        write_kv( os, "esp_bandits", c.esp_bandits );
        write_kv( os, "esp_cops", c.esp_cops );
        write_kv( os, "esp_civilians", c.esp_civilians );
        write_kv( os, "esp_npcs", c.esp_npcs );
        write_kv( os, "esp_max_dist", c.esp_max_dist );
        write_kv( os, "box_style", c.box_style );
        write_kv( os, "skeleton_esp", c.skeleton_esp );
        write_kv( os, "skeleton_thickness", c.skeleton_thickness );
        write_kv( os, "skeleton_head_circle", c.skeleton_head_circle );
        write_kv( os, "skeleton_fade", c.skeleton_fade );
        write_col( os, "col_skeleton", c.col_skeleton );
        write_kv( os, "chams_enabled", c.chams_enabled );
        write_kv( os, "chams_xqz", c.chams_xqz );
        write_kv( os, "chams_self", c.chams_self );
        write_kv( os, "chams_vis_mat", c.chams_vis_mat );
        write_col( os, "col_chams_vis", c.col_chams_vis );
        write_col( os, "col_chams_xqz", c.col_chams_xqz );
        write_kv( os, "esp_vischeck", c.esp_vischeck );
        write_col( os, "col_esp_vis", c.col_esp_vis );
        write_col( os, "col_esp_occ", c.col_esp_occ );
        write_kv( os, "esp_name_dist", c.esp_name_dist );
        write_kv( os, "esp_weapon_mode", c.esp_weapon_mode );
        write_kv( os, "esp_health_bar", c.esp_health_bar );
        write_kv( os, "esp_armor_bar", c.esp_armor_bar );
        write_kv( os, "esp_knocked_status", c.esp_knocked_status );
        write_kv( os, "esp_hide_knocked", c.esp_hide_knocked );
        write_kv( os, "snapline_mode", c.snapline_mode );
        write_kv( os, "oof_arrows", c.oof_arrows );
        write_kv( os, "oof_style", c.oof_style );
        write_kv( os, "oof_radius", c.oof_radius );
        write_kv( os, "oof_size", c.oof_size );
        write_kv( os, "radar_enabled", c.radar_enabled );
        write_kv( os, "radar_players_only", c.radar_players_only );
        write_kv( os, "radar_axes", c.radar_axes );
        write_kv( os, "radar_alpha", c.radar_alpha );
        write_kv( os, "radar_size", c.radar_size );
        write_kv( os, "radar_range_m", c.radar_range_m );
        write_kv( os, "radar_pos_x", c.radar_pos_x );
        write_kv( os, "radar_pos_y", c.radar_pos_y );

        write_kv( os, "world_loot", c.world_loot );
        write_kv( os, "world_loot_mode", c.world_loot_mode );
        write_kv( os, "world_cash", c.world_cash );
        write_kv( os, "world_cargo", c.world_cargo );
        write_kv( os, "world_bags_trunks", c.world_bags_trunks );
        write_kv( os, "loot_min_price", c.loot_min_price );
        write_kv( os, "world_weapon_crates", c.world_weapon_crates );
        write_kv( os, "world_safes", c.world_safes );
        write_kv( os, "world_locked_safes", c.world_locked_safes );
        write_kv( os, "rarity_white", c.rarity_white );
        write_kv( os, "rarity_green", c.rarity_green );
        write_kv( os, "rarity_purple", c.rarity_purple );
        write_kv( os, "rarity_gold", c.rarity_gold );
        write_kv( os, "rarity_red", c.rarity_red );
        write_kv( os, "world_vehicles", c.world_vehicles );
        write_kv( os, "world_doors", c.world_doors );
        write_kv( os, "world_traders", c.world_traders );
        write_kv( os, "world_cameras", c.world_cameras );
        write_kv( os, "world_hide_broken_cam", c.world_hide_broken_cam );
        write_kv( os, "combat_mode", c.combat_mode );
        write_kv( os, "combat_mode_key", c.combat_mode_key );
        write_kv( os, "world_max_dist", c.world_max_dist );
        write_col( os, "col_world_loot", c.col_world_loot );
        write_col( os, "col_world_cash", c.col_world_cash );
        write_col( os, "col_world_cargo", c.col_world_cargo );
        write_col( os, "col_world_bag", c.col_world_bag );
        write_col( os, "col_world_crate", c.col_world_crate );
        write_col( os, "col_world_safe", c.col_world_safe );
        write_col( os, "col_world_veh", c.col_world_veh );
        write_col( os, "col_world_door", c.col_world_door );
        write_col( os, "col_world_trader", c.col_world_trader );
        write_col( os, "col_world_cam_ok", c.col_world_cam_ok );
        write_col( os, "col_world_cam_broken", c.col_world_cam_broken );

        write_kv( os, "cos_suit_idx", c.cos_suit_idx );
        write_kv( os, "cos_mask_idx", c.cos_mask_idx );
        write_kv( os, "cos_bag_idx", c.cos_bag_idx );
        write_kv( os, "cos_show_mask", c.cos_show_mask );
        write_kv( os, "cos_weapon_idx", c.cos_weapon_idx );
        write_kv( os, "cos_weapon_skin_idx", c.cos_weapon_skin_idx );
        write_kv( os, "cos_car_idx", c.cos_car_idx );
        write_kv( os, "char_scale", c.char_scale );

        write_kv( os, "pak_model_idx", c.pak_model_idx );
        write_kv( os, "pak_enemy_model_idx", c.pak_enemy_model_idx );
        write_kv( os, "pak_scale", c.pak_scale );
        write_kv( os, "pak_height_off", c.pak_height_off );
        write_kv( os, "pak_yaw_deg", c.pak_yaw_deg );
        write_kv( os, "pak_animate", c.pak_animate );
        write_kv( os, "pak_first_person", c.pak_first_person );
        write_kv( os, "pak_apply_enemies", c.pak_apply_enemies );

        write_kv( os, "atmo_preset", c.atmo_preset );
        write_kv( os, "custom_sky", c.custom_sky );
        write_col( os, "sky_tint", c.sky_tint );
        write_kv( os, "sky_brightness", c.sky_brightness );
        write_kv( os, "sky_rotation", c.sky_rotation );
        write_kv( os, "sky_spin_speed", c.sky_spin_speed );
        write_kv( os, "sky_sync_light", c.sky_sync_light );
        write_kv( os, "fog_mode", c.fog_mode );
        write_col( os, "fog_color", c.fog_color );
        write_kv( os, "fog_density", c.fog_density );
        write_kv( os, "fullbright", c.fullbright );
        write_kv( os, "disable_shadows", c.disable_shadows );
        write_kv( os, "custom_world_light", c.custom_world_light );
        write_col( os, "world_light_col", c.world_light_col );
        write_kv( os, "world_light_int", c.world_light_int );
        write_kv( os, "custom_sun", c.custom_sun );
        write_col( os, "sun_col", c.sun_col );
        write_kv( os, "sun_int", c.sun_int );
        write_kv( os, "sun_pitch", c.sun_pitch );
        write_kv( os, "sun_yaw", c.sun_yaw );
        write_kv( os, "override_fov", c.override_fov );
        write_kv( os, "camera_fov", c.camera_fov );
        write_kv( os, "stretch_mode", c.stretch_mode );
        write_kv( os, "stretch_custom", c.stretch_custom );
        write_kv( os, "custom_crosshair", c.custom_crosshair );
        write_kv( os, "crosshair_style", c.crosshair_style );
        write_kv( os, "crosshair_size", c.crosshair_size );
        write_kv( os, "crosshair_gap", c.crosshair_gap );
        write_kv( os, "crosshair_thick", c.crosshair_thick );
        write_col( os, "col_crosshair", c.col_crosshair );
        write_kv( os, "particles_enabled", c.particles_enabled );
        write_kv( os, "particles_type", c.particles_type );
        write_kv( os, "tracers_enabled", c.tracers_enabled );
        write_kv( os, "tracer_duration", c.tracer_duration );
        write_kv( os, "tracer_thickness", c.tracer_thickness );
        write_col( os, "col_tracer", c.col_tracer );

        write_kv( os, "fast_loot", c.fast_loot );
        write_kv( os, "fast_loot_mult", c.fast_loot_mult );
        write_kv( os, "fast_loot_key", c.fast_loot_key );
        write_kv( os, "freecam", c.freecam );
        write_kv( os, "freecam_speed", c.freecam_speed );
        write_kv( os, "freecam_key", c.freecam_key );

        for ( const auto& f : c.friends ) {
            os.append( "friend=" );
            os.append( f.id );
            os.push_back( '|' );
            os.append( f.name );
            os.push_back( '\n' );
        }
        g_mem_slots[ slot ] = std::move( os );
        return write_slot_file( slot, g_mem_slots[ slot ] );
    }

    bool load_config( int slot ) {
        if ( slot < 0 ) slot = 0;
        if ( slot > 3 ) slot = 3;
        if ( g_mem_slots[ slot ].empty( ) ) g_mem_slots[ slot ] = read_slot_file( slot );
        if ( g_mem_slots[ slot ].empty( ) ) return false;
        const std::string_view src( g_mem_slots[ slot ] );

        reset_config_defaults( );
        g_cfg.friends.clear( );
        auto& c = g_cfg;

        std::size_t pos = 0;
        while ( pos < src.size( ) ) {
            std::size_t nl = src.find( '\n', pos );
            if ( nl == std::string_view::npos ) nl = src.size( );
            std::string_view line = src.substr( pos, nl - pos );
            pos = nl + 1;
            if ( !line.empty( ) && line.back( ) == '\r' ) line.remove_suffix( 1 );
            const auto eq = line.find( '=' );
            if ( eq == std::string_view::npos ) continue;
            const std::string_view k = line.substr( 0, eq );
            const std::string_view v = line.substr( eq + 1 );

            auto as_b = [ & ]( ) { return parse_int( v, 0 ) != 0; };
            auto as_i = [ & ]( ) { return parse_int( v, 0 ); };
            auto as_f = [ & ]( float def = 0.0f ) { return parse_float( v, def ); };

            if ( k == "language" ) { c.language = std::clamp( as_i( ), 0, 1 ); continue; }
            if ( k == "menu_key_1" ) { c.menu_key_1 = as_i( ); continue; }
            if ( k == "menu_key_2" ) { c.menu_key_2 = as_i( ); continue; }
            if ( k == "block_game_input" ) { c.block_game_input = as_b( ); continue; }
            if ( k == "watermark" ) { c.watermark = as_b( ); continue; }
            if ( k == "show_ammo_hud" ) { c.show_ammo_hud = as_b( ); continue; }
            if ( k == "show_hitlog" ) { c.show_hitlog = as_b( ); continue; }
            if ( k == "vector_aim" ) { c.vector_aim = as_b( ); continue; }
            if ( k == "vector_aim_key" ) { c.vector_aim_key = as_i( ); continue; }
            if ( k == "silent_aim" ) { c.silent_aim = as_b( ); continue; }
            if ( k == "safe_mode" ) { c.safe_mode = as_b( ); continue; }
            if ( k == "hit_chance" ) { c.hit_chance = std::clamp( as_f( c.hit_chance ), 0.0f, 100.0f ); continue; }
            if ( k == "random_bone" ) { c.random_bone = as_b( ); continue; }
            if ( k == "random_bone_head_chance" ) { c.random_bone_head_chance = std::clamp( as_f( c.random_bone_head_chance ), 0.0f, 100.0f ); continue; }
            if ( k == "random_bone_interval_ms" ) { c.random_bone_interval_ms = std::clamp( as_f( c.random_bone_interval_ms ), 50.0f, 5000.0f ); continue; }
            if ( k == "prediction" ) { c.prediction = as_b( ); continue; }
            if ( k == "proj_speed_override" ) { c.proj_speed_override = std::clamp( as_f( c.proj_speed_override ), 0.0f, 3000.0f ); continue; }
            if ( k == "bone_mode" ) { c.bone_mode = std::clamp( as_i( ), 0, 4 ); continue; }
            if ( k == "target_priority" ) { c.target_priority = std::clamp( as_i( ), 0, 3 ); continue; }
            if ( k == "aim_fov" ) { c.aim_fov = std::clamp( as_f( c.aim_fov ), 10.0f, 1200.0f ); continue; }
            if ( k == "switch_delay_ms" ) { c.switch_delay_ms = std::clamp( as_f( c.switch_delay_ms ), 0.0f, 2000.0f ); continue; }
            if ( k == "aim_smooth" ) { c.aim_smooth = std::clamp( as_f( c.aim_smooth ), 1.0f, 50.0f ); continue; }
            if ( k == "humanization" ) { c.humanization = as_b( ); continue; }
            if ( k == "humanize_strength" ) { c.humanize_strength = std::clamp( as_f( c.humanize_strength ), 0.0f, 2.0f ); continue; }
            if ( k == "draw_fov_circle" ) { c.draw_fov_circle = as_b( ); continue; }
            if ( k == "col_fov" ) { parse_col( v, c.col_fov ); continue; }
            if ( k == "draw_target_line" ) { c.draw_target_line = as_b( ); continue; }
            if ( k == "col_target_line" ) { parse_col( v, c.col_target_line ); continue; }
            if ( k == "prediction_crosshair" ) { c.prediction_crosshair = as_b( ); continue; }
            if ( k == "no_recoil" ) { c.no_recoil = as_b( ); continue; }
            if ( k == "no_recoil_strength" ) { c.no_recoil_strength = std::clamp( as_f( c.no_recoil_strength ), 0.0f, 100.0f ); continue; }
            if ( k == "no_spread" ) { c.no_spread = as_b( ); continue; }
            if ( k == "no_spread_strength" ) { c.no_spread_strength = std::clamp( as_f( c.no_spread_strength ), 0.0f, 100.0f ); continue; }
            if ( k == "aim_vischeck" ) { c.aim_vischeck = as_b( ); continue; }
            if ( k == "aim_ignore_knocked" ) { c.aim_ignore_knocked = as_b( ); continue; }
            if ( k == "aim_ignore_vehicle" ) { c.aim_ignore_vehicle = as_b( ); continue; }
            if ( k == "aim_ignore_friends" ) { c.aim_ignore_friends = as_b( ); continue; }
            if ( k == "aim_tgt_players" ) { c.aim_tgt_players = as_b( ); continue; }
            if ( k == "aim_tgt_bandits" ) { c.aim_tgt_bandits = as_b( ); continue; }
            if ( k == "aim_tgt_cops" ) { c.aim_tgt_cops = as_b( ); continue; }
            if ( k == "aim_tgt_civilians" ) { c.aim_tgt_civilians = as_b( ); continue; }
            if ( k == "aim_tgt_npcs" ) { c.aim_tgt_npcs = as_b( ); continue; }
            if ( k == "anti_aim" ) { c.anti_aim = as_b( ); continue; }
            if ( k == "aa_key" ) { c.aa_key = as_i( ); continue; }
            if ( k == "aa_yaw_mode" ) { c.aa_yaw_mode = std::clamp( as_i( ), 0, 4 ); continue; }
            if ( k == "aa_pitch_mode" ) { c.aa_pitch_mode = std::clamp( as_i( ), 0, 3 ); continue; }
            if ( k == "aa_spin_speed" ) { c.aa_spin_speed = std::clamp( as_f( c.aa_spin_speed ), 10.0f, 3600.0f ); continue; }
            if ( k == "shot_offset_enabled" ) { c.shot_offset_enabled = as_b( ); continue; }
            if ( k == "shot_time_offset" ) { c.shot_time_offset = std::clamp( as_i( ), 0, 49 ); continue; }
            if ( k == "shot_offset_key" ) { c.shot_offset_key = as_i( ); continue; }
            if ( k == "esp_enabled" ) { c.esp_enabled = as_b( ); continue; }
            if ( k == "esp_players" ) { c.esp_players = as_b( ); continue; }
            if ( k == "esp_bandits" ) { c.esp_bandits = as_b( ); continue; }
            if ( k == "esp_cops" ) { c.esp_cops = as_b( ); continue; }
            if ( k == "esp_civilians" ) { c.esp_civilians = as_b( ); continue; }
            if ( k == "esp_npcs" ) { c.esp_npcs = as_b( ); continue; }
            if ( k == "esp_max_dist" ) { c.esp_max_dist = std::clamp( as_f( c.esp_max_dist ), 20.0f, 2000.0f ); continue; }
            if ( k == "box_style" ) { c.box_style = std::clamp( as_i( ), 0, 3 ); continue; }
            if ( k == "skeleton_esp" ) { c.skeleton_esp = as_b( ); continue; }
            if ( k == "skeleton_thickness" ) { c.skeleton_thickness = std::clamp( as_f( c.skeleton_thickness ), 0.5f, 6.0f ); continue; }
            if ( k == "skeleton_head_circle" ) { c.skeleton_head_circle = as_b( ); continue; }
            if ( k == "skeleton_fade" ) { c.skeleton_fade = as_b( ); continue; }
            if ( k == "col_skeleton" ) { parse_col( v, c.col_skeleton ); continue; }
            if ( k == "chams_enabled" ) { c.chams_enabled = as_b( ); continue; }
            if ( k == "chams_xqz" ) { c.chams_xqz = as_b( ); continue; }
            if ( k == "chams_self" ) { c.chams_self = as_b( ); continue; }
            if ( k == "chams_vis_mat" ) { c.chams_vis_mat = std::clamp( as_i( ), 0, 9 ); continue; }
            if ( k == "col_chams_vis" ) { parse_col( v, c.col_chams_vis ); continue; }
            if ( k == "col_chams_xqz" ) { parse_col( v, c.col_chams_xqz ); continue; }
            if ( k == "esp_vischeck" ) { c.esp_vischeck = as_b( ); continue; }
            if ( k == "col_esp_vis" ) { parse_col( v, c.col_esp_vis ); continue; }
            if ( k == "col_esp_occ" ) { parse_col( v, c.col_esp_occ ); continue; }
            if ( k == "esp_name_dist" ) { c.esp_name_dist = as_b( ); continue; }
            if ( k == "esp_weapon_mode" ) { c.esp_weapon_mode = std::clamp( as_i( ), 0, 2 ); continue; }
            if ( k == "esp_health_bar" ) { c.esp_health_bar = as_b( ); continue; }
            if ( k == "esp_armor_bar" ) { c.esp_armor_bar = as_b( ); continue; }
            if ( k == "esp_knocked_status" ) { c.esp_knocked_status = as_b( ); continue; }
            if ( k == "esp_hide_knocked" ) { c.esp_hide_knocked = as_b( ); continue; }
            if ( k == "snapline_mode" ) { c.snapline_mode = std::clamp( as_i( ), 0, 3 ); continue; }
            if ( k == "oof_arrows" ) { c.oof_arrows = as_b( ); continue; }
            if ( k == "oof_style" ) { c.oof_style = std::clamp( as_i( ), 0, 6 ); continue; }
            if ( k == "oof_radius" ) { c.oof_radius = std::clamp( as_f( c.oof_radius ), 50.0f, 600.0f ); continue; }
            if ( k == "oof_size" ) { c.oof_size = std::clamp( as_f( c.oof_size ), 6.0f, 40.0f ); continue; }
            if ( k == "radar_enabled" ) { c.radar_enabled = as_b( ); continue; }
            if ( k == "radar_players_only" ) { c.radar_players_only = as_b( ); continue; }
            if ( k == "radar_axes" ) { c.radar_axes = as_b( ); continue; }
            if ( k == "radar_alpha" ) { c.radar_alpha = std::clamp( as_f( c.radar_alpha ), 0.1f, 1.0f ); continue; }
            if ( k == "radar_size" ) { c.radar_size = std::clamp( as_f( c.radar_size ), 100.0f, 400.0f ); continue; }
            if ( k == "radar_range_m" ) { c.radar_range_m = std::clamp( as_f( c.radar_range_m ), 30.0f, 500.0f ); continue; }
            if ( k == "radar_pos_x" ) { c.radar_pos_x = as_f( c.radar_pos_x ); continue; }
            if ( k == "radar_pos_y" ) { c.radar_pos_y = as_f( c.radar_pos_y ); continue; }
            if ( k == "world_loot" ) { c.world_loot = as_b( ); continue; }
            if ( k == "world_loot_mode" ) { c.world_loot_mode = std::clamp( as_i( ), 0, 2 ); continue; }
            if ( k == "world_cash" ) { c.world_cash = as_b( ); continue; }
            if ( k == "world_cargo" ) { c.world_cargo = as_b( ); continue; }
            if ( k == "world_bags_trunks" ) { c.world_bags_trunks = as_b( ); continue; }
            if ( k == "loot_min_price" ) { c.loot_min_price = std::max( 0, as_i( ) ); continue; }
            if ( k == "world_weapon_crates" ) { c.world_weapon_crates = as_b( ); continue; }
            if ( k == "world_safes" ) { c.world_safes = as_b( ); continue; }
            if ( k == "world_locked_safes" ) { c.world_locked_safes = as_b( ); continue; }
            if ( k == "rarity_white" ) { c.rarity_white = as_b( ); continue; }
            if ( k == "rarity_green" ) { c.rarity_green = as_b( ); continue; }
            if ( k == "rarity_purple" ) { c.rarity_purple = as_b( ); continue; }
            if ( k == "rarity_gold" ) { c.rarity_gold = as_b( ); continue; }
            if ( k == "rarity_red" ) { c.rarity_red = as_b( ); continue; }
            if ( k == "world_vehicles" ) { c.world_vehicles = as_b( ); continue; }
            if ( k == "world_doors" ) { c.world_doors = as_b( ); continue; }
            if ( k == "world_traders" ) { c.world_traders = as_b( ); continue; }
            if ( k == "world_cameras" ) { c.world_cameras = as_b( ); continue; }
            if ( k == "world_hide_broken_cam" ) { c.world_hide_broken_cam = as_b( ); continue; }
            if ( k == "combat_mode" ) { c.combat_mode = as_b( ); continue; }
            if ( k == "combat_mode_key" ) { c.combat_mode_key = as_i( ); continue; }
            if ( k == "world_max_dist" ) { c.world_max_dist = std::clamp( as_f( c.world_max_dist ), 20.0f, 1500.0f ); continue; }
            if ( k == "col_world_loot" ) { parse_col( v, c.col_world_loot ); continue; }
            if ( k == "col_world_cash" ) { parse_col( v, c.col_world_cash ); continue; }
            if ( k == "col_world_cargo" ) { parse_col( v, c.col_world_cargo ); continue; }
            if ( k == "col_world_bag" ) { parse_col( v, c.col_world_bag ); continue; }
            if ( k == "col_world_crate" ) { parse_col( v, c.col_world_crate ); continue; }
            if ( k == "col_world_safe" ) { parse_col( v, c.col_world_safe ); continue; }
            if ( k == "col_world_veh" ) { parse_col( v, c.col_world_veh ); continue; }
            if ( k == "col_world_door" ) { parse_col( v, c.col_world_door ); continue; }
            if ( k == "col_world_trader" ) { parse_col( v, c.col_world_trader ); continue; }
            if ( k == "col_world_cam_ok" ) { parse_col( v, c.col_world_cam_ok ); continue; }
            if ( k == "col_world_cam_broken" ) { parse_col( v, c.col_world_cam_broken ); continue; }
            if ( k == "cos_suit_idx" ) { c.cos_suit_idx = std::max( -1, as_i( ) ); continue; }
            if ( k == "cos_mask_idx" ) { c.cos_mask_idx = std::max( -1, as_i( ) ); continue; }
            if ( k == "cos_bag_idx" ) { c.cos_bag_idx = std::max( -1, as_i( ) ); continue; }
            if ( k == "cos_show_mask" ) { c.cos_show_mask = as_b( ); continue; }
            if ( k == "cos_weapon_idx" ) { c.cos_weapon_idx = std::max( 0, as_i( ) ); continue; }
            if ( k == "cos_weapon_skin_idx" ) { c.cos_weapon_skin_idx = std::max( -1, as_i( ) ); continue; }
            if ( k == "cos_car_idx" ) { c.cos_car_idx = std::max( -1, as_i( ) ); continue; }
            if ( k == "char_scale" ) { c.char_scale = std::clamp( as_f( c.char_scale ), 0.3f, 3.0f ); continue; }
            if ( k == "pak_model_idx" ) { c.pak_model_idx = std::max( -1, as_i( ) ); continue; }
            if ( k == "pak_enemy_model_idx" ) { c.pak_enemy_model_idx = std::max( -1, as_i( ) ); continue; }
            if ( k == "pak_scale" ) { c.pak_scale = std::clamp( as_f( c.pak_scale ), 0.1f, 5.0f ); continue; }
            if ( k == "pak_height_off" ) { c.pak_height_off = std::clamp( as_f( c.pak_height_off ), -5.0f, 5.0f ); continue; }
            if ( k == "pak_yaw_deg" ) { c.pak_yaw_deg = std::clamp( as_f( c.pak_yaw_deg ), -360.0f, 360.0f ); continue; }
            if ( k == "pak_animate" ) { c.pak_animate = as_b( ); continue; }
            if ( k == "pak_first_person" ) { c.pak_first_person = as_b( ); continue; }
            if ( k == "pak_apply_enemies" ) { c.pak_apply_enemies = as_b( ); continue; }
            if ( k == "atmo_preset" ) { c.atmo_preset = std::clamp( as_i( ), 0, 8 ); continue; }
            if ( k == "custom_sky" ) { c.custom_sky = as_b( ); continue; }
            if ( k == "sky_tint" ) { parse_col( v, c.sky_tint ); continue; }
            if ( k == "sky_brightness" ) { c.sky_brightness = std::clamp( as_f( c.sky_brightness ), 0.0f, 5.0f ); continue; }
            if ( k == "sky_rotation" ) { c.sky_rotation = std::clamp( as_f( c.sky_rotation ), 0.0f, 360.0f ); continue; }
            if ( k == "sky_spin_speed" ) { c.sky_spin_speed = std::clamp( as_f( c.sky_spin_speed ), -360.0f, 360.0f ); continue; }
            if ( k == "sky_sync_light" ) { c.sky_sync_light = as_b( ); continue; }
            if ( k == "fog_mode" ) { c.fog_mode = std::clamp( as_i( ), 0, 3 ); continue; }
            if ( k == "fog_color" ) { parse_col( v, c.fog_color ); continue; }
            if ( k == "fog_density" ) { c.fog_density = std::clamp( as_f( c.fog_density ), 0.0f, 0.2f ); continue; }
            if ( k == "fullbright" ) { c.fullbright = as_b( ); continue; }
            if ( k == "disable_shadows" ) { c.disable_shadows = as_b( ); continue; }
            if ( k == "custom_world_light" ) { c.custom_world_light = as_b( ); continue; }
            if ( k == "world_light_col" ) { parse_col( v, c.world_light_col ); continue; }
            if ( k == "world_light_int" ) { c.world_light_int = std::clamp( as_f( c.world_light_int ), 0.0f, 10.0f ); continue; }
            if ( k == "custom_sun" ) { c.custom_sun = as_b( ); continue; }
            if ( k == "sun_col" ) { parse_col( v, c.sun_col ); continue; }
            if ( k == "sun_int" ) { c.sun_int = std::clamp( as_f( c.sun_int ), 0.0f, 10.0f ); continue; }
            if ( k == "sun_pitch" ) { c.sun_pitch = std::clamp( as_f( c.sun_pitch ), -90.0f, 90.0f ); continue; }
            if ( k == "sun_yaw" ) { c.sun_yaw = std::clamp( as_f( c.sun_yaw ), 0.0f, 360.0f ); continue; }
            if ( k == "override_fov" ) { c.override_fov = as_b( ); continue; }
            if ( k == "camera_fov" ) { c.camera_fov = std::clamp( as_f( c.camera_fov ), 40.0f, 150.0f ); continue; }
            if ( k == "stretch_mode" ) { c.stretch_mode = std::clamp( as_i( ), 0, 5 ); continue; }
            if ( k == "stretch_custom" ) { c.stretch_custom = std::clamp( as_f( c.stretch_custom ), 0.5f, 4.0f ); continue; }
            if ( k == "custom_crosshair" ) { c.custom_crosshair = as_b( ); continue; }
            if ( k == "crosshair_style" ) { c.crosshair_style = std::clamp( as_i( ), 0, 3 ); continue; }
            if ( k == "crosshair_size" ) { c.crosshair_size = std::clamp( as_f( c.crosshair_size ), 2.0f, 40.0f ); continue; }
            if ( k == "crosshair_gap" ) { c.crosshair_gap = std::clamp( as_f( c.crosshair_gap ), 0.0f, 30.0f ); continue; }
            if ( k == "crosshair_thick" ) { c.crosshair_thick = std::clamp( as_f( c.crosshair_thick ), 1.0f, 6.0f ); continue; }
            if ( k == "col_crosshair" ) { parse_col( v, c.col_crosshair ); continue; }
            if ( k == "particles_enabled" ) { c.particles_enabled = as_b( ); continue; }
            if ( k == "particles_type" ) { c.particles_type = std::clamp( as_i( ), 0, 5 ); continue; }
            if ( k == "tracers_enabled" ) { c.tracers_enabled = as_b( ); continue; }
            if ( k == "tracer_duration" ) { c.tracer_duration = std::clamp( as_f( c.tracer_duration ), 0.1f, 10.0f ); continue; }
            if ( k == "tracer_thickness" ) { c.tracer_thickness = std::clamp( as_f( c.tracer_thickness ), 0.5f, 8.0f ); continue; }
            if ( k == "col_tracer" ) { parse_col( v, c.col_tracer ); continue; }
            if ( k == "fast_loot" ) { c.fast_loot = as_b( ); continue; }
            if ( k == "fast_loot_mult" ) { c.fast_loot_mult = std::clamp( as_f( c.fast_loot_mult ), 1.0f, 10.0f ); continue; }
            if ( k == "fast_loot_key" ) { c.fast_loot_key = as_i( ); continue; }
            if ( k == "freecam" ) { c.freecam = as_b( ); continue; }
            if ( k == "freecam_speed" ) { c.freecam_speed = std::clamp( as_f( c.freecam_speed ), 1.0f, 100.0f ); continue; }
            if ( k == "freecam_key" ) { c.freecam_key = as_i( ); continue; }
            if ( k == "friend" ) {
                const auto sep = v.find( '|' );
                if ( sep != std::string_view::npos ) {
                    c.friends.push_back( { std::string( v.substr( 0, sep ) ), std::string( v.substr( sep + 1 ) ) } );
                }
            }
        }
        return true;
    }
}
