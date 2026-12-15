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
            dl->AddRect( ImVec2( badge_x0, p0.y + 2.0f ), ImVec2( badge_x0 + badge_w, p0.y + row_h - 2.0f ),
                         act ? k_col_accent : k_col_border, 6.0f );
            dl->AddText( ImVec2( badge_x0 + ( badge_w - vsz.x ) * 0.5f, cy - vsz.y * 0.5f ),
                         act ? k_col_accent_hi : k_col_text_bright, vbuf );

            ImGui::SetCursorScreenPos( ImVec2( p0.x, p0.y + row_h ) );
            ImGui::Dummy( ImVec2( 0.0f, 0.0f ) );
            ImGui::PopID( );
            return changed;
        }

        // Combo frame without ImGui's arrow button; draws a thin chevron instead.
        bool begin_combo_frame( const char* id, const char* preview ) {
            ImDrawList* dl = ImGui::GetWindowDrawList( );
            const ImVec2 fp = ImGui::GetCursorScreenPos( );
            const float fw = ImGui::GetContentRegionAvail( ).x;
            const float fh = ImGui::GetFrameHeight( );
            ImGui::SetNextItemWidth( -1.0f );
            const bool open = ImGui::BeginCombo( id, preview, ImGuiComboFlags_NoArrowButton );
            const ImVec2 c( fp.x + fw - 16.0f, fp.y + fh * 0.5f );
            const float s = 3.5f;
            const float dy = open ? -s * 0.5f : s * 0.5f;
            const ImU32 col = open ? k_col_accent_hi : k_col_text_muted;
            dl->AddLine( ImVec2( c.x - s, c.y - dy ), ImVec2( c.x, c.y + dy ), col, 1.5f );
            dl->AddLine( ImVec2( c.x, c.y + dy ), ImVec2( c.x + s, c.y - dy ), col, 1.5f );
            return open;
        }

        bool ui_combo( const char* label, int* idx, const char* const* items, int count ) {
            ImGui::PushID( idx );
            ImGui::PushStyleColor( ImGuiCol_Text, ImVec4( 0.46f, 0.48f, 0.55f, 1.0f ) );
            ImGui::TextUnformatted( label );
            ImGui::PopStyleColor( );
            bool changed = false;
            const char* preview = ( *idx >= 0 && *idx < count ) ? items[ *idx ] : "-";
            if ( begin_combo_frame( "##cmb", preview ) ) {
                for ( int i = 0; i < count; ++i ) {
                    const bool sel = ( *idx == i );
                    ImGui::PushID( i );
                    if ( ImGui::Selectable( items[ i ], sel ) ) {
                        *idx = i;
                        changed = true;
                    }
                    if ( sel ) ImGui::SetItemDefaultFocus( );
                    ImGui::PopID( );
                }
                ImGui::EndCombo( );
            }
            ImGui::Dummy( ImVec2( 0.0f, 2.0f ) );
            ImGui::PopID( );
            return changed;
        }

        void ui_hotkey( const char* label, int* vk_ptr ) {
            ImGui::PushID( vk_ptr );
            const float avail_w = ImGui::GetContentRegionAvail( ).x;
            const float row_h = 24.0f;
            const ImVec2 p0 = ImGui::GetCursorScreenPos( );
            ImDrawList* dl = ImGui::GetWindowDrawList( );

            const bool cap = ( g_capturing_vk == vk_ptr );
            const char* ktxt = cap ? "[ Press key ]" : vk_name( *vk_ptr );
            const ImVec2 ksz = ImGui::CalcTextSize( ktxt );
            const float bw = ( std::max )( 68.0f, ksz.x + 18.0f );
            const float bx0 = p0.x + avail_w - bw;

            dl->AddText( ImVec2( p0.x, p0.y + ( row_h - ImGui::GetFontSize( ) ) * 0.5f ), k_col_text_bright, label );
            ImGui::SetCursorScreenPos( ImVec2( bx0, p0.y + 1.0f ) );
            ImGui::InvisibleButton( "##hk", ImVec2( bw, row_h - 2.0f ) );
            if ( ImGui::IsItemClicked( ) ) {
                if ( cap ) {
                    g_capturing_vk = nullptr;
                } else {
                    g_capturing_vk = vk_ptr;
                    g_capture_wait_release = true;
                }
            }
            poll_key_capture( vk_ptr );
            const bool hov = ImGui::IsItemHovered( );
            dl->AddRectFilled( ImVec2( bx0, p0.y + 1.0f ), ImVec2( bx0 + bw, p0.y + row_h - 1.0f ),
                               ( cap || hov ) ? IM_COL32( 36, 32, 52, 255 ) : k_col_bg_pill, 6.0f );
            dl->AddRect( ImVec2( bx0, p0.y + 1.0f ), ImVec2( bx0 + bw, p0.y + row_h - 1.0f ),
                         cap ? k_col_accent : k_col_border, 6.0f );
            dl->AddText( ImVec2( bx0 + ( bw - ksz.x ) * 0.5f, p0.y + ( row_h - ksz.y ) * 0.5f ),
                         cap ? k_col_accent : k_col_text_bright, ktxt );

            ImGui::SetCursorScreenPos( ImVec2( p0.x, p0.y + row_h ) );
            ImGui::Dummy( ImVec2( 0.0f, 0.0f ) );
            ImGui::PopID( );
        }

        bool ui_color_row( const char* label, float col[ 4 ] ) {
            ImGui::PushID( col );
            const float avail_w = ImGui::GetContentRegionAvail( ).x;
            const float row_h = 22.0f;
            const ImVec2 p0 = ImGui::GetCursorScreenPos( );
            ImDrawList* dl = ImGui::GetWindowDrawList( );
            dl->AddText( ImVec2( p0.x, p0.y + ( row_h - ImGui::GetFontSize( ) ) * 0.5f ), k_col_text_muted, label );

            ImGui::PushStyleVar( ImGuiStyleVar_FramePadding, ImVec2( 2.0f, 1.0f ) );
            const float cw = ImGui::GetFrameHeight( );
            ImGui::SetCursorScreenPos( ImVec2( p0.x + avail_w - cw, p0.y + ( row_h - cw ) * 0.5f ) );
            bool changed = ImGui::ColorEdit4( "##col", col, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel );
            ImGui::PopStyleVar( );

            ImGui::SetCursorScreenPos( ImVec2( p0.x, p0.y + row_h ) );
            ImGui::Dummy( ImVec2( 0.0f, 0.0f ) );
            ImGui::PopID( );
            return changed;
        }

        bool str_contains_icase( const std::string& hay, const char* needle ) {
            if ( !needle || !*needle ) return true;
            std::size_t nlen = std::strlen( needle );
            if ( hay.size( ) < nlen ) return false;
            for ( std::size_t i = 0; i <= hay.size( ) - nlen; ++i ) {
                bool m = true;
                for ( std::size_t j = 0; j < nlen; ++j ) {
                    if ( std::tolower( static_cast<unsigned char>( hay[ i + j ] ) ) !=
                         std::tolower( static_cast<unsigned char>( needle[ j ] ) ) ) {
                        m = false;
                        break;
                    }
                }
                if ( m ) return true;
            }
            return false;
        }

        int g_cos_slot = 0;

        // One square cosmetic tile; it == nullptr draws the "Default" (no override) tile.
        bool cos_tile( int key, const cosmetic_item* it, bool selected, float sz ) {
            ImGui::PushID( key );
            const ImVec2 p0 = ImGui::GetCursorScreenPos( );
            const ImVec2 p1( p0.x + sz, p0.y + sz );
            const bool pressed = ImGui::InvisibleButton( "##tile", ImVec2( sz, sz ) );
            const bool hov = ImGui::IsItemHovered( );
            ImDrawList* dl = ImGui::GetWindowDrawList( );

            dl->AddRectFilled( p0, p1, hov ? k_col_bg_frame : k_col_bg_pill, 8.0f );
            const float pad = 7.0f;
            const float box = sz - pad * 2.0f;
            // Icons arrive later from the game thread; the pointer is published after the UVs.
            ID3D11ShaderResourceView* icon = it ? std::atomic_ref<ID3D11ShaderResourceView*>(
                const_cast<cosmetic_item*>( it )->icon ).load( std::memory_order_acquire ) : nullptr;
            if ( icon ) {
                float w = box, h = box;
                if ( it->aspect > 1.0f ) h = box / it->aspect; else w = box * it->aspect;
                const ImVec2 a( p0.x + ( sz - w ) * 0.5f, p0.y + ( sz - h ) * 0.5f );
                dl->AddImage( reinterpret_cast<ImTextureID>( icon ), a, ImVec2( a.x + w, a.y + h ),
                              ImVec2( it->uv0[ 0 ], it->uv0[ 1 ] ), ImVec2( it->uv1[ 0 ], it->uv1[ 1 ] ) );
            } else if ( it ) {
                // No icon in the game data for this item: show its name inside the tile.
                dl->PushClipRect( ImVec2( p0.x + 4.0f, p0.y + 4.0f ), ImVec2( p1.x - 4.0f, p1.y - 4.0f ), true );
                dl->AddText( ImGui::GetFont( ), ImGui::GetFontSize( ) * 0.85f, ImVec2( p0.x + 6.0f, p0.y + 6.0f ),
                             k_col_text_muted, it->name.c_str( ), nullptr, box );
                dl->PopClipRect( );
            } else {
                const ImVec2 c( ( p0.x + p1.x ) * 0.5f, ( p0.y + p1.y ) * 0.5f );
                const float r = sz * 0.22f;
                dl->AddCircle( c, r, k_col_text_muted, 24, 1.5f );
                dl->AddLine( ImVec2( c.x - r * 0.7f, c.y + r * 0.7f ), ImVec2( c.x + r * 0.7f, c.y - r * 0.7f ), k_col_text_muted, 1.5f );
            }
            dl->AddRect( p0, p1, selected ? k_col_accent : ( hov ? IM_COL32( 52, 56, 76, 255 ) : k_col_border ),
                         8.0f, 0, selected ? 2.0f : 1.0f );
            if ( hov ) ImGui::SetTooltip( "%s", it ? it->name.c_str( ) : "Default" );
            ImGui::PopID( );
            return pressed;
        }

        bool ui_cosmetic_picker( ) {
            static constexpr const char* k_slots[] = { "Suit", "Mask", "Bag", "Skin", "Car" };
            static constexpr cosmetic_slot k_slot_ids[] = { cosmetic_slot::suit, cosmetic_slot::mask, cosmetic_slot::bag,
                                                           cosmetic_slot::weapon_skin, cosmetic_slot::car };
            constexpr int k_tab_count = 5;
            int* const sel_ptrs[] = { &g_cfg.cos_suit_idx, &g_cfg.cos_mask_idx, &g_cfg.cos_bag_idx, &g_cfg.cos_weapon_skin_idx,
                                      &g_cfg.cos_car_idx };
            ImDrawList* dl = ImGui::GetWindowDrawList( );

            // Slot tabs
            const float gap = 6.0f;
            const float seg_w = ( ImGui::GetContentRegionAvail( ).x - gap * ( k_tab_count - 1 ) ) / k_tab_count;
            for ( int i = 0; i < k_tab_count; ++i ) {
                if ( i ) ImGui::SameLine( 0.0f, gap );
                const ImVec2 p0 = ImGui::GetCursorScreenPos( );
                ImGui::PushID( 700 + i );
                if ( ImGui::InvisibleButton( "##slot", ImVec2( seg_w, 26.0f ) ) ) g_cos_slot = i;
                const bool act = ( g_cos_slot == i );
                const bool hov = ImGui::IsItemHovered( );
                dl->AddRectFilled( p0, ImVec2( p0.x + seg_w, p0.y + 26.0f ),
                                   act ? k_col_accent_dim : ( hov ? k_col_bg_frame : k_col_bg_pill ), 6.0f );
                dl->AddRect( p0, ImVec2( p0.x + seg_w, p0.y + 26.0f ), act ? k_col_accent : k_col_border, 6.0f );
                const ImVec2 ts = ImGui::CalcTextSize( k_slots[ i ] );
                dl->AddText( ImVec2( p0.x + ( seg_w - ts.x ) * 0.5f, p0.y + ( 26.0f - ts.y ) * 0.5f ),
                             act ? k_col_text_bright : k_col_text_muted, k_slots[ i ] );
                ImGui::PopID( );
            }
            ImGui::Dummy( ImVec2( 0.0f, 4.0f ) );

            const auto& items = get_cosmetics( k_slot_ids[ g_cos_slot ] );
            int* sel = sel_ptrs[ g_cos_slot ];
            if ( items.empty( ) ) {
                ImGui::PushStyleColor( ImGuiCol_Text, ImVec4( 0.46f, 0.48f, 0.55f, 1.0f ) );
                ImGui::TextUnformatted( "Loading..." );
                ImGui::PopStyleColor( );
                return false;
            }

            bool changed = false;
            const float tile = 64.0f;
            ImGui::PushStyleColor( ImGuiCol_ChildBg, ImVec4( 0.0f, 0.0f, 0.0f, 0.0f ) );
            ImGui::PushStyleVar( ImGuiStyleVar_ItemSpacing, ImVec2( gap, gap ) );
            ImGui::BeginChild( "##cos_grid", ImVec2( 0.0f, tile * 4.0f + gap * 3.0f + 2.0f ), false );
            const int cols = ( std::max )( 1, static_cast<int>( ( ImGui::GetContentRegionAvail( ).x + gap ) / ( tile + gap ) ) );
            int col = 0;
            auto next = [&]( ) { if ( ++col < cols ) ImGui::SameLine( ); else col = 0; };

            if ( cos_tile( -1, nullptr, *sel < 0, tile ) ) { *sel = -1; changed = true; }
            next( );
            for ( std::size_t i = 0; i < items.size( ); ++i ) {
                const auto& it = items[ i ];
                if ( g_cos_search[ 0 ] && !str_contains_icase( it.name, g_cos_search ) ) continue;
                if ( cos_tile( static_cast<int>( i ), &it, *sel == it.index, tile ) ) {
                    *sel = it.index;
                    changed = true;
                }
                next( );
            }
            ImGui::EndChild( );
            ImGui::PopStyleVar( );
            ImGui::PopStyleColor( );
            return changed;
        }

        void begin_two_cols( const char* id ) {
            const float half_w = ImGui::GetContentRegionAvail( ).x * 0.5f;
            ImGui::Columns( 2, id, false );
            ImGui::SetColumnWidth( 0, half_w );
        }

        bool begin_card( const char* id, icon_kind ic, const char* title ) {
            ImGuiID key = ImGui::GetID( id );
            float h = 240.0f;
            if ( auto it = g_card_heights.find( key ); it != g_card_heights.end( ) )
                h = it->second;

            ImGui::PushStyleColor( ImGuiCol_ChildBg, ImVec4( 0.067f, 0.071f, 0.102f, 1.0f ) );
            ImGui::PushStyleColor( ImGuiCol_Border, ImVec4( 0.141f, 0.149f, 0.212f, 1.0f ) );
            ImGui::PushStyleVar( ImGuiStyleVar_ChildRounding, 10.0f );
            ImGui::PushStyleVar( ImGuiStyleVar_WindowPadding, ImVec2( 16.0f, 14.0f ) );
            bool open = ImGui::BeginChild( id, ImVec2( 0.0f, h ), true,
                ImGuiWindowFlags_AlwaysUseWindowPadding | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse );
            ImGui::PopStyleVar( 2 );
            ImGui::PopStyleColor( 2 );

            g_cur_card_id = key;
            g_cur_card_open = open;

            if ( open ) {
                ImDrawList* dl = ImGui::GetWindowDrawList( );
                const ImVec2 hp = ImGui::GetCursorScreenPos( );
                const float cw = ImGui::GetContentRegionAvail( ).x;
                const float x0 = hp.x - 16.0f;
                const float y0 = hp.y - 14.0f;
                const float x1 = hp.x + cw + 16.0f;
                const float hdr_bot = y0 + 38.0f;
                draw_icon( dl, ImVec2( hp.x + 6.0f, y0 + 19.0f ), 12.0f, ic, k_col_accent_hi );
                dl->AddText( ImVec2( hp.x + 20.0f, y0 + 19.0f - ImGui::GetFontSize( ) * 0.5f ), k_col_text_bright, title );
                dl->AddLine( ImVec2( x0 + 14.0f, hdr_bot ), ImVec2( x1 - 14.0f, hdr_bot ), k_col_divider, 1.0f );
                ImGui::Dummy( ImVec2( 0.0f, 34.0f ) );
            }
            return open;
        }

        void end_card( ) {
            if ( g_cur_card_open && g_cur_card_id != 0 ) {
                const float used_h = ImGui::GetCursorPosY( ) + 10.0f;
                g_card_heights[ g_cur_card_id ] = ( std::max )( 84.0f, used_h );
            }
            g_cur_card_id = 0;
            g_cur_card_open = false;
            ImGui::EndChild( );
        }

        void draw_watermark_and_hud( ) {
            auto* dl = ImGui::GetBackgroundDrawList( );
            if ( !dl ) return;

            if ( g_cfg.watermark ) {
                char wm[ 160 ];
                const float fps = ImGui::GetIO( ).Framerate;
                const char* st = g_sdk.h.in_battle ? "in game" : "lobby";
                std::snprintf( wm, sizeof( wm ), OBF_STR( "volsnap | %.0f fps | %s" ), fps, st );
                ImVec2 ts = ImGui::CalcTextSize( wm );
                ImVec2 p0( 14.0f, 12.0f );
                ImVec2 p1( p0.x + ts.x + 32.0f, p0.y + ts.y + 10.0f );
                dl->AddRectFilled( p0, p1, IM_COL32( 12, 13, 19, 232 ), 7.0f );
                dl->AddRectFilledMultiColor( p0, ImVec2( p1.x, p0.y + 2.0f ),
                                             k_col_accent, k_col_accent_hi, k_col_accent_hi, k_col_accent );
                dl->AddRect( p0, p1, k_col_border, 7.0f );
                dl->AddCircleFilled( ImVec2( p0.x + 12.0f, ( p0.y + p1.y ) * 0.5f ), 3.5f,
                                     g_sdk.h.in_battle ? k_col_status_ok : k_col_status_warn, 12 );
                dl->AddText( ImVec2( p0.x + 22.0f, p0.y + 5.0f ), k_col_text_bright, wm );
            }

            if ( g_cfg.show_ammo_hud && g_sdk.has_local && g_sdk.h.in_battle ) {
                char hud[ 128 ];
                const char* wname = g_sdk.local.weapon_name.empty( ) ? "Hands" : g_sdk.local.weapon_name.c_str( );
                std::snprintf( hud, sizeof( hud ), "%s | HP %.0f/%.0f%s",
                               wname, g_sdk.local.health, g_sdk.local.max_health,
                               g_aim_state.is_reloading ? " | RELOADING" : "" );
                ImVec2 ds = ImGui::GetIO( ).DisplaySize;
                ImVec2 ts = ImGui::CalcTextSize( hud );
                ImVec2 p0( ds.x * 0.5f - ts.x * 0.5f - 10.0f, ds.y - 46.0f );
                ImVec2 p1( p0.x + ts.x + 20.0f, p0.y + ts.y + 10.0f );
                dl->AddRectFilled( p0, p1, IM_COL32( 14, 14, 20, 210 ), 6.0f );
                dl->AddRect( p0, p1, k_col_border, 6.0f );
                dl->AddText( ImVec2( p0.x + 10.0f, p0.y + 5.0f ), k_col_text_bright, hud );
            }

            if ( g_cfg.show_hitlog && !g_aim_state.hitlogs.empty( ) ) {
                const std::uint64_t now = GetTickCount64( );
                float y = 52.0f;
                for ( const auto& hl : g_aim_state.hitlogs ) {
                    if ( now > hl.spawn_ms && ( now - hl.spawn_ms ) > 4000 ) continue;
                    ImU32 col = hl.is_head ? IM_COL32( 255, 105, 125, 245 ) : IM_COL32( 168, 124, 255, 245 );
                    dl->AddText( ImVec2( 16.0f, y ), IM_COL32( 0, 0, 0, 200 ), hl.text.c_str( ) );
                    dl->AddText( ImVec2( 15.0f, y - 1.0f ), col, hl.text.c_str( ) );
                    y += 17.0f;
                }
            }
        }

        // --- TAB 0: AIMBOT (General | Weapons | Anti-Aim) ---
        void page_aimbot( int sub ) {
            begin_two_cols( "##aim_cols" );

            if ( sub == 0 ) {
                if ( begin_card( "##aim_main", icon_kind::aimbot, "Main" ) ) {
                    ui_toggle( "Vector Aimbot", &g_cfg.vector_aim, &g_cfg.vector_aim_key );
                    ui_toggle( "Silent Aimbot", &g_cfg.silent_aim );
                    ui_toggle( "Safe Mode", &g_cfg.safe_mode );
                    ui_toggle( "Visibility Check", &g_cfg.aim_vischeck );
                    ui_toggle( "Ignore Teammates", &g_cfg.aim_ignore_friends );
                    ui_slider_float( "Field of View", &g_cfg.aim_fov, 15.0f, 700.0f, "%.0f px" );
                    const char* bones[] = { "Head", "Neck", "Chest", "Pelvis", "Closest" };
                    ui_combo( "Hitbox", &g_cfg.bone_mode, bones, 5 );
                }
                end_card( );
                ImGui::Spacing( );
                if ( begin_card( "##aim_tgt", icon_kind::target, "Targeting" ) ) {
                    const char* prio[] = { "Crosshair", "Distance", "Min HP", "Smart" };
                    ui_combo( "Priority", &g_cfg.target_priority, prio, 4 );
                    ui_slider_float( "Switch Delay", &g_cfg.switch_delay_ms, 0.0f, 800.0f, "%.0f ms" );
                    ui_toggle( "Predict Movement", &g_cfg.prediction );
                    ui_slider_float( "Projectile Speed", &g_cfg.proj_speed_override, 0.0f, 1200.0f, "%.0f m/s" );
                }
                end_card( );

                ImGui::NextColumn( );

                if ( begin_card( "##aim_smooth", icon_kind::sliders, "Smoothing" ) ) {
                    ui_slider_float( "Smoothness", &g_cfg.aim_smooth, 1.0f, 30.0f, "%.1f" );
                    ui_toggle( "Humanization", &g_cfg.humanization );
                    if ( g_cfg.humanization )
                        ui_slider_float( "Curve Strength", &g_cfg.humanize_strength, 0.05f, 1.0f, "%.2f" );
                    ui_slider_float( "Hit Chance", &g_cfg.hit_chance, 10.0f, 100.0f, "%.0f%%" );
                    ui_toggle( "Random Bone", &g_cfg.random_bone );
                    if ( g_cfg.random_bone ) {
                        ui_slider_float( "Head Chance", &g_cfg.random_bone_head_chance, 0.0f, 100.0f, "%.0f%%" );
                        ui_slider_float( "Switch Interval", &g_cfg.random_bone_interval_ms, 150.0f, 2000.0f, "%.0f ms" );
                    }
                }
                end_card( );
                ImGui::Spacing( );
                if ( begin_card( "##aim_fovc", icon_kind::fov, "FOV" ) ) {
                    ui_toggle( "Draw Circle", &g_cfg.draw_fov_circle, nullptr, g_cfg.col_fov );
                    ui_toggle( "Target Line", &g_cfg.draw_target_line, nullptr, g_cfg.col_target_line );
                    ui_toggle( "Prediction Crosshair", &g_cfg.prediction_crosshair );
                }
                end_card( );
            } else if ( sub == 1 ) {
                if ( begin_card( "##aim_weap", icon_kind::aimbot, "Weapon" ) ) {
                    ui_toggle( "No Recoil", &g_cfg.no_recoil );
                    if ( g_cfg.no_recoil )
                        ui_slider_float( "Recoil Reduction", &g_cfg.no_recoil_strength, 0.0f, 100.0f, "%.0f%%" );
                    ui_toggle( "No Spread", &g_cfg.no_spread );
                    if ( g_cfg.no_spread )
                        ui_slider_float( "Spread Reduction", &g_cfg.no_spread_strength, 0.0f, 100.0f, "%.0f%%" );
                }
                end_card( );
                ImGui::NextColumn( );
                if ( begin_card( "##aim_filt", icon_kind::shield, "Filters" ) ) {
                    ui_toggle( "Ignore Knocked", &g_cfg.aim_ignore_knocked );
                    ui_toggle( "Ignore In Vehicle", &g_cfg.aim_ignore_vehicle );
                    ui_toggle( "Target Players", &g_cfg.aim_tgt_players );
                    ui_toggle( "Target Bandits", &g_cfg.aim_tgt_bandits );
                    ui_toggle( "Target Cops", &g_cfg.aim_tgt_cops );
                    ui_toggle( "Target Civilians", &g_cfg.aim_tgt_civilians );
                    ui_toggle( "Target NPCs", &g_cfg.aim_tgt_npcs );
                }
                end_card( );
            } else {
                if ( begin_card( "##aa_main", icon_kind::aimbot, "Anti-Aim" ) ) {
                    ui_toggle( "Enabled", &g_cfg.anti_aim, &g_cfg.aa_key );
                    const char* yaw_m[] = { "Back", "Spinbot", "Jitter", "Left", "Right" };
                    const char* pitch_m[] = { "Down", "Up", "Straight", "Jitter" };
                    ui_combo( "Yaw Mode", &g_cfg.aa_yaw_mode, yaw_m, 5 );
                    ui_combo( "Pitch Mode", &g_cfg.aa_pitch_mode, pitch_m, 4 );
                    ui_slider_float( "Spin Speed", &g_cfg.aa_spin_speed, 90.0f, 2400.0f, "%.0f deg/s" );
                }
                end_card( );
                ImGui::NextColumn( );
                if ( begin_card( "##shot_timing", icon_kind::aimbot, "Shot Timing" ) ) {
                    ui_toggle( "Enabled", &g_cfg.shot_offset_enabled, &g_cfg.shot_offset_key );
                    ui_slider_int( "Offset", &g_cfg.shot_time_offset, 0, 49, "%d ms" );
                }
                end_card( );
            }
            ImGui::Columns( 1 );
        }

        // --- TAB 1: VISUALS (Players | Chams | Radar & OOF) ---
        void page_visuals( int sub ) {
            begin_two_cols( "##vis_cols" );

            if ( sub == 0 ) {
                if ( begin_card( "##vis_main", icon_kind::eye, "ESP" ) ) {
                    ui_toggle( "Enabled", &g_cfg.esp_enabled );
                    ui_slider_float( "Max Distance", &g_cfg.esp_max_dist, 30.0f, 1000.0f, "%.0f m" );
                    ui_toggle( "Players", &g_cfg.esp_players );
                    ui_toggle( "Bandits", &g_cfg.esp_bandits );
                    ui_toggle( "Cops", &g_cfg.esp_cops );
                    ui_toggle( "Civilians", &g_cfg.esp_civilians );
                    ui_toggle( "Static NPCs", &g_cfg.esp_npcs );
                }
                end_card( );
                ImGui::Spacing( );
                if ( begin_card( "##vis_style", icon_kind::sliders, "Style" ) ) {
                    const char* box_en[] = { "Off", "Full", "Corner", "Filled" };
                    ui_combo( "2D Box", &g_cfg.box_style, box_en, 4 );
                    const char* snap_en[] = { "Off", "Bottom", "Center", "Top" };
                    ui_combo( "Snaplines", &g_cfg.snapline_mode, snap_en, 4 );
                }
                end_card( );

                ImGui::NextColumn( );

                if ( begin_card( "##vis_skel", icon_kind::user, "Flags" ) ) {
                    ui_toggle( "Skeleton", &g_cfg.skeleton_esp, nullptr, g_cfg.col_skeleton );
                    if ( g_cfg.skeleton_esp ) {
                        ui_slider_float( "Thickness", &g_cfg.skeleton_thickness, 0.8f, 4.0f, "%.1f px" );
                        ui_toggle( "Head Circle", &g_cfg.skeleton_head_circle );
                        ui_toggle( "Distance Fade", &g_cfg.skeleton_fade );
                    }
                    ui_toggle( "Name & Distance", &g_cfg.esp_name_dist );
                    const char* wp_en[] = { "Off", "Text", "Icon" };
                    ui_combo( "Weapon Display", &g_cfg.esp_weapon_mode, wp_en, 3 );
                    ui_toggle( "Health Bar", &g_cfg.esp_health_bar );
                    ui_toggle( "Armor Bar", &g_cfg.esp_armor_bar );
                    ui_toggle( "Knocked Status", &g_cfg.esp_knocked_status );
                    ui_toggle( "Hide Knocked", &g_cfg.esp_hide_knocked );
                }
                end_card( );
                ImGui::Spacing( );
                if ( begin_card( "##vis_vis", icon_kind::target, "Colors" ) ) {
                    ui_toggle( "Visibility Check", &g_cfg.esp_vischeck );
                    ui_color_row( "Visible Color", g_cfg.col_esp_vis );
                    ui_color_row( "Occluded Color", g_cfg.col_esp_occ );
                }
                end_card( );
            } else if ( sub == 1 ) {
                if ( begin_card( "##chams_gen", icon_kind::sparkle, "Chams" ) ) {
                    ui_toggle( "Enabled", &g_cfg.chams_enabled );
                    ui_toggle( "Through Walls", &g_cfg.chams_xqz );
                    ui_toggle( "Self Chams", &g_cfg.chams_self );
                }
                end_card( );
                ImGui::NextColumn( );
                if ( begin_card( "##chams_mats", icon_kind::palette, "Materials" ) ) {
                    const char* chams_names[] = {
                        "Flat", "Glow", "Ghost", "Pulse", "Matte", "Glossy", "Metallic", "Chrome", "Pearl", "Galaxy"
                    };
                    ui_combo( "Material", &g_cfg.chams_vis_mat, chams_names, 10 );
                    ui_color_row( "Visible Color", g_cfg.col_chams_vis );
                    ui_color_row( "Invisible Color", g_cfg.col_chams_xqz );
                }
                end_card( );
            } else {
                if ( begin_card( "##vis_radar", icon_kind::fov, "Radar" ) ) {
                    ui_toggle( "Enabled", &g_cfg.radar_enabled );
                    ui_toggle( "Players Only", &g_cfg.radar_players_only );
                    ui_toggle( "Show Axes", &g_cfg.radar_axes );
                    ui_slider_float( "Opacity", &g_cfg.radar_alpha, 0.1f, 1.0f, "%.2f" );
                    ui_slider_float( "Size", &g_cfg.radar_size, 100.0f, 360.0f, "%.0f px" );
                    ui_slider_float( "Range", &g_cfg.radar_range_m, 40.0f, 500.0f, "%.0f m" );
                }
                end_card( );
                ImGui::NextColumn( );
                if ( begin_card( "##vis_oof", icon_kind::target, "Off-Screen Arrows" ) ) {
                    ui_toggle( "Enabled", &g_cfg.oof_arrows );
                    const char* oof_s[] = { "Chevron", "Delta", "Outline", "Diamond", "Dot", "Dual Wing", "Arc" };
                    ui_combo( "Arrow Style", &g_cfg.oof_style, oof_s, 7 );
                    ui_slider_float( "Radius", &g_cfg.oof_radius, 80.0f, 500.0f, "%.0f px" );
                    ui_slider_float( "Size", &g_cfg.oof_size, 8.0f, 32.0f, "%.0f px" );
                }
                end_card( );
            }
            ImGui::Columns( 1 );
        }

        // --- TAB 2: WORLD (Loot & Entities | Atmosphere | Camera & FX) ---
        void page_world( int sub ) {
            begin_two_cols( "##world_cols" );

            if ( sub == 0 ) {
                if ( begin_card( "##w_loot", icon_kind::globe, "Loot & Containers" ) ) {
                    ui_toggle( "Combat Mode", &g_cfg.combat_mode, &g_cfg.combat_mode_key );
                    ui_slider_float( "Max Distance", &g_cfg.world_max_dist, 20.0f, 800.0f, "%.0f m" );
                    ui_toggle( "Ground Loot", &g_cfg.world_loot, nullptr, g_cfg.col_world_loot );
                    const char* wm_en[] = { "Off", "Text", "Icon + Text" };
                    ui_combo( "Loot Style", &g_cfg.world_loot_mode, wm_en, 3 );
                    ui_slider_int( "Min Price", &g_cfg.loot_min_price, 0, 50000, "$%d" );
                    ui_toggle( "Cash", &g_cfg.world_cash, nullptr, g_cfg.col_world_cash );
                    ui_toggle( "Cargo", &g_cfg.world_cargo, nullptr, g_cfg.col_world_cargo );
                    ui_toggle( "Bags & Trunks", &g_cfg.world_bags_trunks, nullptr, g_cfg.col_world_bag );
                    ui_toggle( "Weapon Crates", &g_cfg.world_weapon_crates, nullptr, g_cfg.col_world_crate );
                    ui_toggle( "Safes", &g_cfg.world_safes, nullptr, g_cfg.col_world_safe );
                    ui_toggle( "Locked Safes", &g_cfg.world_locked_safes );
                }
                end_card( );

                ImGui::NextColumn( );

                if ( begin_card( "##w_rarity", icon_kind::sparkle, "Rarity Filter" ) ) {
                    ui_toggle( "Common", &g_cfg.rarity_white );
                    ui_toggle( "Uncommon", &g_cfg.rarity_green );
                    ui_toggle( "Epic", &g_cfg.rarity_purple );
                    ui_toggle( "Legendary", &g_cfg.rarity_gold );
                    ui_toggle( "Mythic", &g_cfg.rarity_red );
                }
                end_card( );
                ImGui::Spacing( );
                if ( begin_card( "##w_env", icon_kind::shield, "Objects" ) ) {
                    ui_toggle( "Vehicles", &g_cfg.world_vehicles, nullptr, g_cfg.col_world_veh );
                    ui_toggle( "Doors", &g_cfg.world_doors, nullptr, g_cfg.col_world_door );
                    ui_toggle( "Traders", &g_cfg.world_traders, nullptr, g_cfg.col_world_trader );
                    ui_toggle( "Security Cameras", &g_cfg.world_cameras, nullptr, g_cfg.col_world_cam_ok );
                    ui_toggle( "Hide Broken Cameras", &g_cfg.world_hide_broken_cam, nullptr, g_cfg.col_world_cam_broken );
                }
                end_card( );
            } else if ( sub == 1 ) {
                if ( begin_card( "##atmo_sky", icon_kind::palette, "Sky & Fog" ) ) {
                    const char* atmo_en[] = { "Original", "Night", "Cyberpunk", "Eclipse", "Sunset", "Sakura", "Chroma", "Clean FPS", "Custom" };
                    ui_combo( "Preset", &g_cfg.atmo_preset, atmo_en, 9 );
                    ui_toggle( "Custom Skybox", &g_cfg.custom_sky, nullptr, g_cfg.sky_tint );
                    ui_slider_float( "Sky Brightness", &g_cfg.sky_brightness, 0.1f, 3.0f, "%.2f" );
                    ui_slider_float( "Sky Rotation", &g_cfg.sky_rotation, 0.0f, 360.0f, "%.0f deg" );
                    ui_slider_float( "Sky Spin Speed", &g_cfg.sky_spin_speed, 0.0f, 90.0f, "%.1f/s" );
                    ui_toggle( "Sync Light", &g_cfg.sky_sync_light );
                    const char* fog_m[] = { "Default", "None", "Custom", "Match Sky" };
                    ui_combo( "Fog Mode", &g_cfg.fog_mode, fog_m, 4 );
                    if ( g_cfg.fog_mode == 2 || g_cfg.fog_mode == 3 ) {
                        ui_color_row( "Fog Color", g_cfg.fog_color );
                        ui_slider_float( "Fog Density", &g_cfg.fog_density, 0.0005f, 0.08f, "%.4f" );
                    }
                }
                end_card( );
                ImGui::NextColumn( );
                if ( begin_card( "##atmo_light", icon_kind::sparkle, "Lighting & Sun" ) ) {
                    ui_toggle( "Fullbright", &g_cfg.fullbright );
                    ui_toggle( "Disable Shadows", &g_cfg.disable_shadows );
                    ui_toggle( "Ambient Light", &g_cfg.custom_world_light, nullptr, g_cfg.world_light_col );
                    if ( g_cfg.custom_world_light )
                        ui_slider_float( "Ambient Intensity", &g_cfg.world_light_int, 0.0f, 4.0f, "%.2f" );
                    ui_toggle( "Custom Sun", &g_cfg.custom_sun, nullptr, g_cfg.sun_col );
                    if ( g_cfg.custom_sun ) {
                        ui_slider_float( "Sun Intensity", &g_cfg.sun_int, 0.0f, 5.0f, "%.2f" );
                        ui_slider_float( "Sun Pitch", &g_cfg.sun_pitch, 5.0f, 89.0f, "%.0f deg" );
                        ui_slider_float( "Sun Yaw", &g_cfg.sun_yaw, 0.0f, 360.0f, "%.0f deg" );
                    }
                }
                end_card( );
            } else {
                if ( begin_card( "##cam_view", icon_kind::fov, "Camera & Crosshair" ) ) {
                    ui_toggle( "Camera FOV", &g_cfg.override_fov );
                    if ( g_cfg.override_fov )
                        ui_slider_float( "FOV", &g_cfg.camera_fov, 45.0f, 140.0f, "%.0f deg" );
                    const char* stretch_m[] = { "Native", "4:3", "5:4", "16:10", "21:9", "Custom" };
                    ui_combo( "Screen Stretch", &g_cfg.stretch_mode, stretch_m, 6 );
                    if ( g_cfg.stretch_mode == 5 )
                        ui_slider_float( "Custom Aspect", &g_cfg.stretch_custom, 0.8f, 3.0f, "%.3f" );
                    ui_toggle( "Custom Crosshair", &g_cfg.custom_crosshair, nullptr, g_cfg.col_crosshair );
                    if ( g_cfg.custom_crosshair ) {
                        const char* ch_s[] = { "Cross", "Circle+Dot", "T-Shape", "Chevron" };
                        ui_combo( "Crosshair Style", &g_cfg.crosshair_style, ch_s, 4 );
                        ui_slider_float( "Size", &g_cfg.crosshair_size, 2.0f, 24.0f, "%.1f px" );
                        ui_slider_float( "Gap", &g_cfg.crosshair_gap, 0.0f, 12.0f, "%.1f px" );
                        ui_slider_float( "Thickness", &g_cfg.crosshair_thick, 1.0f, 4.0f, "%.1f px" );
                    }
                }
                end_card( );
                ImGui::NextColumn( );
                if ( begin_card( "##cam_fx", icon_kind::sparkle, "Particles & Tracers" ) ) {
                    ui_toggle( "Particles", &g_cfg.particles_enabled );
                    if ( g_cfg.particles_enabled ) {
                        const char* pt_m[] = { "Rain", "Snow", "Sparks", "Matrix", "Sakura", "Fireflies" };
                        ui_combo( "Particle Type", &g_cfg.particles_type, pt_m, 6 );
                    }
                    ui_toggle( "Bullet Tracers", &g_cfg.tracers_enabled, nullptr, g_cfg.col_tracer );
                    if ( g_cfg.tracers_enabled ) {
                        ui_slider_float( "Duration", &g_cfg.tracer_duration, 0.3f, 5.0f, "%.1f s" );
                        ui_slider_float( "Thickness", &g_cfg.tracer_thickness, 0.8f, 6.0f, "%.1f px" );
                    }
                }
                end_card( );
            }
            ImGui::Columns( 1 );
        }

        // --- TAB 3: COSMETICS (Appearance | Custom 3D) ---
        void page_cosmetics( int sub ) {
            begin_two_cols( "##cos_cols" );

            if ( sub == 0 ) {
                bool cos_changed = false;
                if ( begin_card( "##cos_gear", icon_kind::user, "Outfit" ) ) {
                    ImGui::SetNextItemWidth( -1.0f );
                    ImGui::InputTextWithHint( "##csearch", "Search", g_cos_search, sizeof( g_cos_search ) );
                    ImGui::Spacing( );
                    cos_changed |= ui_cosmetic_picker( );
                    if ( g_cos_slot == 1 )
                        cos_changed |= ui_toggle( "Show Mask", &g_cfg.cos_show_mask );
                    if ( ImGui::Button( "Apply", ImVec2( -1.0f, 28.0f ) ) ) {
                        apply_cosmetics_now( );
                        set_toast( "Cosmetics applied" );
                    }
                }
                end_card( );
                ImGui::NextColumn( );
                if ( begin_card( "##cos_app", icon_kind::palette, "Scale" ) ) {
                    ui_slider_float( "Character Scale", &g_cfg.char_scale, 0.4f, 2.5f, "%.2fx" );
                }
                end_card( );
                if ( cos_changed ) apply_cosmetics_now( );
            } else {
                const auto& paks = get_pak_models( );
                if ( begin_card( "##pak_list", icon_kind::sparkle, "Models" ) ) {
                    // Target slot switcher: Local Player vs Enemies
                    const float half_btn = ( ImGui::GetContentRegionAvail( ).x - 8.0f ) * 0.5f;
                    auto target_btn = [&]( const char* lbl, int tab_id ) {
                        const bool act = ( g_pak_target_tab == tab_id );
                        if ( act ) ImGui::PushStyleColor( ImGuiCol_Button, ImVec4( 0.66f, 0.49f, 1.00f, 0.35f ) );
                        if ( ImGui::Button( lbl, ImVec2( half_btn, 26.0f ) ) ) g_pak_target_tab = tab_id;
                        if ( act ) ImGui::PopStyleColor( );
                    };
                    target_btn( "Local Player", 0 );
                    ImGui::SameLine( );
                    target_btn( "Enemies", 1 );

                    int& active_idx = ( g_pak_target_tab == 0 ) ? g_cfg.pak_model_idx : g_cfg.pak_enemy_model_idx;
                    if ( active_idx >= static_cast<int>( paks.size( ) ) ) active_idx = -1;

                    const float avail_w = ImGui::GetContentRegionAvail( ).x;
                    ImGui::SetNextItemWidth( ( std::max )( 80.0f, avail_w - 86.0f ) );
                    ImGui::InputTextWithHint( "##paksearch", "Search", g_pak_search, sizeof( g_pak_search ) );
                    ImGui::SameLine( );
                    if ( ImGui::Button( "Refresh", ImVec2( 78.0f, 0.0f ) ) ) {
                        world_cosmetics_rescan_paks( );
                        set_toast( "Refreshed" );
                    }
                    ImGui::Spacing( );

                    if ( paks.empty( ) ) {
                        ImGui::PushStyleColor( ImGuiCol_Text, ImVec4( 0.52f, 0.52f, 0.60f, 1.0f ) );
                        ImGui::TextWrapped( "%s", OBF_STR( "No models found" ).c_str( ) );
                        ImGui::PopStyleColor( );
                    } else {
                        ImGui::BeginChild( "##pak_scroll", ImVec2( 0.0f, 260.0f ), true );
                        if ( ImGui::Selectable( "None", active_idx < 0, 0, ImVec2( 0.0f, 24.0f ) ) ) {
                            active_idx = -1;
                        }
                        for ( int i = 0; i < static_cast<int>( paks.size( ) ); ++i ) {
                            const auto& pk = paks[ i ];
                            if ( g_pak_search[ 0 ] != '\0' && !str_contains_icase( pk.filename, g_pak_search ) )
                                continue;
                            ImGui::PushID( i );
                            if ( pk.icon_srv ) {
                                ImGui::Image( reinterpret_cast<ImTextureID>( pk.icon_srv ), ImVec2( 26.0f, 26.0f ) );
                                ImGui::SameLine( );
                            }
                            char lbl[ 160 ];
                            std::snprintf( lbl, sizeof( lbl ), "%s", pk.filename.c_str( ) );
                            if ( ImGui::Selectable( lbl, active_idx == i, 0, ImVec2( 0.0f, 26.0f ) ) ) {
                                active_idx = i;
                                if ( g_pak_target_tab == 1 ) g_cfg.pak_apply_enemies = true;
                            }
                            ImGui::PopID( );
                        }
                        ImGui::EndChild( );
                    }
                }
                end_card( );
                ImGui::NextColumn( );
                if ( begin_card( "##pak_opts", icon_kind::sliders, "Transform" ) ) {
                    auto name_for = [&]( int idx ) -> const char* {
                        return ( idx >= 0 && idx < static_cast<int>( paks.size( ) ) ) ? paks[ idx ].filename.c_str( ) : "None";
                    };
                    ImGui::PushStyleColor( ImGuiCol_Text, ImVec4( 0.66f, 0.49f, 1.00f, 1.0f ) );
                    ImGui::Text( "Local: %s", name_for( g_cfg.pak_model_idx ) );
                    ImGui::Text( "Enemy: %s", name_for( g_cfg.pak_enemy_model_idx >= 0 ? g_cfg.pak_enemy_model_idx : ( g_cfg.pak_apply_enemies ? g_cfg.pak_model_idx : -1 ) ) );
                    ImGui::PopStyleColor( );
                    ImGui::Spacing( );

                    ui_slider_float( "Model Scale", &g_cfg.pak_scale, 0.25f, 3.0f, "%.2fx" );
                    ui_slider_float( "Height Offset", &g_cfg.pak_height_off, -2.0f, 2.0f, "%.2f m" );
                    ui_slider_float( "Yaw Rotation", &g_cfg.pak_yaw_deg, -180.0f, 180.0f, "%.0f deg" );
                    ui_toggle( "Animate", &g_cfg.pak_animate );
                    ui_toggle( "Local Player", &g_cfg.pak_first_person );
                    ui_toggle( "Enemies", &g_cfg.pak_apply_enemies );

                    ImGui::Spacing( );
                    ImGui::PushStyleColor( ImGuiCol_Text, ImVec4( 0.52f, 0.52f, 0.60f, 1.0f ) );
                    ImGui::TextWrapped( "%s", get_pak_status_text( ) );
                    ImGui::PopStyleColor( );
                }
                end_card( );
            }
            ImGui::Columns( 1 );
        }

        // --- TAB 4: MISC (Gameplay & HUD) ---
        void page_misc( int ) {
            begin_two_cols( "##misc_cols" );

            if ( begin_card( "##gp_exp", icon_kind::layers, "Gameplay" ) ) {
                ui_toggle( "Fast Loot", &g_cfg.fast_loot, &g_cfg.fast_loot_key );
                ui_slider_float( "Loot Speed Mult", &g_cfg.fast_loot_mult, 1.0f, 10.0f, "%.1fx" );
                ui_toggle( "Freecam", &g_cfg.freecam, &g_cfg.freecam_key );
                ui_slider_float( "Freecam Speed", &g_cfg.freecam_speed, 2.0f, 80.0f, "%.1f m/s" );
            }
            end_card( );
            ImGui::NextColumn( );
            if ( begin_card( "##gp_hud", icon_kind::eye, "HUD" ) ) {
                ui_toggle( "Watermark", &g_cfg.watermark );
                ui_toggle( "Status HUD", &g_cfg.show_ammo_hud );
                ui_toggle( "Hitlog", &g_cfg.show_hitlog );
            }
            end_card( );
            ImGui::Columns( 1 );
        }

        // --- TAB 5: CONFIGS (Slots | Friends) ---
        void page_configs( int sub ) {
            begin_two_cols( "##cfg_cols" );

            if ( sub == 0 ) {
                if ( begin_card( "##cfg_slots", icon_kind::folder, "Slots" ) ) {
                    for ( int s = 0; s < 4; ++s ) {
                        ImGui::PushID( s );
                        const bool is_cur = ( g_cfg.active_slot == s );
                        const ImVec2 rp0 = ImGui::GetCursorScreenPos( );
                        const float rw = ImGui::GetContentRegionAvail( ).x;
                        const float rh = 30.0f;
                        ImDrawList* rdl = ImGui::GetWindowDrawList( );
                        rdl->AddRectFilled( rp0, ImVec2( rp0.x + rw, rp0.y + rh ),
                                            is_cur ? IM_COL32( 28, 25, 44, 255 ) : k_col_bg_pill, 6.0f );
                        rdl->AddRect( rp0, ImVec2( rp0.x + rw, rp0.y + rh ),
                                      is_cur ? IM_COL32( 142, 108, 255, 110 ) : k_col_border, 6.0f );
                        char sl[ 24 ];
                        std::snprintf( sl, sizeof( sl ), "Slot %d", s + 1 );
                        rdl->AddText( ImVec2( rp0.x + 10.0f, rp0.y + ( rh - ImGui::GetFontSize( ) ) * 0.5f ),
                                      is_cur ? k_col_text_bright : k_col_text_muted, sl );
                        if ( is_cur ) {
                            const float bx = rp0.x + 60.0f;
                            rdl->AddRectFilled( ImVec2( bx, rp0.y + 6.0f ), ImVec2( bx + 52.0f, rp0.y + rh - 6.0f ),
                                                k_col_accent_dim, 4.0f );
                            rdl->AddText( ImVec2( bx + 6.0f, rp0.y + ( rh - ImGui::GetFontSize( ) ) * 0.5f ),
                                          k_col_accent_hi, "ACTIVE" );
                        }
                        ImGui::SetCursorScreenPos( ImVec2( rp0.x + rw - 132.0f, rp0.y + 4.0f ) );
                        if ( ImGui::Button( "Load", ImVec2( 60.0f, 22.0f ) ) ) {
                            g_cfg.active_slot = s;
                            if ( load_config( s ) ) {
                                g_cfg.language = 1;
                                apply_cosmetics_now( );
                                set_toast( "Config loaded" );
                            } else {
                                set_toast( "Slot is empty" );
                            }
                        }
                        ImGui::SameLine( );
                        if ( ImGui::Button( "Save", ImVec2( 60.0f, 22.0f ) ) ) {
                            g_cfg.active_slot = s;
                            if ( save_config( s ) ) set_toast( "Config saved" );
                            else set_toast( "Save failed" );
                        }
                        ImGui::SetCursorScreenPos( ImVec2( rp0.x, rp0.y + rh + 4.0f ) );
                        ImGui::Dummy( ImVec2( 0.0f, 0.0f ) );
                        ImGui::PopID( );
                    }
                    ImGui::Spacing( );
                    if ( ImGui::Button( "Reset", ImVec2( -1.0f, 28.0f ) ) ) {
                        reset_config_defaults( );
                        g_cfg.language = 1;
                        apply_cosmetics_now( );
                        set_toast( "Reset to defaults" );
                    }
                }
                end_card( );
            } else {
                if ( begin_card( "##fr_add", icon_kind::user, "Friends" ) ) {
                    ImGui::SetNextItemWidth( -1.0f );
                    ImGui::InputTextWithHint( "##frid", "ID", g_friend_id_buf, sizeof( g_friend_id_buf ) );
                    ImGui::SetNextItemWidth( -1.0f );
                    ImGui::InputTextWithHint( "##frname", "Name", g_friend_name_buf, sizeof( g_friend_name_buf ) );
                    if ( ImGui::Button( "Add", ImVec2( -1.0f, 26.0f ) ) ) {
                        if ( g_friend_id_buf[ 0 ] || g_friend_name_buf[ 0 ] ) {
                            g_cfg.friends.push_back( { g_friend_id_buf, g_friend_name_buf } );
                            g_friend_id_buf[ 0 ] = '\0';
                            g_friend_name_buf[ 0 ] = '\0';
                        }
                    }
                    ImGui::Spacing( );
                    for ( int i = 0; i < static_cast<int>( g_cfg.friends.size( ) ); ++i ) {
                        ImGui::PushID( 1000 + i );
                        ImGui::Text( "%s (%s)", g_cfg.friends[ i ].name.c_str( ), g_cfg.friends[ i ].id.c_str( ) );
                        ImGui::SameLine( ImGui::GetCursorPosX( ) + ImGui::GetContentRegionAvail( ).x - 28.0f );
                        if ( ImGui::SmallButton( "X" ) ) {
                            g_cfg.friends.erase( g_cfg.friends.begin( ) + i );
                            ImGui::PopID( );
                            break;
                        }
                        ImGui::PopID( );
                    }
                }
                end_card( );
                ImGui::NextColumn( );
                if ( begin_card( "##fr_live", icon_kind::target, "Players" ) ) {
                    for ( std::size_t i = 0; i < g_sdk.players.size( ); ++i ) {
                        const auto& p = g_sdk.players[ i ];
                        if ( p.is_local || p.category == entity_category::npc ) continue;
                        ImGui::PushID( 2000 + static_cast<int>( i ) );
                        ImGui::Text( "%s [%.0fm]", p.name.empty( ) ? "Player" : p.name.c_str( ), p.dist );
                        ImGui::SameLine( ImGui::GetCursorPosX( ) + ImGui::GetContentRegionAvail( ).x - 74.0f );
                        bool fr = is_friend_player( p.public_id, p.name );
                        if ( ImGui::SmallButton( fr ? "Remove" : "+ Friend" ) ) {
                            if ( fr ) {
                                g_cfg.friends.erase(
                                    std::remove_if( g_cfg.friends.begin( ), g_cfg.friends.end( ), [&]( const friend_entry& f ) {
                                        return ( !p.public_id.empty( ) && f.id == p.public_id ) || ( !p.name.empty( ) && f.name == p.name );
                                    } ),
                                    g_cfg.friends.end( ) );
                            } else {
                                g_cfg.friends.push_back( { p.public_id, p.name } );
                            }
                        }
                        ImGui::PopID( );
                    }
                }
                end_card( );
            }
            ImGui::Columns( 1 );
        }

        // --- TAB 6: SETTINGS (Menu & Input) ---
        void page_settings( ) {
            begin_two_cols( "##set_cols" );

            if ( begin_card( "##set_menu", icon_kind::gear, "Menu" ) ) {
                ui_hotkey( "Menu Key #1", &g_cfg.menu_key_1 );
                ui_hotkey( "Menu Key #2", &g_cfg.menu_key_2 );
                ui_toggle( "Block Game Clicks", &g_cfg.block_game_input );
            }
            end_card( );
            ImGui::NextColumn( );
            if ( begin_card( "##set_sys", icon_kind::shield, "Panic" ) ) {
                ImGui::PushStyleColor( ImGuiCol_Button, ImVec4( 0.62f, 0.14f, 0.18f, 1.0f ) );
                ImGui::PushStyleColor( ImGuiCol_ButtonHovered, ImVec4( 0.76f, 0.20f, 0.24f, 1.0f ) );
                if ( ImGui::Button( OBF_STR( "Unload" ), ImVec2( -1.0f, 30.0f ) ) ) {
                    request_unload( );
                }
                ImGui::PopStyleColor( 2 );
            }
            end_card( );
            ImGui::Columns( 1 );
        }
    }

    void menu_ui_apply_theme( ) {
        ImGuiStyle& s = ImGui::GetStyle( );
        s.WindowRounding = 12.0f;
        s.ChildRounding = 10.0f;
        s.FrameRounding = 6.0f;
        s.GrabRounding = 6.0f;
        s.PopupRounding = 8.0f;
        s.ScrollbarRounding = 6.0f;
        s.WindowBorderSize = 1.0f;
        s.ChildBorderSize = 1.0f;
        s.FrameBorderSize = 1.0f;
        s.WindowPadding = ImVec2( 0.0f, 0.0f );
        s.FramePadding = ImVec2( 10.0f, 6.0f );
        s.ItemSpacing = ImVec2( 10.0f, 8.0f );
        s.ScrollbarSize = 4.0f;

        auto* c = s.Colors;
        c[ ImGuiCol_Text ]             = ImVec4( 0.918f, 0.925f, 0.957f, 1.0f );
        c[ ImGuiCol_TextDisabled ]     = ImVec4( 0.463f, 0.478f, 0.549f, 1.0f );
        c[ ImGuiCol_WindowBg ]         = ImVec4( 0.055f, 0.063f, 0.086f, 0.99f );
        c[ ImGuiCol_ChildBg ]          = ImVec4( 0.063f, 0.071f, 0.098f, 1.0f );
        c[ ImGuiCol_PopupBg ]          = ImVec4( 0.067f, 0.075f, 0.106f, 0.98f );
        c[ ImGuiCol_Border ]           = ImVec4( 0.118f, 0.129f, 0.180f, 1.0f );
        c[ ImGuiCol_FrameBg ]          = ImVec4( 0.090f, 0.102f, 0.141f, 1.0f );
        c[ ImGuiCol_FrameBgHovered ]   = ImVec4( 0.118f, 0.133f, 0.180f, 1.0f );
        c[ ImGuiCol_FrameBgActive ]    = ImVec4( 0.149f, 0.165f, 0.216f, 1.0f );
        c[ ImGuiCol_TitleBg ]          = ImVec4( 0.055f, 0.063f, 0.086f, 1.0f );
        c[ ImGuiCol_TitleBgActive ]    = ImVec4( 0.055f, 0.063f, 0.086f, 1.0f );
        c[ ImGuiCol_CheckMark ]        = ImVec4( 0.545f, 0.486f, 0.902f, 1.0f );
        c[ ImGuiCol_SliderGrab ]       = ImVec4( 0.545f, 0.486f, 0.902f, 1.0f );
        c[ ImGuiCol_SliderGrabActive ] = ImVec4( 0.690f, 0.643f, 0.961f, 1.0f );
        c[ ImGuiCol_Button ]           = ImVec4( 0.098f, 0.110f, 0.149f, 1.0f );
        c[ ImGuiCol_ButtonHovered ]    = ImVec4( 0.137f, 0.149f, 0.200f, 1.0f );
        c[ ImGuiCol_ButtonActive ]     = ImVec4( 0.545f, 0.486f, 0.902f, 0.72f );
        c[ ImGuiCol_Header ]           = ImVec4( 0.545f, 0.486f, 0.902f, 0.18f );
        c[ ImGuiCol_HeaderHovered ]    = ImVec4( 0.545f, 0.486f, 0.902f, 0.28f );
        c[ ImGuiCol_HeaderActive ]     = ImVec4( 0.545f, 0.486f, 0.902f, 0.38f );
        c[ ImGuiCol_Separator ]        = ImVec4( 0.098f, 0.110f, 0.149f, 1.0f );
        c[ ImGuiCol_ScrollbarBg ]      = ImVec4( 0.0f, 0.0f, 0.0f, 0.0f );
        c[ ImGuiCol_ScrollbarGrab ]    = ImVec4( 0.196f, 0.204f, 0.267f, 0.60f );
    }

    void menu_ui_render( ) {
        g_lang = 1;
        g_cfg.language = 1;
        draw_watermark_and_hud( );

        if ( !g_cfg.menu_open ) {
            g_capturing_vk = nullptr;
            return;
        }

        ImGui::SetNextWindowSize( ImVec2( 920.0f, 620.0f ), ImGuiCond_Always );
        ImGuiWindowFlags wflags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                                  ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
        ImGui::Begin( OBF_STR( "##RobRunSuite" ), &g_cfg.menu_open, wflags );

        const ImVec2 wp = ImGui::GetWindowPos( );
        const ImVec2 ws = ImGui::GetWindowSize( );
        ImDrawList* wdl = ImGui::GetWindowDrawList( );

        constexpr float k_side_w = 192.0f;
        constexpr float k_hdr_h = 54.0f;

        // Sidebar bg drawn here so its left corners follow the window rounding.
        wdl->AddRectFilled( wp, ImVec2( wp.x + k_side_w, wp.y + ws.y ), k_col_bg_sidebar,
                            ImGui::GetStyle( ).WindowRounding, ImDrawFlags_RoundCornersLeft );

        // --- LEFT SIDEBAR ---
        ImGui::PushStyleColor( ImGuiCol_ChildBg, ImVec4( 0.0f, 0.0f, 0.0f, 0.0f ) );
        ImGui::PushStyleVar( ImGuiStyleVar_WindowPadding, ImVec2( 14.0f, 16.0f ) );
        ImGui::PushStyleVar( ImGuiStyleVar_ItemSpacing, ImVec2( 0.0f, 2.0f ) );
        ImGui::BeginChild( "##sidebar", ImVec2( k_side_w, ws.y ), false,
                           ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_AlwaysUseWindowPadding );
        {
            ImDrawList* sdl = ImGui::GetWindowDrawList( );
            const ImVec2 sp = ImGui::GetWindowPos( );
            sdl->AddLine( ImVec2( sp.x + k_side_w - 1.0f, sp.y ), ImVec2( sp.x + k_side_w - 1.0f, sp.y + ws.y ), k_col_divider, 1.0f );

            // Brand Header
            sdl->AddRectFilled( ImVec2( sp.x + 15.0f, sp.y + 15.0f ), ImVec2( sp.x + 41.0f, sp.y + 41.0f ), k_col_accent_dim, 7.0f );
            draw_icon( sdl, ImVec2( sp.x + 28.0f, sp.y + 28.0f ), 17.0f, icon_kind::diamond, k_col_accent_hi );
            sdl->AddText( ImVec2( sp.x + 50.0f, sp.y + 28.0f - ImGui::GetFontSize( ) * 0.5f ), k_col_text_bright, OBF_STR( "VOLSNAP" ) );
            ImGui::SetCursorPosY( 66.0f );

            struct nav_item { int tab; const char* group; icon_kind ic; const char* name; };
            static constexpr nav_item k_nav[] = {
                { 0, "COMBAT",  icon_kind::aimbot,  "Aimbot" },
                { 1, "VISUALS", icon_kind::eye,     "Visuals" },
                { 2, nullptr,   icon_kind::globe,   "World" },
                { 3, nullptr,   icon_kind::sparkle, "Cosmetics" },
                { 4, "GENERAL", icon_kind::layers,  "Misc" },
                { 5, nullptr,   icon_kind::folder,  "Configs" },
                { 6, nullptr,   icon_kind::gear,    "Settings" }
            };

            for ( const auto& item : k_nav ) {
                if ( item.group ) {
                    ImGui::Dummy( ImVec2( 0.0f, 12.0f ) );
                    const ImVec2 gp = ImGui::GetCursorScreenPos( );
                    sdl->AddText( ImVec2( gp.x + 10.0f, gp.y ), IM_COL32( 84, 88, 108, 255 ), item.group );
                    ImGui::Dummy( ImVec2( 0.0f, ImGui::GetFontSize( ) + 6.0f ) );
                }
                const bool active = ( g_active_tab == item.tab );
                const ImVec2 bp = ImGui::GetCursorScreenPos( );
                const float bw = k_side_w - 28.0f;
                const float bh = 32.0f;
                ImGui::PushID( item.tab );
                if ( ImGui::InvisibleButton( "##nav", ImVec2( bw, bh ) ) ) {
                    if ( g_active_tab != item.tab ) {
                        g_active_tab = item.tab;
                        g_capturing_vk = nullptr;
                    }
                }
                const bool hov = ImGui::IsItemHovered( );
                const float act_t = anim_step( ImGui::GetID( "##nact" ), active ? 1.0f : 0.0f, 16.0f );
                const float hov_t = anim_step( ImGui::GetID( "##nhov" ), ( hov && !active ) ? 1.0f : 0.0f, 16.0f );
                if ( act_t > 0.02f || hov_t > 0.02f ) {
                    const int bg_a_act = static_cast<int>( 46.0f * act_t );
                    const int bg_a_hov = static_cast<int>( 120.0f * hov_t );
                    const ImU32 bg_col = active
                        ? IM_COL32( 139, 124, 230, bg_a_act )
                        : IM_COL32( 22, 24, 34, bg_a_hov );
                    sdl->AddRectFilled( bp, ImVec2( bp.x + bw, bp.y + bh ), bg_col, 8.0f );
                }
                if ( act_t > 0.02f ) {
                    const float bar_h = 18.0f * act_t;
                    const float bar_cy = bp.y + bh * 0.5f;
                    sdl->AddRectFilled( ImVec2( bp.x - 2.0f, bar_cy - bar_h * 0.5f ),
                                        ImVec2( bp.x + 1.0f, bar_cy + bar_h * 0.5f ), k_col_accent_hi, 1.5f );
                }
                const ImU32 ic_col = lerp_col( hov ? k_col_text_bright : k_col_text_muted, k_col_accent_hi, act_t );
                const ImU32 tx_col = lerp_col( hov ? k_col_text_bright : k_col_text_muted, k_col_text_bright, act_t );
                draw_icon( sdl, ImVec2( bp.x + 19.0f, bp.y + bh * 0.5f ), 14.0f, item.ic, ic_col );
                sdl->AddText( ImVec2( bp.x + 37.0f, bp.y + ( bh - ImGui::GetFontSize( ) ) * 0.5f ), tx_col, item.name );
                ImGui::PopID( );
            }

            // Bottom Footer Profile Strip
            const float fy = sp.y + ws.y - 56.0f;
            sdl->AddLine( ImVec2( sp.x, fy ), ImVec2( sp.x + k_side_w - 1.0f, fy ), k_col_divider, 1.0f );
            sdl->AddCircleFilled( ImVec2( sp.x + 28.0f, fy + 28.0f ), 14.0f, k_col_accent_dim, 20 );
            sdl->AddCircle( ImVec2( sp.x + 28.0f, fy + 28.0f ), 14.0f, k_col_accent, 20, 1.0f );
            draw_icon( sdl, ImVec2( sp.x + 28.0f, fy + 28.0f ), 12.0f, icon_kind::user, k_col_accent_hi );

            char status_line[ 48 ];
            std::snprintf( status_line, sizeof( status_line ), "%s | %.0f fps",
                           g_sdk.h.in_battle ? "In Battle" : "Lobby", ImGui::GetIO( ).Framerate );
            sdl->AddText( ImVec2( sp.x + 50.0f, fy + 13.0f ), k_col_text_bright, OBF_STR( "VOLSNAP" ) );
            sdl->AddCircleFilled( ImVec2( sp.x + 53.5f, fy + 36.0f ), 3.2f,
                                  g_sdk.h.in_battle ? k_col_status_ok : k_col_status_warn, 12 );
            sdl->AddText( ImVec2( sp.x + 62.0f, fy + 29.0f ), k_col_text_muted, status_line );

            ImGui::SetCursorScreenPos( ImVec2( sp.x + k_side_w - 34.0f, fy + 16.0f ) );
            if ( ImGui::InvisibleButton( "##footer_gear", ImVec2( 24.0f, 24.0f ) ) ) {
                g_active_tab = 6;
                g_capturing_vk = nullptr;
            }
            draw_icon( sdl, ImVec2( sp.x + k_side_w - 22.0f, fy + 28.0f ), 13.0f, icon_kind::gear,
                       ImGui::IsItemHovered( ) ? k_col_accent_hi : k_col_text_muted );
        }
        ImGui::EndChild( );
        ImGui::PopStyleVar( 2 );
        ImGui::PopStyleColor( );

        // --- RIGHT AREA: TOP SUB-TAB HEADER + BODY ---
        ImGui::SetCursorScreenPos( ImVec2( wp.x + k_side_w, wp.y ) );
        ImGui::BeginChild( "##main_area", ImVec2( ws.x - k_side_w, ws.y ), false, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoBackground );
        {
            ImDrawList* mdl = ImGui::GetWindowDrawList( );
            const ImVec2 mp = ImGui::GetWindowPos( );
            mdl->AddLine( ImVec2( mp.x, mp.y + k_hdr_h ), ImVec2( mp.x + ws.x - k_side_w, mp.y + k_hdr_h ), k_col_divider, 1.0f );

            struct sub_info { icon_kind ic; const char* title; const char* subs[ 3 ]; int cnt; };
            static constexpr sub_info k_tabs[ 7 ] = {
                { icon_kind::aimbot,  "Aimbot",    { "General", "Weapons", "Anti-Aim" }, 3 },
                { icon_kind::eye,     "Visuals",   { "Players", "Chams", "Radar" }, 3 },
                { icon_kind::globe,   "World",     { "Loot", "Atmosphere", "Camera" }, 3 },
                { icon_kind::sparkle, "Cosmetics", { "Appearance", "Models", "" }, 2 },
                { icon_kind::layers,  "Misc",      { "General", "", "" }, 1 },
                { icon_kind::folder,  "Configs",   { "Slots", "Friends", "" }, 2 },
                { icon_kind::gear,    "Settings",  { "Menu", "", "" }, 1 }
            };
            const auto& info = k_tabs[ std::clamp( g_active_tab, 0, 6 ) ];
            g_sub_tab[ g_active_tab ] = std::clamp( g_sub_tab[ g_active_tab ], 0, info.cnt - 1 );

            const float mid_y = mp.y + k_hdr_h * 0.5f;
            draw_icon( mdl, ImVec2( mp.x + 26.0f, mid_y ), 15.0f, info.ic, k_col_accent_hi );
            mdl->AddText( ImVec2( mp.x + 42.0f, mid_y - ImGui::GetFontSize( ) * 0.5f ), k_col_text_bright, info.title );
            const float tw = ImGui::CalcTextSize( info.title ).x;

            float sx = mp.x + 60.0f + tw + 18.0f;
            for ( int s = 0; s < info.cnt; ++s ) {
                const bool sact = ( g_sub_tab[ g_active_tab ] == s );
                const char* slbl = info.subs[ s ];
                const ImVec2 lsz = ImGui::CalcTextSize( slbl );
                const float pw = lsz.x + 18.0f;
                ImGui::SetCursorScreenPos( ImVec2( sx, mp.y + 13.0f ) );
                ImGui::PushID( 300 + s );
                if ( ImGui::InvisibleButton( "##sub", ImVec2( pw, 28.0f ) ) ) {
                    if ( g_sub_tab[ g_active_tab ] != s ) {
                        g_sub_tab[ g_active_tab ] = s;
                        g_capturing_vk = nullptr;
                    }
                }
                const bool shov = ImGui::IsItemHovered( );
                const float ul_t = anim_step( ImGui::GetID( "##subul" ), sact ? 1.0f : 0.0f, 18.0f );
                mdl->AddText( ImVec2( sx + ( pw - lsz.x ) * 0.5f, mid_y - lsz.y * 0.5f ),
                              sact ? k_col_text_bright : ( shov ? k_col_text_bright : k_col_text_muted ), slbl );
                if ( ul_t > 0.02f ) {
                    const float bar_w = ( pw - 14.0f ) * ul_t;
                    const float bar_cx = sx + pw * 0.5f;
                    mdl->AddRectFilled( ImVec2( bar_cx - bar_w * 0.5f, mp.y + k_hdr_h - 2.0f ),
                                        ImVec2( bar_cx + bar_w * 0.5f, mp.y + k_hdr_h - 0.5f ),
                                        k_col_accent_hi, 0.75f );
                }
                ImGui::PopID( );
                sx += pw + 10.0f;
            }

            const std::uint64_t now_toast = GetTickCount64( );
            if ( !g_status_toast.empty( ) && now_toast < g_toast_until_ms ) {
                const float rem = static_cast<float>( g_toast_until_ms - now_toast );
                const float fade = std::clamp( rem / 400.0f, 0.0f, 1.0f );
                const int alpha = static_cast<int>( 255.0f * fade );
                const ImVec2 tsz = ImGui::CalcTextSize( g_status_toast.c_str( ) );
                const float tx1 = mp.x + ( ws.x - k_side_w ) - 44.0f;
                const float tx0 = tx1 - tsz.x - 18.0f;
                mdl->AddRectFilled( ImVec2( tx0, mp.y + 14.0f ), ImVec2( tx1, mp.y + 40.0f ),
                                    IM_COL32( 142, 108, 255, static_cast<int>( 36.0f * fade ) ), 6.0f );
                mdl->AddRect( ImVec2( tx0, mp.y + 14.0f ), ImVec2( tx1, mp.y + 40.0f ),
                              IM_COL32( 142, 108, 255, static_cast<int>( 110.0f * fade ) ), 6.0f );
                mdl->AddText( ImVec2( tx0 + 9.0f, mid_y - tsz.y * 0.5f ),
                              IM_COL32( 182, 152, 255, alpha ), g_status_toast.c_str( ) );
            }
            ImGui::SetCursorScreenPos( ImVec2( mp.x + ( ws.x - k_side_w ) - 36.0f, mp.y + 14.0f ) );
            if ( ImGui::InvisibleButton( "##close_btn", ImVec2( 24.0f, 24.0f ) ) ) {
                g_cfg.menu_open = false;
            }
            const bool chov = ImGui::IsItemHovered( );
            const ImVec2 cc( mp.x + ( ws.x - k_side_w ) - 24.0f, mid_y );
            mdl->AddLine( ImVec2( cc.x - 4, cc.y - 4 ), ImVec2( cc.x + 4, cc.y + 4 ), chov ? k_col_accent : k_col_text_muted, 1.5f );
            mdl->AddLine( ImVec2( cc.x + 4, cc.y - 4 ), ImVec2( cc.x - 4, cc.y + 4 ), chov ? k_col_accent : k_col_text_muted, 1.5f );

            ImGui::SetCursorScreenPos( ImVec2( mp.x, mp.y + k_hdr_h + 1.0f ) );
            ImGui::PushStyleVar( ImGuiStyleVar_WindowPadding, ImVec2( 16.0f, 16.0f ) );
            ImGui::BeginChild( "##cards_body", ImVec2( ws.x - k_side_w, ws.y - k_hdr_h - 1.0f ), false, ImGuiWindowFlags_AlwaysUseWindowPadding | ImGuiWindowFlags_NoBackground );
            switch ( g_active_tab ) {
            case 0: page_aimbot( g_sub_tab[ 0 ] ); break;
            case 1: page_visuals( g_sub_tab[ 1 ] ); break;
            case 2: page_world( g_sub_tab[ 2 ] ); break;
            case 3: page_cosmetics( g_sub_tab[ 3 ] ); break;
            case 4: page_misc( g_sub_tab[ 4 ] ); break;
            case 5: page_configs( g_sub_tab[ 5 ] ); break;
            case 6: page_settings( ); break;
            default: break;
            }
            ImGui::EndChild( );
            ImGui::PopStyleVar( );
        }
        ImGui::EndChild( );

        ImGui::End( );
    }
}

