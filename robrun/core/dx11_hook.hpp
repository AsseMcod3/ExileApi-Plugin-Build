// robrun_internal/core/dx11_hook.hpp
// C++23 / robrun_internal / user-mode / x64 / Windows 10-11
#pragma once

#include <d3d11.h>
#include <dxgi.h>
#include <cstdint>

namespace rr {
    bool dx11_hook_install( );
    void dx11_hook_uninstall( );
    void request_unload( );
    void release_rtv( );
    ID3D11Device* get_d3d_device( );
    ID3D11DeviceContext* get_d3d_context( );
    HWND get_game_hwnd( );
    bool is_vk_down( int vk );

    struct dx_diag_info {
        HWND top_hwnd = nullptr;
        HWND out_hwnd = nullptr;
        HWND fg_hwnd = nullptr;
        WNDPROC orig_wndproc = nullptr;
        float mouse_x = -1.0f;
        float mouse_y = -1.0f;
        bool lmb_os = false;
        bool lmb_wm = false;
        std::uint32_t wm_mouse_cnt = 0;
        std::uint32_t wm_key_cnt = 0;
        std::uint32_t timer_tick_cnt = 0;
        std::uint32_t last_tick_ms = 0;
    };
    const dx_diag_info& get_dx_diag( );
}
