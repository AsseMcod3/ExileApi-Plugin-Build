// robrun_internal/dllmain.cpp
// C++23 / robrun_internal / user-mode / x64 / Windows 10-11
#include "core/dx11_hook.hpp"
#include <Windows.h>

BOOL APIENTRY DllMain( HMODULE, DWORD reason, LPVOID ) {
    if ( reason == DLL_PROCESS_ATTACH ) {
        rr::dx11_hook_install( );
    } else if ( reason == DLL_PROCESS_DETACH ) {
        rr::dx11_hook_uninstall( );
    }
    return TRUE;
}
