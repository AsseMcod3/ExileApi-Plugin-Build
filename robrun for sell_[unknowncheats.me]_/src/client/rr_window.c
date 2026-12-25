#define WIN32_LEAN_AND_MEAN
#include "rr_window.h"
#include <dwmapi.h>
#include <string.h>

static RR_WINDOW_STATE* hooked_state;
static void hide_overlay(RR_WINDOW_STATE* state) {
    InterlockedExchange(&state->shown, 0);
    if (GetWindowLongPtrW(state->overlay, GWL_EXSTYLE) & WS_EX_TOPMOST)
        SetWindowPos(state->overlay, HWND_NOTOPMOST, 0,0,0,0, SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_HIDEWINDOW);
    else if (IsWindowVisible(state->overlay)) ShowWindow(state->overlay, SW_HIDE);
}
static int target_valid(const RR_WINDOW_STATE* state) {
    DWORD pid = 0;
    if (!state->target || !IsWindow(state->target)) return 0;
    GetWindowThreadProcessId(state->target, &pid);
    return state->pid && pid == state->pid;
}
static int target_visible(const RR_WINDOW_STATE* state) {
    DWORD cloaked = 0; RECT client;
    if (!target_valid(state) || !IsWindowVisible(state->target) || IsIconic(state->target)) return 0;
    if (SUCCEEDED(DwmGetWindowAttribute(state->target, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) return 0;
    return GetClientRect(state->target, &client) && client.right > 0 && client.bottom > 0;
}
int rr_window_game_focused(const RR_WINDOW_STATE* state) {
    HWND foreground = GetForegroundWindow();
    return target_visible(state) && foreground && GetAncestor(foreground, GA_ROOT) == state->target;
}
int rr_window_render_allowed(const RR_WINDOW_STATE* state) {
    return state->mode == RR_WINDOW_DEMO ||
        (state->mode == RR_WINDOW_BOUND && target_visible(state));
}
int rr_window_context_allowed(const RR_WINDOW_STATE* state, HWND menu, int menu_open) {
    HWND foreground;
    if (state->mode != RR_WINDOW_BOUND) return 1;
    if (!target_visible(state)) return 0;
    foreground = GetForegroundWindow();
    if (!foreground) return 0;
    foreground = GetAncestor(foreground, GA_ROOT);
    return foreground == state->target || (menu_open && menu && foreground == menu);
}
typedef struct RR_SEARCH { RR_WINDOW_STATE* state; HWND best; LONGLONG area; } RR_SEARCH;
static BOOL CALLBACK find_target(HWND window, LPARAM parameter) {
    RR_SEARCH* search = (RR_SEARCH*)parameter; DWORD pid = 0; RECT client;
    GetWindowThreadProcessId(window, &pid);
    if (pid != search->state->pid || window == search->state->overlay || GetWindow(window, GW_OWNER) ||
        (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) ||
        !IsWindowVisible(window) || !GetClientRect(window, &client)) return TRUE;
    LONGLONG area = (LONGLONG)client.right * client.bottom;
    if (client.right > 100 && client.bottom > 100 && area > search->area) {search->area = area; search->best = window;}
    return TRUE;
}
static void CALLBACK window_event(HWINEVENTHOOK hook, DWORD event, HWND window, LONG object, LONG child, DWORD thread, DWORD stamp) {
    RR_WINDOW_STATE* state = hooked_state;
    (void)hook; (void)thread; (void)stamp;
    if (!state || !state->overlay) return;
    if (event != EVENT_SYSTEM_FOREGROUND && event != EVENT_SYSTEM_MINIMIZESTART && event != EVENT_SYSTEM_MINIMIZEEND &&
        (object != OBJID_WINDOW || child != CHILDID_SELF)) return;
    if (event != EVENT_SYSTEM_FOREGROUND && state->target && window != state->target && event != EVENT_OBJECT_CREATE && event != EVENT_OBJECT_SHOW) return;
    if (!InterlockedCompareExchange(&state->pending, 1, 0)) {
        if (!PostMessageW(state->overlay, RR_WM_WINDOW_SYNC, 0, 0)) InterlockedExchange(&state->pending, 0);
    }
}
void rr_window_init(RR_WINDOW_STATE* state, HWND overlay, DWORD pid, int mode) {
    memset(state, 0, sizeof(*state)); state->overlay = overlay; state->pid = pid; state->mode = mode;
    if (mode == RR_WINDOW_BOUND) {
        hooked_state = state;
        state->foreground_hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, NULL, window_event, 0, 0, WINEVENT_OUTOFCONTEXT);
        if (pid) {
            state->target_hook = SetWinEventHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_LOCATIONCHANGE, NULL, window_event, pid, 0, WINEVENT_OUTOFCONTEXT);
            state->minimize_hook = SetWinEventHook(EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND, NULL, window_event, pid, 0, WINEVENT_OUTOFCONTEXT);
        }
    }
}
void rr_window_sync(RR_WINDOW_STATE* state, HWND menu, int menu_open) {
    RECT client, actual; POINT origin = {0,0}; int show, foreground_changed;
    InterlockedExchange(&state->pending, 0);
    if (!state->overlay || !IsWindow(state->overlay)) {InterlockedExchange(&state->shown, 0); return;}
    foreground_changed = state->foreground != GetForegroundWindow();
    state->foreground = GetForegroundWindow();
    if (state->mode == RR_WINDOW_BOUND && !target_valid(state)) {
        RR_SEARCH search = {state, NULL, 0};
        if (state->pid) EnumWindows(find_target, (LPARAM)&search);
        state->target = search.best;
    }
    show = rr_window_render_allowed(state);
    if (!show) {
        hide_overlay(state);
        return;
    }
    if (state->mode == RR_WINDOW_DEMO) {
        if (!IsWindowVisible(state->overlay)) SetWindowPos(state->overlay, HWND_TOPMOST, 0,0,0,0, SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_SHOWWINDOW);
    } else {
        if (!GetClientRect(state->target, &client) || !ClientToScreen(state->target, &origin)) {
            hide_overlay(state); return;
        }
        GetWindowRect(state->overlay, &actual);
        int overlay_topmost = (GetWindowLongPtrW(state->overlay, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
        int active = rr_window_context_allowed(state, menu, menu_open);
        int target_topmost = (GetWindowLongPtrW(state->target, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
        int want_topmost = active || target_topmost;
        if (!IsWindowVisible(state->overlay) || actual.left != origin.x || actual.top != origin.y ||
            actual.right-actual.left != client.right || actual.bottom-actual.top != client.bottom ||
            foreground_changed || overlay_topmost != want_topmost ||
            (!active && GetWindow(state->target, GW_HWNDPREV) != state->overlay)) {
            HWND after = HWND_TOPMOST;
            if (!active) {
                /* Keep rendering on the game while another app is active.
                   Place ESP directly above the game, beneath its occluders.
                   Demote before choosing the predecessor so we do not inherit
                   a topmost window's band at the ordinary-window boundary. */
                if (overlay_topmost && !target_topmost &&
                    !SetWindowPos(state->overlay, HWND_NOTOPMOST, 0,0,0,0,
                                  SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOOWNERZORDER)) {
                    hide_overlay(state); return;
                }
                after = GetWindow(state->target, GW_HWNDPREV);
                if (after == state->overlay) after = GetWindow(after, GW_HWNDPREV);
                if (!after || (!target_topmost && (GetWindowLongPtrW(after, GWL_EXSTYLE) & WS_EX_TOPMOST)))
                    after = target_topmost ? HWND_TOPMOST : HWND_TOP;
            }
            /* Active flip-model games still need the topmost presentation
               workaround. Inactive windows use the game's actual Z-order. */
            if (!rr_window_render_allowed(state) ||
                !SetWindowPos(state->overlay, after, origin.x, origin.y, client.right, client.bottom,
                              SWP_NOACTIVATE|SWP_NOOWNERZORDER|SWP_SHOWWINDOW)) {
                hide_overlay(state); return;
            }
            if (menu_open && menu && GetAncestor(GetForegroundWindow(), GA_ROOT) == menu)
                SetWindowPos(state->overlay, menu, 0,0,0,0, SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOOWNERZORDER);
        }
    }
    if (!InterlockedExchange(&state->shown, 1)) InvalidateRect(state->overlay, NULL, FALSE);
}
void rr_window_destroy(RR_WINDOW_STATE* state) {
    if (hooked_state == state) hooked_state = NULL;
    if (state->foreground_hook) UnhookWinEvent(state->foreground_hook);
    if (state->target_hook) UnhookWinEvent(state->target_hook);
    if (state->minimize_hook) UnhookWinEvent(state->minimize_hook);
    memset(state, 0, sizeof(*state));
}
