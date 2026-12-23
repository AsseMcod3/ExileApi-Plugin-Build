#ifndef RR_WINDOW_H
#define RR_WINDOW_H
#include <windows.h>
#ifdef __cplusplus
extern "C" {
#endif
#define RR_WM_WINDOW_SYNC (WM_APP + 12)
#define RR_WINDOW_BOUND 0
#define RR_WINDOW_DEMO 1
#define RR_WINDOW_MENU 2
typedef struct RR_WINDOW_STATE {
    HWND overlay, target, foreground;
    DWORD pid;
    int mode;
    volatile LONG shown, pending;
    HWINEVENTHOOK foreground_hook, target_hook, minimize_hook;
} RR_WINDOW_STATE;
void rr_window_init(RR_WINDOW_STATE* state, HWND overlay, DWORD pid, int mode);
void rr_window_sync(RR_WINDOW_STATE* state, HWND menu, int menu_open);
int rr_window_context_allowed(const RR_WINDOW_STATE* state, HWND menu, int menu_open);
int rr_window_render_allowed(const RR_WINDOW_STATE* state);
int rr_window_game_focused(const RR_WINDOW_STATE* state);
void rr_window_destroy(RR_WINDOW_STATE* state);
#ifdef __cplusplus
}
#endif
#endif
