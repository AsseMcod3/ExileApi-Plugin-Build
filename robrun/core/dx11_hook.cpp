// robrun_internal/core/dx11_hook.cpp
// C++23 / robrun_internal / user-mode / x64 / Windows 10-11
#include "dx11_hook.hpp"
#include "config.hpp"
#include "il2cpp.hpp"
#include "localization.hpp"
#include "menu_ui.hpp"
#include "obf_str.hpp"
#include "../game/robrun_sdk.hpp"
#include "../features/aim_combat.hpp"
#include "../features/visuals_esp.hpp"
#include "../features/world_cosmetics.hpp"

#include "../../VolsnapFn/overlay/imgui/imgui.h"
#include "../../VolsnapFn/overlay/imgui/imgui_impl_dx11.h"

#include <Windows.h>
#include <d3dcommon.h>
#include <dxgi1_5.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <vector>

namespace {
    // Precompiled DXBC bytecode for imgui_impl_dx11.cpp (vs_4_0 / ps_4_0) — eliminates LoadLibraryA("d3dcompiler_47.dll").
    const BYTE k_imgui_vs_dxbc[] = {
         68,  88,  66,  67, 122,  84, 132, 150, 223, 209, 158,  33, 253, 133, 134,  61,
         40, 209,   3, 174,   1,   0,   0,   0, 108,   3,   0,   0,   5,   0,   0,   0,
         52,   0,   0,   0,   4,   1,   0,   0, 116,   1,   0,   0, 232,   1,   0,   0,
        240,   2,   0,   0,  82,  68,  69,  70, 200,   0,   0,   0,   1,   0,   0,   0,
         76,   0,   0,   0,   1,   0,   0,   0,  28,   0,   0,   0,   0,   4, 254, 255,
          0,   1,   0,   0, 160,   0,   0,   0,  60,   0,   0,   0,   0,   0,   0,   0,
          0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
          1,   0,   0,   0,   1,   0,   0,   0, 118, 101, 114, 116, 101, 120,  66, 117,
        102, 102, 101, 114,   0, 171, 171, 171,  60,   0,   0,   0,   1,   0,   0,   0,
        100,   0,   0,   0,  64,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
        124,   0,   0,   0,   0,   0,   0,   0,  64,   0,   0,   0,   2,   0,   0,   0,
        144,   0,   0,   0,   0,   0,   0,   0,  80, 114, 111, 106, 101,  99, 116, 105,
        111, 110,  77,  97, 116, 114, 105, 120,   0, 171, 171, 171,   3,   0,   3,   0,
          4,   0,   4,   0,   0,   0,   0,   0,   0,   0,   0,   0,  77, 105,  99, 114,
        111, 115, 111, 102, 116,  32,  40,  82,  41,  32,  72,  76,  83,  76,  32,  83,
        104,  97, 100, 101, 114,  32,  67, 111, 109, 112, 105, 108, 101, 114,  32,  49,
         48,  46,  49,   0,  73,  83,  71,  78, 104,   0,   0,   0,   3,   0,   0,   0,
          8,   0,   0,   0,  80,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
          3,   0,   0,   0,   0,   0,   0,   0,   3,   3,   0,   0,  89,   0,   0,   0,
          0,   0,   0,   0,   0,   0,   0,   0,   3,   0,   0,   0,   1,   0,   0,   0,
         15,  15,   0,   0,  95,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
          3,   0,   0,   0,   2,   0,   0,   0,   3,   3,   0,   0,  80,  79,  83,  73,
         84,  73,  79,  78,   0,  67,  79,  76,  79,  82,   0,  84,  69,  88,  67,  79,
         79,  82,  68,   0,  79,  83,  71,  78, 108,   0,   0,   0,   3,   0,   0,   0,
          8,   0,   0,   0,  80,   0,   0,   0,   0,   0,   0,   0,   1,   0,   0,   0,
          3,   0,   0,   0,   0,   0,   0,   0,  15,   0,   0,   0,  92,   0,   0,   0,
          0,   0,   0,   0,   0,   0,   0,   0,   3,   0,   0,   0,   1,   0,   0,   0,
         15,   0,   0,   0,  98,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
          3,   0,   0,   0,   2,   0,   0,   0,   3,  12,   0,   0,  83,  86,  95,  80,
         79,  83,  73,  84,  73,  79,  78,   0,  67,  79,  76,  79,  82,   0,  84,  69,
         88,  67,  79,  79,  82,  68,   0, 171,  83,  72,  68,  82,   0,   1,   0,   0,
         64,   0,   1,   0,  64,   0,   0,   0,  89,   0,   0,   4,  70, 142,  32,   0,
          0,   0,   0,   0,   4,   0,   0,   0,  95,   0,   0,   3,  50,  16,  16,   0,
          0,   0,   0,   0,  95,   0,   0,   3, 242,  16,  16,   0,   1,   0,   0,   0,
         95,   0,   0,   3,  50,  16,  16,   0,   2,   0,   0,   0, 103,   0,   0,   4,
        242,  32,  16,   0,   0,   0,   0,   0,   1,   0,   0,   0, 101,   0,   0,   3,
        242,  32,  16,   0,   1,   0,   0,   0, 101,   0,   0,   3,  50,  32,  16,   0,
          2,   0,   0,   0, 104,   0,   0,   2,   1,   0,   0,   0,  56,   0,   0,   8,
        242,   0,  16,   0,   0,   0,   0,   0,  86,  21,  16,   0,   0,   0,   0,   0,
         70, 142,  32,   0,   0,   0,   0,   0,   1,   0,   0,   0,  50,   0,   0,  10,
        242,   0,  16,   0,   0,   0,   0,   0,  70, 142,  32,   0,   0,   0,   0,   0,
          0,   0,   0,   0,   6,  16,  16,   0,   0,   0,   0,   0,  70,  14,  16,   0,
          0,   0,   0,   0,   0,   0,   0,   8, 242,  32,  16,   0,   0,   0,   0,   0,
         70,  14,  16,   0,   0,   0,   0,   0,  70, 142,  32,   0,   0,   0,   0,   0,
          3,   0,   0,   0,  54,   0,   0,   5, 242,  32,  16,   0,   1,   0,   0,   0,
         70,  30,  16,   0,   1,   0,   0,   0,  54,   0,   0,   5,  50,  32,  16,   0,
          2,   0,   0,   0,  70,  16,  16,   0,   2,   0,   0,   0,  62,   0,   0,   1,
         83,  84,  65,  84, 116,   0,   0,   0,   6,   0,   0,   0,   1,   0,   0,   0,
          0,   0,   0,   0,   6,   0,   0,   0,   3,   0,   0,   0,   0,   0,   0,   0,
          0,   0,   0,   0,   1,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
          0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
          0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
          0,   0,   0,   0,   2,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
          0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
          0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0
    };
    static_assert( sizeof( k_imgui_vs_dxbc ) == 876, "VS DXBC length mismatch" );

    const BYTE k_imgui_ps_dxbc[] = {
         68,  88,  66,  67, 158, 206, 133, 114, 167, 151,  82, 180, 109, 196,  40, 250,
         16, 192, 210, 193,   1,   0,   0,   0, 148,   2,   0,   0,   5,   0,   0,   0,
         52,   0,   0,   0, 212,   0,   0,   0,  72,   1,   0,   0, 124,   1,   0,   0,
         24,   2,   0,   0,  82,  68,  69,  70, 152,   0,   0,   0,   0,   0,   0,   0,
          0,   0,   0,   0,   2,   0,   0,   0,  28,   0,   0,   0,   0,   4, 255, 255,
          0,   1,   0,   0, 110,   0,   0,   0,  92,   0,   0,   0,   3,   0,   0,   0,
          0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
          1,   0,   0,   0,   0,   0,   0,   0, 101,   0,   0,   0,   2,   0,   0,   0,
          5,   0,   0,   0,   4,   0,   0,   0, 255, 255, 255, 255,   0,   0,   0,   0,
          1,   0,   0,   0,  12,   0,   0,   0, 115,  97, 109, 112, 108, 101, 114,  48,
          0, 116, 101, 120, 116, 117, 114, 101,  48,   0,  77, 105,  99, 114, 111, 115,
        111, 102, 116,  32,  40,  82,  41,  32,  72,  76,  83,  76,  32,  83, 104,  97,
        100, 101, 114,  32,  67, 111, 109, 112, 105, 108, 101, 114,  32,  49,  48,  46,
         49,   0, 171, 171,  73,  83,  71,  78, 108,   0,   0,   0,   3,   0,   0,   0,
          8,   0,   0,   0,  80,   0,   0,   0,   0,   0,   0,   0,   1,   0,   0,   0,
          3,   0,   0,   0,   0,   0,   0,   0,  15,   0,   0,   0,  92,   0,   0,   0,
          0,   0,   0,   0,   0,   0,   0,   0,   3,   0,   0,   0,   1,   0,   0,   0,
         15,  15,   0,   0,  98,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
          3,   0,   0,   0,   2,   0,   0,   0,   3,   3,   0,   0,  83,  86,  95,  80,
         79,  83,  73,  84,  73,  79,  78,   0,  67,  79,  76,  79,  82,   0,  84,  69,
         88,  67,  79,  79,  82,  68,   0, 171,  79,  83,  71,  78,  44,   0,   0,   0,
          1,   0,   0,   0,   8,   0,   0,   0,  32,   0,   0,   0,   0,   0,   0,   0,
          0,   0,   0,   0,   3,   0,   0,   0,   0,   0,   0,   0,  15,   0,   0,   0,
         83,  86,  95,  84,  97, 114, 103, 101, 116,   0, 171, 171,  83,  72,  68,  82,
        148,   0,   0,   0,  64,   0,   0,   0,  37,   0,   0,   0,  90,   0,   0,   3,
          0,  96,  16,   0,   0,   0,   0,   0,  88,  24,   0,   4,   0, 112,  16,   0,
          0,   0,   0,   0,  85,  85,   0,   0,  98,  16,   0,   3, 242,  16,  16,   0,
          1,   0,   0,   0,  98,  16,   0,   3,  50,  16,  16,   0,   2,   0,   0,   0,
        101,   0,   0,   3, 242,  32,  16,   0,   0,   0,   0,   0, 104,   0,   0,   2,
          1,   0,   0,   0,  69,   0,   0,   9, 242,   0,  16,   0,   0,   0,   0,   0,
         70,  16,  16,   0,   2,   0,   0,   0,  70, 126,  16,   0,   0,   0,   0,   0,
          0,  96,  16,   0,   0,   0,   0,   0,  56,   0,   0,   7, 242,  32,  16,   0,
          0,   0,   0,   0,  70,  14,  16,   0,   0,   0,   0,   0,  70,  30,  16,   0,
          1,   0,   0,   0,  62,   0,   0,   1,  83,  84,  65,  84, 116,   0,   0,   0,
          3,   0,   0,   0,   1,   0,   0,   0,   0,   0,   0,   0,   3,   0,   0,   0,
          1,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   1,   0,   0,   0,
          0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
          0,   0,   0,   0,   0,   0,   0,   0,   1,   0,   0,   0,   0,   0,   0,   0,
          0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
          0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
          0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
          0,   0,   0,   0
    };
    static_assert( sizeof( k_imgui_ps_dxbc ) == 660, "PS DXBC length mismatch" );

    class static_dxbc_blob final : public ID3DBlob {
    public:
        static_dxbc_blob( const void* data, SIZE_T size ) : m_data( data ), m_size( size ) {}
        HRESULT STDMETHODCALLTYPE QueryInterface( REFIID riid, void** ppv ) override {
            if ( !ppv ) return E_POINTER;
            if ( riid == __uuidof( IUnknown ) || riid == __uuidof( ID3DBlob ) ) {
                *ppv = static_cast<ID3DBlob*>( this );
                AddRef( );
                return S_OK;
            }
            *ppv = nullptr;
            return E_NOINTERFACE;
        }
        ULONG STDMETHODCALLTYPE AddRef( ) override { return m_ref.fetch_add( 1, std::memory_order_relaxed ) + 1; }
        ULONG STDMETHODCALLTYPE Release( ) override {
            const ULONG n = m_ref.fetch_sub( 1, std::memory_order_acq_rel ) - 1;
            if ( n == 0 ) delete this;
            return n;
        }
        LPVOID STDMETHODCALLTYPE GetBufferPointer( ) override { return const_cast<void*>( m_data ); }
        SIZE_T STDMETHODCALLTYPE GetBufferSize( ) override { return m_size; }
    private:
        const void* m_data;
        SIZE_T m_size;
        std::atomic<ULONG> m_ref{ 1 };
    };
}

extern "C" HRESULT WINAPI D3DCompile(
    LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*,
    LPCSTR, LPCSTR pTarget, UINT, UINT, ID3DBlob** ppCode, ID3DBlob** ) {
    if ( !ppCode || !pTarget ) return E_INVALIDARG;
    if ( std::strncmp( pTarget, "vs_", 3 ) == 0 ) {
        *ppCode = new static_dxbc_blob( k_imgui_vs_dxbc, sizeof( k_imgui_vs_dxbc ) );
        return S_OK;
    }
    if ( std::strncmp( pTarget, "ps_", 3 ) == 0 ) {
        *ppCode = new static_dxbc_blob( k_imgui_ps_dxbc, sizeof( k_imgui_ps_dxbc ) );
        return S_OK;
    }
    *ppCode = nullptr;
    return E_FAIL;
}

namespace rr {
    namespace {
        // --- Main-thread input & timing snapshot (updated on Unity Main Thread via UnityEngine.Input) ---
        std::array<std::atomic<bool>, 256> g_vk_down{};
        std::atomic<float> g_mouse_x{ -1.0f };
        std::atomic<float> g_mouse_y{ -1.0f };
        std::atomic<float> g_wheel_accum{ 0.0f };
        CRITICAL_SECTION g_char_cs{};
        bool g_char_cs_inited = false;
        std::vector<std::uint16_t> g_queued_chars;

        // UnityEngine.Input resolved handles (Main Thread only)
        using unity_get_key_icall_t = std::uint8_t( *)( int );
        using unity_get_mouse_icall_t = std::uint8_t( *)( int );
        unity_get_key_icall_t g_icall_get_key = nullptr;
        unity_get_mouse_icall_t g_icall_get_mouse = nullptr;
        const il2::MethodInfo* g_m_input_get_key = nullptr;
        const il2::MethodInfo* g_m_input_get_mouse = nullptr;
        const il2::MethodInfo* g_m_input_mouse_pos = nullptr;
        const il2::MethodInfo* g_m_input_scroll = nullptr;
        const il2::MethodInfo* g_m_input_str = nullptr;
        bool g_input_resolved = false;
        bool g_unity_input_usable = false;

        int vk_to_unity_keycode( int vk ) {
            if ( vk >= 'A' && vk <= 'Z' ) return 97 + ( vk - 'A' );
            if ( vk >= '0' && vk <= '9' ) return 48 + ( vk - '0' );
            if ( vk >= VK_F1 && vk <= VK_F12 ) return 282 + ( vk - VK_F1 );
            switch ( vk ) {
            case VK_BACK:       return 8;
            case VK_TAB:        return 9;
            case VK_RETURN:     return 13;
            case VK_ESCAPE:     return 27;
            case VK_SPACE:      return 32;
            case VK_OEM_7:      return 39;
            case VK_OEM_COMMA:  return 44;
            case VK_OEM_MINUS:  return 45;
            case VK_OEM_PERIOD: return 46;
            case VK_OEM_2:      return 47;
            case VK_OEM_1:      return 59;
            case VK_OEM_PLUS:   return 61;
            case VK_OEM_4:      return 91;
            case VK_OEM_5:      return 92;
            case VK_OEM_6:      return 93;
            case VK_OEM_3:      return 96;
            case VK_DELETE:     return 127;
            case VK_UP:         return 273;
            case VK_DOWN:       return 274;
            case VK_RIGHT:      return 275;
            case VK_LEFT:       return 276;
            case VK_INSERT:     return 277;
            case VK_HOME:       return 278;
            case VK_END:        return 279;
            case VK_PRIOR:      return 280;
            case VK_NEXT:       return 281;
            case VK_CAPITAL:    return 301;
            case VK_RSHIFT:     return 303;
            case VK_LSHIFT:     return 304;
            case VK_RCONTROL:   return 305;
            case VK_LCONTROL:   return 306;
            case VK_RMENU:      return 307;
            case VK_LMENU:      return 308;
            default:            return 0;
            }
        }

        int vk_to_unity_mouse_btn( int vk ) {
            switch ( vk ) {
            case VK_LBUTTON:  return 0;
            case VK_RBUTTON:  return 1;
            case VK_MBUTTON:  return 2;
            case VK_XBUTTON1: return 3;
            case VK_XBUTTON2: return 4;
            default:          return -1;
            }
        }

        void resolve_unity_input( ) {
            if ( g_input_resolved ) return;
            g_input_resolved = true;

            auto* inp_cls = il2::find_class( "UnityEngine", "Input" );
            if ( !inp_cls ) return;

            // Strictly match KeyCode overload — NEVER fall back to GetKey(System.String), which would
            // interpret an integer keycode as an Il2CppString* and dereference an invalid pointer.
            g_m_input_get_key = il2::find_method_with_param_type( inp_cls, "GetKey", 1, 0, "KeyCode" );
            if ( !g_m_input_get_key )
                g_m_input_get_key = il2::find_method_with_param_type( inp_cls, "GetKeyInt", 1, 0, "KeyCode" );
            g_m_input_get_mouse = il2::find_method_with_param_type( inp_cls, "GetMouseButton", 1, 0, "Int32" );
            if ( !g_m_input_get_mouse )
                g_m_input_get_mouse = il2::find_method( inp_cls, "GetMouseButton", 1 );
            g_m_input_mouse_pos = il2::find_method( inp_cls, "get_mousePosition", 0 );
            g_m_input_scroll = il2::find_method( inp_cls, "get_mouseScrollDelta", 0 );
            g_m_input_str = il2::find_method( inp_cls, "get_inputString", 0 );

            // Probe once via il2cpp_runtime_invoke (exception-safe) so we detect InputSystem-only titles
            // instead of calling methodPointer directly and letting an InvalidOperationException crash.
            if ( g_m_input_get_key ) {
                int test_kc = 27; // KeyCode.Escape
                void* args[ 1 ] = { &test_kc };
                if ( il2::invoke_safe( g_m_input_get_key, nullptr, args ) != nullptr ) {
                    g_unity_input_usable = true;
                } else {
                    g_m_input_get_key = nullptr;
                }
            }
            if ( g_unity_input_usable ) {
                if ( void* fn = il2::resolve_icall_cached( "UnityEngine.Input::GetKeyInt(UnityEngine.KeyCode)" ) )
                    g_icall_get_key = reinterpret_cast<unity_get_key_icall_t>( fn );
                if ( void* fn = il2::resolve_icall_cached( "UnityEngine.Input::GetMouseButton(System.Int32)" ) )
                    g_icall_get_mouse = reinterpret_cast<unity_get_mouse_icall_t>( fn );
            }
        }

        bool query_unity_key_raw( int keycode ) {
            if ( !g_unity_input_usable || !keycode ) return false;
            if ( g_icall_get_key )
                return g_icall_get_key( keycode ) != 0;
            if ( g_m_input_get_key && il2::is_exec_addr( il2::g_api.game_assembly, g_m_input_get_key->methodPointer ) ) {
                using fn_t = std::uint8_t( *)( int, const il2::MethodInfo* );
                return reinterpret_cast<fn_t>( g_m_input_get_key->methodPointer )( keycode, g_m_input_get_key ) != 0;
            }
            return false;
        }

        bool query_unity_mouse_raw( int btn ) {
            if ( !g_unity_input_usable || btn < 0 ) return false;
            if ( g_icall_get_mouse )
                return g_icall_get_mouse( btn ) != 0;
            if ( g_m_input_get_mouse && il2::is_exec_addr( il2::g_api.game_assembly, g_m_input_get_mouse->methodPointer ) ) {
                using fn_t = std::uint8_t( *)( int, const il2::MethodInfo* );
                return reinterpret_cast<fn_t>( g_m_input_get_mouse->methodPointer )( btn, g_m_input_get_mouse ) != 0;
            }
            return false;
        }

        HWND g_hwnd = nullptr;
        HWND g_out_hwnd = nullptr;

        void poll_unity_input_main_thread( int screen_h ) {
            resolve_unity_input( );

            if ( !g_unity_input_usable ) {
                // Fallback when UnityEngine.Input throws/is stripped: synchronous main-thread queue state only.
                for ( int vk = 1; vk < 255; ++vk ) {
                    const bool down = ( GetKeyState( vk ) & 0x8000 ) != 0;
                    g_vk_down[ vk ].store( down, std::memory_order_relaxed );
                }
                if ( g_out_hwnd ) {
                    POINT pt{};
                    if ( GetCursorPos( &pt ) && ScreenToClient( g_out_hwnd, &pt ) ) {
                        g_mouse_x.store( static_cast<float>( pt.x ), std::memory_order_relaxed );
                        g_mouse_y.store( static_cast<float>( pt.y ), std::memory_order_relaxed );
                    }
                }
                return;
            }

            for ( int vk = 1; vk < 255; ++vk ) {
                bool down = false;
                if ( const int mb = vk_to_unity_mouse_btn( vk ); mb >= 0 ) {
                    down = query_unity_mouse_raw( mb );
                } else if ( vk == VK_SHIFT ) {
                    down = query_unity_key_raw( 304 ) || query_unity_key_raw( 303 );
                } else if ( vk == VK_CONTROL ) {
                    down = query_unity_key_raw( 306 ) || query_unity_key_raw( 305 );
                } else if ( vk == VK_MENU ) {
                    down = query_unity_key_raw( 308 ) || query_unity_key_raw( 307 );
                } else if ( const int kc = vk_to_unity_keycode( vk ); kc != 0 ) {
                    down = query_unity_key_raw( kc );
                }
                g_vk_down[ vk ].store( down, std::memory_order_relaxed );
            }

            if ( g_m_input_mouse_pos && il2::g_api.object_unbox ) {
                if ( auto* o = il2::invoke_safe( g_m_input_mouse_pos, nullptr ) ) {
                    const auto* p = reinterpret_cast<const il2::vec3*>( il2::g_api.object_unbox( o ) );
                    if ( p && std::isfinite( p->x ) && std::isfinite( p->y ) ) {
                        g_mouse_x.store( p->x, std::memory_order_relaxed );
                        g_mouse_y.store( static_cast<float>( screen_h ) - p->y, std::memory_order_relaxed );
                    }
                }
            }

            if ( g_cfg.menu_open ) {
                if ( g_m_input_scroll && il2::g_api.object_unbox ) {
                    if ( auto* o = il2::invoke_safe( g_m_input_scroll, nullptr ) ) {
                        const auto* d = reinterpret_cast<const il2::vec2*>( il2::g_api.object_unbox( o ) );
                        if ( d && std::isfinite( d->y ) && d->y != 0.0f ) {
                            float cur = g_wheel_accum.load( std::memory_order_relaxed );
                            while ( !g_wheel_accum.compare_exchange_weak( cur, cur + d->y, std::memory_order_relaxed ) ) {}
                        }
                    }
                }
                if ( g_m_input_str && g_char_cs_inited ) {
                    if ( auto* s = il2::invoke_safe( g_m_input_str, nullptr ) ) {
                        const std::int32_t len = il2::read_field<std::int32_t>( s, 0x10, 0 );
                        if ( len > 0 && len <= 64 ) {
                            const wchar_t* wchars = il2::g_api.string_chars
                                ? il2::g_api.string_chars( reinterpret_cast<il2::Il2CppString*>( s ) )
                                : reinterpret_cast<const wchar_t*>( reinterpret_cast<const std::uint8_t*>( s ) + 0x14 );
                            if ( il2::safe_ptr( wchars ) ) {
                                EnterCriticalSection( &g_char_cs );
                                for ( std::int32_t i = 0; i < len && g_queued_chars.size( ) < 128; ++i ) {
                                    const std::uint16_t ch = static_cast<std::uint16_t>( wchars[ i ] );
                                    if ( ch >= 0x20 ) g_queued_chars.push_back( ch );
                                }
                                LeaveCriticalSection( &g_char_cs );
                            }
                        }
                    }
                }
            }
        }

        // --- DX11 state ---
        IDXGISwapChain* g_real_sc = nullptr;
        ID3D11Device* g_device = nullptr;
        ID3D11DeviceContext* g_context = nullptr;
        ID3D11RenderTargetView* g_rtv = nullptr;

        bool g_imgui_inited = false;
        bool g_dx_assets_inited = false;
        bool g_il2cpp_inited = false;
        std::atomic<bool> g_unloading{ false };
        std::atomic<bool> g_main_restored{ false };
        std::atomic<bool> g_hooked_swapchain{ false };

        int g_screen_w = 1920;
        int g_screen_h = 1080;
        std::uint64_t g_last_main_ms = 0;
        std::uint64_t g_last_render_ms = 0;

        bool g_prev_menu_1 = false;
        bool g_prev_menu_2 = false;
        bool g_prev_os_btn[ 3 ] = { false, false, false };
        bool g_prev_nav_keys[ 12 ] = {};

        const il2::MethodInfo* g_m_cursor_set_vis = nullptr;
        const il2::MethodInfo* g_m_cursor_get_lock = nullptr;
        const il2::MethodInfo* g_m_cursor_set_lock = nullptr;
        bool g_changed_cursor_in_battle = false;
        int g_saved_lock_state = 1;

        bool g_prev_fast_loot = false;
        bool g_prev_freecam = false;
        bool g_prev_aa = false;
        bool g_prev_shot_off = false;
        bool g_prev_combat = false;

        dx_diag_info g_diag{};

        // --- Unity Main-Thread MethodInfo hook (replaces Win32 SetTimer) ---
        il2::MethodInfo* g_hooked_method = nullptr;
        void* g_orig_method_ptr = nullptr;
        bool g_method_is_0arg = false;

        void run_main_thread_game_tick( );

        void hk_unity_1arg( void* arg0, const il2::MethodInfo* m ) {
            using fn_t = void( *)( void*, const il2::MethodInfo* );
            if ( g_orig_method_ptr )
                reinterpret_cast<fn_t>( g_orig_method_ptr )( arg0, m );
            run_main_thread_game_tick( );
        }

        void hk_unity_0arg( const il2::MethodInfo* m ) {
            using fn_t = void( *)( const il2::MethodInfo* );
            if ( g_orig_method_ptr )
                reinterpret_cast<fn_t>( g_orig_method_ptr )( m );
            run_main_thread_game_tick( );
        }

        bool install_unity_main_hook( ) {
            if ( g_hooked_method ) return true;
            if ( !g_il2cpp_inited ) {
                g_il2cpp_inited = il2::init( );
                if ( !g_il2cpp_inited ) return false;
            }

            struct candidate {
                const char* ns;
                const char* cls;
                const char* method;
                int args;
                bool is_0arg_static;
            };
            static constexpr candidate k_cands[] = {
                { "Start",       "UnityEntry", "Update",                  0, false },
                { "Start",       "UnityEntry", "LateUpdate",              0, false },
                { "Game",        "Game",       "Update",                  0, false },
                { "UnityEngine", "Canvas",     "SendWillRenderCanvases",  0, true  },
                { "UnityEngine", "Camera",     "FireOnPreCull",           1, true  },
                { "UnityEngine", "Camera",     "FireOnPostRender",        1, true  }
            };

            for ( const auto& c : k_cands ) {
                auto* k = il2::find_class( c.ns, c.cls );
                if ( !k ) continue;
                const auto* m = il2::find_method( k, c.method, c.args );
                if ( !m || !il2::safe_ptr( m ) || !il2::safe_ptr( m->methodPointer ) ) continue;
                auto* mut_m = const_cast<il2::MethodInfo*>( m );
                if ( !il2::is_writable_addr( il2::g_api.game_assembly, &mut_m->methodPointer ) ) continue;

                void* replacement = c.is_0arg_static
                    ? reinterpret_cast<void*>( &hk_unity_0arg )
                    : reinterpret_cast<void*>( &hk_unity_1arg );
                g_method_is_0arg = c.is_0arg_static;
                g_orig_method_ptr = InterlockedExchangePointer( &mut_m->methodPointer, replacement );
                g_hooked_method = mut_m;
                return true;
            }
            return false;
        }

        void restore_unity_main_hook( ) {
            if ( g_hooked_method && g_orig_method_ptr ) {
                InterlockedExchangePointer( &g_hooked_method->methodPointer, g_orig_method_ptr );
                g_hooked_method = nullptr;
                g_orig_method_ptr = nullptr;
            }
        }

        // --- D3D11Window +0x320 swapchain slot resolver (no PEB/dxgi VMT tampering) ---
        std::uintptr_t scan_rel32_d3d11window( std::uintptr_t mod_base ) {
            if ( !mod_base ) return 0;
            static const std::uint8_t pat[] = {
                0xBA, 0xA0, 0x03, 0x00, 0x00,
                0x41, 0xB8, 0x08, 0x00, 0x00, 0x00,
                0x89, 0x5C, 0x24, 0x20,
                0xE8, 0x00, 0x00, 0x00, 0x00,
                0x48, 0x85, 0xC0, 0x74, 0x0B,
                0x48, 0x8B, 0xC8,
                0xE8, 0x00, 0x00, 0x00, 0x00,
                0x48, 0x8B, 0xD8,
                0x48, 0x89, 0x1D
            };
            static const char mask[] = "xxxxxxxxxxxxxxxx????xxxxxxxxx????xxxxxx";
            const std::size_t plen = sizeof( pat );

            const auto* base = reinterpret_cast<const std::uint8_t*>( mod_base );
            const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>( mod_base );
            if ( dos->e_magic != IMAGE_DOS_SIGNATURE ) return 0;
            const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>( mod_base + dos->e_lfanew );
            if ( nt->Signature != IMAGE_NT_SIGNATURE ) return 0;
            const std::size_t img_sz = nt->OptionalHeader.SizeOfImage;
            const auto* secs = IMAGE_FIRST_SECTION( nt );
            for ( WORD s = 0; s < nt->FileHeader.NumberOfSections; ++s ) {
                if ( ( secs[ s ].Characteristics & IMAGE_SCN_MEM_EXECUTE ) == 0 ) continue;
                const std::size_t vsz = secs[ s ].Misc.VirtualSize ? secs[ s ].Misc.VirtualSize : secs[ s ].SizeOfRawData;
                if ( secs[ s ].VirtualAddress >= img_sz || vsz <= plen + 8 ) continue;
                const std::size_t clamped = ( std::min )( vsz, img_sz - secs[ s ].VirtualAddress );
                const auto* sec_ptr = base + secs[ s ].VirtualAddress;
                for ( std::size_t i = 0; i + plen + 4 <= clamped; ++i ) {
                    bool ok = true;
                    for ( std::size_t j = 0; j < plen; ++j ) {
                        if ( mask[ j ] == 'x' && sec_ptr[ i + j ] != pat[ j ] ) { ok = false; break; }
                    }
                    if ( ok ) {
                        std::int32_t rel = *reinterpret_cast<const std::int32_t*>( sec_ptr + i + plen );
                        return reinterpret_cast<std::uintptr_t>( sec_ptr + i + plen + 4 ) + rel;
                    }
                }
            }
            return 0;
        }

        IDXGISwapChain** resolve_live_swapchain_slot( ) {
            HMODULE unity = GetModuleHandleW( OBF_WSTR( L"UnityPlayer.dll" ) );
            if ( !unity ) return nullptr;
            const std::uintptr_t base = reinterpret_cast<std::uintptr_t>( unity );

            std::uintptr_t slot_addr = scan_rel32_d3d11window( base );
            if ( !slot_addr ) slot_addr = base + 0x2223DB0;
            if ( !il2::safe_ptr( reinterpret_cast<const void*>( slot_addr ) ) ) return nullptr;

            const std::uintptr_t d3d_win = *reinterpret_cast<const std::uintptr_t*>( slot_addr );
            if ( !il2::safe_ptr( reinterpret_cast<const void*>( d3d_win ) ) ) return nullptr;

            auto** sc_slot = reinterpret_cast<IDXGISwapChain**>( d3d_win + 0x320 );
            if ( !il2::safe_ptr( *sc_slot ) ) return nullptr;
            void** vmt = *reinterpret_cast<void***>( *sc_slot );
            if ( !il2::safe_ptr( vmt ) ) return nullptr;
            return sc_slot;
        }

        void create_rtv( IDXGISwapChain* sc ) {
            if ( g_rtv || !g_device || !sc ) return;
            ID3D11Texture2D* back_buf = nullptr;
            if ( SUCCEEDED( sc->GetBuffer( 0, __uuidof( ID3D11Texture2D ), reinterpret_cast<void**>( &back_buf ) ) ) && back_buf ) {
                D3D11_TEXTURE2D_DESC td{};
                back_buf->GetDesc( &td );
                g_screen_w = static_cast<int>( td.Width );
                g_screen_h = static_cast<int>( td.Height );
                g_device->CreateRenderTargetView( back_buf, nullptr, &g_rtv );
                back_buf->Release( );
            }
        }

        void init_imgui_on_render_thread( IDXGISwapChain* sc ) {
            if ( g_imgui_inited ) return;
            if ( FAILED( sc->GetDevice( __uuidof( ID3D11Device ), reinterpret_cast<void**>( &g_device ) ) ) || !g_device )
                return;
            g_device->GetImmediateContext( &g_context );

            DXGI_SWAP_CHAIN_DESC sd{};
            sc->GetDesc( &sd );
            g_out_hwnd = sd.OutputWindow;
            if ( !g_hwnd && sd.OutputWindow ) {
                HWND root = GetAncestor( sd.OutputWindow, GA_ROOT );
                g_hwnd = root ? root : sd.OutputWindow;
            }

            g_screen_w = static_cast<int>( sd.BufferDesc.Width );
            g_screen_h = static_cast<int>( sd.BufferDesc.Height );
            create_rtv( sc );

            IMGUI_CHECKVERSION( );
            ImGui::CreateContext( );
            ImGuiIO& io = ImGui::GetIO( );
            io.IniFilename = nullptr;
            io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
            io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;

            ImFontConfig fc{};
            fc.OversampleH = 2;
            fc.OversampleV = 2;
            fc.PixelSnapH = true;
            const char* font_paths[] = {
                "C:\\Windows\\Fonts\\segoeui.ttf",
                "C:\\Windows\\Fonts\\arial.ttf",
                "C:\\Windows\\Fonts\\tahoma.ttf"
            };
            ImFont* loaded = nullptr;
            for ( const char* fp : font_paths ) {
                if ( GetFileAttributesA( fp ) != INVALID_FILE_ATTRIBUTES ) {
                    loaded = io.Fonts->AddFontFromFileTTF( fp, 15.5f, &fc, io.Fonts->GetGlyphRangesCyrillic( ) );
                    if ( loaded ) break;
                }
            }
            if ( !loaded ) io.Fonts->AddFontDefault( );

            const char* bold_paths[] = {
                "C:\\Windows\\Fonts\\seguibl.ttf",
                "C:\\Windows\\Fonts\\segoeuib.ttf",
                "C:\\Windows\\Fonts\\arialbd.ttf",
                "C:\\Windows\\Fonts\\tahomabd.ttf"
            };
            for ( const char* fp : bold_paths ) {
                if ( GetFileAttributesA( fp ) != INVALID_FILE_ATTRIBUTES &&
                     io.Fonts->AddFontFromFileTTF( fp, 15.0f, &fc, io.Fonts->GetGlyphRangesCyrillic( ) ) )
                    break;
            }

            menu_ui_apply_theme( );
            ImGui_ImplDX11_Init( g_device, g_context );
            g_last_render_ms = GetTickCount64( );
            g_imgui_inited = true;

            if ( !g_dx_assets_inited ) {
                world_cosmetics_init( g_device );
                load_config( g_cfg.active_slot );
                g_lang = g_cfg.language;
                g_dx_assets_inited = true;
            }
        }

        void sync_cursor_main_thread( ) {
            if ( !g_m_cursor_set_vis ) {
                auto* c_cls = il2::find_class( "UnityEngine", "Cursor" );
                if ( c_cls ) {
                    g_m_cursor_set_vis = il2::find_method( c_cls, "set_visible", 1 );
                    g_m_cursor_get_lock = il2::find_method( c_cls, "get_lockState", 0 );
                    g_m_cursor_set_lock = il2::find_method( c_cls, "set_lockState", 1 );
                }
            }

            if ( g_cfg.menu_open ) {
                if ( g_sdk.h.in_battle ) {
                    if ( !g_changed_cursor_in_battle && g_m_cursor_get_lock ) {
                        auto* r = il2::invoke_safe( g_m_cursor_get_lock, nullptr );
                        g_saved_lock_state = ( r && il2::g_api.object_unbox )
                            ? *static_cast<int*>( il2::g_api.object_unbox( r ) ) : 1;
                    }
                    if ( g_m_cursor_set_lock ) {
                        int mode = 0; // CursorLockMode.None
                        void* a[] = { &mode };
                        il2::invoke_safe( g_m_cursor_set_lock, nullptr, a );
                    }
                    if ( g_m_cursor_set_vis ) {
                        std::uint8_t vis = 1;
                        void* a[] = { &vis };
                        il2::invoke_safe( g_m_cursor_set_vis, nullptr, a );
                    }
                    g_changed_cursor_in_battle = true;
                }
            } else if ( g_changed_cursor_in_battle ) {
                if ( g_m_cursor_set_lock ) {
                    int mode = g_sdk.h.in_battle ? 1 : g_saved_lock_state;
                    void* a[] = { &mode };
                    il2::invoke_safe( g_m_cursor_set_lock, nullptr, a );
                }
                if ( g_m_cursor_set_vis ) {
                    std::uint8_t vis = g_sdk.h.in_battle ? 0 : 1;
                    void* a[] = { &vis };
                    il2::invoke_safe( g_m_cursor_set_vis, nullptr, a );
                }
                g_changed_cursor_in_battle = false;
            }
        }

        void poll_main_thread_hotkeys( ) {
            auto edge_toggle = []( int vk, bool& prev, bool& target ) {
                if ( vk <= 0 || vk >= 256 ) return;
                bool down = is_vk_down( vk );
                if ( down && !prev ) target = !target;
                prev = down;
            };
            edge_toggle( g_cfg.menu_key_1, g_prev_menu_1, g_cfg.menu_open );
            edge_toggle( g_cfg.menu_key_2, g_prev_menu_2, g_cfg.menu_open );
            edge_toggle( g_cfg.fast_loot_key, g_prev_fast_loot, g_cfg.fast_loot );
            edge_toggle( g_cfg.freecam_key, g_prev_freecam, g_cfg.freecam );
            edge_toggle( g_cfg.aa_key, g_prev_aa, g_cfg.anti_aim );
            edge_toggle( g_cfg.shot_offset_key, g_prev_shot_off, g_cfg.shot_offset_enabled );
            edge_toggle( g_cfg.combat_mode_key, g_prev_combat, g_cfg.combat_mode );
        }

        void run_main_thread_game_tick( ) {
            static std::atomic<DWORD> s_tick_tid{ 0 };
            const DWORD self_tid = GetCurrentThreadId( );
            if ( s_tick_tid.load( std::memory_order_acquire ) == self_tid ) return;
            DWORD expected = 0;
            if ( !s_tick_tid.compare_exchange_strong( expected, self_tid, std::memory_order_acq_rel ) )
                return;
            struct tick_guard {
                std::atomic<DWORD>& tid;
                ~tick_guard( ) { tid.store( 0, std::memory_order_release ); }
            } tg{ s_tick_tid };

            if ( g_unloading.load( ) ) {
                if ( !g_main_restored.load( ) ) {
                    restore_unity_main_hook( );
                    sdk_lock( );
                    aim_combat_restore_all( );
                    visuals_chams_restore_all( );
                    world_cosmetics_restore_all( );
                    sdk_unlock( );
                    g_main_restored.store( true );
                }
                return;
            }

            if ( !g_dx_assets_inited || !g_cfg.sdk_tick_enabled ) return;

            if ( !g_il2cpp_inited ) {
                g_il2cpp_inited = il2::init( );
                if ( !g_il2cpp_inited ) return;
            }
            if ( !sdk_init( ) ) return;

            const std::uint64_t now_ms = GetTickCount64( );
            if ( g_last_main_ms > 0 && ( now_ms - g_last_main_ms ) < 14 ) return;
            float dt = ( g_last_main_ms > 0 ) ? static_cast<float>( now_ms - g_last_main_ms ) * 0.001f : 0.016f;
            dt = std::clamp( dt, 0.001f, 0.1f );
            g_last_main_ms = now_ms;

            poll_unity_input_main_thread( g_screen_h );
            poll_main_thread_hotkeys( );

            const std::uint64_t t0 = GetTickCount64( );
            sdk_tick( g_screen_w, g_screen_h );
            sync_cursor_main_thread( );
            aim_combat_tick( dt );
            visuals_chams_tick( dt );
            world_cosmetics_tick( dt );
            g_diag.last_tick_ms = static_cast<std::uint32_t>( GetTickCount64( ) - t0 );
            ++g_diag.timer_tick_cnt;
        }

        void* volatile* g_vtable_slot = nullptr;
        void** g_orig_vmt = nullptr;
        void** g_shadow_vmt = nullptr;
        std::size_t g_shadow_vmt_count = 0;

        using present_fn_t = HRESULT( STDMETHODCALLTYPE* )( IDXGISwapChain*, UINT, UINT );
        using present1_fn_t = HRESULT( STDMETHODCALLTYPE* )( IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS* );
        using resize_fn_t = HRESULT( STDMETHODCALLTYPE* )( IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT );
        using resize1_fn_t = HRESULT( STDMETHODCALLTYPE* )( IDXGISwapChain3*, UINT, UINT, UINT, DXGI_FORMAT, UINT, const UINT*, IUnknown* const* );

        present_fn_t g_orig_present = nullptr;
        present1_fn_t g_orig_present1 = nullptr;
        resize_fn_t g_orig_resize = nullptr;
        resize1_fn_t g_orig_resize1 = nullptr;

        void perform_cleanup_inside_present( ) {
            if ( g_imgui_inited ) {
                ImGui_ImplDX11_Shutdown( );
                ImGui::DestroyContext( );
                g_imgui_inited = false;
            }
            if ( g_rtv ) {
                g_rtv->Release( );
                g_rtv = nullptr;
            }
            if ( g_context ) {
                g_context->Release( );
                g_context = nullptr;
            }
            if ( g_device ) {
                g_device->Release( );
                g_device = nullptr;
            }
            if ( g_vtable_slot && g_orig_vmt ) {
                InterlockedExchangePointer( g_vtable_slot, g_orig_vmt );
                g_hooked_swapchain.store( false );
            }
            if ( g_shadow_vmt ) {
                if ( g_shadow_vmt_count )
                    std::memset( g_shadow_vmt, 0, g_shadow_vmt_count * sizeof( void* ) );
                HeapFree( GetProcessHeap( ), 0, g_shadow_vmt );
                g_shadow_vmt = nullptr;
                g_shadow_vmt_count = 0;
            }
            g_vtable_slot = nullptr;
            g_orig_vmt = nullptr;
        }

        void render_overlay_frame( IDXGISwapChain* sc ) {
            if ( !g_imgui_inited ) {
                init_imgui_on_render_thread( sc );
            }
            if ( !g_imgui_inited ) return;
            if ( !g_rtv ) create_rtv( sc );

            ImGuiIO& io = ImGui::GetIO( );
            const std::uint64_t now_ms = GetTickCount64( );
            float dt = ( g_last_render_ms > 0 ) ? static_cast<float>( now_ms - g_last_render_ms ) * 0.001f : ( 1.0f / 60.0f );
            g_last_render_ms = now_ms;
            io.DeltaTime = std::clamp( dt, 0.0005f, 0.25f );

            if ( g_screen_w > 0 && g_screen_h > 0 ) {
                io.DisplaySize = ImVec2( static_cast<float>( g_screen_w ), static_cast<float>( g_screen_h ) );
            }

            if ( g_cfg.menu_open ) {
                const float mx = g_mouse_x.load( std::memory_order_relaxed );
                const float my = g_mouse_y.load( std::memory_order_relaxed );
                if ( mx >= 0.0f && my >= 0.0f ) {
                    io.AddMousePosEvent( mx, my );
                    g_diag.mouse_x = mx;
                    g_diag.mouse_y = my;
                }
                static const int vks[ 3 ] = { VK_LBUTTON, VK_RBUTTON, VK_MBUTTON };
                for ( int b = 0; b < 3; ++b ) {
                    const bool down = is_vk_down( vks[ b ] );
                    if ( down != g_prev_os_btn[ b ] ) {
                        io.AddMouseButtonEvent( b, down );
                        g_prev_os_btn[ b ] = down;
                    }
                    if ( b == 0 ) g_diag.lmb_os = down;
                }
                const float wh = g_wheel_accum.exchange( 0.0f, std::memory_order_relaxed );
                if ( wh != 0.0f ) io.AddMouseWheelEvent( 0.0f, wh );

                struct nav_map { int vk; ImGuiKey ik; };
                static constexpr nav_map k_nav[ 12 ] = {
                    { VK_BACK,    ImGuiKey_Backspace },
                    { VK_TAB,     ImGuiKey_Tab },
                    { VK_RETURN,  ImGuiKey_Enter },
                    { VK_ESCAPE,  ImGuiKey_Escape },
                    { VK_DELETE,  ImGuiKey_Delete },
                    { VK_LEFT,    ImGuiKey_LeftArrow },
                    { VK_RIGHT,   ImGuiKey_RightArrow },
                    { VK_UP,      ImGuiKey_UpArrow },
                    { VK_DOWN,    ImGuiKey_DownArrow },
                    { VK_HOME,    ImGuiKey_Home },
                    { VK_END,     ImGuiKey_End },
                    { VK_CONTROL, ImGuiMod_Ctrl }
                };
                for ( int i = 0; i < 12; ++i ) {
                    const bool d = is_vk_down( k_nav[ i ].vk );
                    if ( d != g_prev_nav_keys[ i ] ) {
                        io.AddKeyEvent( k_nav[ i ].ik, d );
                        g_prev_nav_keys[ i ] = d;
                    }
                }

                if ( g_char_cs_inited ) {
                    std::vector<std::uint16_t> chars;
                    EnterCriticalSection( &g_char_cs );
                    chars.swap( g_queued_chars );
                    LeaveCriticalSection( &g_char_cs );
                    for ( std::uint16_t ch : chars ) io.AddInputCharacterUTF16( ch );
                }
            } else {
                for ( int b = 0; b < 3; ++b ) {
                    if ( g_prev_os_btn[ b ] ) {
                        io.AddMouseButtonEvent( b, false );
                        g_prev_os_btn[ b ] = false;
                    }
                }
                for ( int i = 0; i < 12; ++i ) g_prev_nav_keys[ i ] = false;
                g_diag.lmb_os = false;
            }
            io.MouseDrawCursor = false;

            ImGui_ImplDX11_NewFrame( );
            ImGui::NewFrame( );

            sdk_read_lock( );
            visuals_esp_render( io.DeltaTime );
            menu_ui_render( );
            sdk_read_unlock( );

            ImGui::Render( );
            if ( g_rtv && g_context ) {
                g_context->OMSetRenderTargets( 1, &g_rtv, nullptr );
                ImGui_ImplDX11_RenderDrawData( ImGui::GetDrawData( ) );
            }
        }

        HRESULT STDMETHODCALLTYPE hk_present( IDXGISwapChain* sc, UINT sync, UINT flags ) {
            const auto orig = g_orig_present;
            if ( g_unloading.load( ) ) {
                if ( g_main_restored.load( ) ) perform_cleanup_inside_present( );
                return orig ? orig( sc, sync, flags ) : S_OK;
            }
            render_overlay_frame( sc );
            return orig( sc, sync, flags );
        }

        HRESULT STDMETHODCALLTYPE hk_present1( IDXGISwapChain1* sc, UINT sync, UINT flags, const DXGI_PRESENT_PARAMETERS* pp ) {
            const auto orig = g_orig_present1;
            if ( g_unloading.load( ) ) {
                if ( g_main_restored.load( ) ) perform_cleanup_inside_present( );
                return orig ? orig( sc, sync, flags, pp ) : S_OK;
            }
            render_overlay_frame( sc );
            return orig( sc, sync, flags, pp );
        }

        HRESULT STDMETHODCALLTYPE hk_resize_buffers( IDXGISwapChain* sc, UINT c, UINT w, UINT h, DXGI_FORMAT f, UINT fl ) {
            if ( g_rtv ) { g_rtv->Release( ); g_rtv = nullptr; }
            if ( w > 0 && h > 0 ) { g_screen_w = static_cast<int>( w ); g_screen_h = static_cast<int>( h ); }
            return g_orig_resize( sc, c, w, h, f, fl );
        }

        HRESULT STDMETHODCALLTYPE hk_resize_buffers1( IDXGISwapChain3* sc, UINT c, UINT w, UINT h, DXGI_FORMAT f, UINT fl, const UINT* n, IUnknown* const* q ) {
            if ( g_rtv ) { g_rtv->Release( ); g_rtv = nullptr; }
            if ( w > 0 && h > 0 ) { g_screen_w = static_cast<int>( w ); g_screen_h = static_cast<int>( h ); }
            return g_orig_resize1( sc, c, w, h, f, fl, n, q );
        }
    }

    bool is_vk_down( int vk ) {
        if ( vk <= 0 || vk >= 256 ) return false;
        return g_vk_down[ vk ].load( std::memory_order_relaxed );
    }

    bool dx11_hook_install( ) {
        g_unloading.store( false );
        g_main_restored.store( false );
        if ( !g_char_cs_inited ) {
            InitializeCriticalSection( &g_char_cs );
            g_char_cs_inited = true;
        }

        const bool main_ok = install_unity_main_hook( );

        IDXGISwapChain** slot = resolve_live_swapchain_slot( );
        if ( slot && *slot ) {
            g_real_sc = *slot;
            DXGI_SWAP_CHAIN_DESC sd{};
            if ( SUCCEEDED( g_real_sc->GetDesc( &sd ) ) && sd.OutputWindow ) {
                g_out_hwnd = sd.OutputWindow;
                HWND root = GetAncestor( sd.OutputWindow, GA_ROOT );
                g_hwnd = root ? root : sd.OutputWindow;
                g_diag.top_hwnd = g_hwnd;
                g_diag.out_hwnd = g_out_hwnd;
            }

            // Clone this instance's vtable to process heap so D3D11Window+0x320 stays pointing
            // at the real CDXGISwapChain object and dxgi.dll's .rdata vtable stays untouched.
            auto* vptr_slot = reinterpret_cast<void* volatile*>( g_real_sc );
            void** orig_vmt = static_cast<void**>( *vptr_slot );
            MEMORY_BASIC_INFORMATION mbi{};
            if ( orig_vmt && VirtualQuery( orig_vmt, &mbi, sizeof( mbi ) ) && mbi.State == MEM_COMMIT &&
                 ( mbi.Protect & ( PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE ) ) != 0 ) {
                const std::uintptr_t reg_end = reinterpret_cast<std::uintptr_t>( mbi.BaseAddress ) + mbi.RegionSize;
                const std::size_t avail_slots = ( reg_end > reinterpret_cast<std::uintptr_t>( orig_vmt ) )
                    ? ( reg_end - reinterpret_cast<std::uintptr_t>( orig_vmt ) ) / sizeof( void* )
                    : 0;
                const std::size_t copy_slots = ( std::min<std::size_t> )( avail_slots, 96 );
                if ( copy_slots >= 41 ) {
                    auto* shadow = static_cast<void**>( HeapAlloc( GetProcessHeap( ), 0, copy_slots * sizeof( void* ) ) );
                    if ( shadow ) {
                        std::memcpy( shadow, orig_vmt, copy_slots * sizeof( void* ) );
                        g_orig_present  = reinterpret_cast<present_fn_t>( orig_vmt[ 8 ] );
                        g_orig_resize   = reinterpret_cast<resize_fn_t>( orig_vmt[ 13 ] );
                        g_orig_present1 = reinterpret_cast<present1_fn_t>( orig_vmt[ 22 ] );
                        g_orig_resize1  = reinterpret_cast<resize1_fn_t>( orig_vmt[ 39 ] );
                        shadow[ 8 ]  = reinterpret_cast<void*>( &hk_present );
                        shadow[ 13 ] = reinterpret_cast<void*>( &hk_resize_buffers );
                        shadow[ 22 ] = reinterpret_cast<void*>( &hk_present1 );
                        shadow[ 39 ] = reinterpret_cast<void*>( &hk_resize_buffers1 );
                        g_orig_vmt = orig_vmt;
                        g_shadow_vmt = shadow;
                        g_shadow_vmt_count = copy_slots;
                        g_vtable_slot = vptr_slot;
                        InterlockedExchangePointer( g_vtable_slot, g_shadow_vmt );
                        g_hooked_swapchain.store( true );
                    }
                }
            }
        }

        return g_hooked_swapchain.load( ) || main_ok;
    }

    void dx11_hook_uninstall( ) { g_unloading.store( true ); }
    void request_unload( ) { g_unloading.store( true ); }

    void release_rtv( ) {
        if ( g_rtv ) {
            g_rtv->Release( );
            g_rtv = nullptr;
        }
    }

    ID3D11Device* get_d3d_device( ) { return g_device; }
    ID3D11DeviceContext* get_d3d_context( ) { return g_context; }
    HWND get_game_hwnd( ) { return g_hwnd; }
    const dx_diag_info& get_dx_diag( ) { return g_diag; }
}
