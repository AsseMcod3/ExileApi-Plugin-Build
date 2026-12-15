// robrun_internal/features/visuals_esp.cpp
// C++23 / robrun_internal / user-mode / x64 / Windows 10-11
#include "visuals_esp.hpp"
#include "aim_combat.hpp"
#include "../core/config.hpp"
#include "../core/localization.hpp"

#include "../../VolsnapFn/overlay/imgui/imgui.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <unordered_map>
#include <vector>

namespace rr {
    namespace {
        inline ImU32 to_u32( const float c[ 4 ], float alpha_mul = 1.0f ) {
            const float a = std::clamp( c[ 3 ] * alpha_mul, 0.0f, 1.0f );
            return ImGui::ColorConvertFloat4ToU32( ImVec4( c[ 0 ], c[ 1 ], c[ 2 ], a ) );
        }

        ImU32 rarity_to_col( rarity_tier r ) {
            switch ( r ) {
            case rarity_tier::white:  return IM_COL32( 235, 235, 235, 255 );
            case rarity_tier::green:  return IM_COL32( 75, 235, 115, 255 );
            case rarity_tier::purple: return IM_COL32( 185, 85, 255, 255 );
            case rarity_tier::gold:   return IM_COL32( 255, 205, 45, 255 );
            case rarity_tier::red:    return IM_COL32( 255, 65, 70, 255 );
            default:                  return IM_COL32( 220, 220, 220, 255 );
            }
        }

        bool rarity_enabled( rarity_tier r ) {
            switch ( r ) {
            case rarity_tier::white:  return g_cfg.rarity_white;
            case rarity_tier::green:  return g_cfg.rarity_green;
            case rarity_tier::purple: return g_cfg.rarity_purple;
            case rarity_tier::gold:   return g_cfg.rarity_gold;
            case rarity_tier::red:    return g_cfg.rarity_red;
            default:                  return true;
            }
        }

        bool esp_category_enabled( entity_category c ) {
            switch ( c ) {
            case entity_category::player:   return g_cfg.esp_players;
            case entity_category::bandit:   return g_cfg.esp_bandits;
            case entity_category::cop:      return g_cfg.esp_cops;
            case entity_category::civilian: return g_cfg.esp_civilians;
            case entity_category::npc:      return g_cfg.esp_npcs;
            default:                        return false;
            }
        }

        void draw_text_outlined( ImDrawList* dl, ImVec2 pos, ImU32 col, const char* txt ) {
            const ImU32 oc = IM_COL32( 0, 0, 0, 230 );
            dl->AddText( ImVec2( pos.x - 1.0f, pos.y ), oc, txt );
            dl->AddText( ImVec2( pos.x + 1.0f, pos.y ), oc, txt );
            dl->AddText( ImVec2( pos.x, pos.y - 1.0f ), oc, txt );
            dl->AddText( ImVec2( pos.x, pos.y + 1.0f ), oc, txt );
            dl->AddText( pos, col, txt );
        }

        // Civilian = white, Cop = blue, Bandit = red; 0 means "use the configured vis/occluded color"
        ImU32 role_color( entity_category c ) {
            switch ( c ) {
            case entity_category::civilian: return IM_COL32( 245, 245, 245, 255 );
            case entity_category::cop:      return IM_COL32( 60, 140, 255, 255 );
            case entity_category::bandit:   return IM_COL32( 255, 55, 55, 255 );
            default:                        return 0;
            }
        }

        ImU32 player_color( const player_snap& p ) {
            if ( p.is_friend ) return IM_COL32( 85, 200, 255, 255 );
            if ( const ImU32 rc = role_color( p.category ) ) {
                // Behind a wall: keep the role hue but dim it
                if ( g_cfg.esp_vischeck && !p.is_visible ) return ( rc & 0x00FFFFFF ) | 0x8C000000;
                return rc;
            }
            return to_u32( ( g_cfg.esp_vischeck && !p.is_visible ) ? g_cfg.col_esp_occ : g_cfg.col_esp_vis );
        }

        void draw_weapon_icon( ImDrawList* dl, ImVec2 center, ImU32 col, const std::string& wname_raw ) {
            std::string wname = wname_raw;
            for ( char& c : wname ) c = static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) );
            // Crisp silhouette icon keyed by gun name
            const bool is_pistol = ( wname.find( "dp9" ) != std::string::npos ||
                                     wname.find( "lbr" ) != std::string::npos ||
                                     wname.find( "mc10" ) != std::string::npos );
            if ( is_pistol ) {
                dl->AddRectFilled( ImVec2( center.x - 8, center.y - 3 ), ImVec2( center.x + 8, center.y + 1 ), col, 1.0f );
                dl->AddRectFilled( ImVec2( center.x - 8, center.y + 1 ), ImVec2( center.x - 3, center.y + 7 ), col, 1.0f );
            }
            else {
                dl->AddRectFilled( ImVec2( center.x - 14, center.y - 2 ), ImVec2( center.x + 14, center.y + 2 ), col, 1.0f );
                dl->AddRectFilled( ImVec2( center.x - 13, center.y + 1 ), ImVec2( center.x - 9, center.y + 6 ), col, 1.0f );
                dl->AddRectFilled( ImVec2( center.x - 2, center.y + 2 ), ImVec2( center.x + 2, center.y + 7 ), col, 1.0f );
                dl->AddLine( ImVec2( center.x + 14, center.y ), ImVec2( center.x + 20, center.y ), col, 1.5f );
            }
        }

        // Each shape is drawn twice: a thick dark pass for the outline, then the colored pass on top
        void draw_loot_icon( ImDrawList* dl, ImVec2 c, ImU32 col, world_kind k ) {
            const ImU32 oc = IM_COL32( 0, 0, 0, 220 );
            for ( int pass = 0; pass < 2; ++pass ) {
                const ImU32 cc = pass == 0 ? oc : col;
                const float th = pass == 0 ? 3.6f : 1.6f;
                const float g = pass == 0 ? 1.0f : 0.0f; // outline grows filled shapes by 1px
                switch ( k ) {
                case world_kind::ground_loot: // diamond
                    dl->AddQuadFilled( ImVec2( c.x, c.y - 7 - g ), ImVec2( c.x + 7 + g, c.y ), ImVec2( c.x, c.y + 7 + g ), ImVec2( c.x - 7 - g, c.y ), cc );
                    break;
                case world_kind::cash: // banknote
                    dl->AddRect( ImVec2( c.x - 8, c.y - 5 ), ImVec2( c.x + 8, c.y + 5 ), cc, 1.0f, 0, th );
                    dl->AddCircle( c, 2.5f, cc, 12, th );
                    break;
                case world_kind::cargo:
                case world_kind::weapon_crate: // crate with cross
                    dl->AddRect( ImVec2( c.x - 7, c.y - 7 ), ImVec2( c.x + 7, c.y + 7 ), cc, 0.0f, 0, th );
                    dl->AddLine( ImVec2( c.x - 7, c.y - 7 ), ImVec2( c.x + 7, c.y + 7 ), cc, th );
                    dl->AddLine( ImVec2( c.x + 7, c.y - 7 ), ImVec2( c.x - 7, c.y + 7 ), cc, th );
                    break;
                case world_kind::player_bag:
                case world_kind::vehicle_trunk: // bag
                    dl->AddRect( ImVec2( c.x - 6, c.y - 3 ), ImVec2( c.x + 6, c.y + 7 ), cc, 2.0f, 0, th );
                    dl->AddRect( ImVec2( c.x - 3, c.y - 7 ), ImVec2( c.x + 3, c.y - 3 ), cc, 1.0f, 0, th );
                    break;
                case world_kind::safe_container: // safe with dial
                    dl->AddRect( ImVec2( c.x - 7, c.y - 7 ), ImVec2( c.x + 7, c.y + 7 ), cc, 1.5f, 0, th );
                    dl->AddCircle( c, 3.0f, cc, 12, th );
                    break;
                case world_kind::vehicle_car: // car body + wheels
                    dl->AddRect( ImVec2( c.x - 9, c.y - 2 ), ImVec2( c.x + 9, c.y + 4 ), cc, 1.5f, 0, th );
                    dl->AddRect( ImVec2( c.x - 5, c.y - 6 ), ImVec2( c.x + 4, c.y - 2 ), cc, 1.0f, 0, th );
                    dl->AddCircleFilled( ImVec2( c.x - 5, c.y + 5 ), 2.2f + g, cc );
                    dl->AddCircleFilled( ImVec2( c.x + 5, c.y + 5 ), 2.2f + g, cc );
                    break;
                case world_kind::vehicle_heli: // cabin + rotor
                    dl->AddCircle( ImVec2( c.x, c.y + 2 ), 4.5f, cc, 14, th );
                    dl->AddLine( ImVec2( c.x - 10, c.y - 5 ), ImVec2( c.x + 10, c.y - 5 ), cc, th );
                    dl->AddLine( ImVec2( c.x, c.y - 5 ), ImVec2( c.x, c.y - 2 ), cc, th );
                    break;
                case world_kind::door: // door + knob
                    dl->AddRect( ImVec2( c.x - 4, c.y - 8 ), ImVec2( c.x + 4, c.y + 8 ), cc, 0.0f, 0, th );
                    dl->AddCircleFilled( ImVec2( c.x + 2, c.y + 1 ), 1.2f + g, cc );
                    break;
                case world_kind::trader: // coin with $ bar
                    dl->AddCircle( c, 7.0f, cc, 16, th );
                    dl->AddLine( ImVec2( c.x, c.y - 5 ), ImVec2( c.x, c.y + 5 ), cc, th );
                    dl->AddLine( ImVec2( c.x - 3, c.y - 2 ), ImVec2( c.x + 3, c.y - 2 ), cc, th );
                    dl->AddLine( ImVec2( c.x - 3, c.y + 2 ), ImVec2( c.x + 3, c.y + 2 ), cc, th );
                    break;
                case world_kind::security_camera: // camera wedge
                    dl->AddTriangle( ImVec2( c.x - 7, c.y - 5 ), ImVec2( c.x + 7, c.y ), ImVec2( c.x - 7, c.y + 5 ), cc, th );
                    break;
                }
            }
        }

        void draw_oof_arrow_styled( ImDrawList* dl, ImVec2 center, float angle_rad, float size, ImU32 col, int style ) {
            const float ca = std::cos( angle_rad );
            const float sa = std::sin( angle_rad );
            auto rot = [&]( float lx, float ly ) -> ImVec2 {
                return ImVec2( center.x + lx * ca - ly * sa, center.y + lx * sa + ly * ca );
            };

            const ImVec2 tip  = rot( size, 0.0f );
            const ImVec2 left = rot( -size * 0.7f, -size * 0.65f );
            const ImVec2 right = rot( -size * 0.7f, size * 0.65f );
            const ImVec2 back = rot( -size * 0.35f, 0.0f );

            switch ( style ) {
            case 0: // Filled chevron
                dl->AddTriangleFilled( tip, left, back, col );
                dl->AddTriangleFilled( tip, back, right, col );
                break;
            case 1: // Filled delta triangle
                dl->AddTriangleFilled( tip, left, right, col );
                break;
            case 2: // Outlined triangle
                dl->AddTriangle( tip, left, right, col, 1.8f );
                break;
            case 3: // Diamond
                dl->AddQuadFilled( tip, rot( 0.0f, -size * 0.55f ), rot( -size, 0.0f ), rot( 0.0f, size * 0.55f ), col );
                break;
            case 4: // Chevron + center dot
                dl->AddLine( left, tip, col, 2.2f );
                dl->AddLine( tip, right, col, 2.2f );
                dl->AddCircleFilled( back, size * 0.22f, col );
                break;
            case 5: // Dual wing
                dl->AddLine( left, tip, col, 2.0f );
                dl->AddLine( tip, right, col, 2.0f );
                dl->AddLine( rot( -size * 1.1f, -size * 0.45f ), back, col, 1.6f );
                dl->AddLine( rot( -size * 1.1f, size * 0.45f ), back, col, 1.6f );
                break;
            case 6: // Curved arc indicator
            default:
                dl->AddTriangleFilled( tip, rot( 0.0f, -size * 0.4f ), rot( 0.0f, size * 0.4f ), col );
                dl->PathArcTo( center, size * 0.9f, angle_rad - 0.55f, angle_rad + 0.55f, 10 );
                dl->PathStroke( col, 0, 2.0f );
                break;
            }
        }

        // --- Particle system (6 ambient types) ---
        struct particle_t {
            float x, y, vx, vy, size, life, phase;
        };
        std::vector<particle_t> g_particles;
        int g_last_p_type = -1;

        void draw_particles( ImDrawList* dl, int w, int h, float dt ) {
            if ( !g_cfg.particles_enabled ) return;
            const std::size_t target_cnt = ( g_cfg.particles_type == 3 ) ? 75 : 95;
            if ( g_particles.size( ) != target_cnt || g_last_p_type != g_cfg.particles_type ) {
                g_last_p_type = g_cfg.particles_type;
                g_particles.clear( );
                g_particles.reserve( target_cnt );
                for ( std::size_t i = 0; i < target_cnt; ++i ) {
                    particle_t p{};
                    p.x = static_cast< float >( ( i * 197 ) % ( std::max )( 1, w ) );
                    p.y = static_cast< float >( ( i * 313 ) % ( std::max )( 1, h ) );
                    p.size = 1.8f + static_cast< float >( i % 4 );
                    p.phase = static_cast< float >( i ) * 0.37f;
                    p.life = 1.0f;
                    g_particles.push_back( p );
                }
            }

            const float t_now = static_cast< float >( GetTickCount64( ) ) * 0.001f;
            for ( std::size_t i = 0; i < g_particles.size( ); ++i ) {
                auto& p = g_particles[ i ];
                switch ( g_cfg.particles_type ) {
                case 0: // Rain
                    p.x += 110.0f * dt;
                    p.y += 680.0f * dt;
                    dl->AddLine( ImVec2( p.x, p.y ), ImVec2( p.x - 4.0f, p.y - 16.0f ), IM_COL32( 160, 205, 255, 130 ), 1.2f );
                    break;
                case 1: // Snow
                    p.x += std::sin( t_now * 1.4f + p.phase ) * 30.0f * dt;
                    p.y += 75.0f * dt;
                    dl->AddCircleFilled( ImVec2( p.x, p.y ), p.size, IM_COL32( 245, 250, 255, 175 ) );
                    break;
                case 2: // Sparks
                    p.x += std::cos( t_now * 2.5f + p.phase ) * 45.0f * dt;
                    p.y -= 130.0f * dt;
                    dl->AddCircleFilled( ImVec2( p.x, p.y ), p.size * 0.8f, IM_COL32( 255, 165, 45, 200 ) );
                    break;
                case 3: { // Matrix
                    p.y += 160.0f * dt;
                    const char sym[ 2 ] = { static_cast< char >( '0' + ( ( i + static_cast< int >( t_now * 8.0f ) ) % 10 ) ), '\0' };
                    dl->AddText( ImVec2( p.x, p.y ), IM_COL32( 40, 240, 95, 190 ), sym );
                    break;
                }
                case 4: { // Sakura petals
                    p.x += ( 45.0f + std::sin( t_now + p.phase ) * 25.0f ) * dt;
                    p.y += 55.0f * dt;
                    const float a = t_now + p.phase;
                    const float rx = p.size * 1.4f;
                    const float ry = p.size * 0.65f;
                    const float c = std::cos( a );
                    const float s = std::sin( a );
                    dl->AddQuadFilled(
                        ImVec2( p.x + rx * c, p.y + rx * s ),
                        ImVec2( p.x - ry * s, p.y + ry * c ),
                        ImVec2( p.x - rx * c, p.y - rx * s ),
                        ImVec2( p.x + ry * s, p.y - ry * c ),
                        IM_COL32( 255, 155, 195, 180 ) );
                    break;
                }
                case 5: // Fireflies
                default: {
                    p.x += std::sin( t_now * 0.8f + p.phase ) * 40.0f * dt;
                    p.y += std::cos( t_now * 0.6f + p.phase * 1.3f ) * 30.0f * dt;
                    const int a = static_cast< int >( 110.0f + 100.0f * std::sin( t_now * 2.5f + p.phase ) );
                    dl->AddCircleFilled( ImVec2( p.x, p.y ), p.size * 1.2f, IM_COL32( 175, 255, 90, std::clamp( a, 20, 230 ) ) );
                    break;
                }
                }
                if ( p.y > h + 20 ) p.y = -15.0f;
                if ( p.y < -20 ) p.y = static_cast< float >( h ) + 15.0f;
                if ( p.x > w + 20 ) p.x = -15.0f;
                if ( p.x < -20 ) p.x = static_cast< float >( w ) + 15.0f;
            }
        }

        // --- Engine-Native Chams Engine (14 Visible + 9 XQZ Materials) ---
        struct cham_backup {
            void* orig_shared_mat = nullptr;
            std::vector<void*> orig_shared_mats;
            void* applied_mat = nullptr;
            std::uint64_t last_seen_tick = 0;
        };

        struct cham_engine {
            bool inited = false;
            il2::Il2CppClass* cls_shader = nullptr;
            il2::Il2CppClass* cls_mat = nullptr;
            il2::Il2CppClass* cls_rend = nullptr;
            const il2::MethodInfo* shader_find = nullptr;
            const il2::MethodInfo* mat_ctor_shader = nullptr;
            const il2::MethodInfo* mat_get_shader = nullptr;
            const il2::MethodInfo* mat_set_color = nullptr;
            const il2::MethodInfo* mat_set_color_id = nullptr;
            const il2::MethodInfo* mat_set_int = nullptr;
            const il2::MethodInfo* mat_set_float = nullptr;
            const il2::MethodInfo* mat_set_queue = nullptr;
            const il2::MethodInfo* obj_set_hide_flags = nullptr;
            const il2::MethodInfo* shader_prop_to_id = nullptr;
            const il2::MethodInfo* rend_get_shared_mat = nullptr;
            const il2::MethodInfo* rend_set_shared_mat = nullptr;
            const il2::MethodInfo* rend_get_shared_mats = nullptr;
            const il2::MethodInfo* rend_set_shared_mats = nullptr;
            void* shader_colored = nullptr;
            void* shader_urp_unlit = nullptr;
            void* kefir_shader = nullptr; // the game's character shader (has a matcap), taken from a player's material
            void* kefir_template = nullptr; // our own copy of that player material: keeps the game's lighting setup
            const il2::MethodInfo* mat_ctor_copy = nullptr;
            void* vis_mat = nullptr;
            void* xqz_mat = nullptr;
            void* fx_mats[ 11 ]{};          // per effect type, created on first use
            std::uint64_t fx_baked[ 11 ]{}; // tint hash each matcap was baked with (0 = not baked)
            std::uint64_t fx_tint_changed_ms = 0;
            const il2::MethodInfo* tex_ctor = nullptr;
            const il2::MethodInfo* tex_load_raw = nullptr;
            const il2::MethodInfo* tex_apply = nullptr;
            const il2::MethodInfo* tex_set_wrap = nullptr;
            const il2::MethodInfo* tex_white = nullptr;
            const il2::MethodInfo* mat_set_tex = nullptr;
            const il2::MethodInfo* mat_set_float_name = nullptr;
            const il2::MethodInfo* obj_get_name = nullptr;
            il2::Il2CppClass* cls_tex2d = nullptr;
            il2::Il2CppClass* cls_byte = nullptr;
            int base_col_pid = -1;
            int col_pid = -1;
            int ztest_pid = -1;
            int zwrite_pid = -1;
            int cull_pid = -1;
            int src_blend_pid = -1;
            int dst_blend_pid = -1;
            int metallic_pid = -1;
            int smoothness_pid = -1;
            int emission_col_pid = -1;
            std::uint64_t last_cham_col_hash = 0;
            std::uint64_t last_cham_anim_ms = 0;
            std::uint64_t tick_seq = 0;
            std::unordered_map<void*, cham_backup> backups;
        } s_chams;

        void init_cham_engine( ) {
            if ( s_chams.inited ) return;
            s_chams.cls_shader = il2::find_class( "UnityEngine", "Shader" );
            s_chams.cls_mat = il2::find_class( "UnityEngine", "Material" );
            s_chams.cls_rend = il2::find_class( "UnityEngine", "Renderer" );
            if ( !s_chams.cls_shader || !s_chams.cls_mat || !s_chams.cls_rend ) return;
            s_chams.inited = true;
            s_chams.shader_find = il2::find_method( s_chams.cls_shader, "Find", 1 );
            s_chams.shader_prop_to_id = il2::find_method( s_chams.cls_shader, "PropertyToID", 1 );
            s_chams.mat_ctor_shader = il2::find_method_with_param_type( s_chams.cls_mat, ".ctor", 1, 0, "Shader" );
            s_chams.mat_ctor_copy = il2::find_method_with_param_type( s_chams.cls_mat, ".ctor", 1, 0, "Material" );
            if ( !s_chams.mat_ctor_shader )
                s_chams.mat_ctor_shader = il2::find_method( s_chams.cls_mat, ".ctor", 1 );
            s_chams.mat_get_shader = il2::find_method( s_chams.cls_mat, "get_shader", 0 );
            s_chams.mat_set_color = il2::find_method( s_chams.cls_mat, "set_color", 1 );
            s_chams.mat_set_color_id = il2::find_method( s_chams.cls_mat, "SetColorImpl", 2 );
            s_chams.mat_set_int = il2::find_method( s_chams.cls_mat, "SetIntImpl", 2 );
            s_chams.mat_set_float = il2::find_method( s_chams.cls_mat, "SetFloatImpl", 2 );
            s_chams.mat_set_queue = il2::find_method( s_chams.cls_mat, "set_renderQueue", 1 );
            if ( auto* obj_cls = il2::find_class( "UnityEngine", "Object" ) )
                s_chams.obj_set_hide_flags = il2::find_method( obj_cls, "set_hideFlags", 1 );
            s_chams.rend_get_shared_mat = il2::find_method( s_chams.cls_rend, "get_sharedMaterial", 0 );
            s_chams.rend_set_shared_mat = il2::find_method( s_chams.cls_rend, "set_sharedMaterial", 1 );
            s_chams.rend_get_shared_mats = il2::find_method( s_chams.cls_rend, "get_sharedMaterials", 0 );
            s_chams.rend_set_shared_mats = il2::find_method( s_chams.cls_rend, "set_sharedMaterials", 1 );
            if ( s_chams.shader_prop_to_id && il2::g_api.string_new && il2::g_api.object_unbox ) {
                auto prop_id = [&]( const char* pn ) -> int {
                    void* s = il2::g_api.string_new( pn );
                    void* a[ 1 ] = { s };
                    auto* o = il2::invoke_safe( s_chams.shader_prop_to_id, nullptr, a );
                    return o ? *reinterpret_cast<const int*>( il2::g_api.object_unbox( o ) ) : -1;
                };
                s_chams.base_col_pid = prop_id( "_BaseColor" );
                s_chams.col_pid = prop_id( "_Color" );
                s_chams.ztest_pid = prop_id( "_ZTest" );
                s_chams.zwrite_pid = prop_id( "_ZWrite" );
                s_chams.cull_pid = prop_id( "_Cull" );
                s_chams.src_blend_pid = prop_id( "_SrcBlend" );
                s_chams.dst_blend_pid = prop_id( "_DstBlend" );
                s_chams.metallic_pid = prop_id( "_Metallic" );
                s_chams.smoothness_pid = prop_id( "_Smoothness" );
                s_chams.emission_col_pid = prop_id( "_EmissionColor" );
            }
            if ( s_chams.shader_find && il2::g_api.string_new ) {
                auto find_sh = [&]( const char* n ) -> void* {
                    void* s = il2::g_api.string_new( n );
                    void* args[ 1 ] = { s };
                    return il2::invoke_safe( s_chams.shader_find, nullptr, args );
                };
                s_chams.shader_colored = find_sh( "Hidden/Internal-Colored" );
                if ( !s_chams.shader_colored ) s_chams.shader_colored = find_sh( "Sprites/Default" );
                if ( !s_chams.shader_colored ) s_chams.shader_colored = find_sh( "GUI/Text Shader" );
                s_chams.shader_urp_unlit = find_sh( "Universal Render Pipeline/Unlit" );
                if ( !s_chams.shader_urp_unlit ) s_chams.shader_urp_unlit = find_sh( "Unlit/Color" );
                if ( !s_chams.shader_urp_unlit ) s_chams.shader_urp_unlit = find_sh( "Sprites/Default" );
            }
            s_chams.cls_tex2d = il2::find_class( "UnityEngine", "Texture2D" );
            s_chams.cls_byte = il2::find_class( "System", "Byte" );
            if ( s_chams.cls_tex2d ) {
                s_chams.tex_ctor = il2::find_method_with_param_type( s_chams.cls_tex2d, ".ctor", 4, 2, "TextureFormat" );
                s_chams.tex_load_raw = il2::find_method_with_param_type( s_chams.cls_tex2d, "LoadRawTextureData", 1, 0, "Byte[]" );
                s_chams.tex_apply = il2::find_method( s_chams.cls_tex2d, "Apply", 0 );
                s_chams.tex_white = il2::find_method( s_chams.cls_tex2d, "get_whiteTexture", 0 );
            }
            if ( auto* tex_cls = il2::find_class( "UnityEngine", "Texture" ) )
                s_chams.tex_set_wrap = il2::find_method( tex_cls, "set_wrapMode", 1 );
            s_chams.mat_set_tex = il2::find_method_with_param_type( s_chams.cls_mat, "SetTexture", 2, 0, "String" );
            s_chams.mat_set_float_name = il2::find_method_with_param_type( s_chams.cls_mat, "SetFloat", 2, 0, "String" );
            if ( auto* obj_cls = il2::find_class( "UnityEngine", "Object" ) )
                s_chams.obj_get_name = il2::find_method( obj_cls, "get_name", 0 );
        }

        void* create_material( void* shader ) {
            if ( !shader || !s_chams.cls_mat || !il2::g_api.object_new || !s_chams.mat_ctor_shader )
                return nullptr;
            auto* mat = il2::g_api.object_new( s_chams.cls_mat );
            if ( !mat ) return nullptr;
            void* args[ 1 ] = { shader };
            il2::invoke_safe( s_chams.mat_ctor_shader, mat, args );
            if ( s_chams.obj_set_hide_flags ) {
                int hf = 61; // HideFlags.HideAndDontSave
                void* hfa[ 1 ] = { &hf };
                il2::invoke_safe( s_chams.obj_set_hide_flags, mat, hfa );
            }
            return mat;
        }

        // ---- Effect textures (128x128 RGBA, seamless) ----
        // Types: 0 Flat, 1 Mega Galaxy, 2 Damascus, 3 Damascus 2, 4 Glitter, 5 Lightning, 6 Geometric Dissolve,
        //        7 Fire Blue, 8 Fire Red, 9 Fluent, 10 X-Ray. Flat and X-Ray are solid colors (no texture).
        constexpr int k_fx_size = 128;

        float fx_hash( int x, int y, int seed ) {
            std::uint32_t h = static_cast<std::uint32_t>( x ) * 374761393u + static_cast<std::uint32_t>( y ) * 668265263u + static_cast<std::uint32_t>( seed ) * 2246822519u;
            h = ( h ^ ( h >> 13 ) ) * 1274126177u;
            return static_cast<float>( ( h ^ ( h >> 16 ) ) & 0xFFFFFF ) / 16777215.0f;
        }

        // Value noise on a lattice of `period` cells that wraps, so the texture tiles when scrolled.
        float fx_noise( float x, float y, int period, int seed ) {
            const int x0 = static_cast<int>( std::floor( x ) ), y0 = static_cast<int>( std::floor( y ) );
            const float fx = x - x0, fy = y - y0;
            const float sx = fx * fx * ( 3.0f - 2.0f * fx ), sy = fy * fy * ( 3.0f - 2.0f * fy );
            auto at = [&]( int xi, int yi ) { return fx_hash( ( ( xi % period ) + period ) % period, ( ( yi % period ) + period ) % period, seed ); };
            const float a = at( x0, y0 ), b = at( x0 + 1, y0 ), c = at( x0, y0 + 1 ), d = at( x0 + 1, y0 + 1 );
            return ( a + ( b - a ) * sx ) + ( ( c + ( d - c ) * sx ) - ( a + ( b - a ) * sx ) ) * sy;
        }

        float fx_fbm( float u, float v, int base_period, int seed ) {
            float sum = 0.0f, amp = 0.5f;
            for ( int o = 0, p = base_period; o < 4; ++o, p *= 2, amp *= 0.5f )
                sum += amp * fx_noise( u * p, v * p, p, seed + o );
            return sum / 0.9375f;
        }

        // Chams styles. 0-3 use the always-available unlit colored shader (and work through walls); 4-9 use the game's
        // character shader (lit), with the base texture carrying the chosen color, a per-style mask (metallic/smoothness)
        // and a neutral matcap for the sheen.
        enum chams_style { cs_flat, cs_glow, cs_ghost, cs_pulse, cs_matte, cs_glossy, cs_metallic, cs_chrome, cs_pearl, cs_galaxy, cs_count };
        bool style_is_lit( int s ) { return s >= cs_matte; }

        // Mask map, usual packing: R metallic, G occlusion, B detail mask, A smoothness. All-white (metallic 1) made the
        // shader drop the base color, which is why the earlier version rendered black and white.
        struct lit_style { float metallic, smoothness, matcap_strength; };
        constexpr lit_style k_lit_styles[ cs_count ] = {
            {}, {}, {}, {},
            { 0.0f, 0.15f, 0.6f },  // Matte
            { 0.0f, 0.85f, 1.5f },  // Glossy
            { 0.5f, 0.80f, 2.0f },  // Metallic
            { 0.9f, 1.00f, 3.0f },  // Chrome
            { 0.1f, 0.80f, 2.0f },  // Pearl
            { 0.0f, 1.00f, 2.5f },  // Galaxy
        };

        // Neutral matcap per lit style: a sphere the shader maps by surface normal (lighting/sheen only; color comes
        // from the base texture).
        std::vector<std::uint8_t> gen_matcap( int style ) {
            constexpr int n = k_fx_size;
            constexpr float tau = 6.2831853f;
            std::vector<std::uint8_t> px( static_cast<std::size_t>( n ) * n * 4, 255 );
            const float lx = -0.45f, ly = 0.55f, lz = 0.70f;
            const float ll = std::sqrt( lx * lx + ly * ly + lz * lz );
            for ( int y = 0; y < n; ++y ) {
                for ( int x = 0; x < n; ++x ) {
                    float nx = ( x + 0.5f ) / ( n * 0.5f ) - 1.0f, ny = ( y + 0.5f ) / ( n * 0.5f ) - 1.0f;
                    const float r2 = nx * nx + ny * ny;
                    if ( r2 > 1.0f ) { const float k = 1.0f / std::sqrt( r2 ); nx *= k; ny *= k; }
                    const float nz = std::sqrt( ( std::max )( 0.0f, 1.0f - nx * nx - ny * ny ) );
                    const float diff = ( std::max )( 0.0f, ( nx * lx + ny * ly + nz * lz ) / ll );
                    const float hz = nz * 0.85f + ( nx * lx + ny * ly ) / ll * 0.5f;
                    const float spec = std::pow( std::clamp( hz, 0.0f, 1.0f ), 40.0f );
                    const float rim = std::pow( 1.0f - nz, 2.5f );
                    float r, g, b;
                    switch ( style ) {
                    case cs_glossy: r = g = b = 0.15f + 0.35f * diff + spec * 1.2f + rim * 0.3f; break;
                    case cs_metallic: { // soft environment: bright sky above, dark ground below
                        const float env = 0.25f + 0.6f * std::clamp( ny * 0.5f + 0.5f, 0.0f, 1.0f );
                        r = g = b = env * ( 0.6f + 0.4f * diff ) + spec;
                        break;
                    }
                    case cs_chrome: { // hard horizon reflection
                        const float env = ny > 0.05f ? 0.7f + 0.3f * ny : ( ny > -0.05f ? 1.0f : 0.15f + 0.1f * ( 1.0f + ny ) );
                        r = g = b = env + spec;
                        break;
                    }
                    case cs_pearl: { // pastel iridescence toward the rim
                        const float h = rim * 3.0f + ny * 0.3f;
                        const float base = 0.55f + 0.35f * diff + spec;
                        r = base + rim * 0.5f * ( 0.5f + 0.5f * std::sin( h * tau ) );
                        g = base + rim * 0.5f * ( 0.5f + 0.5f * std::sin( h * tau + 2.094f ) );
                        b = base + rim * 0.5f * ( 0.5f + 0.5f * std::sin( h * tau + 4.188f ) );
                        break;
                    }
                    case cs_galaxy: { // nebula + stars over the base color
                        const float u = static_cast<float>( x ) / n, v = static_cast<float>( y ) / n;
                        const float neb = fx_fbm( u, v, 3, 11 ) * fx_fbm( u, v, 6, 23 );
                        const float star = fx_hash( x, y, 7 ) > 0.982f ? 0.6f + 0.4f * fx_hash( x, y, 8 ) : 0.0f;
                        r = 0.1f + neb * 0.9f + rim * 0.5f + star;
                        g = 0.05f + neb * 0.4f + rim * 0.3f + star;
                        b = 0.2f + neb * 1.0f + rim * 0.8f + star;
                        break;
                    }
                    default: r = g = b = 0.35f + 0.65f * diff; break; // Matte
                    }
                    std::uint8_t* p = &px[ ( static_cast<std::size_t>( y ) * n + x ) * 4 ];
                    p[ 0 ] = static_cast<std::uint8_t>( std::clamp( r, 0.0f, 1.0f ) * 255.0f );
                    p[ 1 ] = static_cast<std::uint8_t>( std::clamp( g, 0.0f, 1.0f ) * 255.0f );
                    p[ 2 ] = static_cast<std::uint8_t>( std::clamp( b, 0.0f, 1.0f ) * 255.0f );
                }
            }
            return px;
        }

        std::vector<std::uint8_t> solid_pixels( int size, float r, float g, float b, float a ) {
            std::vector<std::uint8_t> px( static_cast<std::size_t>( size ) * size * 4 );
            for ( std::size_t i = 0; i < px.size( ); i += 4 ) {
                px[ i ] = static_cast<std::uint8_t>( std::clamp( r, 0.0f, 1.0f ) * 255.0f );
                px[ i + 1 ] = static_cast<std::uint8_t>( std::clamp( g, 0.0f, 1.0f ) * 255.0f );
                px[ i + 2 ] = static_cast<std::uint8_t>( std::clamp( b, 0.0f, 1.0f ) * 255.0f );
                px[ i + 3 ] = static_cast<std::uint8_t>( std::clamp( a, 0.0f, 1.0f ) * 255.0f );
            }
            return px;
        }
        // Uploads RGBA pixels into a new repeat-wrapped Texture2D (no mipmaps). The pointer is used immediately to
        // assign it to a material and not kept.
        void* make_texture( const std::vector<std::uint8_t>& px, int size ) {
            auto& c = s_chams;
            if ( !c.cls_tex2d || !c.cls_byte || !c.tex_ctor || !c.tex_load_raw || !c.tex_apply ||
                 !il2::g_api.object_new || !il2::g_api.array_new ) return nullptr;
            void* tex = il2::g_api.object_new( c.cls_tex2d );
            if ( !tex ) return nullptr;
            int w = size, h = size, fmt = 4; // TextureFormat.RGBA32
            std::uint8_t mips = 0;
            void* ca[ 4 ] = { &w, &h, &fmt, &mips };
            il2::invoke_safe( c.tex_ctor, tex, ca );
            if ( c.obj_set_hide_flags ) {
                int hf = 61; // HideAndDontSave: survives unused-asset cleanup
                void* hfa[ 1 ] = { &hf };
                il2::invoke_safe( c.obj_set_hide_flags, tex, hfa );
            }
            auto* arr = il2::g_api.array_new( c.cls_byte, px.size( ) );
            if ( !arr ) return nullptr;
            std::memcpy( reinterpret_cast<std::uint8_t*>( arr ) + 0x20, px.data( ), px.size( ) );
            void* la[ 1 ] = { arr };
            il2::invoke_safe( c.tex_load_raw, tex, la );
            if ( c.tex_set_wrap ) {
                int clamp = 1; // TextureWrapMode.Clamp: a matcap must not wrap at the sphere edge
                void* wa[ 1 ] = { &clamp };
                il2::invoke_safe( c.tex_set_wrap, tex, wa );
            }
            il2::invoke_safe( c.tex_apply, tex );
            return tex;
        }

        void mat_tex( void* mat, const char* name, void* tex ) {
            if ( !s_chams.mat_set_tex || !il2::g_api.string_new ) return;
            void* a[ 2 ] = { il2::g_api.string_new( name ), tex };
            il2::invoke_safe( s_chams.mat_set_tex, mat, a );
        }

        void mat_float( void* mat, const char* name, float v ) {
            if ( !s_chams.mat_set_float_name || !il2::g_api.string_new ) return;
            void* a[ 2 ] = { il2::g_api.string_new( name ), &v };
            il2::invoke_safe( s_chams.mat_set_float_name, mat, a );
        }

        // Lit style material on the game's own character shader (Kefir/Kefir_Character_BSSDF): opaque and depth-writing.
        // Per-style mask (metallic/smoothness) and neutral matcap are set once; the color goes in via bake_style_color.
        // Normal map cleared (one material is shared by many meshes); per-character light-probe buffer off.
        // Copy of a material (Material(Material) constructor), hidden and kept across scene cleanup.
        void* copy_material( void* src ) {
            auto& c = s_chams;
            if ( !il2::safe_get_class( src ) || !c.mat_ctor_copy || !il2::g_api.object_new ) return nullptr;
            void* mat = il2::g_api.object_new( c.cls_mat );
            if ( !mat ) return nullptr;
            void* a[ 1 ] = { src };
            il2::invoke_safe( c.mat_ctor_copy, mat, a );
            if ( c.obj_set_hide_flags ) {
                int hf = 61; // HideAndDontSave
                void* hfa[ 1 ] = { &hf };
                il2::invoke_safe( c.obj_set_hide_flags, mat, hfa );
            }
            return mat;
        }

        void* create_lit_style_material( int style ) {
            auto& c = s_chams;
            if ( !c.kefir_shader ) return nullptr;
            // A copy of a real player material keeps the game's lighting (light-probe buffer etc.); the bare shader
            // with that lighting switched off rendered everything dark.
            void* mat = c.kefir_template ? copy_material( c.kefir_template ) : create_material( c.kefir_shader );
            if ( !mat ) return nullptr;
            const lit_style& ls = k_lit_styles[ style ];
            // Smoothness goes into both B and A: all styles looked identical with B = 0, so B is the channel this
            // shader reads for smoothness (A kept too in case it is the conventional one).
            if ( void* mask = make_texture( solid_pixels( 4, ls.metallic, 1.0f, ls.smoothness, ls.smoothness ), 4 ) )
                mat_tex( mat, "_MaskMap", mask );
            if ( void* mc = make_texture( gen_matcap( style ), k_fx_size ) )
                mat_tex( mat, "_MatCapMap", mc );
            mat_tex( mat, "_BumpMap", nullptr );
            mat_float( mat, "_MatCapMapSkinSmoothnessMultiplier", 1.0f );
            mat_float( mat, "_MatCapMapClothSmoothnessMultiplier", 1.0f );
            mat_float( mat, "_MatCapMapPower", 1.0f );
            mat_float( mat, "_MatCapMapStrength", ls.matcap_strength );
            return mat;
        }

        // Unlit colored style on Hidden/Internal-Colored. blend: 0 opaque, 1 additive glow, 2 see-through.
        void set_colored_style( void* mat, const il2::color_t& col, int blend, bool through_walls ) {
            if ( !il2::safe_ptr( mat ) ) return;
            auto set_f = [&]( int pid, float v ) {
                if ( pid < 0 || !s_chams.mat_set_float ) return;
                void* a[ 2 ] = { &pid, &v };
                il2::invoke_safe( s_chams.mat_set_float, mat, a );
            };
            if ( s_chams.mat_set_color ) {
                il2::color_t c = col;
                void* a[ 1 ] = { &c };
                il2::invoke_safe( s_chams.mat_set_color, mat, a );
            }
            const bool opaque = blend == 0 && col.a >= 0.99f && !through_walls;
            set_f( s_chams.src_blend_pid, opaque ? 1.0f : 5.0f );                      // One / SrcAlpha
            set_f( s_chams.dst_blend_pid, opaque ? 0.0f : ( blend == 1 ? 1.0f : 10.0f ) ); // Zero / One / OneMinusSrcAlpha
            set_f( s_chams.zwrite_pid, opaque ? 1.0f : 0.0f );
            set_f( s_chams.ztest_pid, through_walls ? 8.0f : 4.0f );                    // Always / LEqual
            set_f( s_chams.cull_pid, 2.0f );                                              // Back
            if ( s_chams.mat_set_queue ) {
                int rq = through_walls ? 4000 : ( opaque ? 2000 : 3000 );
                void* a[ 1 ] = { &rq };
                il2::invoke_safe( s_chams.mat_set_queue, mat, a );
            }
        }

        void bake_style_color( void* mat, const float col[ 3 ] ) {
            if ( void* tex = make_texture( solid_pixels( 4, col[ 0 ], col[ 1 ], col[ 2 ], 1.0f ), 4 ) )
                mat_tex( mat, "_BaseMap", tex );
        }    }

    namespace {
        void restore_single_cham( void* r, const cham_backup& bk ) {
            if ( !il2::safe_ptr( r ) || !s_chams.rend_set_shared_mat ) return;
            if ( !bk.orig_shared_mats.empty( ) && s_chams.rend_set_shared_mats && s_chams.cls_mat && il2::g_api.array_new ) {
                if ( auto* arr = il2::g_api.array_new( s_chams.cls_mat, bk.orig_shared_mats.size( ) ) ) {
                    auto* dst = reinterpret_cast<void**>( reinterpret_cast<std::uint8_t*>( arr ) + 0x20 );
                    for ( std::size_t i = 0; i < bk.orig_shared_mats.size( ); ++i )
                        dst[ i ] = bk.orig_shared_mats[ i ];
                    void* args[ 1 ] = { arr };
                    il2::invoke_safe( s_chams.rend_set_shared_mats, r, args );
                    return;
                }
            }
            if ( il2::safe_ptr( bk.orig_shared_mat ) ) {
                void* args[ 1 ] = { bk.orig_shared_mat };
                il2::invoke_safe( s_chams.rend_set_shared_mat, r, args );
            }
        }
    }

    void visuals_chams_restore_all( ) {
        if ( !s_chams.inited || !s_chams.rend_set_shared_mat ) return;
        for ( const auto& kv : s_chams.backups ) {
            restore_single_cham( kv.first, kv.second );
        }
        s_chams.backups.clear( );
    }

    void visuals_chams_tick( float ) {
        if ( !g_cfg.chams_enabled || !g_sdk.h.in_battle ) {
            if ( !s_chams.backups.empty( ) )
                visuals_chams_restore_all( );
            return;
        }

        init_cham_engine( );
        if ( !s_chams.rend_set_shared_mat || !s_chams.rend_get_shared_mat ) return;

        void* use_shader = s_chams.shader_colored ? s_chams.shader_colored : s_chams.shader_urp_unlit;
        if ( !use_shader ) return;
        if ( !s_chams.vis_mat ) s_chams.vis_mat = create_material( use_shader );
        if ( !s_chams.xqz_mat ) s_chams.xqz_mat = create_material( use_shader );

        const int style = std::clamp( g_cfg.chams_vis_mat, 0, cs_count - 1 );
        const std::uint64_t now_ms = GetTickCount64( );
        const float* vc = g_cfg.col_chams_vis;
        const float* ic = g_cfg.col_chams_xqz;

        // Visible material: the unlit colored material for Flat/Glow/Ghost/Pulse, a lit material for the others
        // (falls back to Flat until the game's character shader has been seen on a player).
        void* vis_target = s_chams.vis_mat;
        if ( style_is_lit( style ) && s_chams.kefir_shader ) {
            if ( !s_chams.fx_mats[ style ] ) s_chams.fx_mats[ style ] = create_lit_style_material( style );
            if ( void* m = s_chams.fx_mats[ style ] ) {
                vis_target = m;
                // Re-bake the color, debounced so dragging the color picker doesn't make a texture per frame.
                std::uint64_t th = 1469598103934665603ULL;
                for ( int i = 0; i < 3; ++i ) th = ( th ^ static_cast<std::uint64_t>( vc[ i ] * 255.0f ) ) * 1099511628211ULL;
                static std::uint64_t s_seen_tint = 0;
                if ( th != s_seen_tint ) { s_seen_tint = th; s_chams.fx_tint_changed_ms = now_ms; }
                if ( s_chams.fx_baked[ style ] != th && ( s_chams.fx_baked[ style ] == 0 || now_ms - s_chams.fx_tint_changed_ms >= 250 ) ) {
                    bake_style_color( m, vc );
                    s_chams.fx_baked[ style ] = th;
                }
            }
        }

        const bool pulsing = style == cs_pulse;
        std::uint64_t ch = 14695981039346656037ULL;
        auto mix = [&]( const void* p, std::size_t n ) {
            const auto* b = static_cast<const std::uint8_t*>( p );
            for ( std::size_t i = 0; i < n; ++i ) { ch ^= b[ i ]; ch *= 1099511628211ULL; }
        };
        mix( g_cfg.col_chams_vis, sizeof( g_cfg.col_chams_vis ) );
        mix( g_cfg.col_chams_xqz, sizeof( g_cfg.col_chams_xqz ) );
        mix( &style, sizeof( style ) );
        mix( &vis_target, sizeof( vis_target ) );
        mix( &g_cfg.chams_xqz, sizeof( g_cfg.chams_xqz ) );

        if ( ch != s_chams.last_cham_col_hash || ( pulsing && ( now_ms - s_chams.last_cham_anim_ms ) >= 40 ) ) {
            s_chams.last_cham_col_hash = ch;
            s_chams.last_cham_anim_ms = now_ms;
            const float t_sec = static_cast<float>( now_ms % 1000000 ) * 0.001f;
            const float wave = 0.5f + 0.5f * std::sin( t_sec * 1.4f * 6.2831853f ); // 1.4 Hz breathing
            const float k = pulsing ? 0.25f + 0.75f * wave : 1.0f;
            // Blend per unlit style; lit styles show as Ghost behind walls.
            const int blend = style == cs_glow ? 1 : ( style == cs_ghost ? 2 : 0 );
            const int wall_blend = style_is_lit( style ) ? 2 : ( blend == 0 ? 2 : blend );
            if ( vis_target == s_chams.vis_mat ) {
                // Flat/Pulse solid, Glow boosted additive, Ghost faint; the color's own alpha only matters behind walls.
                const float boost = style == cs_glow ? 1.6f : 1.0f;
                const float a = style == cs_ghost ? 0.3f : ( pulsing ? 0.55f + 0.45f * wave : 1.0f );
                set_colored_style( s_chams.vis_mat, { vc[ 0 ] * k * boost, vc[ 1 ] * k * boost, vc[ 2 ] * k * boost, a },
                                   style_is_lit( style ) ? 0 : ( pulsing ? 2 : blend ), false );
            }
            const float wa = wall_blend == 2 ? ( std::min )( ic[ 3 ], 0.6f ) : ic[ 3 ];
            set_colored_style( s_chams.xqz_mat, { ic[ 0 ] * k, ic[ 1 ] * k, ic[ 2 ] * k, wa }, wall_blend, true );
        }
        ++s_chams.tick_seq;
        for ( const auto& p : g_sdk.players ) {
            if ( p.is_dead ) continue;
            if ( p.is_local && !g_cfg.chams_self ) continue;
            if ( !p.is_local && p.is_friend ) continue;
            if ( !p.is_local && !esp_category_enabled( p.category ) ) continue;

            const bool use_xqz = !p.is_local && g_cfg.chams_xqz && !p.is_visible;
            void* target_mat = use_xqz ? s_chams.xqz_mat : vis_target;
            if ( !target_mat ) continue;

            for ( void* r : p.renderers ) {
                if ( !il2::safe_ptr( r ) ) continue;
                auto& bk = s_chams.backups[ r ];
                bk.last_seen_tick = s_chams.tick_seq;
                if ( !bk.orig_shared_mat ) {
                    bk.orig_shared_mat = il2::invoke_safe( s_chams.rend_get_shared_mat, r );
                    if ( !s_chams.kefir_shader && s_chams.mat_get_shader && s_chams.obj_get_name && il2::safe_get_class( bk.orig_shared_mat ) ) {
                        void* sh = il2::invoke_safe( s_chams.mat_get_shader, bk.orig_shared_mat );
                        const std::string sn = il2::safe_get_class( sh ) ? il2::read_cs_string( il2::invoke_safe( s_chams.obj_get_name, sh ) ) : std::string( );
                        if ( sn.find( "Kefir_Character" ) != std::string::npos ) {
                            s_chams.kefir_shader = sh;
                            s_chams.kefir_template = copy_material( bk.orig_shared_mat ); // copied now, while it is alive
                        }
                    }
                    if ( s_chams.rend_get_shared_mats ) {
                        if ( auto* arr = il2::invoke_safe( s_chams.rend_get_shared_mats, r ) )
                            il2::read_cs_array_ptrs( arr, bk.orig_shared_mats );
                    }
                }
                if ( bk.applied_mat != target_mat ) {
                    if ( !bk.orig_shared_mats.empty( ) && s_chams.rend_set_shared_mats && s_chams.cls_mat && il2::g_api.array_new ) {
                        if ( auto* arr = il2::g_api.array_new( s_chams.cls_mat, bk.orig_shared_mats.size( ) ) ) {
                            auto* dst = reinterpret_cast<void**>( reinterpret_cast<std::uint8_t*>( arr ) + 0x20 );
                            for ( std::size_t i = 0; i < bk.orig_shared_mats.size( ); ++i )
                                dst[ i ] = target_mat;
                            void* args[ 1 ] = { arr };
                            il2::invoke_safe( s_chams.rend_set_shared_mats, r, args );
                        }
                    } else {
                        void* args[ 1 ] = { target_mat };
                        il2::invoke_safe( s_chams.rend_set_shared_mat, r, args );
                    }
                    bk.applied_mat = target_mat;
                }
            }
        }

        // Restore any renderer no longer in the active chams set (e.g. toggled chams_self / category off or player died)
        for ( auto it = s_chams.backups.begin( ); it != s_chams.backups.end( ); ) {
            if ( it->second.last_seen_tick != s_chams.tick_seq ) {
                restore_single_cham( it->first, it->second );
                it = s_chams.backups.erase( it );
            } else {
                ++it;
            }
        }
    }

    static void visuals_esp_render_impl( float dt );

    void visuals_esp_render( float dt ) {
        // Thick ESP font is Fonts[1] (loaded in dx11_hook); falls back to the default font if missing
        auto& fonts = ImGui::GetIO( ).Fonts->Fonts;
        ImFont* esp_font = fonts.Size > 1 ? fonts[ 1 ] : nullptr;
        if ( esp_font ) ImGui::PushFont( esp_font );
        visuals_esp_render_impl( dt );
        if ( esp_font ) ImGui::PopFont( );
    }

    static void visuals_esp_render_impl( float dt ) {
        ImDrawList* dl = ImGui::GetBackgroundDrawList( );
        const int sw = g_sdk.cam.screen_w;
        const int sh = g_sdk.cam.screen_h;
        const float cx = static_cast< float >( sw ) * 0.5f;
        const float cy = static_cast< float >( sh ) * 0.5f;
        const std::uint64_t now_ms = GetTickCount64( );

        // 0. Combat Mode indicator (menu_ui.cpp draws unified Watermark + Hitlog + HUD)
        if ( g_cfg.combat_mode ) {
            const char* cm = tr( "[БОЕВОЙ РЕЖИМ]", "[COMBAT MODE]" );
            const ImVec2 ts = ImGui::CalcTextSize( cm );
            dl->AddRectFilled( ImVec2( cx - ts.x * 0.5f - 10, 12 ), ImVec2( cx + ts.x * 0.5f + 10, 32 ), IM_COL32( 165, 35, 35, 215 ), 4.0f );
            draw_text_outlined( dl, ImVec2( cx - ts.x * 0.5f, 15 ), IM_COL32( 255, 240, 240, 255 ), cm );
        }

        // Particles overlay (66)
        draw_particles( dl, sw, sh, dt );

        // 1. FOV circle (15), target line (16), prediction crosshair (17), custom crosshair (65)
        if ( g_cfg.draw_fov_circle && ( g_cfg.vector_aim || g_cfg.silent_aim || g_cfg.safe_mode ) ) {
            dl->AddCircle( ImVec2( cx, cy ), g_cfg.aim_fov, to_u32( g_cfg.col_fov ), 64, 1.3f );
        }
        if ( g_aim_state.has_target ) {
            if ( g_cfg.draw_target_line && g_aim_state.target_on_screen ) {
                dl->AddLine( ImVec2( cx, cy ), ImVec2( g_aim_state.target_sx, g_aim_state.target_sy ),
                             to_u32( g_cfg.col_target_line ), 1.4f );
            }
            if ( g_cfg.prediction_crosshair && g_aim_state.pred_on_screen ) {
                const float px = g_aim_state.pred_sx, py = g_aim_state.pred_sy;
                dl->AddCircle( ImVec2( px, py ), 5.5f, IM_COL32( 255, 225, 55, 240 ), 16, 1.5f );
                dl->AddLine( ImVec2( px - 7, py ), ImVec2( px + 7, py ), IM_COL32( 255, 225, 55, 220 ), 1.2f );
                dl->AddLine( ImVec2( px, py - 7 ), ImVec2( px, py + 7 ), IM_COL32( 255, 225, 55, 220 ), 1.2f );
            }
        }

        if ( g_cfg.custom_crosshair ) {
            const ImU32 cc = to_u32( g_cfg.col_crosshair );
            const float sz = g_cfg.crosshair_size;
            const float g = g_cfg.crosshair_gap;
            const float th = g_cfg.crosshair_thick;
            switch ( g_cfg.crosshair_style ) {
            case 0: // Cross
                dl->AddLine( ImVec2( cx - g - sz, cy ), ImVec2( cx - g, cy ), cc, th );
                dl->AddLine( ImVec2( cx + g, cy ), ImVec2( cx + g + sz, cy ), cc, th );
                dl->AddLine( ImVec2( cx, cy - g - sz ), ImVec2( cx, cy - g ), cc, th );
                dl->AddLine( ImVec2( cx, cy + g ), ImVec2( cx, cy + g + sz ), cc, th );
                break;
            case 1: // Circle + dot
                dl->AddCircle( ImVec2( cx, cy ), sz + g * 0.5f, cc, 24, th );
                dl->AddCircleFilled( ImVec2( cx, cy ), ( std::max )( 1.5f, th ), cc );
                break;
            case 2: // T-Shape
                dl->AddLine( ImVec2( cx - g - sz, cy ), ImVec2( cx - g, cy ), cc, th );
                dl->AddLine( ImVec2( cx + g, cy ), ImVec2( cx + g + sz, cy ), cc, th );
                dl->AddLine( ImVec2( cx, cy + g ), ImVec2( cx, cy + g + sz ), cc, th );
                break;
            case 3: // Chevron
                dl->AddLine( ImVec2( cx - sz, cy + sz * 0.7f ), ImVec2( cx, cy ), cc, th );
                dl->AddLine( ImVec2( cx, cy ), ImVec2( cx + sz, cy + sz * 0.7f ), cc, th );
                break;
            }
        }

        if ( !g_sdk.h.in_battle || !g_sdk.cam.valid ) return;

        // 2. Bullet tracers (67)
        if ( g_cfg.tracers_enabled ) {
            for ( const auto& b : g_aim_state.tracers ) {
                float sx0 = 0, sy0 = 0, sx1 = 0, sy1 = 0;
                if ( world_to_screen( b.start, sx0, sy0 ) && world_to_screen( b.end, sx1, sy1 ) ) {
                    const float age = static_cast< float >( now_ms - b.spawn_ms ) * 0.001f;
                    const float alpha = 1.0f - std::clamp( age / ( std::max )( 0.1f, b.duration_s ), 0.0f, 1.0f );
                    dl->AddLine( ImVec2( sx0, sy0 ), ImVec2( sx1, sy1 ), to_u32( b.color, alpha ), b.thickness );
                }
            }
        }

        // 3. World & Loot ESP (39-51) — suppressed when Combat Mode is active or all world toggles are off
        const bool any_world_esp = g_cfg.world_loot || g_cfg.world_cash || g_cfg.world_cargo ||
            g_cfg.world_bags_trunks || g_cfg.world_weapon_crates || g_cfg.world_safes ||
            g_cfg.world_locked_safes || g_cfg.world_vehicles || g_cfg.world_doors ||
            g_cfg.world_traders || g_cfg.world_cameras;
        if ( !g_cfg.combat_mode && any_world_esp ) {
            for ( const auto& w : g_sdk.world ) {
                if ( w.dist > g_cfg.world_max_dist ) continue;

                const float* col_ptr = g_cfg.col_world_loot;
                bool show = false;
                switch ( w.kind ) {
                case world_kind::ground_loot:
                    show = g_cfg.world_loot && rarity_enabled( w.rarity ) && w.price >= g_cfg.loot_min_price;
                    col_ptr = g_cfg.col_world_loot;
                    break;
                case world_kind::cash:
                    show = g_cfg.world_cash;
                    col_ptr = g_cfg.col_world_cash;
                    break;
                case world_kind::cargo:
                    show = g_cfg.world_cargo;
                    col_ptr = g_cfg.col_world_cargo;
                    break;
                case world_kind::player_bag:
                case world_kind::vehicle_trunk:
                    show = g_cfg.world_bags_trunks;
                    col_ptr = g_cfg.col_world_bag;
                    break;
                case world_kind::weapon_crate:
                    show = g_cfg.world_weapon_crates;
                    col_ptr = g_cfg.col_world_crate;
                    break;
                case world_kind::safe_container:
                    show = w.locked ? g_cfg.world_locked_safes : g_cfg.world_safes;
                    col_ptr = g_cfg.col_world_safe;
                    break;
                case world_kind::vehicle_car:
                case world_kind::vehicle_heli:
                    show = g_cfg.world_vehicles;
                    col_ptr = g_cfg.col_world_veh;
                    break;
                case world_kind::door:
                    show = g_cfg.world_doors;
                    col_ptr = g_cfg.col_world_door;
                    break;
                case world_kind::trader:
                    show = g_cfg.world_traders;
                    col_ptr = g_cfg.col_world_trader;
                    break;
                case world_kind::security_camera:
                    if ( w.broken && g_cfg.world_hide_broken_cam ) continue;
                    show = g_cfg.world_cameras;
                    col_ptr = w.broken ? g_cfg.col_world_cam_broken : g_cfg.col_world_cam_ok;
                    break;
                }
                if ( !show || w.empty ) continue;
                // Loot Style: 0 = Off, 1 = Text, 2 = Icon + Text
                if ( w.kind == world_kind::ground_loot && g_cfg.world_loot_mode == 0 ) continue;

                float sx = 0, sy = 0;
                if ( !world_to_screen( w.pos, sx, sy ) ) continue;

                ImU32 col = ( w.kind == world_kind::ground_loot && w.rarity > rarity_tier::white )
                    ? rarity_to_col( w.rarity )
                    : to_u32( col_ptr );

                if ( w.kind != world_kind::ground_loot || g_cfg.world_loot_mode >= 2 )
                    draw_loot_icon( dl, ImVec2( sx, sy - 12.0f ), col, w.kind );

                char buf[ 96 ]{};
                std::snprintf( buf, sizeof( buf ), "%s [%.0fm]", w.label.c_str( ), w.dist );
                const ImVec2 ts = ImGui::CalcTextSize( buf );
                draw_text_outlined( dl, ImVec2( sx - ts.x * 0.5f, sy ), col, buf );
            }
        }

        // 4. Player / NPC ESP (26-37)
        if ( g_cfg.esp_enabled ) {
            static constexpr int k_skel_pairs[][ 2 ] = {
                { B_HEAD, B_NECK }, { B_NECK, B_CHEST }, { B_CHEST, B_SPINE_MID }, { B_SPINE_MID, B_PELVIS },
                { B_CHEST, B_L_SHOULD }, { B_L_SHOULD, B_L_ELBOW }, { B_L_ELBOW, B_L_HAND },
                { B_CHEST, B_R_SHOULD }, { B_R_SHOULD, B_R_ELBOW }, { B_R_ELBOW, B_R_HAND },
                { B_PELVIS, B_L_HIP }, { B_L_HIP, B_L_KNEE }, { B_L_KNEE, B_L_FOOT },
                { B_PELVIS, B_R_HIP }, { B_R_HIP, B_R_KNEE }, { B_R_KNEE, B_R_FOOT }
            };

            for ( const auto& p : g_sdk.players ) {
                if ( p.is_local || p.is_dead ) continue;
                if ( p.dist > g_cfg.esp_max_dist ) continue;
                if ( g_cfg.esp_hide_knocked && p.is_knocked ) continue;
                if ( !esp_category_enabled( p.category ) ) continue;

                float fx = 0, fy = 0, hx = 0, hy = 0;
                const bool feet_on = world_to_screen( p.pos, fx, fy );
                il2::vec3 head_top = { p.head_pos.x, p.head_pos.y + 0.18f, p.head_pos.z };
                const bool head_on = world_to_screen( head_top, hx, hy );

                const ImU32 box_col = player_color( p );

                // Offscreen arrows (37): treat player as on-screen if either feet or head projects near viewport
                const bool feet_vis = feet_on && fx >= -80.0f && fx <= static_cast< float >( sw ) + 80.0f &&
                    fy >= -80.0f && fy <= static_cast< float >( sh ) + 80.0f;
                const bool head_vis = head_on && hx >= -80.0f && hx <= static_cast< float >( sw ) + 80.0f &&
                    hy >= -80.0f && hy <= static_cast< float >( sh ) + 80.0f;
                const bool on_screen = feet_vis || head_vis;

                if ( !on_screen && g_cfg.oof_arrows ) {
                    const float dx = p.pos.x - g_sdk.cam.pos.x;
                    const float dz = p.pos.z - g_sdk.cam.pos.z;
                    const float right_dot = dx * g_sdk.cam.right.x + dz * g_sdk.cam.right.z;
                    const float fwd_dot   = dx * g_sdk.cam.fwd.x   + dz * g_sdk.cam.fwd.z;
                    const float ang = std::atan2( right_dot, fwd_dot ) - 1.5707963f;
                    const ImVec2 arrow_pos( cx + std::cos( ang ) * g_cfg.oof_radius, cy + std::sin( ang ) * g_cfg.oof_radius );
                    draw_oof_arrow_styled( dl, arrow_pos, ang, g_cfg.oof_size, box_col, g_cfg.oof_style );
                    continue;
                }

                if ( !on_screen || ( !feet_on && !head_on ) ) continue;
                if ( !feet_on ) { fx = hx; fy = static_cast< float >( sh ) + 20.0f; }
                if ( !head_on ) { hx = fx; hy = -20.0f; }
                const float bh = ( std::max )( 16.0f, fy - hy );
                const float bw = bh * 0.56f;
                const float x0 = fx - bw * 0.5f;
                const float y0 = hy;
                const float x1 = x0 + bw;
                const float y1 = fy;

                // Box (28)
                if ( g_cfg.box_style == 1 ) {
                    dl->AddRect( ImVec2( x0 - 1, y0 - 1 ), ImVec2( x1 + 1, y1 + 1 ), IM_COL32( 0, 0, 0, 190 ), 0.0f, 0, 1.0f );
                    dl->AddRect( ImVec2( x0, y0 ), ImVec2( x1, y1 ), box_col, 0.0f, 0, 1.3f );
                }
                else if ( g_cfg.box_style == 2 ) {
                    const float cl = bw * 0.28f;
                    auto corner = [&]( ImVec2 a, ImVec2 b, ImVec2 c ) {
                        dl->AddLine( a, b, box_col, 1.5f );
                        dl->AddLine( a, c, box_col, 1.5f );
                    };
                    corner( ImVec2( x0, y0 ), ImVec2( x0 + cl, y0 ), ImVec2( x0, y0 + cl ) );
                    corner( ImVec2( x1, y0 ), ImVec2( x1 - cl, y0 ), ImVec2( x1, y0 + cl ) );
                    corner( ImVec2( x0, y1 ), ImVec2( x0 + cl, y1 ), ImVec2( x0, y1 - cl ) );
                    corner( ImVec2( x1, y1 ), ImVec2( x1 - cl, y1 ), ImVec2( x1, y1 - cl ) );
                }
                else if ( g_cfg.box_style == 3 ) {
                    dl->AddRectFilled( ImVec2( x0, y0 ), ImVec2( x1, y1 ), ( box_col & 0x00FFFFFF ) | 0x2E000000 );
                    dl->AddRect( ImVec2( x0, y0 ), ImVec2( x1, y1 ), box_col, 0.0f, 0, 1.2f );
                }

                // Skeleton (29) — project each of the 17 bones once per player
                if ( g_cfg.skeleton_esp && p.bones_valid ) {
                    const float fade = g_cfg.skeleton_fade
                        ? std::clamp( 1.0f - ( p.dist / ( std::max )( 50.0f, g_cfg.esp_max_dist ) ) * 0.7f, 0.2f, 1.0f )
                        : 1.0f;
                    const ImU32 scol = to_u32( g_cfg.col_skeleton, fade );
                    ImVec2 b2d[ B_COUNT ]{};
                    bool bok[ B_COUNT ]{};
                    for ( int b = 0; b < B_COUNT; ++b ) {
                        bok[ b ] = world_to_screen( p.bones[ b ], b2d[ b ].x, b2d[ b ].y );
                    }
                    for ( const auto& pr : k_skel_pairs ) {
                        if ( bok[ pr[ 0 ] ] && bok[ pr[ 1 ] ] ) {
                            dl->AddLine( b2d[ pr[ 0 ] ], b2d[ pr[ 1 ] ], scol, g_cfg.skeleton_thickness );
                        }
                    }
                    if ( g_cfg.skeleton_head_circle && bok[ B_HEAD ] ) {
                        const float r = std::clamp( bh * 0.085f, 3.0f, 22.0f );
                        dl->AddCircle( b2d[ B_HEAD ], r, scol, 20, g_cfg.skeleton_thickness );
                    }
                }

                // Health & Armor bars (34)
                if ( g_cfg.esp_health_bar ) {
                    const float hp_pct = std::clamp( p.health / ( std::max )( 1.0f, p.max_health ), 0.0f, 1.0f );
                    const ImU32 hcol = IM_COL32( static_cast< int >( ( 1.0f - hp_pct ) * 255 ), static_cast< int >( hp_pct * 255 ), 55, 255 );
                    dl->AddRectFilled( ImVec2( x0 - 6, y0 - 1 ), ImVec2( x0 - 2, y1 + 1 ), IM_COL32( 0, 0, 0, 190 ) );
                    dl->AddRectFilled( ImVec2( x0 - 5, y1 - bh * hp_pct ), ImVec2( x0 - 3, y1 ), hcol );
                }
                if ( g_cfg.esp_armor_bar && p.has_armor ) {
                    dl->AddRectFilled( ImVec2( x0 - 10, y0 ), ImVec2( x0 - 8, y1 ), IM_COL32( 70, 165, 255, 255 ) );
                }

                // Snaplines (36)
                if ( g_cfg.snapline_mode > 0 ) {
                    ImVec2 origin( cx, static_cast< float >( sh ) );
                    if ( g_cfg.snapline_mode == 2 ) origin = ImVec2( cx, cy );
                    else if ( g_cfg.snapline_mode == 3 ) origin = ImVec2( cx, 0.0f );
                    dl->AddLine( origin, ImVec2( fx, fy ), box_col, 1.1f );
                }

                // Name + Distance (32) + Knocked (35) + Weapon (33)
                float top_y = y0 - 15.0f;
                if ( g_cfg.esp_name_dist ) {
                    char nb[ 80 ]{};
                    const char* lbl = !p.name.empty( ) ? p.name.c_str( )
                        : ( p.category == entity_category::cop ? "Cop"
                        : p.category == entity_category::bandit ? "Bandit"
                        : p.category == entity_category::civilian ? "Civilian"
                        : p.category == entity_category::npc ? "NPC" : "Player" );
                    std::snprintf( nb, sizeof( nb ), p.is_friend ? "[ALLY] %s [%.0fm]" : "%s [%.0fm]", lbl, p.dist );
                    const ImVec2 ts = ImGui::CalcTextSize( nb );
                    draw_text_outlined( dl, ImVec2( fx - ts.x * 0.5f, top_y ), box_col, nb );
                    top_y -= 13.0f;
                }
                if ( g_cfg.esp_knocked_status && p.is_knocked ) {
                    const char* kt = tr( "НОКНУТ", "KNOCKED" );
                    const ImVec2 ts = ImGui::CalcTextSize( kt );
                    draw_text_outlined( dl, ImVec2( fx - ts.x * 0.5f, top_y ), IM_COL32( 255, 195, 35, 255 ), kt );
                }

                if ( g_cfg.esp_weapon_mode > 0 && !p.weapon_name.empty( ) ) {
                    if ( g_cfg.esp_weapon_mode == 1 ) {
                        const ImVec2 ts = ImGui::CalcTextSize( p.weapon_name.c_str( ) );
                        draw_text_outlined( dl, ImVec2( fx - ts.x * 0.5f, y1 + 3.0f ), IM_COL32( 235, 235, 245, 240 ), p.weapon_name.c_str( ) );
                    }
                    else {
                        draw_weapon_icon( dl, ImVec2( fx, y1 + 9.0f ), IM_COL32( 235, 235, 245, 240 ), p.weapon_name );
                    }
                }
            }
        }

        // 5. Draggable 2D Radar (38)
        if ( g_cfg.radar_enabled ) {
            if ( g_cfg.radar_pos_x < 0.0f )
                g_cfg.radar_pos_x = static_cast< float >( sw ) - g_cfg.radar_size - 20.0f;

            static float s_last_cfg_rx = -9999.0f;
            static float s_last_cfg_ry = -9999.0f;
            const bool cfg_moved = std::fabs( g_cfg.radar_pos_x - s_last_cfg_rx ) > 0.5f ||
                                   std::fabs( g_cfg.radar_pos_y - s_last_cfg_ry ) > 0.5f;
            ImGui::SetNextWindowPos( ImVec2( g_cfg.radar_pos_x, g_cfg.radar_pos_y ),
                                     cfg_moved ? ImGuiCond_Always : ImGuiCond_FirstUseEver );
            ImGui::SetNextWindowSize( ImVec2( g_cfg.radar_size, g_cfg.radar_size ), ImGuiCond_Always );
            ImGui::SetNextWindowBgAlpha( g_cfg.radar_alpha );

            ImGuiWindowFlags rflags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings;
            if ( !g_cfg.menu_open ) rflags |= ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoInputs;

            if ( ImGui::Begin( "##Radar2D", nullptr, rflags ) ) {
                const ImVec2 wp = ImGui::GetWindowPos( );
                const ImVec2 ws = ImGui::GetWindowSize( );
                if ( g_cfg.menu_open ) {
                    g_cfg.radar_pos_x = wp.x;
                    g_cfg.radar_pos_y = wp.y;
                }
                s_last_cfg_rx = g_cfg.radar_pos_x;
                s_last_cfg_ry = g_cfg.radar_pos_y;

                ImDrawList* rdl = ImGui::GetWindowDrawList( );
                const ImVec2 rc( wp.x + ws.x * 0.5f, wp.y + ws.y * 0.5f );
                const float half = ws.x * 0.5f - 4.0f;

                if ( g_cfg.radar_axes ) {
                    rdl->AddLine( ImVec2( wp.x, rc.y ), ImVec2( wp.x + ws.x, rc.y ), IM_COL32( 255, 255, 255, 45 ) );
                    rdl->AddLine( ImVec2( rc.x, wp.y ), ImVec2( rc.x, wp.y + ws.y ), IM_COL32( 255, 255, 255, 45 ) );
                    rdl->AddCircle( rc, half * 0.5f, IM_COL32( 255, 255, 255, 30 ) );
                }
                rdl->AddCircleFilled( rc, 3.0f, IM_COL32( 95, 200, 255, 255 ) );

                for ( const auto& p : g_sdk.players ) {
                    if ( p.is_local || p.is_dead ) continue;
                    if ( g_cfg.radar_players_only && p.category != entity_category::player &&
                         p.category != entity_category::bandit && p.category != entity_category::cop ) continue;

                    const float dx = p.pos.x - g_sdk.cam.pos.x;
                    const float dz = p.pos.z - g_sdk.cam.pos.z;
                    const float lx = dx * g_sdk.cam.right.x + dz * g_sdk.cam.right.z;
                    const float lz = dx * g_sdk.cam.fwd.x   + dz * g_sdk.cam.fwd.z;
                    const float scale = half / ( std::max )( 10.0f, g_cfg.radar_range_m );
                    float px = std::clamp( rc.x + lx * scale, wp.x + 4.0f, wp.x + ws.x - 4.0f );
                    float py = std::clamp( rc.y - lz * scale, wp.y + 4.0f, wp.y + ws.y - 4.0f );
                    const ImU32 bcol = player_color( p );
                    rdl->AddCircleFilled( ImVec2( px, py ), 3.3f, bcol );
                }
            }
            ImGui::End( );
        }
    }
}
