// language: C++, file: robrun_min.cpp, target: ROB RUN 27650318, Windows 11 x64
// Minimal external: players ESP, cars ESP, aimbot (Alt), FOV changer (X).
// Transport: rr_mem.c + rr_unity.c. Overlay: GDI layered window, color-key black.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>

#include "rr_mem.h"
#include "rr_unity.h"

// ---- 27650318 / catalog 2026.12.24.1 offsets --------------------------------
#define OFF_ENTRY_GAME          0x28
#define OFF_GAME_MODEL          0xB8
#define OFF_GAME_BATTLE         0xA0
#define OFF_GAME_SGP            0x38
#define OFF_SGP_SM              0x28
#define OFF_SM_UPDATER          0x10
#define OFF_BSU_UPDATER         0x20
#define OFF_BU_AIM              0x358
#define OFF_BATU_BRAIN          0x40
#define OFF_BRAIN_LENS          0xB0

#define OFF_BATTLE_ENTITIES     0x180
#define OFF_BATTLE_WORLD        0x20
#define OFF_BATTLE_WORLD_ALT    0x518
#define OFF_BATTLE_CAMERA       0x358

#define OFF_WORLD_CHARS         0x18
#define OFF_WORLD_CARS          0x60

#define OFF_CHAR_ID             0x38
#define OFF_CHAR_DATA           0x40
#define OFF_CHAR_TRANSFORM      0x58
#define OFF_CHAR_DEAD           0xF0
#define OFF_DATA_COMMON         0x20
#define OFF_DATA_PRIVATE        0x28
#define OFF_DATA_PUBLIC         0x30
#define OFF_COMMON_ROLE         0x20
#define OFF_PRIVATE_HEALTH      0x38
#define OFF_HEALTH_VALUE        0x10
#define OFF_HEALTH_DEAD         0x18
#define OFF_HEALTH_MAX          0x20
#define OFF_PUBLIC_NICK         0x48

#define OFF_CAR_ID              0x10
#define OFF_CAR_DESC            0x78
#define OFF_CAR_TRANSFORM       0xC0

#define OFF_CTM_X               0x10
#define OFF_CTM_Y               0x14
#define OFF_CTM_Z               0x18
#define OFF_TM_X                0x10
#define OFF_TM_Y                0x18
#define OFF_TM_Z                0x20

#define OFF_CAM_POS             0x70
#define OFF_CAM_ORIENT          0x60
#define OFF_CAM_FWD             0x24
#define OFF_CAM_RIGHT           0x54
#define OFF_CAM_UP              0x30

#define UNITY_GOM_RVA           0x2277BB8

// ---- types -----------------------------------------------------------------
struct V3 { float x, y, z; };
static V3 vsub(V3 a, V3 b) { return {a.x-b.x, a.y-b.y, a.z-b.z}; }
static float vdot(V3 a, V3 b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
static float vlen(V3 a) { return sqrtf(vdot(a,a)); }
static V3 vnorm(V3 a) { float l = vlen(a); if (l < 1e-6f) return {0,0,1}; return {a.x/l, a.y/l, a.z/l}; }

struct Player {
    uint64_t addr;
    int32_t id;
    V3 pos;
    char name[40];
    char role[24];
    int health, maxHealth;
    bool dead;
};

struct Car {
    uint64_t addr;
    int32_t id;
    V3 pos;
};

struct Camera {
    V3 pos, fwd, right, up;
    float fov;
    bool valid;
};

// ---- scene globals ---------------------------------------------------------
static uint64_t g_entry, g_game, g_gm, g_bm, g_be, g_world, g_camObj;
static Player g_players[320];
static int g_nplayers;
static Car g_cars[128];
static int g_ncars;
static Camera g_cam;
static bool g_espOn = true;

// ---- small helpers ---------------------------------------------------------
static int ascii_at(uint64_t p, char* out, size_t n) {
    out[0] = 0;
    if (!PL(p)) return 0;
    char tmp[96];
    static const size_t tries[] = {96,64,32,16,8};
    int ok = 0;
    for (size_t t = 0; t < sizeof(tries)/sizeof(tries[0]); ++t)
        if (rr_read(p, tmp, tries[t])) { ok = 1; break; }
    if (!ok) return 0;
    size_t i = 0;
    while (i + 1 < sizeof(tmp) && i + 1 < n && tmp[i]) {
        unsigned char c = (unsigned char)tmp[i];
        if (c < 32 || c > 126) return 0;
        out[i++] = tmp[i];
    }
    out[i] = 0;
    return i > 0;
}

static uint64_t entry_component(uint64_t obj) {
    uint64_t array = rr_u64(obj + 0x20);
    int count = rr_i32(obj + 0x30);
    if (!PL(array) || count < 1 || count > 256) return 0;
    for (int i = 0; i < count; ++i) {
        uint64_t native = rr_u64(array + (uint64_t)i * 0x10 + 8);
        if (!PL(native)) continue;
        uint64_t handle = rr_u64(native + 0x18) & ~7ULL;
        uint64_t managed = PL(handle) ? rr_u64(handle) : 0;
        if (u_is(managed, "UnityEntry")) return managed;
        managed = rr_u64(native + 0x28);
        if (u_is(managed, "UnityEntry")) return managed;
    }
    return 0;
}

static uint64_t find_unity_entry(uint64_t gom) {
    const unsigned lists[] = {0x18, 0x28, 0x08};
    for (unsigned l = 0; l < 3; ++l) {
        uint64_t node = rr_u64(gom + lists[l]);
        uint64_t end  = rr_u64(gom + lists[l] - 8);
        for (int n = 0; PL(node) && node != end && n < 4096; ++n) {
            uint64_t obj = rr_u64(node + 0x10);
            char name[64];
            if (PL(obj) && ascii_at(rr_u64(obj + 0x50), name, sizeof(name)) &&
                !strcmp(name, "UnityEntry")) {
                uint64_t e = entry_component(obj);
                if (u_is(e, "UnityEntry")) return e;
            }
            uint64_t next = rr_u64(node + 8);
            if (next == node) break;
            node = next;
        }
    }
    return 0;
}

// ---- resolver --------------------------------------------------------------
static int resolve_scene(void) {
    uint64_t up = 0;
    if (!rr_module("UnityPlayer.dll", &up, 0) || !PL(up)) return 0;
    uint64_t gom = rr_u64(up + UNITY_GOM_RVA);
    if (!PL(gom)) return 0;

    uint64_t entry = find_unity_entry(gom);
    if (!PL(entry)) return 0;
    uint64_t game = rr_u64(entry + OFF_ENTRY_GAME);
    if (!PL(game)) return 0;
    uint64_t gm = rr_u64(game + OFF_GAME_MODEL);
    if (!PL(gm)) return 0;
    uint64_t bm = rr_u64(gm + OFF_GAME_BATTLE);
    if (!PL(bm)) return 0;
    uint64_t be = rr_u64(bm + OFF_BATTLE_ENTITIES);
    if (!PL(be)) return 0;
    uint64_t world = rr_u64(be + OFF_BATTLE_WORLD);
    if (!PL(world)) world = rr_u64(bm + OFF_BATTLE_WORLD_ALT);
    if (!PL(world)) return 0;

    g_entry = entry; g_game = game; g_gm = gm; g_bm = bm; g_be = be;
    g_world = world;
    g_camObj = rr_u64(bm + OFF_BATTLE_CAMERA);
    return PL(g_world);
}

static int read_camera(void) {
    if (!PL(g_camObj)) { g_cam.valid = false; return 0; }
    V3 pos, fwd, right, up;
    if (!rr_read(g_camObj + OFF_CAM_POS,   &pos,   sizeof(pos)))   return 0;
    if (!rr_read(g_camObj + OFF_CAM_FWD,   &fwd,   sizeof(fwd)))   return 0;
    if (!rr_read(g_camObj + OFF_CAM_RIGHT, &right, sizeof(right))) return 0;
    if (!rr_read(g_camObj + OFF_CAM_UP,    &up,    sizeof(up)))    return 0;
    if (!isfinite(pos.x) || !isfinite(pos.y) || !isfinite(pos.z)) return 0;
    float fl = vlen(fwd);
    if (!(fl > 0.9f && fl < 1.1f)) return 0;
    g_cam.pos = pos;
    g_cam.fwd = vnorm(fwd);
    g_cam.right = vnorm(right);
    g_cam.up = vnorm(up);
    g_cam.fov = 90.0f;
    g_cam.valid = true;
    return 1;
}

static int read_players(void) {
    g_nplayers = 0;
    if (!PL(g_world)) return 0;
    uint64_t dict = rr_u64(g_world + OFF_WORLD_CHARS);
    int count = 0, stride = 0; uint64_t entries = 0;
    if (!u_dict(dict, &count, &entries, &stride) || count <= 0 || count > 512 || stride != 0x18)
        return 0;

    for (int i = 0; i < count && g_nplayers < 320; ++i) {
        uint64_t obj = rr_u64(entries + (uint64_t)i * stride + 0x10);
        if (!PL(obj)) continue;
        Player p; memset(&p, 0, sizeof(p));
        p.addr = obj;
        p.id = rr_i32(obj + OFF_CHAR_ID);
        uint64_t tr = rr_u64(obj + OFF_CHAR_TRANSFORM);
        if (!PL(tr)) continue;
        p.pos.x = rr_f32(tr + OFF_CTM_X);
        p.pos.y = rr_f32(tr + OFF_CTM_Y);
        p.pos.z = rr_f32(tr + OFF_CTM_Z);
        if (!isfinite(p.pos.x) || !isfinite(p.pos.y) || !isfinite(p.pos.z)) continue;

        uint64_t data = rr_u64(obj + OFF_CHAR_DATA);
        if (PL(data)) {
            uint64_t priv = rr_u64(data + OFF_DATA_PRIVATE);
            if (PL(priv)) {
                uint64_t hm = rr_u64(priv + OFF_PRIVATE_HEALTH);
                if (PL(hm)) {
                    p.health = rr_i32(hm + OFF_HEALTH_VALUE);
                    p.maxHealth = rr_i32(hm + OFF_HEALTH_MAX);
                    p.dead = rr_i32(hm + OFF_HEALTH_DEAD) != 0;
                }
            }
            uint64_t pub = rr_u64(data + OFF_DATA_PUBLIC);
            if (PL(pub)) {
                uint64_t ref = rr_u64(pub + OFF_PUBLIC_NICK);
                uint64_t str = PL(ref) ? rr_u64(ref + 0x18) : 0;
                if (PL(str)) u_string(str, p.name, sizeof(p.name));
            }
            uint64_t common = rr_u64(data + OFF_DATA_COMMON);
            if (PL(common)) {
                uint64_t ref = rr_u64(common + OFF_COMMON_ROLE);
                uint64_t desc = PL(ref) ? rr_u64(ref + 0x18) : 0;
                uint64_t str = PL(desc) ? rr_u64(desc + 0x10) : 0;
                if (PL(str)) u_string(str, p.role, sizeof(p.role));
            }
        }
        if (!p.name[0]) snprintf(p.name, sizeof(p.name), "player%d", p.id);
        if (p.maxHealth <= 0) p.maxHealth = 100;
        g_players[g_nplayers++] = p;
    }
    return g_nplayers;
}

static int read_cars(void) {
    g_ncars = 0;
    if (!PL(g_world)) return 0;
    uint64_t dict = rr_u64(g_world + OFF_WORLD_CARS);
    int count = 0, stride = 0; uint64_t entries = 0;
    if (!u_dict(dict, &count, &entries, &stride) || count <= 0 || count > 256 || stride != 0x18)
        return 0;

    for (int i = 0; i < count && g_ncars < 128; ++i) {
        uint64_t car = rr_u64(entries + (uint64_t)i * stride + 0x10);
        if (!PL(car)) continue;
        uint64_t tr = rr_u64(car + OFF_CAR_TRANSFORM);
        if (!PL(tr)) continue;
        Car c; memset(&c, 0, sizeof(c));
        c.addr = car;
        c.id = rr_i32(car + OFF_CAR_ID);
        c.pos.x = rr_f32(tr + OFF_TM_X);
        c.pos.y = rr_f32(tr + OFF_TM_Y);
        c.pos.z = rr_f32(tr + OFF_TM_Z);
        if (!isfinite(c.pos.x) || !isfinite(c.pos.y) || !isfinite(c.pos.z)) continue;
        g_cars[g_ncars++] = c;
    }
    return g_ncars;
}

// ---- projection ------------------------------------------------------------
static bool w2s(const Camera& c, V3 p, int w, int h, float& sx, float& sy) {
    V3 d = vsub(p, c.pos);
    float x = vdot(d, c.right);
    float y = vdot(d, c.up);
    float z = vdot(d, c.fwd);
    if (z < 0.1f) return false;
    float f = 1.0f / tanf(c.fov * 0.5f * 3.14159265f / 180.0f);
    float aspect = (float)w / (float)h;
    float nx = (x * f / aspect) / z;
    float ny = (y * f) / z;
    sx = (nx * 0.5f + 0.5f) * (float)w;
    sy = (0.5f - ny * 0.5f) * (float)h;
    return sx > -w && sx < 2*w && sy > -h && sy < 2*h;
}

// ---- drawing ---------------------------------------------------------------
static void line(HDC dc, int x1, int y1, int x2, int y2, COLORREF col) {
    HPEN pen = CreatePen(PS_SOLID, 1, col);
    HGDIOBJ old = SelectObject(dc, pen);
    MoveToEx(dc, x1, y1, NULL); LineTo(dc, x2, y2);
    SelectObject(dc, old); DeleteObject(pen);
}

static void box(HDC dc, float x, float y, float w, float h, COLORREF col) {
    int l = (int)(x - w/2), t = (int)y, r = (int)(x + w/2), b = (int)(y + h);
    line(dc, l, t, r, t, col); line(dc, r, t, r, b, col);
    line(dc, r, b, l, b, col); line(dc, l, b, l, t, col);
}

static void text(HDC dc, int x, int y, const char* s, COLORREF col) {
    SetTextColor(dc, col);
    TextOutA(dc, x, y, s, (int)strlen(s));
}

static void draw_esp(HDC dc, int w, int h) {
    if (!g_espOn || !g_cam.valid) return;
    SetBkMode(dc, TRANSPARENT);

    for (int i = 0; i < g_nplayers; ++i) {
        Player& p = g_players[i];
        if (p.dead) continue;
        V3 foot = p.pos;
        V3 head = {p.pos.x, p.pos.y + 1.8f, p.pos.z};
        float fx, fy, hx, hy;
        if (!w2s(g_cam, foot, w, h, fx, fy)) continue;
        if (!w2s(g_cam, head, w, h, hx, hy)) continue;
        float bh = fabsf(fy - hy);
        if (bh < 4.0f || bh > h * 0.8f) continue;
        float bw = bh * 0.45f;
        float top = fy < hy ? fy : hy;
        box(dc, fx, top, bw, bh, RGB(0, 255, 64));
        char label[96];
        float dist = vlen(vsub(p.pos, g_cam.pos));
        snprintf(label, sizeof(label), "%s [%s] %.0fm", p.name, p.role, dist);
        text(dc, (int)(fx - bw/2), (int)(top - 14), label, RGB(0, 255, 64));
        if (p.health >= 0 && p.maxHealth > 0) {
            int hp = (int)((float)p.health / (float)p.maxHealth * bh);
            if (hp < 0) hp = 0; if (hp > (int)bh) hp = (int)bh;
            line(dc, (int)(fx - bw/2 - 5), (int)(top + bh - hp),
                      (int)(fx - bw/2 - 5), (int)(top + bh), RGB(255, 64, 64));
        }
    }

    for (int i = 0; i < g_ncars; ++i) {
        Car& c = g_cars[i];
        V3 base = c.pos;
        V3 top = {c.pos.x, c.pos.y + 1.2f, c.pos.z};
        float bx, by, tx, ty;
        if (!w2s(g_cam, base, w, h, bx, by)) continue;
        if (!w2s(g_cam, top, w, h, tx, ty)) continue;
        float bh = fabsf(by - ty);
        if (bh < 4.0f || bh > h * 0.8f) continue;
        float bw = bh * 1.1f;
        float y0 = by < ty ? by : ty;
        box(dc, bx, y0, bw, bh, RGB(64, 160, 255));
        char label[64];
        float dist = vlen(vsub(c.pos, g_cam.pos));
        snprintf(label, sizeof(label), "car %d %.0fm", c.id, dist);
        text(dc, (int)(bx - bw/2), (int)(y0 - 14), label, RGB(64, 160, 255));
    }
}

// ---- aimbot ----------------------------------------------------------------
static void aim_tick(int w, int h) {
    if (!g_espOn || !g_cam.valid || !(GetAsyncKeyState(VK_MENU) & 0x8000)) return;
    float cx = w * 0.5f, cy = h * 0.5f;
    float best = 150.0f;
    bool found = false;
    float tx = 0, ty = 0;

    for (int i = 0; i < g_nplayers; ++i) {
        Player& p = g_players[i];
        if (p.dead) continue;
        V3 head = {p.pos.x, p.pos.y + 1.55f, p.pos.z};
        float sx, sy;
        if (!w2s(g_cam, head, w, h, sx, sy)) continue;
        float dx = sx - cx, dy = sy - cy;
        float d = sqrtf(dx*dx + dy*dy);
        if (d < best) { best = d; tx = sx; ty = sy; found = true; }
    }
    if (!found) return;

    float dx = tx - cx, dy = ty - cy;
    float scale = 0.35f;
    int mx = (int)(dx * scale), my = (int)(dy * scale);
    if (mx == 0 && my == 0) return;

    INPUT in; memset(&in, 0, sizeof(in));
    in.type = INPUT_MOUSE;
    in.mi.dx = mx; in.mi.dy = my;
    in.mi.dwFlags = MOUSEEVENTF_MOVE;
    SendInput(1, &in, sizeof(in));
}

// ---- FOV changer -----------------------------------------------------------
static bool g_fovOn = false;
static bool g_xDown = false;
static float g_origFov = 0.0f;
static bool g_haveOrigFov = false;

static uint64_t find_cinemachine_brain(void) {
    if (!PL(g_game)) return 0;
    uint64_t sgp = rr_u64(g_game + OFF_GAME_SGP);
    if (!PL(sgp)) return 0;
    uint64_t sm = rr_u64(sgp + OFF_SGP_SM);
    if (!PL(sm)) return 0;
    uint64_t bsu = rr_u64(sm + OFF_SM_UPDATER);
    if (!PL(bsu)) return 0;
    uint64_t bu = rr_u64(bsu + OFF_BSU_UPDATER);
    if (!PL(bu)) return 0;
    uint64_t batu = rr_u64(bu + OFF_BU_AIM);
    if (!PL(batu)) return 0;
    return rr_u64(batu + OFF_BATU_BRAIN);
}

static void fov_tick(void) {
    bool down = (GetAsyncKeyState('X') & 0x8000) != 0;
    if (down && !g_xDown) {
        g_fovOn = !g_fovOn;
        if (!g_fovOn && g_haveOrigFov) {
            uint64_t brain = find_cinemachine_brain();
            if (PL(brain)) rr_write(brain + OFF_BRAIN_LENS, &g_origFov, sizeof(g_origFov));
            g_haveOrigFov = false;
        }
    }
    g_xDown = down;

    if (!g_fovOn) return;
    uint64_t brain = find_cinemachine_brain();
    if (!PL(brain)) return;
    float cur = rr_f32(brain + OFF_BRAIN_LENS);
    if (cur > 5.0f && cur < 175.0f) {
        if (!g_haveOrigFov) { g_origFov = cur; g_haveOrigFov = true; }
        float target = 90.0f;
        rr_write(brain + OFF_BRAIN_LENS, &target, sizeof(target));
    }
}

// ---- overlay window --------------------------------------------------------
static HWND g_hwnd;
static int g_sw, g_sh;

static LRESULT CALLBACK wnd_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    (void)l;
    switch (m) {
    case WM_TIMER:
        if (w == 1) {
            static DWORD lastResolve = 0;
            DWORD now = GetTickCount();
            if (now - lastResolve >= 100) {
                lastResolve = now;
                resolve_scene();
                read_camera();
            }
            read_players();
            read_cars();
            aim_tick(g_sw, g_sh);
            fov_tick();
            if (GetAsyncKeyState(VK_F1) & 0x8000) g_espOn = !g_espOn;
            if (GetAsyncKeyState(VK_END) & 0x8000) PostQuitMessage(0);
            InvalidateRect(h, NULL, FALSE);
        }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc; GetClientRect(h, &rc);
        HBRUSH black = (HBRUSH)GetStockObject(BLACK_BRUSH);
        FillRect(dc, &rc, black);
        draw_esp(dc, rc.right, rc.bottom);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcA(h, m, w, l);
    }
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int) {
    if (!rr_drv_open()) {
        MessageBoxA(NULL, "driver not ready", "RobRunMin", MB_OK);
        return 2;
    }
    if (!rr_attach("ROB RUN.exe")) {
        MessageBoxA(NULL, "ROB RUN.exe not found", "RobRunMin", MB_OK);
        return 1;
    }
    g_sw = GetSystemMetrics(SM_CXSCREEN);
    g_sh = GetSystemMetrics(SM_CYSCREEN);

    WNDCLASSA wc; memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hInst;
    wc.lpszClassName = "RobRunMinOverlay";
    RegisterClassA(&wc);
    g_hwnd = CreateWindowExA(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        wc.lpszClassName, "RobRunMin", WS_POPUP,
        0, 0, g_sw, g_sh, NULL, NULL, hInst, NULL);
    if (!g_hwnd) return 3;
    SetLayeredWindowAttributes(g_hwnd, RGB(0,0,0), 255, LWA_COLORKEY);
    ShowWindow(g_hwnd, SW_SHOW);
    SetTimer(g_hwnd, 1, 16, NULL);

    MSG msg;
    while (GetMessageA(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
    if (g_haveOrigFov) {
        uint64_t brain = find_cinemachine_brain();
        if (PL(brain)) rr_write(brain + OFF_BRAIN_LENS, &g_origFov, sizeof(g_origFov));
    }
    rr_drv_close();
    return 0;
}
