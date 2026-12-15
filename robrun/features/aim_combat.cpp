// robrun_internal/features/aim_combat.cpp
// C++23 / robrun_internal / user-mode / x64 / Windows 10-11
#include "aim_combat.hpp"
#include "../core/config.hpp"
#include "../core/dx11_hook.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace rr {
    namespace {
        constexpr float k_rad2deg = 57.2957795f;
        constexpr float k_deg2rad = 0.0174532925f;

        std::uint64_t g_rng_state = 0x9E3779B97F4A7C15ULL;
        inline std::uint32_t next_rand_u32( ) {
            g_rng_state ^= g_rng_state << 13;
            g_rng_state ^= g_rng_state >> 7;
            g_rng_state ^= g_rng_state << 17;
            return static_cast< std::uint32_t >( g_rng_state >> 32 );
        }
        inline float next_rand_0_100( ) {
            return static_cast< float >( next_rand_u32( ) & 0x00FFFFFFU ) * ( 100.0f / 16777216.0f );
        }
        std::uint64_t g_last_bone_pick_ms = 0;
        int g_random_bone_id = B_HEAD;
        std::uint64_t g_prev_target_id = 0;
        std::uint64_t g_switch_block_until_ms = 0;
        float g_aa_spin_yaw = 0.0f;
        bool g_aa_jitter_flip = false;
        bool g_aa_was_on = false;
        bool g_prev_firing = false;
        bool g_prev_hitmarker = false;
        bool g_hit_roll_misses = false;
        std::uint64_t g_last_hit_roll_ms = 0;
        float g_mouse_rem_x = 0.0f;
        float g_mouse_rem_y = 0.0f;
        std::uint64_t g_last_reload_check_ms = 0;
        bool g_cached_reloading = false;
        il2::vec2 g_prev_rec_written{};
        float g_prev_spread_written[ 3 ]{};

        // Dynamic offsets resolved once for combat models
        struct combat_offs {
            bool inited = false;
            std::int32_t bcm_look_dir = -1;
            std::int32_t bcm_shot_interp = -1;
            std::int32_t bcm_last_look = -1;
            std::int32_t bcm_repl_look = -1;
            std::int32_t bcm_desired_yaw = -1;
            std::int32_t bcm_data = -1;
            std::int32_t bcm_weapon = -1;
            std::int32_t bcm_weapon_reload = -1;
            std::int32_t bcd_common = -1;
            std::int32_t bcd_priv = -1;
            std::int32_t bcd_pub = -1;
            std::int32_t common_is_firing = -1;
            const il2::MethodInfo* reload_in_process = nullptr;
            std::int32_t pub_shot_pos = -1;
            std::int32_t pub_shot_dir = -1;

            std::int32_t look_val = -1;
            std::int32_t look_yaw = -1;
            std::int32_t look_pitch = -1;
            std::int32_t sint_look = -1;
            std::int32_t llook_dir = -1;
            std::int32_t llook_yaw = -1;
            std::int32_t llook_pitch = -1;
            std::int32_t inp_look = -1;
            std::int32_t inp_changed = -1;
            std::int32_t inp_is_shot = -1;
            std::int32_t inp_shot_look_off = -1;
            std::int32_t inp_shot_player_off = -1;
            std::int32_t inp_shot_sim_off = -1;
            std::int32_t rot_yaw = -1;
            std::int32_t rot_pitch = -1;
            std::int32_t recoil_off = -1;
            std::int32_t spread_val = -1;
            std::int32_t spread_air = -1;
            std::int32_t spread_move = -1;
            std::int32_t repl_look_val = -1;
            std::int32_t desired_yaw_val = -1;
            std::int32_t hm_has_shot = -1;
            std::int32_t hm_is_head = -1;
            std::int32_t hm_is_armor = -1;
        } s_c;

        void ensure_combat_offs( ) {
            if ( s_c.inited ) return;
            auto FO = []( const char* ns, const char* cls, const char* fld ) {
                auto* k = il2::find_class( ns, cls );
                return k ? il2::get_field_offset( k, fld ) : -1;
            };
            s_c.bcm_look_dir = FO( "Models.Models.BattleCharacter", "BattleCharacterModel", "<LookDirection>k__BackingField" );
            s_c.bcm_shot_interp = FO( "Models.Models.BattleCharacter", "BattleCharacterModel", "<ShotInterpolationModel>k__BackingField" );
            s_c.bcm_last_look = FO( "Models.Models.BattleCharacter", "BattleCharacterModel", "<LastLookDirection>k__BackingField" );
            s_c.bcm_repl_look = FO( "Models.Models.BattleCharacter", "BattleCharacterModel", "<ReplicatedLookDirection>k__BackingField" );
            s_c.bcm_desired_yaw = FO( "Models.Models.BattleCharacter", "BattleCharacterModel", "<DesiredYawModel>k__BackingField" );
            s_c.bcm_data = FO( "Models.Models.BattleCharacter", "BattleCharacterModel", "<Data>k__BackingField" );
            s_c.bcm_weapon = FO( "Models.Models.BattleCharacter", "BattleCharacterModel", "<Weapon>k__BackingField" );
            s_c.bcm_weapon_reload = FO( "Models.Models.BattleCharacter", "BattleCharacterModel", "<WeaponReload>k__BackingField" );
            s_c.bcd_common = FO( "Models.Data", "BattleCharacterData", "<CommonData>k__BackingField" );
            if ( s_c.bcd_common < 0 ) s_c.bcd_common = 0x20;
            s_c.bcd_priv = FO( "Models.Data", "BattleCharacterData", "<PrivateData>k__BackingField" );
            if ( s_c.bcd_priv < 0 ) s_c.bcd_priv = 0x28;
            s_c.bcd_pub = FO( "Models.Data", "BattleCharacterData", "<PublicData>k__BackingField" );
            if ( s_c.bcd_pub < 0 ) s_c.bcd_pub = 0x30;
            s_c.common_is_firing = FO( "Models.Data", "BattleCharacterCommonData", "<IsFiring>k__BackingField" );
            if ( auto* wrm = il2::find_class( "Models.Models.WeaponReload", "WeaponReloadModel" ) ) {
                s_c.reload_in_process = il2::find_method( wrm, "get_IsInProcess", 0 );
            }
            s_c.pub_shot_pos = FO( "Models.Data", "BattleCharacterPublicData", "<ShotPosition>k__BackingField" );
            s_c.pub_shot_dir = FO( "Models.Data", "BattleCharacterPublicData", "<ShotDirection>k__BackingField" );

            s_c.look_val = FO( "Models.Models.LookDirection", "LookDirectionModel", "_value" );
            s_c.look_yaw = FO( "Models.Models.LookDirection", "LookDirectionModel", "_yaw" );
            s_c.look_pitch = FO( "Models.Models.LookDirection", "LookDirectionModel", "_pitch" );
            s_c.sint_look = FO( "Models.Models.ShotInterpolation", "ShotInterpolationModel", "_lookDirection" );
            s_c.llook_dir = FO( "Models.Models.LastLookDirection", "LastLookDirectionModel", "<Direction>k__BackingField" );
            s_c.llook_yaw = FO( "Models.Models.LastLookDirection", "LastLookDirectionModel", "<Yaw>k__BackingField" );
            s_c.llook_pitch = FO( "Models.Models.LastLookDirection", "LastLookDirectionModel", "<Pitch>k__BackingField" );

            s_c.inp_look = FO( "Game.Battle", "BattleInputModel", "<LookDirection>k__BackingField" );
            if ( s_c.inp_look < 0 ) s_c.inp_look = 0x18;
            s_c.inp_changed = 0x32;
            auto FO_bim = [&]( const char* backing, const char* plain, std::int32_t fallback ) {
                std::int32_t o = FO( "Models.Prediction.BattleInput", "BattleInputModel", backing );
                if ( o < 0 ) o = FO( "Models.Prediction.BattleInput", "BattleInputModel", plain );
                if ( o < 0 ) o = FO( "Game.Battle", "BattleInputModel", backing );
                if ( o < 0 ) o = FO( "Game.Battle", "BattleInputModel", plain );
                return o >= 0 ? o : fallback;
            };
            s_c.inp_is_shot = FO_bim( "<IsShot>k__BackingField", "IsShot", 0x34 );
            s_c.inp_shot_look_off = FO_bim( "<ShotLookOffset>k__BackingField", "ShotLookOffset", 0x38 );
            s_c.inp_shot_player_off = FO_bim( "<ShotPlayerTimeOffset>k__BackingField", "ShotPlayerTimeOffset", 0x3C );
            s_c.inp_shot_sim_off = FO_bim( "<ShotSimulatedTimeOffset>k__BackingField", "ShotSimulatedTimeOffset", 0x40 );
            s_c.rot_yaw = FO( "Game.Battle.EntityModel.Player", "PlayerRotationInputModel", "_yaw" );
            s_c.rot_pitch = FO( "Game.Battle.EntityModel.Player", "PlayerRotationInputModel", "_pitch" );

            s_c.recoil_off = FO( "Game.Battle.Entities.Player.Recoil", "RecoilModel", "RecoilOffset" );
            s_c.spread_val = FO( "Game.Battle.Entities.Player.Spread", "PlayerFakeSpreadModel", "Spread" );
            s_c.spread_air = FO( "Game.Battle.Entities.Player.Spread", "PlayerFakeSpreadModel", "Air" );
            s_c.spread_move = FO( "Game.Battle.Entities.Player.Spread", "PlayerFakeSpreadModel", "Move" );

            s_c.desired_yaw_val = FO( "Models.Models.DesiredYaw", "DesiredYawModel", "<DesiredYaw>k__BackingField" );
            s_c.repl_look_val = -1;

            s_c.hm_has_shot = FO( "Game.Battle.EntityModel.Player", "HitMarkerModel", "<HasShot>k__BackingField" );
            s_c.hm_is_head = FO( "Game.Battle.EntityModel.Player", "HitMarkerModel", "<IsHead>k__BackingField" );
            s_c.hm_is_armor = FO( "Game.Battle.EntityModel.Player", "HitMarkerModel", "<IsArmor>k__BackingField" );
            s_c.inited = ( s_c.bcm_data >= 0 );
        }

        bool key_down( int vk ) {
            return rr::is_vk_down( vk );
        }

        bool category_allowed_aim( entity_category c ) {
            switch ( c ) {
            case entity_category::player:   return g_cfg.aim_tgt_players;
            case entity_category::bandit:   return g_cfg.aim_tgt_bandits;
            case entity_category::cop:      return g_cfg.aim_tgt_cops;
            case entity_category::civilian: return g_cfg.aim_tgt_civilians;
            case entity_category::npc:      return g_cfg.aim_tgt_npcs;
            default:                        return false;
            }
        }

        int pick_target_bone( const player_snap& p, float cx, float cy, std::uint64_t now_ms ) {
            if ( !p.bones_valid ) return -1;
            if ( g_cfg.random_bone ) {
                if ( ( now_ms - g_last_bone_pick_ms ) >= static_cast< std::uint64_t >( g_cfg.random_bone_interval_ms ) ) {
                    g_last_bone_pick_ms = now_ms;
                    if ( next_rand_0_100( ) <= g_cfg.random_bone_head_chance ) {
                        g_random_bone_id = B_HEAD;
                    } else {
                        static constexpr int body_pool[] = { B_NECK, B_CHEST, B_SPINE_MID, B_PELVIS };
                        g_random_bone_id = body_pool[ next_rand_u32( ) & 3U ];
                    }
                }
                return g_random_bone_id;
            }

            switch ( g_cfg.bone_mode ) {
            case 0: return B_HEAD;
            case 1: return B_NECK;
            case 2: return B_CHEST;
            case 3: return B_PELVIS;
            case 4: {
                static constexpr int cand[] = { B_HEAD, B_NECK, B_CHEST, B_SPINE_MID, B_PELVIS, B_L_ELBOW, B_R_ELBOW };
                float best_d = 1e9f;
                int best_b = B_HEAD;
                for ( int b : cand ) {
                    float sx = 0.0f, sy = 0.0f;
                    if ( world_to_screen( p.bones[ b ], sx, sy ) ) {
                        const float d = std::hypot( sx - cx, sy - cy );
                        if ( d < best_d ) { best_d = d; best_b = b; }
                    }
                }
                return best_b;
            }
            default: return B_HEAD;
            }
        }

        il2::vec3 apply_prediction( const il2::vec3& target_pos, const il2::vec3& target_vel, float dist_m ) {
            if ( !g_cfg.prediction ) return target_pos;
            const float proj_speed = ( g_cfg.proj_speed_override > 10.0f ) ? g_cfg.proj_speed_override : 580.0f;
            const float t = std::clamp( dist_m / proj_speed, 0.0f, 1.2f );
            il2::vec3 out = target_pos;
            out.x += target_vel.x * t;
            out.y += target_vel.y * t + 0.5f * 9.81f * t * t;
            out.z += target_vel.z * t;
            return out;
        }

        void apply_silent_direction( const il2::vec3& eye, const il2::vec3& target ) {
            void* ch = g_sdk.h.local_char_model;
            if ( !il2::safe_ptr( ch ) ) return;

            float dx = target.x - eye.x;
            float dy = target.y - eye.y;
            float dz = target.z - eye.z;
            float len = std::sqrt( dx * dx + dy * dy + dz * dz );
            if ( len < 1e-3f ) return;
            il2::vec3 dir = { dx / len, dy / len, dz / len };

            const float horiz = std::sqrt( dx * dx + dz * dz );
            float yaw_rad = std::atan2( dx, dz );
            float pitch_rad = -std::atan2( dy, horiz );
            const float lim = 89.0f * k_deg2rad;
            pitch_rad = std::clamp( pitch_rad, -lim, lim );
            const float yaw_deg = yaw_rad * k_rad2deg;
            const float pitch_deg = pitch_rad * k_rad2deg;

            if ( void* ld = il2::read_field<void*>( ch, s_c.bcm_look_dir, nullptr ) ) {
                if ( s_c.look_val >= 0 ) il2::write_field( ld, s_c.look_val, dir );
                if ( s_c.look_yaw >= 0 ) il2::write_field( ld, s_c.look_yaw, yaw_deg );
                if ( s_c.look_pitch >= 0 ) il2::write_field( ld, s_c.look_pitch, pitch_deg );
            }
            if ( void* si = il2::read_field<void*>( ch, s_c.bcm_shot_interp, nullptr ) ) {
                if ( s_c.sint_look >= 0 ) il2::write_field( si, s_c.sint_look, dir );
            }
            if ( void* ll = il2::read_field<void*>( ch, s_c.bcm_last_look, nullptr ) ) {
                if ( s_c.llook_dir >= 0 ) il2::write_field( ll, s_c.llook_dir, dir );
                if ( s_c.llook_yaw >= 0 ) il2::write_field( ll, s_c.llook_yaw, yaw_deg );
                if ( s_c.llook_pitch >= 0 ) il2::write_field( ll, s_c.llook_pitch, pitch_deg );
            }
            if ( il2::safe_ptr( g_sdk.h.battle_input_model ) ) {
                struct look_pair { float y, p; } lp{ yaw_rad, pitch_rad };
                il2::write_field( g_sdk.h.battle_input_model, s_c.inp_look, lp );
                il2::write_field<std::uint8_t>( g_sdk.h.battle_input_model, s_c.inp_changed, 1 );
            }
        }

        // Writes smoothed angular steps directly into PlayerRotationInputModel / BattleInputModel (no SendInput LLMHF_INJECTED).
        void apply_vector_aim_step( const il2::vec3& eye, const il2::vec3& target, float dx_px, float dy_px, float dt ) {
            const float dx = target.x - eye.x;
            const float dy = target.y - eye.y;
            const float dz = target.z - eye.z;
            const float horiz = std::hypot( dx, dz );
            if ( horiz < 1e-3f && std::fabs( dy ) < 1e-3f ) return;

            float tgt_yaw = std::atan2( dx, dz );
            float tgt_pitch = -std::atan2( dy, horiz );
            const float lim = 89.0f * k_deg2rad;
            tgt_pitch = std::clamp( tgt_pitch, -lim, lim );

            if ( g_cfg.humanization && g_cfg.humanize_strength > 0.0f ) {
                const float t = static_cast< float >( GetTickCount64( ) ) * 0.008f;
                const float dist_px = std::hypot( dx_px, dy_px );
                const float amp_rad = std::min( dist_px * 0.00025f, 0.015f ) * g_cfg.humanize_strength;
                tgt_yaw += std::sin( t * 1.7f ) * amp_rad;
                tgt_pitch = std::clamp( tgt_pitch + std::cos( t * 2.3f ) * amp_rad * 0.75f, -lim, lim );
            }

            static const std::int32_t s_vrot_yaw = [] {
                auto* k = il2::find_class( "Game.Battle.EntityModel.Player", "PlayerRotationInputModel" );
                const std::int32_t o = k ? il2::get_field_offset( k, "_yaw" ) : -1;
                return o >= 0 ? o : 0x10;
            }( );
            static const std::int32_t s_vrot_pitch = [] {
                auto* k = il2::find_class( "Game.Battle.EntityModel.Player", "PlayerRotationInputModel" );
                const std::int32_t o = k ? il2::get_field_offset( k, "_pitch" ) : -1;
                return o >= 0 ? o : 0x14;
            }( );

            float cur_yaw = std::atan2( g_sdk.cam.fwd.x, g_sdk.cam.fwd.z );
            float cur_pitch = -std::atan2( g_sdk.cam.fwd.y, std::hypot( g_sdk.cam.fwd.x, g_sdk.cam.fwd.z ) );
            if ( void* rot = g_sdk.h.player_rot_input; il2::safe_ptr( rot ) ) {
                const float ry = il2::read_field<float>( rot, s_vrot_yaw, NAN );
                const float rp = il2::read_field<float>( rot, s_vrot_pitch, NAN );
                if ( std::isfinite( ry ) && std::isfinite( rp ) ) {
                    cur_yaw = ry;
                    cur_pitch = rp;
                }
            }

            constexpr float k_two_pi = 6.28318530718f;
            float dyaw = std::remainder( tgt_yaw - cur_yaw, k_two_pi );
            float dpitch = tgt_pitch - cur_pitch;

            const float smooth = ( std::max )( 1.0f, g_cfg.aim_smooth );
            const float step_scale = std::clamp( ( dt * 60.0f ) / smooth, 0.03f, 1.0f );
            const float next_yaw = cur_yaw + dyaw * step_scale;
            const float next_pitch = std::clamp( cur_pitch + dpitch * step_scale, -lim, lim );

            if ( void* rot = g_sdk.h.player_rot_input; il2::safe_ptr( rot ) ) {
                il2::write_field( rot, s_vrot_yaw, next_yaw );
                il2::write_field( rot, s_vrot_pitch, next_pitch );
            }
            if ( il2::safe_ptr( g_sdk.h.battle_input_model ) && s_c.inp_look >= 0 ) {
                struct look_pair { float y, p; } lp{ next_yaw, next_pitch };
                il2::write_field( g_sdk.h.battle_input_model, s_c.inp_look, lp );
                il2::write_field<std::uint8_t>( g_sdk.h.battle_input_model, s_c.inp_changed, 1 );
            }
        }

        void apply_recoil_and_spread( ) {
            if ( g_cfg.no_recoil && g_cfg.no_recoil_strength > 0.5f &&
                 il2::safe_ptr( g_sdk.h.recoil_model ) && s_c.recoil_off >= 0 ) {
                const float keep = 1.0f - std::clamp( g_cfg.no_recoil_strength, 0.0f, 100.0f ) / 100.0f;
                il2::vec2 rec = il2::read_field<il2::vec2>( g_sdk.h.recoil_model, s_c.recoil_off, {} );
                if ( std::isfinite( rec.x ) && std::isfinite( rec.y ) ) {
                    if ( keep <= 0.005f ) {
                        g_prev_rec_written = {};
                        il2::write_field( g_sdk.h.recoil_model, s_c.recoil_off, g_prev_rec_written );
                    } else {
                        il2::vec2 nv{
                            ( std::fabs( rec.x ) < std::fabs( g_prev_rec_written.x ) ) ? rec.x : ( g_prev_rec_written.x + ( rec.x - g_prev_rec_written.x ) * keep ),
                            ( std::fabs( rec.y ) < std::fabs( g_prev_rec_written.y ) ) ? rec.y : ( g_prev_rec_written.y + ( rec.y - g_prev_rec_written.y ) * keep )
                        };
                        g_prev_rec_written = nv;
                        il2::write_field( g_sdk.h.recoil_model, s_c.recoil_off, nv );
                    }
                }
            } else {
                g_prev_rec_written = {};
            }

            if ( g_cfg.no_spread && g_cfg.no_spread_strength > 0.5f && il2::safe_ptr( g_sdk.h.fake_spread_model ) ) {
                const float keep = 1.0f - std::clamp( g_cfg.no_spread_strength, 0.0f, 100.0f ) / 100.0f;
                auto scale_flt = [&]( std::int32_t off, float& prev ) {
                    if ( off < 0 ) return;
                    float v = il2::read_field<float>( g_sdk.h.fake_spread_model, off, 0.0f );
                    if ( !std::isfinite( v ) || v <= 0.0f ) { prev = 0.0f; return; }
                    if ( keep <= 0.005f ) {
                        prev = 0.0f;
                        il2::write_field( g_sdk.h.fake_spread_model, off, 0.0f );
                    } else {
                        float nv = ( v <= prev ) ? v : ( prev + ( v - prev ) * keep );
                        prev = nv;
                        il2::write_field( g_sdk.h.fake_spread_model, off, nv );
                    }
                };
                scale_flt( s_c.spread_val, g_prev_spread_written[ 0 ] );
                scale_flt( s_c.spread_air, g_prev_spread_written[ 1 ] );
                scale_flt( s_c.spread_move, g_prev_spread_written[ 2 ] );
            } else {
                g_prev_spread_written[ 0 ] = g_prev_spread_written[ 1 ] = g_prev_spread_written[ 2 ] = 0.0f;
            }
        }

        struct verified_aa_field {
            il2::Il2CppClass* klass = nullptr;
            std::int32_t direct_off = -1;
            std::int32_t prop_off = -1;
            std::int32_t prop_val_off = -1;
        };
        verified_aa_field g_aa_yaw_field{};
        verified_aa_field g_aa_look_field{};

        std::int32_t find_typed_field_on_class( il2::Il2CppClass* cls, const char* exact_type ) {
            if ( !cls || !exact_type || !il2::g_api.class_get_fields || !il2::g_api.field_get_type ||
                 !il2::g_api.type_get_name || !il2::g_api.field_get_offset ) {
                return -1;
            }
            for ( il2::Il2CppClass* cur = cls; cur; cur = il2::g_api.class_get_parent( cur ) ) {
                void* iter = nullptr;
                while ( auto* f = il2::g_api.class_get_fields( cur, &iter ) ) {
                    if ( il2::g_api.field_get_flags && ( il2::g_api.field_get_flags( f ) & 0x10 ) != 0 )
                        continue;
                    const std::int32_t off = static_cast<std::int32_t>( il2::g_api.field_get_offset( f ) );
                    if ( off < 0x10 )
                        continue;
                    const auto* ft = il2::g_api.field_get_type( f );
                    const char* tn = ft ? il2::g_api.type_get_name( ft ) : nullptr;
                    if ( tn && std::strcmp( tn, exact_type ) == 0 ) {
                        return off;
                    }
                }
            }
            return -1;
        }

        template <typename T>
        void write_verified_aa_field( void* obj, verified_aa_field& cache, const char* exact_type, const T& val ) {
            auto* cls = il2::safe_get_class( obj );
            if ( !cls ) return;
            if ( cache.klass != cls ) {
                cache = verified_aa_field{};
                cache.klass = cls;
                cache.direct_off = find_typed_field_on_class( cls, exact_type );
                if ( cache.direct_off < 0 && il2::g_api.class_get_fields && il2::g_api.field_get_type &&
                     il2::g_api.type_get_name && il2::g_api.field_get_offset ) {
                    for ( il2::Il2CppClass* cur = cls; cur && cache.prop_val_off < 0; cur = il2::g_api.class_get_parent( cur ) ) {
                        void* iter = nullptr;
                        while ( auto* f = il2::g_api.class_get_fields( cur, &iter ) ) {
                            if ( il2::g_api.field_get_flags && ( il2::g_api.field_get_flags( f ) & 0x10 ) != 0 )
                                continue;
                            const std::int32_t poff = static_cast<std::int32_t>( il2::g_api.field_get_offset( f ) );
                            if ( poff < 0x10 )
                                continue;
                            const auto* ft = il2::g_api.field_get_type( f );
                            const char* tn = ft ? il2::g_api.type_get_name( ft ) : nullptr;
                            if ( !tn || ( std::strstr( tn, "Property" ) == nullptr && std::strstr( tn, "Reactive" ) == nullptr ) )
                                continue;
                            if ( std::strstr( tn, "Action" ) || std::strstr( tn, "Delegate" ) || std::strstr( tn, "Event" ) ||
                                 std::strstr( tn, "Subject" ) || std::strstr( tn, "Observer" ) || std::strstr( tn, "[]" ) )
                                continue;
                            void* sub = il2::read_field<void*>( obj, poff, nullptr );
                            if ( !il2::safe_ptr( sub ) )
                                continue;
                            if ( auto* sub_cls = il2::safe_get_class( sub ) ) {
                                const std::int32_t voff = find_typed_field_on_class( sub_cls, exact_type );
                                if ( voff >= 0 ) {
                                    cache.prop_off = poff;
                                    cache.prop_val_off = voff;
                                    break;
                                }
                            }
                        }
                    }
                }
            }
            if ( cache.direct_off >= 0 ) {
                il2::write_field( obj, cache.direct_off, val );
            } else if ( cache.prop_off >= 0 && cache.prop_val_off >= 0 ) {
                if ( void* sub = il2::read_field<void*>( obj, cache.prop_off, nullptr ); il2::safe_ptr( sub ) )
                    il2::write_field( sub, cache.prop_val_off, val );
            }
        }

        // Local visual: the game re-aims the character root every frame from the real look, so instead we
        // rotate the child model transform (the Animator's GameObject) by the anti-aim offset. Restored on disable.
        void* g_aa_model_xf = nullptr;
        il2::quat g_aa_model_orig{ 0.0f, 0.0f, 0.0f, 1.0f };

        const il2::MethodInfo* xf_lrot_method( bool set ) {
            static auto* k = il2::find_class( "UnityEngine", "Transform" );
            static const il2::MethodInfo* s_get = k ? il2::find_method( k, "get_localRotation", 0 ) : nullptr;
            static const il2::MethodInfo* s_set = k ? il2::find_method( k, "set_localRotation", 1 ) : nullptr;
            return set ? s_set : s_get;
        }

        void restore_model_yaw( ) {
            if ( il2::safe_ptr( g_aa_model_xf ) && xf_lrot_method( true ) ) {
                il2::quat q = g_aa_model_orig;
                void* a[ 1 ] = { &q };
                il2::invoke_safe( xf_lrot_method( true ), g_aa_model_xf, a );
            }
            g_aa_model_xf = nullptr;
        }

        void set_model_yaw_offset( float offset_deg ) {
            void* anim = g_sdk.has_local ? g_sdk.local.anim_ptr : nullptr;
            void* xf = il2::safe_ptr( anim ) ? unity_component_get_transform( anim ) : nullptr;
            if ( !il2::safe_ptr( xf ) || !xf_lrot_method( false ) || !xf_lrot_method( true ) || !il2::g_api.object_unbox ) return;
            if ( xf != g_aa_model_xf ) {
                restore_model_yaw( );
                auto* o = il2::invoke_safe( xf_lrot_method( false ), xf );
                if ( !o ) return;
                g_aa_model_orig = *reinterpret_cast<const il2::quat*>( il2::g_api.object_unbox( o ) );
                g_aa_model_xf = xf;
            }
            // q = yaw(offset) * orig
            const float h = offset_deg * k_deg2rad * 0.5f;
            const float s = std::sin( h ), c = std::cos( h );
            const il2::quat& b = g_aa_model_orig;
            il2::quat q{ c * b.x + s * b.z, c * b.y + s * b.w, c * b.z - s * b.x, c * b.w - s * b.y };
            void* a[ 1 ] = { &q };
            il2::invoke_safe( xf_lrot_method( true ), xf, a );
        }

        void apply_anti_aim( float dt, bool firing_now ) {
            if ( !il2::safe_ptr( g_sdk.h.local_char_model ) ) {
                g_aa_was_on = false;
                return;
            }
            void* ch = g_sdk.h.local_char_model;

            // What the server receives (verified in IDA, GameAssembly sub_180AA0830 / BattleInputModel.set_LookDirection):
            // each frame the game reads PlayerRotationInputModel {_yaw @0x10, _pitch @0x14} (radians, absolute), and only
            // when that differs from the last value it sent does it call set_LookDirection -> BattleInputModel._lookDirection
            // (@0x18, Vector2{yaw,pitch}) + IsLookDirectionChanged (@0x32). TryGetInputData copies it into BattleInputData.Lx/Ly.
            // So writing _lookDirection + the flag sticks until the real mouse look changes, and is what other players see.
            static const std::int32_t s_rot_yaw = [] {
                auto* k = il2::find_class( "Game.Battle.EntityModel.Player", "PlayerRotationInputModel" );
                const std::int32_t o = k ? il2::get_field_offset( k, "_yaw" ) : -1;
                return o >= 0 ? o : 0x10;
            }( );
            static const std::int32_t s_rot_pitch = [] {
                auto* k = il2::find_class( "Game.Battle.EntityModel.Player", "PlayerRotationInputModel" );
                const std::int32_t o = k ? il2::get_field_offset( k, "_pitch" ) : -1;
                return o >= 0 ? o : 0x14;
            }( );

            float base_yaw = std::atan2( g_sdk.cam.fwd.x, g_sdk.cam.fwd.z ) * k_rad2deg;
            float cam_pitch = -std::atan2( g_sdk.cam.fwd.y, std::hypot( g_sdk.cam.fwd.x, g_sdk.cam.fwd.z ) ) * k_rad2deg;
            if ( void* rot = g_sdk.h.player_rot_input; il2::safe_ptr( rot ) ) {
                const float ry = il2::read_field<float>( rot, s_rot_yaw, NAN );
                const float rp = il2::read_field<float>( rot, s_rot_pitch, NAN );
                if ( std::isfinite( ry ) && std::isfinite( rp ) ) {
                    base_yaw = ry * k_rad2deg;
                    cam_pitch = rp * k_rad2deg;
                }
            }

            // Sends the real look to the server (used while firing and when anti-aim turns off so shots register)
            auto send_real_look = [&]( ) {
                if ( !il2::safe_ptr( g_sdk.h.battle_input_model ) || s_c.inp_look < 0 ) return;
                struct look_pair { float y, p; } lp{ base_yaw * k_deg2rad, cam_pitch * k_deg2rad };
                il2::write_field( g_sdk.h.battle_input_model, s_c.inp_look, lp );
                il2::write_field<std::uint8_t>( g_sdk.h.battle_input_model, s_c.inp_changed, 1 );
            };

            // The game stores every look/yaw angle in RADIANS (LookDirection._yaw, LastLookDirection.Yaw,
            // DesiredYaw, CharacterTransformModel.Yaw); dir.x = sin(yaw)*cos(pitch). Inputs here are degrees.
            auto write_aa_angles = [&]( float yaw_deg, float pitch_deg, const il2::vec3& dir ) {
                const float yaw_rad = yaw_deg * k_deg2rad;
                const float pitch_rad = pitch_deg * k_deg2rad;
                if ( s_c.bcm_look_dir >= 0 ) {
                    if ( void* ld = il2::read_field<void*>( ch, s_c.bcm_look_dir, nullptr ); il2::safe_ptr( ld ) ) {
                        if ( s_c.look_val >= 0 ) il2::write_field( ld, s_c.look_val, dir );
                        if ( s_c.look_yaw >= 0 ) il2::write_field( ld, s_c.look_yaw, yaw_rad );
                        if ( s_c.look_pitch >= 0 ) il2::write_field( ld, s_c.look_pitch, pitch_rad );
                    }
                }
                if ( s_c.bcm_last_look >= 0 ) {
                    if ( void* ll = il2::read_field<void*>( ch, s_c.bcm_last_look, nullptr ); il2::safe_ptr( ll ) ) {
                        if ( s_c.llook_dir >= 0 ) il2::write_field( ll, s_c.llook_dir, dir );
                        if ( s_c.llook_yaw >= 0 ) il2::write_field( ll, s_c.llook_yaw, yaw_rad );
                        if ( s_c.llook_pitch >= 0 ) il2::write_field( ll, s_c.llook_pitch, pitch_rad );
                    }
                }
                if ( s_c.bcm_desired_yaw >= 0 ) {
                    if ( void* dy = il2::read_field<void*>( ch, s_c.bcm_desired_yaw, nullptr ); il2::safe_ptr( dy ) )
                        write_verified_aa_field( dy, g_aa_yaw_field, "System.Single", yaw_rad );
                }
                if ( s_c.bcm_repl_look >= 0 ) {
                    // ReplicatedLookDirectionModel._data -> Vector3Data._value is System.Numerics.Vector3
                    if ( void* rl = il2::read_field<void*>( ch, s_c.bcm_repl_look, nullptr ); il2::safe_ptr( rl ) ) {
                        if ( void* vd = il2::read_field<void*>( rl, 0x10, nullptr ); il2::safe_ptr( vd ) )
                            il2::write_field( vd, 0x18, dir );
                    }
                }
                if ( il2::safe_ptr( g_sdk.h.battle_input_model ) ) {
                    struct look_pair { float y, p; } lp{ yaw_deg * k_deg2rad, pitch_deg * k_deg2rad };
                    il2::write_field( g_sdk.h.battle_input_model, s_c.inp_look, lp );
                    il2::write_field<std::uint8_t>( g_sdk.h.battle_input_model, s_c.inp_changed, 1 );
                }
            };

            if ( !g_cfg.anti_aim ) {
                if ( g_aa_was_on ) {
                    write_aa_angles( base_yaw, cam_pitch, g_sdk.cam.fwd );
                    send_real_look( );
                    restore_model_yaw( );
                    g_aa_was_on = false;
                }
                return;
            }
            g_aa_was_on = true;
            if ( firing_now ) {
                // Otherwise the server keeps the anti-aim angle until the mouse moves and shots go off-target
                send_real_look( );
                set_model_yaw_offset( 0.0f );
                return;
            }

            g_aa_jitter_flip = !g_aa_jitter_flip;

            float aa_yaw = base_yaw;
            switch ( g_cfg.aa_yaw_mode ) {
            case 0: aa_yaw = base_yaw + 180.0f; break;
            case 1:
                g_aa_spin_yaw = std::fmod( g_aa_spin_yaw + g_cfg.aa_spin_speed * dt, 360.0f );
                aa_yaw = g_aa_spin_yaw;
                break;
            case 2: aa_yaw = base_yaw + ( g_aa_jitter_flip ? 135.0f : -135.0f ); break;
            case 3: aa_yaw = base_yaw - 90.0f; break;
            case 4: aa_yaw = base_yaw + 90.0f; break;
            }
            while ( aa_yaw > 180.0f ) aa_yaw -= 360.0f;
            while ( aa_yaw < -180.0f ) aa_yaw += 360.0f;

            float aa_pitch = 0.0f;
            switch ( g_cfg.aa_pitch_mode ) {
            case 0: aa_pitch = 89.0f; break;
            case 1: aa_pitch = -89.0f; break;
            case 2: aa_pitch = 0.0f; break;
            case 3: aa_pitch = g_aa_jitter_flip ? 89.0f : -89.0f; break;
            }

            const float yr = aa_yaw * k_deg2rad;
            const float pr = aa_pitch * k_deg2rad;
            il2::vec3 dir = { std::sin( yr ) * std::cos( pr ), -std::sin( pr ), std::cos( yr ) * std::cos( pr ) };

            // Diagnostics: what BattleInputModel holds right before our write (did the game overwrite/consume it?),
            // and what the server echoes back for us in Data.CommonData.LookDirection (Vector3Data._value @0x18).
            if ( il2::safe_ptr( g_sdk.h.battle_input_model ) ) {
                const float by = il2::read_field<float>( g_sdk.h.battle_input_model, s_c.inp_look, 0.0f );
                g_sdk_diag.aa_bim_yaw = by * k_rad2deg;
                g_sdk_diag.aa_bim_flag = il2::read_field<std::uint8_t>( g_sdk.h.battle_input_model, s_c.inp_changed, 0 ) != 0;
            }
            g_sdk_diag.aa_cam_yaw = base_yaw;
            g_sdk_diag.aa_sent_yaw = aa_yaw;
            g_sdk_diag.aa_server_ok = false;
            if ( void* data_m = il2::read_field<void*>( ch, 0x40, nullptr ); il2::safe_ptr( data_m ) ) {
                if ( void* common = il2::read_field<void*>( data_m, 0x20, nullptr ); il2::safe_ptr( common ) ) {
                    if ( void* ld = il2::read_field<void*>( common, 0x30, nullptr ); il2::safe_ptr( ld ) ) {
                        const il2::vec3 sv = il2::read_field<il2::vec3>( ld, 0x18, il2::vec3{} );
                        if ( std::isfinite( sv.x ) && std::isfinite( sv.z ) && ( sv.x != 0.0f || sv.z != 0.0f ) ) {
                            g_sdk_diag.aa_server_yaw = std::atan2( sv.x, sv.z ) * k_rad2deg;
                            g_sdk_diag.aa_server_ok = true;
                        }
                    }
                }
            }

            write_aa_angles( aa_yaw, aa_pitch, dir );
            set_model_yaw_offset( std::remainder( aa_yaw - base_yaw, 360.0f ) );
        }

        void apply_shot_timing( bool firing_now ) {
            // 50ms (20Hz) prediction tick -> server clamps ShotSimulatedTimeOffset to [0, 49] and
            // ShotPlayerTimeOffset / ShotLookOffset <= 50; keep all three in [0, 49] ms.
            constexpr int k_shot_off_min = 0;
            constexpr int k_shot_off_max = 49;

            void* bim = g_sdk.h.battle_input_model;
            if ( !il2::safe_ptr( bim ) ) {
                g_sdk_diag.shot_is_shot = false;
                g_sdk_diag.shot_wrote_last = false;
                return;
            }

            const bool is_shot = ( s_c.inp_is_shot >= 0 ) &&
                                 ( il2::read_field<std::uint8_t>( bim, s_c.inp_is_shot, 0 ) != 0 );
            const int game_player = ( s_c.inp_shot_player_off >= 0 )
                ? il2::read_field<std::int32_t>( bim, s_c.inp_shot_player_off, 0 ) : 0;
            const int game_sim = ( s_c.inp_shot_sim_off >= 0 )
                ? il2::read_field<std::int32_t>( bim, s_c.inp_shot_sim_off, 0 ) : 0;
            const int game_look = ( s_c.inp_shot_look_off >= 0 )
                ? il2::read_field<std::int32_t>( bim, s_c.inp_shot_look_off, 0 ) : 0;

            g_sdk_diag.shot_is_shot = is_shot;
            if ( is_shot ) {
                g_sdk_diag.shot_game_player_off = game_player;
                g_sdk_diag.shot_game_sim_off = game_sim;
                g_sdk_diag.shot_game_look_off = game_look;
            }

            const int clamped = std::clamp( g_cfg.shot_time_offset, k_shot_off_min, k_shot_off_max );
            if ( g_cfg.shot_offset_enabled && firing_now && is_shot ) {
                if ( s_c.inp_shot_player_off >= 0 )
                    il2::write_field<std::int32_t>( bim, s_c.inp_shot_player_off, clamped );
                if ( s_c.inp_shot_sim_off >= 0 )
                    il2::write_field<std::int32_t>( bim, s_c.inp_shot_sim_off, clamped );
                if ( s_c.inp_shot_look_off >= 0 )
                    il2::write_field<std::int32_t>( bim, s_c.inp_shot_look_off, clamped );
                g_sdk_diag.shot_written_off = clamped;
                g_sdk_diag.shot_wrote_last = true;
            } else {
                g_sdk_diag.shot_wrote_last = false;
            }
        }
    }

    void aim_combat_tick( float dt ) {
        ensure_combat_offs( );
        const std::uint64_t now_ms = GetTickCount64( );

        bool next_has_target = false;
        bool next_target_on_screen = false;
        bool next_pred_on_screen = false;
        std::uint64_t next_target_id = 0;
        il2::vec3 next_aim_point{};
        il2::vec3 next_pred_point{};
        float next_target_sx = 0.0f, next_target_sy = 0.0f;
        float next_pred_sx = 0.0f, next_pred_sy = 0.0f;
        int next_chosen_bone = B_HEAD;
        bool next_silent_active = false;
        bool next_reloading = g_cached_reloading;
        bool has_new_tracer = false;
        tracer_beam new_tracer{};
        bool has_new_hitlog = false;
        hit_log_entry new_hitlog{};

        bool firing_now = false;

        if ( g_sdk.h.in_battle && g_sdk.cam.valid ) {
            if ( il2::safe_ptr( g_sdk.h.local_char_model ) ) {
                void* ch = g_sdk.h.local_char_model;
                if ( g_cfg.show_ammo_hud ) {
                    if ( ( now_ms - g_last_reload_check_ms ) >= 66 ) {
                        g_last_reload_check_ms = now_ms;
                        g_cached_reloading = false;
                        if ( s_c.bcm_weapon_reload >= 0 && s_c.reload_in_process && il2::g_api.object_unbox ) {
                            if ( void* wr = il2::read_field<void*>( ch, s_c.bcm_weapon_reload, nullptr ); il2::safe_ptr( wr ) ) {
                                if ( auto* o = il2::invoke_safe( s_c.reload_in_process, wr ) )
                                    g_cached_reloading = ( *reinterpret_cast<const std::uint8_t*>( il2::g_api.object_unbox( o ) ) != 0 );
                            }
                        }
                    }
                    next_reloading = g_cached_reloading;
                } else {
                    next_reloading = false;
                }

                if ( void* dm = il2::read_field<void*>( ch, s_c.bcm_data, nullptr ); il2::safe_get_class( dm ) ) {
                    if ( void* cd = il2::read_field<void*>( dm, s_c.bcd_common, nullptr ); il2::safe_get_class( cd ) ) {
                        // CommonData.IsFiring is IPrimitiveData<bool> (BoolData*), not an inline bool: the value is
                        // BoolData._value @0x18. Reading the pointer's low byte made firing_now always true, which
                        // made anti-aim bail out every tick.
                        if ( s_c.common_is_firing >= 0 ) {
                            void* fd = il2::read_field<void*>( cd, s_c.common_is_firing, nullptr );
                            firing_now = il2::safe_ptr( fd ) && il2::read_field<std::uint8_t>( fd, 0x18, 0 ) != 0;
                        }

                        if ( firing_now && !g_prev_firing && g_cfg.tracers_enabled ) {
                            il2::vec3 s_pos = g_sdk.cam.pos;
                            il2::vec3 s_dir = g_sdk.cam.fwd;
                            // PublicData.ShotPosition/ShotDirection are IPrimitiveData<Vector3> holders, not inline
                            // vectors: read them through get_Value (reading the field itself drew lines from pointer bits).
                            auto holder_vec3 = [&]( void* owner, std::int32_t off, il2::vec3& out ) -> bool {
                                void* h = off >= 0 ? il2::read_field<void*>( owner, off, nullptr ) : nullptr;
                                auto* hc = il2::safe_get_class( h );
                                if ( !hc || !il2::g_api.object_unbox ) return false;
                                auto* boxed = il2::invoke_safe( il2::find_method( hc, "get_Value", 0 ), h );
                                if ( !boxed ) return false;
                                out = *static_cast<const il2::vec3*>( il2::g_api.object_unbox( boxed ) );
                                return std::isfinite( out.x ) && std::isfinite( out.y ) && std::isfinite( out.z );
                            };
                            if ( void* pd = il2::read_field<void*>( dm, s_c.bcd_pub, nullptr ); il2::safe_get_class( pd ) ) {
                                il2::vec3 p{}, d{};
                                // Accept the shot origin only near the camera (a stale/zero value would draw a stray line).
                                if ( holder_vec3( pd, s_c.pub_shot_pos, p ) ) {
                                    const float dx = p.x - s_pos.x, dy = p.y - s_pos.y, dz = p.z - s_pos.z;
                                    if ( dx * dx + dy * dy + dz * dz < 4.0f * 4.0f ) s_pos = p;
                                }
                                if ( holder_vec3( pd, s_c.pub_shot_dir, d ) ) {
                                    const float len = std::sqrt( d.x * d.x + d.y * d.y + d.z * d.z );
                                    if ( len > 0.5f && len < 2.0f ) s_dir = { d.x / len, d.y / len, d.z / len };
                                }
                            }
                            if ( s_pos.x == g_sdk.cam.pos.x && s_pos.y == g_sdk.cam.pos.y && s_pos.z == g_sdk.cam.pos.z )
                                s_pos = { s_pos.x + s_dir.x, s_pos.y + s_dir.y, s_pos.z + s_dir.z }; // camera origin can't be projected
                            new_tracer.start = s_pos;
                            new_tracer.end = { s_pos.x + s_dir.x * 160.0f, s_pos.y + s_dir.y * 160.0f, s_pos.z + s_dir.z * 160.0f };
                            new_tracer.spawn_ms = now_ms;
                            new_tracer.duration_s = g_cfg.tracer_duration;
                            new_tracer.thickness = g_cfg.tracer_thickness;
                            std::memcpy( new_tracer.color, g_cfg.col_tracer, sizeof( new_tracer.color ) );
                            has_new_tracer = true;
                        }
                        g_prev_firing = firing_now;
                    }
                }
            }

            // HitMarker edge detection -> Hit-log
            if ( il2::safe_ptr( g_sdk.h.hit_marker_model ) && s_c.hm_has_shot >= 0 ) {
                const bool shot = il2::read_field<std::uint8_t>( g_sdk.h.hit_marker_model, s_c.hm_has_shot, 0 ) != 0;
                if ( shot && !g_prev_hitmarker ) {
                    const bool hd = ( s_c.hm_is_head >= 0 ) && il2::read_field<std::uint8_t>( g_sdk.h.hit_marker_model, s_c.hm_is_head, 0 ) != 0;
                    const bool ar = ( s_c.hm_is_armor >= 0 ) && il2::read_field<std::uint8_t>( g_sdk.h.hit_marker_model, s_c.hm_is_armor, 0 ) != 0;
                    if ( g_cfg.show_hitlog ) {
                        new_hitlog.spawn_ms = now_ms;
                        new_hitlog.is_head = hd;
                        new_hitlog.text = hd ? ( ar ? "[HIT] HEAD (ARMOR)" : "[HIT] HEADSHOT" )
                                             : ( ar ? "[HIT] BODY (ARMOR)" : "[HIT] BODY" );
                        has_new_hitlog = true;
                    }
                }
                g_prev_hitmarker = shot;
            }

            apply_recoil_and_spread( );
            apply_anti_aim( dt, firing_now );
            apply_shot_timing( firing_now );

            const bool any_aim_needed = g_cfg.vector_aim || g_cfg.silent_aim || g_cfg.safe_mode ||
                                        g_cfg.draw_target_line || g_cfg.prediction_crosshair;

            if ( any_aim_needed && !g_cfg.menu_open ) {
                const float cx = static_cast< float >( g_sdk.cam.screen_w ) * 0.5f;
                const float cy = static_cast< float >( g_sdk.cam.screen_h ) * 0.5f;

                const player_snap* best = nullptr;
                float best_score = 1e9f;
                int best_bone = B_HEAD;
                float best_sx = 0.0f, best_sy = 0.0f;

                for ( const auto& p : g_sdk.players ) {
                    if ( p.is_local || p.is_dead ) continue;
                    if ( !category_allowed_aim( p.category ) ) continue;
                    if ( g_cfg.aim_ignore_knocked && p.is_knocked ) continue;
                    if ( g_cfg.aim_ignore_vehicle && p.is_in_vehicle ) continue;
                    if ( g_cfg.aim_ignore_friends && p.is_friend ) continue;
                    if ( g_cfg.aim_vischeck && !p.is_visible ) continue;
                    if ( p.dist > g_cfg.esp_max_dist || p.dist < 0.4f ) continue;

                    const int b = pick_target_bone( p, cx, cy, now_ms );
                    const il2::vec3& tgt_pt = ( b >= 0 && b < B_COUNT ) ? p.bones[ b ] : p.head_pos;
                    float sx = 0.0f, sy = 0.0f;
                    if ( !world_to_screen( tgt_pt, sx, sy ) ) continue;

                    const float fov_d = std::hypot( sx - cx, sy - cy );
                    if ( fov_d > g_cfg.aim_fov ) continue;

                    float score = fov_d;
                    switch ( g_cfg.target_priority ) {
                    case 0: score = fov_d; break;
                    case 1: score = p.dist; break;
                    case 2: score = p.health; break;
                    case 3:
                        score = fov_d + p.dist * 0.65f + p.health * 0.35f - ( p.is_visible ? 30.0f : 0.0f );
                        break;
                    }
                    if ( score < best_score ) {
                        best_score = score;
                        best = &p;
                        best_bone = ( b >= 0 ) ? b : B_HEAD;
                        best_sx = sx;
                        best_sy = sy;
                    }
                }

                if ( !best ) {
                    if ( g_prev_target_id != 0 ) {
                        g_prev_target_id = 0;
                        g_switch_block_until_ms = now_ms + static_cast< std::uint64_t >( g_cfg.switch_delay_ms );
                    }
                    g_mouse_rem_x = g_mouse_rem_y = 0.0f;
                } else {
                    if ( g_prev_target_id != 0 && best->entity_id != g_prev_target_id ) {
                        g_prev_target_id = 0;
                        g_switch_block_until_ms = now_ms + static_cast< std::uint64_t >( g_cfg.switch_delay_ms );
                        g_mouse_rem_x = g_mouse_rem_y = 0.0f;
                    }
                    if ( now_ms >= g_switch_block_until_ms ) {
                        g_prev_target_id = best->entity_id;

                        il2::vec3 aim_pt = best->bones_valid ? best->bones[ best_bone ] : best->head_pos;
                        il2::vec3 pred_pt = apply_prediction( aim_pt, best->vel, best->dist );

                        next_has_target = true;
                        next_target_id = best->entity_id;
                        next_aim_point = aim_pt;
                        next_pred_point = pred_pt;
                        next_chosen_bone = best_bone;
                        next_target_sx = best_sx;
                        next_target_sy = best_sy;
                        next_target_on_screen = true;
                        next_pred_on_screen = world_to_screen( pred_pt, next_pred_sx, next_pred_sy );
                        if ( !next_pred_on_screen ) {
                            next_pred_sx = 0.0f;
                            next_pred_sy = 0.0f;
                        }

                        // Decide Vector vs Silent mode (Safe mode forces Silent <= 30m, Vector > 30m)
                        bool use_silent = g_cfg.silent_aim;
                        bool use_vector = g_cfg.vector_aim && key_down( g_cfg.vector_aim_key );
                        if ( g_cfg.safe_mode ) {
                            if ( best->dist <= 30.0f ) {
                                use_silent = true;
                                use_vector = false;
                            } else {
                                use_silent = false;
                                use_vector = g_cfg.vector_aim ? key_down( g_cfg.vector_aim_key ) : key_down( VK_RBUTTON );
                            }
                        }

                        const bool trigger_fire = key_down( VK_LBUTTON ) || firing_now;
                        il2::vec3 fire_pt = pred_pt;
                        if ( g_cfg.hit_chance < 99.5f && trigger_fire ) {
                            if ( ( now_ms - g_last_hit_roll_ms ) >= 120 ) {
                                g_last_hit_roll_ms = now_ms;
                                g_hit_roll_misses = ( next_rand_0_100( ) > g_cfg.hit_chance );
                            }
                            if ( g_hit_roll_misses ) {
                                fire_pt.x += g_sdk.cam.right.x * 0.65f + g_sdk.cam.up.x * 0.35f;
                                fire_pt.y += g_sdk.cam.right.y * 0.65f + g_sdk.cam.up.y * 0.35f;
                                fire_pt.z += g_sdk.cam.right.z * 0.65f + g_sdk.cam.up.z * 0.35f;
                            }
                        }

                        if ( use_silent && trigger_fire ) {
                            apply_silent_direction( g_sdk.cam.pos, fire_pt );
                            next_silent_active = true;
                        }
                        if ( use_vector && next_pred_on_screen ) {
                            float vec_sx = next_pred_sx, vec_sy = next_pred_sy;
                            if ( g_hit_roll_misses && g_cfg.hit_chance < 99.5f && trigger_fire ) {
                                float fx = 0.0f, fy = 0.0f;
                                if ( world_to_screen( fire_pt, fx, fy ) ) {
                                    vec_sx = fx;
                                    vec_sy = fy;
                                }
                            }
                            apply_vector_aim_step( g_sdk.cam.pos, fire_pt, vec_sx - cx, vec_sy - cy, dt );
                        } else {
                            g_mouse_rem_x = g_mouse_rem_y = 0.0f;
                        }
                    }
                }
            } else {
                g_mouse_rem_x = g_mouse_rem_y = 0.0f;
            }
        } else {
            g_prev_target_id = 0;
            g_mouse_rem_x = g_mouse_rem_y = 0.0f;
            g_aa_was_on = false;
            g_prev_rec_written = {};
            g_prev_spread_written[ 0 ] = g_prev_spread_written[ 1 ] = g_prev_spread_written[ 2 ] = 0.0f;
        }

        // Publish runtime state to render thread under sdk_lock()
        sdk_lock( );
        g_aim_state.has_target = next_has_target;
        g_aim_state.target_on_screen = next_target_on_screen;
        g_aim_state.pred_on_screen = next_pred_on_screen;
        g_aim_state.target_id = next_target_id;
        g_aim_state.aim_point = next_aim_point;
        g_aim_state.predicted_point = next_pred_point;
        g_aim_state.target_sx = next_target_sx;
        g_aim_state.target_sy = next_target_sy;
        g_aim_state.pred_sx = next_pred_sx;
        g_aim_state.pred_sy = next_pred_sy;
        g_aim_state.chosen_bone = next_chosen_bone;
        g_aim_state.silent_active_now = next_silent_active;
        g_aim_state.is_reloading = next_reloading;

        while ( !g_aim_state.tracers.empty( ) &&
                ( now_ms - g_aim_state.tracers.front( ).spawn_ms ) > static_cast< std::uint64_t >( g_aim_state.tracers.front( ).duration_s * 1000.0f ) ) {
            g_aim_state.tracers.pop_front( );
        }
        if ( has_new_tracer ) {
            g_aim_state.tracers.push_back( new_tracer );
            if ( g_aim_state.tracers.size( ) > 64 ) g_aim_state.tracers.pop_front( );
        }

        while ( !g_aim_state.hitlogs.empty( ) && ( now_ms - g_aim_state.hitlogs.front( ).spawn_ms ) > 4000ULL ) {
            g_aim_state.hitlogs.pop_front( );
        }
        if ( has_new_hitlog ) {
            g_aim_state.hitlogs.push_back( std::move( new_hitlog ) );
        }
        sdk_unlock( );
    }

    void aim_combat_restore_all( ) {
        restore_model_yaw( );
        if ( g_aa_was_on && il2::safe_ptr( g_sdk.h.local_char_model ) ) {
            if ( s_c.bcm_desired_yaw >= 0 ) {
                if ( void* dy = il2::read_field<void*>( g_sdk.h.local_char_model, s_c.bcm_desired_yaw, nullptr ) )
                    write_verified_aa_field( dy, g_aa_yaw_field, "System.Single", g_sdk.local.yaw ); // local.yaw is Transform.Yaw (radians)
            }
            if ( s_c.bcm_repl_look >= 0 ) {
                if ( void* rl = il2::read_field<void*>( g_sdk.h.local_char_model, s_c.bcm_repl_look, nullptr ); il2::safe_ptr( rl ) ) {
                    if ( void* vd = il2::read_field<void*>( rl, 0x10, nullptr ); il2::safe_ptr( vd ) )
                        il2::write_field( vd, 0x18, g_sdk.cam.fwd );
                }
            }
            g_aa_was_on = false;
        }
        g_aim_state = aim_runtime_state{};
    }
}
