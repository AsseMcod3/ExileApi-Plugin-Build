// robrun_internal/core/menu_ui.cpp
// C++23 / robrun_internal / user-mode / x64 / Windows 10-11
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "menu_ui.hpp"
#include "config.hpp"
#include "dx11_hook.hpp"
#include "localization.hpp"
#include "obf_str.hpp"
#include "../game/robrun_sdk.hpp"
#include "../features/aim_combat.hpp"
#include "../features/world_cosmetics.hpp"

#include "../../VolsnapFn/overlay/imgui/imgui.h"
#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

namespace rr {
    namespace {
        // NL-inspired muted navy palette with a violet accent.
        constexpr ImU32 k_col_bg_win      = IM_COL32( 14, 16, 22, 252 );
        constexpr ImU32 k_col_bg_sidebar  = IM_COL32( 10, 12, 17, 255 );
        constexpr ImU32 k_col_bg_card     = IM_COL32( 16, 18, 25, 255 );
        constexpr ImU32 k_col_bg_card_hdr = IM_COL32( 19, 21, 29, 255 );
        constexpr ImU32 k_col_bg_frame    = IM_COL32( 23, 26, 36, 255 );
        constexpr ImU32 k_col_bg_pill     = IM_COL32( 19, 21, 29, 255 );
        constexpr ImU32 k_col_border      = IM_COL32( 30, 33, 46, 255 );
        constexpr ImU32 k_col_divider     = IM_COL32( 23, 25, 36, 255 );
        constexpr ImU32 k_col_accent      = IM_COL32( 139, 124, 230, 255 );
        constexpr ImU32 k_col_accent_hi   = IM_COL32( 176, 164, 245, 255 );
        constexpr ImU32 k_col_accent_dim  = IM_COL32( 139, 124, 230, 28 );
        constexpr ImU32 k_col_text_bright = IM_COL32( 234, 236, 244, 255 );
        constexpr ImU32 k_col_text_muted  = IM_COL32( 118, 122, 140, 255 );
        constexpr ImU32 k_col_switch_off  = IM_COL32( 40, 43, 58, 255 );
        constexpr ImU32 k_col_thumb_off   = IM_COL32( 136, 140, 158, 255 );
        constexpr ImU32 k_col_status_ok   = IM_COL32( 76, 206, 140, 255 );
        constexpr ImU32 k_col_status_warn = IM_COL32( 222, 172, 82, 255 );

        enum class icon_kind {
            diamond, aimbot, eye, globe, sparkle, layers, folder, gear,
            sliders, target, fov, user, shield, palette
        };

        int g_active_tab = 0; // 0..6
        int g_sub_tab[ 7 ] = { 0, 0, 0, 0, 0, 0, 0 };
        int* g_capturing_vk = nullptr;
        bool g_capture_wait_release = false;
        int g_pak_target_tab = 0; // 0=Local Player, 1=Enemies
        char g_cos_search[ 64 ]{};
        char g_pak_search[ 64 ]{};
        char g_friend_id_buf[ 64 ]{};
        char g_friend_name_buf[ 64 ]{};
        std::string g_status_toast;
        std::uint64_t g_toast_until_ms = 0;

        // Smooth per-widget animation state & auto-measured card heights
        std::unordered_map<ImGuiID, float> g_anim;
        std::unordered_map<ImGuiID, float> g_card_heights;
        ImGuiID g_cur_card_id = 0;
        bool g_cur_card_open = false;

        float anim_step( ImGuiID id, float target, float speed = 14.0f ) {
            float& cur = g_anim.try_emplace( id, target ).first->second;
            const float dt = std::clamp( ImGui::GetIO( ).DeltaTime, 0.001f, 0.05f );
            cur += ( target - cur ) * std::clamp( dt * speed, 0.0f, 1.0f );
            return cur;
        }

        ImU32 lerp_col( ImU32 a, ImU32 b, float t ) {
            t = std::clamp( t, 0.0f, 1.0f );
            auto ch = [&]( int sh ) -> ImU32 {
                const float ca = static_cast<float>( ( a >> sh ) & 0xFF );
                const float cb = static_cast<float>( ( b >> sh ) & 0xFF );
                return static_cast<ImU32>( std::lround( ca + ( cb - ca ) * t ) );
            };
            return IM_COL32( ch( 0 ), ch( 8 ), ch( 16 ), ch( 24 ) );
        }

        void set_toast( const char* msg ) {
            g_status_toast = msg ? msg : "";
            g_toast_until_ms = GetTickCount64( ) + 2600;
        }

        const char* vk_name( int vk ) {
            static char bufs[ 4 ][ 32 ];
            static int slot = 0;
            if ( vk <= 0 ) return "None";
            switch ( vk ) {
            case VK_LBUTTON:  return "LMB";
            case VK_RBUTTON:  return "RMB";
            case VK_MBUTTON:  return "MMB";
            case VK_XBUTTON1: return "M4";
            case VK_XBUTTON2: return "M5";
            case VK_INSERT:   return "INS";
            case VK_DELETE:   return "DEL";
            case VK_SHIFT:
            case VK_LSHIFT:   return "LSHIFT";
            case VK_RSHIFT:   return "RSHIFT";
            case VK_CONTROL:
            case VK_LCONTROL: return "CTRL";
            case VK_MENU:
            case VK_LMENU:    return "ALT";
            case VK_SPACE:    return "SPACE";
            case VK_TAB:      return "TAB";
            case VK_END:      return "END";
            case VK_HOME:     return "HOME";
            default: break;
            }
            char* buf = bufs[ slot++ & 3 ];
            if ( ( vk >= '0' && vk <= '9' ) || ( vk >= 'A' && vk <= 'Z' ) ) {
                std::snprintf( buf, 32, "%c", static_cast<char>( vk ) );
                return buf;
            }
            if ( vk >= VK_F1 && vk <= VK_F12 ) {
                std::snprintf( buf, 32, "F%d", ( vk - VK_F1 ) + 1 );
                return buf;
            }
            std::snprintf( buf, 32, "0x%02X", vk );
            return buf;
        }

        void draw_icon( ImDrawList* dl, ImVec2 c, float s, icon_kind k, ImU32 col ) {
            const float r = s * 0.5f;
            switch ( k ) {
            case icon_kind::diamond: {
                ImVec2 top( c.x, c.y - r );
                ImVec2 left( c.x - r * 0.95f, c.y - r * 0.15f );
                ImVec2 right( c.x + r * 0.95f, c.y - r * 0.15f );
                ImVec2 bot( c.x, c.y + r );
                dl->AddTriangleFilled( top, left, right, col );
                dl->AddTriangleFilled( left, bot, right, ( col & 0x00FFFFFF ) | 0xB8000000 );
                dl->AddLine( left, right, IM_COL32( 235, 220, 255, 190 ), 1.1f );
                break;
            }
            case icon_kind::aimbot:
            case icon_kind::target:
                dl->AddCircle( c, r * 0.85f, col, 16, 1.4f );
                dl->AddCircle( c, r * 0.32f, col, 12, 1.3f );
                dl->AddLine( ImVec2( c.x - r, c.y ), ImVec2( c.x - r * 0.45f, c.y ), col, 1.3f );
                dl->AddLine( ImVec2( c.x + r * 0.45f, c.y ), ImVec2( c.x + r, c.y ), col, 1.3f );
                dl->AddLine( ImVec2( c.x, c.y - r ), ImVec2( c.x, c.y - r * 0.45f ), col, 1.3f );
                dl->AddLine( ImVec2( c.x, c.y + r * 0.45f ), ImVec2( c.x, c.y + r ), col, 1.3f );
                break;
            case icon_kind::eye:
                dl->AddBezierQuadratic( ImVec2( c.x - r, c.y ), ImVec2( c.x, c.y - r * 0.85f ), ImVec2( c.x + r, c.y ), col, 1.4f );
                dl->AddBezierQuadratic( ImVec2( c.x - r, c.y ), ImVec2( c.x, c.y + r * 0.85f ), ImVec2( c.x + r, c.y ), col, 1.4f );
                dl->AddCircleFilled( c, r * 0.28f, col );
                break;
            case icon_kind::globe:
                dl->AddCircle( c, r * 0.85f, col, 16, 1.3f );
                dl->AddLine( ImVec2( c.x - r * 0.8f, c.y ), ImVec2( c.x + r * 0.8f, c.y ), col, 1.1f );
                dl->AddLine( ImVec2( c.x, c.y - r * 0.8f ), ImVec2( c.x, c.y + r * 0.8f ), col, 1.1f );
                break;
            case icon_kind::sparkle:
            case icon_kind::palette:
                dl->AddQuad( ImVec2( c.x, c.y - r * 0.9f ), ImVec2( c.x + r * 0.7f, c.y ),
                             ImVec2( c.x, c.y + r * 0.9f ), ImVec2( c.x - r * 0.7f, c.y ), col, 1.3f );
                dl->AddCircleFilled( c, r * 0.22f, col );
                break;
            case icon_kind::layers:
                dl->AddQuad( ImVec2( c.x, c.y - r * 0.75f ), ImVec2( c.x + r * 0.85f, c.y - r * 0.2f ),
                             ImVec2( c.x, c.y + r * 0.35f ), ImVec2( c.x - r * 0.85f, c.y - r * 0.2f ), col, 1.2f );
                dl->AddLine( ImVec2( c.x - r * 0.75f, c.y + r * 0.35f ), ImVec2( c.x, c.y + r * 0.8f ), col, 1.2f );
                dl->AddLine( ImVec2( c.x, c.y + r * 0.8f ), ImVec2( c.x + r * 0.75f, c.y + r * 0.35f ), col, 1.2f );
                break;
            case icon_kind::folder:
                dl->AddRect( ImVec2( c.x - r * 0.85f, c.y - r * 0.55f ), ImVec2( c.x + r * 0.85f, c.y + r * 0.7f ), col, 2.0f, 0, 1.3f );
                dl->AddLine( ImVec2( c.x - r * 0.85f, c.y - r * 0.25f ), ImVec2( c.x + r * 0.85f, c.y - r * 0.25f ), col, 1.1f );
                break;
            case icon_kind::gear:
                dl->AddCircle( c, r * 0.75f, col, 8, 1.4f );
                dl->AddCircle( c, r * 0.28f, col, 10, 1.3f );
                break;
            case icon_kind::sliders:
                for ( int row = -1; row <= 1; ++row ) {
                    float yy = c.y + row * r * 0.58f;
                    dl->AddLine( ImVec2( c.x - r * 0.85f, yy ), ImVec2( c.x + r * 0.85f, yy ), col, 1.2f );
                    dl->AddCircleFilled( ImVec2( c.x + row * r * 0.35f, yy ), 2.0f, col );
                }
                break;
            case icon_kind::fov: {
                float d = r * 0.82f;
                float l = r * 0.42f;
                dl->AddLine( ImVec2( c.x - d, c.y - d ), ImVec2( c.x - d + l, c.y - d ), col, 1.4f );
                dl->AddLine( ImVec2( c.x - d, c.y - d ), ImVec2( c.x - d, c.y - d + l ), col, 1.4f );
                dl->AddLine( ImVec2( c.x + d, c.y - d ), ImVec2( c.x + d - l, c.y - d ), col, 1.4f );
                dl->AddLine( ImVec2( c.x + d, c.y - d ), ImVec2( c.x + d, c.y - d + l ), col, 1.4f );
                dl->AddLine( ImVec2( c.x - d, c.y + d ), ImVec2( c.x - d + l, c.y + d ), col, 1.4f );
                dl->AddLine( ImVec2( c.x - d, c.y + d ), ImVec2( c.x - d, c.y + d - l ), col, 1.4f );
                dl->AddLine( ImVec2( c.x + d, c.y + d ), ImVec2( c.x + d - l, c.y + d ), col, 1.4f );
                dl->AddLine( ImVec2( c.x + d, c.y + d ), ImVec2( c.x + d, c.y + d - l ), col, 1.4f );
                break;
            }
            case icon_kind::shield:
                dl->AddQuad( ImVec2( c.x - r * 0.7f, c.y - r * 0.7f ), ImVec2( c.x + r * 0.7f, c.y - r * 0.7f ),
                             ImVec2( c.x + r * 0.6f, c.y + r * 0.25f ), ImVec2( c.x - r * 0.6f, c.y + r * 0.25f ), col, 1.2f );
                dl->AddTriangle( ImVec2( c.x - r * 0.6f, c.y + r * 0.25f ), ImVec2( c.x + r * 0.6f, c.y + r * 0.25f ),
                                 ImVec2( c.x, c.y + r * 0.85f ), col, 1.2f );
                break;
            case icon_kind::user:
            default:
                dl->AddCircle( ImVec2( c.x, c.y - r * 0.25f ), r * 0.34f, col, 12, 1.3f );
                dl->PathArcTo( ImVec2( c.x, c.y + r * 0.85f ), r * 0.62f, 3.4f, 6.02f, 10 );
                dl->PathStroke( col, 0, 1.3f );
                break;
            }
        }

        void poll_key_capture( int* vk_ptr ) {
            if ( g_capturing_vk != vk_ptr ) return;
            if ( g_capture_wait_release ) {
                if ( !rr::is_vk_down( VK_LBUTTON ) )
                    g_capture_wait_release = false;
                return;
            }
            for ( int vk = 1; vk < 255; ++vk ) {
                if ( vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU ) continue;
                if ( rr::is_vk_down( vk ) ) {
                    *vk_ptr = ( vk == VK_ESCAPE ) ? 0 : vk;
                    g_capturing_vk = nullptr;
                    break;
                }
            }
        }

        bool ui_toggle( const char* label, bool* v, int* key_vk = nullptr, float* col4 = nullptr ) {
            ImGui::PushID( v );
            const float avail_w = ImGui::GetContentRegionAvail( ).x;
            const float row_h = 24.0f;
            const ImVec2 p0 = ImGui::GetCursorScreenPos( );
            ImDrawList* dl = ImGui::GetWindowDrawList( );

            const float sw_w = 34.0f;
            const float sw_h = 18.0f;
            const float sw_x0 = p0.x + avail_w - sw_w;
            const float sw_y0 = p0.y + ( row_h - sw_h ) * 0.5f;

            float cursor_right = sw_x0 - 8.0f;

            if ( key_vk ) {
                const bool cap = ( g_capturing_vk == key_vk );
                const char* ktxt = cap ? "..." : vk_name( *key_vk );
                const ImVec2 ksz = ImGui::CalcTextSize( ktxt );
                const float kw = ( std::max )( 28.0f, ksz.x + 12.0f );
                const float kx0 = cursor_right - kw;
                const float ky0 = p0.y + 2.0f;
                ImGui::SetCursorScreenPos( ImVec2( kx0, ky0 ) );
                ImGui::InvisibleButton( "##bind", ImVec2( kw, row_h - 4.0f ) );
                if ( ImGui::IsItemClicked( ) ) {
                    if ( cap ) {
                        g_capturing_vk = nullptr;
                    } else {
                        g_capturing_vk = key_vk;
                        g_capture_wait_release = true;
                    }
                }
                poll_key_capture( key_vk );
                const bool khov = ImGui::IsItemHovered( );
                dl->AddRectFilled( ImVec2( kx0, ky0 ), ImVec2( kx0 + kw, ky0 + row_h - 4.0f ),
                                   ( cap || khov ) ? IM_COL32( 36, 33, 54, 255 ) : k_col_bg_pill, 5.0f );
                dl->AddRect( ImVec2( kx0, ky0 ), ImVec2( kx0 + kw, ky0 + row_h - 4.0f ),
                             cap ? k_col_accent : ( khov ? IM_COL32( 95, 82, 138, 255 ) : k_col_border ), 5.0f );
                dl->AddText( ImVec2( kx0 + ( kw - ksz.x ) * 0.5f, ky0 + ( row_h - 4.0f - ksz.y ) * 0.5f - 0.5f ),
                             cap ? k_col_accent_hi : ( *key_vk ? k_col_text_bright : k_col_text_muted ), ktxt );
                cursor_right = kx0 - 8.0f;
            }

            if ( col4 ) {
                ImGui::PushStyleVar( ImGuiStyleVar_FramePadding, ImVec2( 2.0f, 1.0f ) );
                const float cw = ImGui::GetFrameHeight( );
                const float cx0 = cursor_right - cw;
                const float cy0 = p0.y + ( row_h - cw ) * 0.5f;
                ImGui::SetCursorScreenPos( ImVec2( cx0, cy0 ) );
                ImGui::ColorEdit4( "##swatch", col4, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel );
                ImGui::PopStyleVar( );
                cursor_right = cx0 - 8.0f;
            }

            ImGui::SetCursorScreenPos( p0 );
            const float label_hit_w = ( std::max )( 40.0f, cursor_right - p0.x );
            bool changed = false;
            if ( ImGui::InvisibleButton( "##lbl_hit", ImVec2( label_hit_w, row_h ) ) ) {
                *v = !*v;
                changed = true;
            }
            const bool lbl_hov = ImGui::IsItemHovered( );
            ImGui::SetCursorScreenPos( ImVec2( sw_x0, sw_y0 ) );
            if ( ImGui::InvisibleButton( "##sw_hit", ImVec2( sw_w, sw_h ) ) ) {
                *v = !*v;
                changed = true;
            }
            const bool sw_hov = ImGui::IsItemHovered( );
            const float hover_a = anim_step( ImGui::GetID( "##rhov" ), ( lbl_hov || sw_hov ) ? 1.0f : 0.0f, 16.0f );
            if ( hover_a > 0.02f ) {
                dl->AddRectFilled( ImVec2( p0.x - 6.0f, p0.y ), ImVec2( p0.x + avail_w + 6.0f, p0.y + row_h ),
                                   IM_COL32( 142, 108, 255, static_cast<int>( 14.0f * hover_a ) ), 6.0f );
            }

            const float t_on = anim_step( ImGui::GetID( "##ton" ), *v ? 1.0f : 0.0f, 16.0f );
            dl->AddText( ImVec2( p0.x, p0.y + ( row_h - ImGui::GetFontSize( ) ) * 0.5f ),
                         lerp_col( k_col_text_muted, k_col_text_bright, t_on ), label );

            if ( t_on > 0.05f ) {
                dl->AddRect( ImVec2( sw_x0 - 1.5f, sw_y0 - 1.5f ), ImVec2( sw_x0 + sw_w + 1.5f, sw_y0 + sw_h + 1.5f ),
                             IM_COL32( 142, 108, 255, static_cast<int>( 60.0f * t_on ) ), sw_h * 0.5f + 1.5f );
            }
            dl->AddRectFilled( ImVec2( sw_x0, sw_y0 ), ImVec2( sw_x0 + sw_w, sw_y0 + sw_h ),
                               lerp_col( k_col_switch_off, k_col_accent, t_on ), sw_h * 0.5f );
            const float tr = ( sw_h - 6.0f ) * 0.5f;
            const float tcx = ( sw_x0 + 3.0f + tr ) + t_on * ( sw_w - 6.0f - tr * 2.0f );
            dl->AddCircleFilled( ImVec2( tcx, sw_y0 + sw_h * 0.5f ), tr,
                                 lerp_col( k_col_thumb_off, IM_COL32( 255, 255, 255, 255 ), t_on ), 16 );

            ImGui::SetCursorScreenPos( ImVec2( p0.x, p0.y + row_h ) );
            ImGui::Dummy( ImVec2( 0.0f, 0.0f ) );
            ImGui::PopID( );
            return changed;
        }

        bool ui_slider_float( const char* label, float* v, float mn, float mx, const char* fmt ) {
            ImGui::PushID( v );
            const float avail_w = ImGui::GetContentRegionAvail( ).x;
            const float row_h = 26.0f;
            const ImVec2 p0 = ImGui::GetCursorScreenPos( );
            ImDrawList* dl = ImGui::GetWindowDrawList( );

            char vbuf[ 32 ]{};
            std::snprintf( vbuf, sizeof( vbuf ), fmt, *v );
            const ImVec2 vsz = ImGui::CalcTextSize( vbuf );
            const float badge_w = ( std::max )( 56.0f, vsz.x + 16.0f );
            const float badge_x0 = p0.x + avail_w - badge_w;
            // Shrink the track so it never runs into a long label.
            const float track_min_x0 = p0.x + ImGui::CalcTextSize( label ).x + 14.0f;
            const float track_w = ( std::max )( 36.0f, ( std::min )( ( std::min )( 148.0f, ( std::max )( 70.0f, avail_w * 0.40f ) ),
                                                                     badge_x0 - 12.0f - track_min_x0 ) );
            const float track_x0 = badge_x0 - 12.0f - track_w;
            const float cy = p0.y + row_h * 0.5f;

            dl->AddText( ImVec2( p0.x, cy - ImGui::GetFontSize( ) * 0.5f ), k_col_text_bright, label );

            ImGui::SetCursorScreenPos( ImVec2( track_x0 - 4.0f, p0.y ) );
            ImGui::InvisibleButton( "##sld", ImVec2( track_w + 8.0f, row_h ) );
            const bool act = ImGui::IsItemActive( );
            const bool hov = ImGui::IsItemHovered( );
            bool changed = false;
            if ( act && ImGui::IsMouseDown( 0 ) && mx > mn ) {
                float t = std::clamp( ( ImGui::GetIO( ).MousePos.x - track_x0 ) / track_w, 0.0f, 1.0f );
                float nv = mn + t * ( mx - mn );
                if ( nv != *v ) {
                    *v = nv;
                    changed = true;
                }
            }

            const float focus_t = anim_step( ImGui::GetID( "##sfoc" ), ( act || hov ) ? 1.0f : 0.0f, 16.0f );
            const float frac = ( mx > mn ) ? std::clamp( ( *v - mn ) / ( mx - mn ), 0.0f, 1.0f ) : 0.0f;
            const float fill_x = track_x0 + frac * track_w;
            dl->AddRectFilled( ImVec2( track_x0, cy - 2.0f ), ImVec2( track_x0 + track_w, cy + 2.0f ), k_col_switch_off, 2.0f );
            if ( fill_x > track_x0 + 1.0f ) {
                dl->AddRectFilledMultiColor( ImVec2( track_x0, cy - 2.0f ), ImVec2( fill_x, cy + 2.0f ),
                                             k_col_accent, k_col_accent_hi, k_col_accent_hi, k_col_accent );
            }
            if ( focus_t > 0.05f ) {
                dl->AddCircleFilled( ImVec2( fill_x, cy ), 7.5f + focus_t * 1.5f,
                                     IM_COL32( 168, 124, 255, static_cast<int>( 55.0f * focus_t ) ), 16 );
            }
            dl->AddCircleFilled( ImVec2( fill_x, cy ), 5.0f + focus_t * 1.2f, IM_COL32( 255, 255, 255, 255 ), 16 );

            dl->AddRectFilled( ImVec2( badge_x0, p0.y + 2.0f ), ImVec2( badge_x0 + badge_w, p0.y + row_h - 2.0f ),
                               act ? IM_COL32( 32, 28, 48, 255 ) : k_col_bg_pill, 6.0f );
            dl->AddRect( ImVec2( badge_x0, p0.y + 2.0f ), ImVec2( badge_x0 + badge_w, p0.y + row_h - 2.0f ),
                         act ? k_col_accent : k_col_border, 6.0f );
            dl->AddText( ImVec2( badge_x0 + ( badge_w - vsz.x ) * 0.5f, cy - vsz.y * 0.5f ),
                         act ? k_col_accent_hi : k_col_text_bright, vbuf );

            ImGui::SetCursorScreenPos( ImVec2( p0.x, p0.y + row_h ) );
            ImGui::Dummy( ImVec2( 0.0f, 0.0f ) );
            ImGui::PopID( );
            return changed;
        }

        bool ui_slider_int( const char* label, int* v, int mn, int mx, const char* fmt = "%d" ) {
            ImGui::PushID( v );
            const float avail_w = ImGui::GetContentRegionAvail( ).x;
            const float row_h = 26.0f;
            const ImVec2 p0 = ImGui::GetCursorScreenPos( );
            ImDrawList* dl = ImGui::GetWindowDrawList( );

            char vbuf[ 32 ]{};
            std::snprintf( vbuf, sizeof( vbuf ), fmt, *v );
            const ImVec2 vsz = ImGui::CalcTextSize( vbuf );
            const float badge_w = ( std::max )( 56.0f, vsz.x + 16.0f );
            const float badge_x0 = p0.x + avail_w - badge_w;
            // Shrink the track so it never runs into a long label.
            const float track_min_x0 = p0.x + ImGui::CalcTextSize( label ).x + 14.0f;
            const float track_w = ( std::max )( 36.0f, ( std::min )( ( std::min )( 148.0f, ( std::max )( 70.0f, avail_w * 0.40f ) ),
                                                                     badge_x0 - 12.0f - track_min_x0 ) );
            const float track_x0 = badge_x0 - 12.0f - track_w;
            const float cy = p0.y + row_h * 0.5f;

            dl->AddText( ImVec2( p0.x, cy - ImGui::GetFontSize( ) * 0.5f ), k_col_text_bright, label );

            ImGui::SetCursorScreenPos( ImVec2( track_x0 - 4.0f, p0.y ) );
            ImGui::InvisibleButton( "##sldi", ImVec2( track_w + 8.0f, row_h ) );
            const bool act = ImGui::IsItemActive( );
            const bool hov = ImGui::IsItemHovered( );
            bool changed = false;
            if ( act && ImGui::IsMouseDown( 0 ) && mx > mn ) {
                float t = std::clamp( ( ImGui::GetIO( ).MousePos.x - track_x0 ) / track_w, 0.0f, 1.0f );
                int nv = mn + static_cast<int>( std::lround( t * static_cast<float>( mx - mn ) ) );
                if ( nv != *v ) {
                    *v = nv;
                    changed = true;
                }
            }

            const float focus_t = anim_step( ImGui::GetID( "##sfoci" ), ( act || hov ) ? 1.0f : 0.0f, 16.0f );
            const float frac = ( mx > mn ) ? std::clamp( static_cast<float>( *v - mn ) / static_cast<float>( mx - mn ), 0.0f, 1.0f ) : 0.0f;
            const float fill_x = track_x0 + frac * track_w;
            dl->AddRectFilled( ImVec2( track_x0, cy - 2.0f ), ImVec2( track_x0 + track_w, cy + 2.0f ), k_col_switch_off, 2.0f );
            if ( fill_x > track_x0 + 1.0f ) {
                dl->AddRectFilledMultiColor( ImVec2( track_x0, cy - 2.0f ), ImVec2( fill_x, cy + 2.0f ),
                                             k_col_accent, k_col_accent_hi, k_col_accent_hi, k_col_accent );
            }
            if ( focus_t > 0.05f ) {
                dl->AddCircleFilled( ImVec2( fill_x, cy ), 7.5f + focus_t * 1.5f,
                                     IM_COL32( 168, 124, 255, static_cast<int>( 55.0f * focus_t ) ), 16 );
            }
            dl->AddCircleFilled( ImVec2( fill_x, cy ), 5.0f + focus_t * 1.2f, IM_COL32( 255, 255, 255, 255 ), 16 );

            dl->AddRectFilled( ImVec2( badge_x0, p0.y + 2.0f ), ImVec2( badge_x0 + badge_w, p0.y + row_h - 2.0f ),
                               act ? IM_COL32( 32, 28, 48, 255 ) : k_col_bg_pill, 6.0f );
            dl->AddRect( ImVec2( badge_x0, p0