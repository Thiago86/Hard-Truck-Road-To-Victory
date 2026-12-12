/* Camada Win32 do guest de 32 bits -> API nativa de 64 bits (so Windows). */
#include <windows.h>
#ifdef ST
#undef ST
#endif
#include "recomp.h"
#include "shim.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SX(i) ((uintptr_t)(intptr_t)(int32_t)a[i])
#define SHIM(nm) static uint32_t sh_##nm(const uint32_t *a, const Shim *s)
#define GUEST_IMAGE 0x400000u
#define TRAMP_RET 0xCA11BACCu

extern int RT_TRACE_ON(void);
static HMODULE g_resmod;       /* exe original aberto como arquivo de dados, para recursos */
static HMODULE g_hostexe;
static char g_exe_path[MAX_PATH];

/* ------------------------------------------------------------ estado de threads do guest */
static void guest_thread_init(void) {
    if (esp.u32) return;
    uint32_t st = va_alloc(1u << 20);
    esp.u32 = st + (1u << 20) - 64;
    FSBASE = va_alloc(4096);
    FINIT();
}
typedef struct { Reg a, c, d, b, sp, bp, si, di; } RegSave;
static void regs_save(RegSave *s) { s->a = eax; s->c = ecx; s->d = edx; s->b = ebx; s->sp = esp; s->bp = ebp; s->si = esi; s->di = edi; }
static void regs_restore(const RegSave *s) { eax = s->a; ecx = s->c; edx = s->d; ebx = s->b; esp = s->sp; ebp = s->bp; esi = s->si; edi = s->di; }

/* ------------------------------------------------------------ mapa lParam guest -> host */
typedef struct { uint32_t guest; LPARAM host; int kind; } LMap;
static TLS LMap g_lmap[32]; static TLS int g_nlmap;
static void lmap_push(uint32_t g, LPARAM h, int kind) { if (g_nlmap < 32) { g_lmap[g_nlmap].guest = g; g_lmap[g_nlmap].host = h; g_lmap[g_nlmap].kind = kind; g_nlmap++; } }
static void lmap_pop(void) { if (g_nlmap) g_nlmap--; }
static void wp_guest_to_host(uint32_t g, LPARAM h) {       /* WINDOWPOS 28 bytes -> 40 bytes */
    WINDOWPOS *p = (WINDOWPOS *)h;
    p->hwndInsertAfter = (HWND)(intptr_t)(int32_t)M32(g + 4);
    p->x = (int)M32(g + 8); p->y = (int)M32(g + 12); p->cx = (int)M32(g + 16); p->cy = (int)M32(g + 20); p->flags = M32(g + 24);
}
static LPARAM lparam_to_host(uint32_t l) {
    for (int i = g_nlmap - 1; i >= 0; i--)
        if (g_lmap[i].guest == l && l) { if (g_lmap[i].kind == 2) wp_guest_to_host(l, g_lmap[i].host); return g_lmap[i].host; }
    return (LPARAM)(intptr_t)(int32_t)l;
}

/* ------------------------------------------------------------ mapa do mouse quando a imagem e escalada (menu F5 -> Tela) */
extern volatile int g_map_on; extern int g_map_dl, g_map_dt, g_map_dw, g_map_dh, g_map_ox, g_map_oy, g_map_gw, g_map_gh, g_map_wl, g_map_wt;
static int map_clamp(int v, int lo, int n) { if (v < lo) return lo; if (v > lo + n - 1) return lo + n - 1; return v; }
static void map_pt_screen(POINT *p) {      /* tela real -> posicao no espaco original do jogo */
    if (!g_map_on || g_map_dw <= 0 || g_map_dh <= 0) return;
    p->x = map_clamp(g_map_ox + (int)(((long long)(p->x - g_map_dl) * g_map_gw) / g_map_dw), g_map_ox, g_map_gw);
    p->y = map_clamp(g_map_oy + (int)(((long long)(p->y - g_map_dt) * g_map_gh) / g_map_dh), g_map_oy, g_map_gh);
}
static LPARAM map_lparam(UINT m, LPARAM l) {   /* coordenadas de cliente do mouse */
    if (!g_map_on || m < 0x200 || m > 0x209 || g_map_dw <= 0 || g_map_dh <= 0) return l;
    POINT p; p.x = (short)LOWORD(l) + g_map_wl; p.y = (short)HIWORD(l) + g_map_wt;
    p.x = map_clamp(g_map_ox + (int)(((long long)(p.x - g_map_dl) * g_map_gw) / g_map_dw), g_map_ox, g_map_gw) - g_map_ox;
    p.y = map_clamp(g_map_oy + (int)(((long long)(p.y - g_map_dt) * g_map_gh) / g_map_dh), g_map_oy, g_map_gh) - g_map_oy;
    return (LPARAM)MAKELONG((WORD)p.x, (WORD)p.y);
}
/* ------------------------------------------------------------ trampolins WNDPROC/DLGPROC/TIMERPROC (4 args) */
#define NTRAMP 64
static uint32_t g_tramp_guest[NTRAMP];
static int g_ntramp;

static LRESULT tramp_run(int slot, HWND h, UINT m, WPARAM w, LPARAM l) {
    uint32_t guest = g_tramp_guest[slot];
    l = map_lparam(m, l);
    guest_thread_init();
    RegSave sv; regs_save(&sv);
    uint32_t l32 = (uint32_t)l, tmp = 0; int kind = 0;
    if ((m == WM_NCCREATE || m == WM_CREATE) && l) {
        CREATESTRUCTA *c = (CREATESTRUCTA *)l;
        tmp = low_alloc(48); kind = 1;
        M32(tmp + 0) = (uint32_t)(uintptr_t)c->lpCreateParams; M32(tmp + 4) = GUEST_IMAGE; M32(tmp + 8) = (uint32_t)(uintptr_t)c->hMenu;
        M32(tmp + 12) = (uint32_t)(uintptr_t)c->hwndParent; M32(tmp + 16) = (uint32_t)c->cy; M32(tmp + 20) = (uint32_t)c->cx;
        M32(tmp + 24) = (uint32_t)c->y; M32(tmp + 28) = (uint32_t)c->x; M32(tmp + 32) = (uint32_t)c->style;
        M32(tmp + 36) = (uint32_t)(uintptr_t)c->lpszName; M32(tmp + 40) = (uint32_t)(uintptr_t)c->lpszClass; M32(tmp + 44) = c->dwExStyle;
        l32 = tmp;
    } else if ((m == WM_WINDOWPOSCHANGING || m == WM_WINDOWPOSCHANGED) && l) {
        WINDOWPOS *p = (WINDOWPOS *)l;
        tmp = low_alloc(28); kind = 2;
        M32(tmp + 0) = (uint32_t)(uintptr_t)p->hwnd; M32(tmp + 4) = (uint32_t)(uintptr_t)p->hwndInsertAfter;
        M32(tmp + 8) = (uint32_t)p->x; M32(tmp + 12) = (uint32_t)p->y; M32(tmp + 16) = (uint32_t)p->cx; M32(tmp + 20) = (uint32_t)p->cy; M32(tmp + 24) = p->flags;
        l32 = tmp;
    }
    lmap_push(l32, l, kind);
    PUSH32(l32); PUSH32((uint32_t)w); PUSH32((uint32_t)m); PUSH32((uint32_t)(uintptr_t)h);
    PUSH32(TRAMP_RET);
    call_guest(guest);
    uint32_t r = eax.u32;
    if (kind == 2 && m == WM_WINDOWPOSCHANGING) wp_guest_to_host(tmp, l);
    lmap_pop();
    if (tmp) low_free(tmp);
    regs_restore(&sv);
    return (LRESULT)(int32_t)r;
}
static LRESULT CALLBACK tramp_0(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(0, h, m, w, l); }
static LRESULT CALLBACK tramp_1(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(1, h, m, w, l); }
static LRESULT CALLBACK tramp_2(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(2, h, m, w, l); }
static LRESULT CALLBACK tramp_3(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(3, h, m, w, l); }
static LRESULT CALLBACK tramp_4(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(4, h, m, w, l); }
static LRESULT CALLBACK tramp_5(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(5, h, m, w, l); }
static LRESULT CALLBACK tramp_6(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(6, h, m, w, l); }
static LRESULT CALLBACK tramp_7(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(7, h, m, w, l); }
static LRESULT CALLBACK tramp_8(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(8, h, m, w, l); }
static LRESULT CALLBACK tramp_9(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(9, h, m, w, l); }
static LRESULT CALLBACK tramp_10(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(10, h, m, w, l); }
static LRESULT CALLBACK tramp_11(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(11, h, m, w, l); }
static LRESULT CALLBACK tramp_12(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(12, h, m, w, l); }
static LRESULT CALLBACK tramp_13(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(13, h, m, w, l); }
static LRESULT CALLBACK tramp_14(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(14, h, m, w, l); }
static LRESULT CALLBACK tramp_15(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(15, h, m, w, l); }
static LRESULT CALLBACK tramp_16(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(16, h, m, w, l); }
static LRESULT CALLBACK tramp_17(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(17, h, m, w, l); }
static LRESULT CALLBACK tramp_18(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(18, h, m, w, l); }
static LRESULT CALLBACK tramp_19(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(19, h, m, w, l); }
static LRESULT CALLBACK tramp_20(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(20, h, m, w, l); }
static LRESULT CALLBACK tramp_21(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(21, h, m, w, l); }
static LRESULT CALLBACK tramp_22(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(22, h, m, w, l); }
static LRESULT CALLBACK tramp_23(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(23, h, m, w, l); }
static LRESULT CALLBACK tramp_24(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(24, h, m, w, l); }
static LRESULT CALLBACK tramp_25(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(25, h, m, w, l); }
static LRESULT CALLBACK tramp_26(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(26, h, m, w, l); }
static LRESULT CALLBACK tramp_27(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(27, h, m, w, l); }
static LRESULT CALLBACK tramp_28(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(28, h, m, w, l); }
static LRESULT CALLBACK tramp_29(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(29, h, m, w, l); }
static LRESULT CALLBACK tramp_30(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(30, h, m, w, l); }
static LRESULT CALLBACK tramp_31(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(31, h, m, w, l); }
static LRESULT CALLBACK tramp_32(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(32, h, m, w, l); }
static LRESULT CALLBACK tramp_33(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(33, h, m, w, l); }
static LRESULT CALLBACK tramp_34(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(34, h, m, w, l); }
static LRESULT CALLBACK tramp_35(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(35, h, m, w, l); }
static LRESULT CALLBACK tramp_36(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(36, h, m, w, l); }
static LRESULT CALLBACK tramp_37(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(37, h, m, w, l); }
static LRESULT CALLBACK tramp_38(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(38, h, m, w, l); }
static LRESULT CALLBACK tramp_39(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(39, h, m, w, l); }
static LRESULT CALLBACK tramp_40(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(40, h, m, w, l); }
static LRESULT CALLBACK tramp_41(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(41, h, m, w, l); }
static LRESULT CALLBACK tramp_42(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(42, h, m, w, l); }
static LRESULT CALLBACK tramp_43(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(43, h, m, w, l); }
static LRESULT CALLBACK tramp_44(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(44, h, m, w, l); }
static LRESULT CALLBACK tramp_45(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(45, h, m, w, l); }
static LRESULT CALLBACK tramp_46(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(46, h, m, w, l); }
static LRESULT CALLBACK tramp_47(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(47, h, m, w, l); }
static LRESULT CALLBACK tramp_48(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(48, h, m, w, l); }
static LRESULT CALLBACK tramp_49(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(49, h, m, w, l); }
static LRESULT CALLBACK tramp_50(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(50, h, m, w, l); }
static LRESULT CALLBACK tramp_51(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(51, h, m, w, l); }
static LRESULT CALLBACK tramp_52(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(52, h, m, w, l); }
static LRESULT CALLBACK tramp_53(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(53, h, m, w, l); }
static LRESULT CALLBACK tramp_54(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(54, h, m, w, l); }
static LRESULT CALLBACK tramp_55(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(55, h, m, w, l); }
static LRESULT CALLBACK tramp_56(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(56, h, m, w, l); }
static LRESULT CALLBACK tramp_57(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(57, h, m, w, l); }
static LRESULT CALLBACK tramp_58(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(58, h, m, w, l); }
static LRESULT CALLBACK tramp_59(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(59, h, m, w, l); }
static LRESULT CALLBACK tramp_60(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(60, h, m, w, l); }
static LRESULT CALLBACK tramp_61(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(61, h, m, w, l); }
static LRESULT CALLBACK tramp_62(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(62, h, m, w, l); }
static LRESULT CALLBACK tramp_63(HWND h, UINT m, WPARAM w, LPARAM l) { return tramp_run(63, h, m, w, l); }
static WNDPROC g_tramp_fn[NTRAMP] = { tramp_0, tramp_1, tramp_2, tramp_3, tramp_4, tramp_5, tramp_6, tramp_7, tramp_8, tramp_9, tramp_10, tramp_11, tramp_12, tramp_13, tramp_14, tramp_15, tramp_16, tramp_17, tramp_18, tramp_19, tramp_20, tramp_21, tramp_22, tramp_23, tramp_24, tramp_25, tramp_26, tramp_27, tramp_28, tramp_29, tramp_30, tramp_31, tramp_32, tramp_33, tramp_34, tramp_35, tramp_36, tramp_37, tramp_38, tramp_39, tramp_40, tramp_41, tramp_42, tramp_43, tramp_44, tramp_45, tramp_46, tramp_47, tramp_48, tramp_49, tramp_50, tramp_51, tramp_52, tramp_53, tramp_54, tramp_55, tramp_56, tramp_57, tramp_58, tramp_59, tramp_60, tramp_61, tramp_62, tramp_63 };

static WNDPROC tramp_for(uint32_t guest) {
    for (int i = 0; i < g_ntramp; i++) if (g_tramp_guest[i] == guest) return g_tramp_fn[i];
    if (g_ntramp >= NTRAMP) rt_fatal("trampolins de callback esgotados");
    g_tramp_guest[g_ntramp] = guest;
    return g_tramp_fn[g_ntramp++];
}
static uint32_t guest_of_tramp(WNDPROC p) {
    for (int i = 0; i < g_ntramp; i++) if (g_tramp_fn[i] == p) return g_tramp_guest[i];
    return 0;
}
/* procs do host expostos ao guest como tokens */
static WNDPROC g_hostprocs[64]; static int g_nhostprocs;
static uint32_t host_proc_token(WNDPROC p) {
    uint32_t g = guest_of_tramp(p); if (g) return g;
    for (int i = 0; i < g_nhostprocs; i++) if (g_hostprocs[i] == p) return 0x7d000000u + (uint32_t)i;
    if (g_nhostprocs >= 64) rt_fatal("tokens de proc esgotados");
    g_hostprocs[g_nhostprocs] = p; return 0x7d000000u + (uint32_t)g_nhostprocs++;
}

/* ------------------------------------------------------------ encaminhador generico */
enum { F_HINST0 = 1, F_HINST10 = 2, F_DLGPROC3 = 4, F_TIMERPROC3 = 8 };
typedef struct { void *fn; int flags; } FInfo;

static uintptr_t call_host(void *f, int n, const uintptr_t *A) {
    uintptr_t r = 0;
    switch (n) {
    case 0: r = ((uintptr_t (WINAPI *)(void))f)(); break;
    case 1: r = ((uintptr_t (WINAPI *)(uintptr_t))f)(A[0]); break;
    case 2: r = ((uintptr_t (WINAPI *)(uintptr_t, uintptr_t))f)(A[0], A[1]); break;
    case 3: r = ((uintptr_t (WINAPI *)(uintptr_t, uintptr_t, uintptr_t))f)(A[0], A[1], A[2]); break;
    case 4: r = ((uintptr_t (WINAPI *)(uintptr_t, uintptr_t, uintptr_t, uintptr_t))f)(A[0], A[1], A[2], A[3]); break;
    case 5: r = ((uintptr_t (WINAPI *)(uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t))f)(A[0], A[1], A[2], A[3], A[4]); break;
    case 6: r = ((uintptr_t (WINAPI *)(uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t))f)(A[0], A[1], A[2], A[3], A[4], A[5]); break;
    case 7: r = ((uintptr_t (WINAPI *)(uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t))f)(A[0], A[1], A[2], A[3], A[4], A[5], A[6]); break;
    case 8: r = ((uintptr_t (WINAPI *)(uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t))f)(A[0], A[1], A[2], A[3], A[4], A[5], A[6], A[7]); break;
    case 9: r = ((uintptr_t (WINAPI *)(uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t))f)(A[0], A[1], A[2], A[3], A[4], A[5], A[6], A[7], A[8]); break;
    case 10: r = ((uintptr_t (WINAPI *)(uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t))f)(A[0], A[1], A[2], A[3], A[4], A[5], A[6], A[7], A[8], A[9]); break;
    case 11: r = ((uintptr_t (WINAPI *)(uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t))f)(A[0], A[1], A[2], A[3], A[4], A[5], A[6], A[7], A[8], A[9], A[10]); break;
    case 12: r = ((uintptr_t (WINAPI *)(uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t))f)(A[0], A[1], A[2], A[3], A[4], A[5], A[6], A[7], A[8], A[9], A[10], A[11]); break;
    case 13: r = ((uintptr_t (WINAPI *)(uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t))f)(A[0], A[1], A[2], A[3], A[4], A[5], A[6], A[7], A[8], A[9], A[10], A[11], A[12]); break;
    default: rt_fatal("encaminhador: %d argumentos nao suportados", n);
    }
    return r;
}
static uint32_t fwd_call(const uint32_t *a, const Shim *s) {
    FInfo *fi = (FInfo *)s->host;
    uintptr_t A[16];
    for (int i = 0; i < s->nargs && i < 16; i++) A[i] = SX(i);
    if ((fi->flags & F_HINST0) && a[0] == GUEST_IMAGE) A[0] = (uintptr_t)g_resmod;
    if ((fi->flags & F_HINST10) && a[10] == GUEST_IMAGE) A[10] = (uintptr_t)g_hostexe;
    if (fi->flags & F_DLGPROC3) { if (a[3]) A[3] = (uintptr_t)tramp_for(a[3]); }
    if (fi->flags & F_TIMERPROC3) { if (a[3]) A[3] = (uintptr_t)tramp_for(a[3]); }
    if (s->nargs >= 4 && (a[0] == 0 || 1)) { /* lParam com ponteiro de estrutura traduzida */ }
    return (uint32_t)call_host(fi->fn, s->nargs, A);
}

typedef struct { const char *name; int nargs; } Sig;
static const Sig g_sigs[] = {
    {"CloseHandle", 1},
    {"CreateDirectoryA", 2},
    {"CreateEventA", 4},
    {"CreateFileA", 7},
    {"CreateFileMappingA", 6},
    {"CreateMutexA", 3},
    {"DeleteFileA", 1},
    {"DuplicateHandle", 7},
    {"FindClose", 1},
    {"FindFirstFileA", 2},
    {"FindNextFileA", 2},
    {"FlushFileBuffers", 1},
    {"GetCurrentDirectoryA", 2},
    {"GetDiskFreeSpaceA", 5},
    {"GetFileAttributesA", 1},
    {"GetFullPathNameA", 4},
    {"GetPrivateProfileIntA", 4},
    {"GetPrivateProfileStringA", 6},
    {"GetShortPathNameA", 3},
    {"GetVolumeInformationA", 8},
    {"MoveFileA", 2},
    {"MulDiv", 3},
    {"MultiByteToWideChar", 6},
    {"WideCharToMultiByte", 8},
    {"ReadFile", 5},
    {"ReleaseMutex", 1},
    {"ResumeThread", 1},
    {"SetCurrentDirectoryA", 1},
    {"SetEndOfFile", 1},
    {"SetEvent", 1},
    {"SetFilePointer", 4},
    {"SetThreadPriority", 2},
    {"Sleep", 1},
    {"WaitForSingleObject", 2},
    {"WriteFile", 5},
    {"WritePrivateProfileStringA", 4},
    {"lstrcmpiA", 2},
    {"GlobalAddAtomA", 1},
    {"GlobalDeleteAtom", 1},
    {"GlobalGetAtomNameA", 3},
    {"LockFile", 5},
    {"UnlockFile", 5},
    {"UnmapViewOfFile", 1},
    {"DosDateTimeToFileTime", 3},
    {"FileTimeToDosDateTime", 3},
    {"FileTimeToLocalFileTime", 2},
    {"LocalFileTimeToFileTime", 2},
    {"GetLocalTime", 1},
    {"GetTimeZoneInformation", 1},
    {"ExitThread", 1},
    {"GetLastError", 0},
    {"ReadConsoleInputA", 4},
    {"WriteConsoleA", 5},
    {"SetConsoleMode", 2},
    {"SetStdHandle", 2},
    {"SetConsoleCtrlHandler", 2},
    {"GetConsoleMode", 2},
    {"SetErrorMode", 1},
    {"GetCurrentThreadId", 0},
    {"GetCurrentProcessId", 0},
    {"AdjustWindowRect", 3},
    {"AdjustWindowRectEx", 4},
    {"BringWindowToTop", 1},
    {"CharLowerBuffA", 2},
    {"CharToOemA", 2},
    {"CharUpperA", 1},
    {"CheckMenuItem", 3},
    {"ClientToScreen", 2},
    {"CopyRect", 2},
    {"DeferWindowPos", 8},
    {"DeleteMenu", 3},
    {"DestroyMenu", 1},
    {"DestroyWindow", 1},
    {"DrawTextA", 5},
    {"EnableMenuItem", 3},
    {"EnableWindow", 2},
    {"EndDeferWindowPos", 1},
    {"EndDialog", 2},
    {"EqualRect", 2},
    {"FillRect", 3},
    {"GetActiveWindow", 0},
    {"GetCapture", 0},
    {"GetClassNameA", 3},
    {"GetClientRect", 2},
    {"GetCursorPos", 1},
    {"GetDC", 1},
    {"GetDCEx", 3},
    {"GetDesktopWindow", 0},
    {"GetDlgCtrlID", 1},
    {"GetDlgItem", 2},
    {"GetDlgItemTextA", 4},
    {"GetFocus", 0},
    {"GetForegroundWindow", 0},
    {"GetKeyState", 1},
    {"GetLastActivePopup", 1},
    {"GetMenu", 1},
    {"GetMenuCheckMarkDimensions", 0},
    {"GetMenuItemCount", 1},
    {"GetMenuItemID", 2},
    {"GetMenuState", 3},
    {"GetMessagePos", 0},
    {"GetMessageTime", 0},
    {"GetNextDlgGroupItem", 3},
    {"GetNextDlgTabItem", 3},
    {"GetParent", 1},
    {"GetPropA", 2},
    {"GetScrollPos", 2},
    {"GetScrollRange", 4},
    {"GetSubMenu", 2},
    {"GetSysColor", 1},
    {"GetSystemMetrics", 1},
    {"GetTopWindow", 1},
    {"GetWindow", 2},
    {"GetWindowDC", 1},
    {"GetWindowRect", 2},
    {"GetWindowTextA", 3},
    {"GetWindowTextLengthA", 1},
    {"GrayStringA", 9},
    {"InflateRect", 3},
    {"InsertMenuA", 5},
    {"IntersectRect", 3},
    {"InvalidateRect", 3},
    {"InvertRect", 2},
    {"IsChild", 2},
    {"IsIconic", 1},
    {"IsWindow", 1},
    {"IsWindowEnabled", 1},
    {"IsWindowVisible", 1},
    {"KillTimer", 2},
    {"LockWindowUpdate", 1},
    {"MessageBoxA", 4},
    {"ModifyMenuA", 5},
    {"MoveWindow", 6},
    {"OemToCharA", 2},
    {"OffsetRect", 3},
    {"PostMessageA", 4},
    {"PostQuitMessage", 1},
    {"PostThreadMessageA", 4},
    {"RegisterWindowMessageA", 1},
    {"ReleaseCapture", 0},
    {"ReleaseDC", 2},
    {"RemovePropA", 2},
    {"ScreenToClient", 2},
    {"SendDlgItemMessageA", 5},
    {"SendMessageA", 4},
    {"SetActiveWindow", 1},
    {"SetCapture", 1},
    {"SetClassLongA", 3},
    {"SetCursor", 1},
    {"SetCursorPos", 2},
    {"SetDlgItemTextA", 3},
    {"SetFocus", 1},
    {"SetForegroundWindow", 1},
    {"SetMenu", 2},
    {"SetMenuItemBitmaps", 5},
    {"SetParent", 2},
    {"SetPropA", 3},
    {"SetRect", 5},
    {"SetRectEmpty", 1},
    {"SetScrollPos", 4},
    {"SetScrollRange", 5},
    {"SetWindowPos", 7},
    {"SetWindowTextA", 2},
    {"ShowOwnedPopups", 2},
    {"ShowScrollBar", 3},
    {"ShowWindow", 2},
    {"SystemParametersInfoA", 4},
    {"TabbedTextOutA", 8},
    {"TrackPopupMenu", 7},
    {"UnhookWindowsHookEx", 1},
    {"UpdateWindow", 1},
    {"ValidateRect", 2},
    {"WinHelpA", 4},
    {"DragFinish", 1},
    {"DragQueryFileA", 4},
    {"BitBlt", 9},
    {"CreateCompatibleDC", 1},
    {"CreateDCA", 4},
    {"CreateFontIndirectA", 1},
    {"CreatePalette", 1},
    {"CreateSolidBrush", 1},
    {"DeleteDC", 1},
    {"DeleteObject", 1},
    {"GetDeviceCaps", 2},
    {"GetObjectA", 3},
    {"GetStockObject", 1},
    {"GetTextExtentPointA", 4},
    {"GetTextMetricsA", 2},
    {"RealizePalette", 1},
    {"SelectObject", 2},
    {"SelectPalette", 3},
    {"SetBkColor", 2},
    {"SetBkMode", 2},
    {"SetTextColor", 2},
    {"TextOutA", 5},
    {"ExtTextOutA", 8},
    {"StretchDIBits", 13},
    {"SetDIBitsToDevice", 12},
    {"CreateRectRgn", 4},
    {"CreateBitmap", 5},
    {"CreatePen", 3},
    {"GetClipBox", 2},
    {"SetMapMode", 2},
    {"SaveDC", 1},
    {"RestoreDC", 2},
    {"PatBlt", 6},
    {"LineTo", 3},
    {"MoveToEx", 4},
    {"SetROP2", 2},
    {"SetStretchBltMode", 2},
    {"SetTextAlign", 2},
    {"SelectClipRgn", 2},
    {"IntersectClipRect", 5},
    {"joyGetDevCapsA", 3},
    {"joyGetPos", 2},
    {"mixerGetNumDevs", 0},
    {"mciGetDeviceIDA", 1},
    {"mciGetErrorStringA", 3},
    {"waveOutGetVolume", 2},
    {"waveOutSetVolume", 2},
    {"RegCloseKey", 1},
    {"RegDeleteKeyA", 2},
    {"RegDeleteValueA", 2},
    {"RegQueryValueExA", 6},
    {"RegSetValueExA", 6},
    {"BeginDeferWindowPos", 1},
    {"ArcTo", 9},
    {"ChoosePixelFormat", 2},
    {"CombineRgn", 4},
    {"CreateHatchBrush", 2},
    {"CreatePatternBrush", 1},
    {"CreateRectRgnIndirect", 1},
    {"DPtoLP", 3},
    {"Escape", 5},
    {"ExcludeClipRect", 5},
    {"ExtCreatePen", 5},
    {"ExtSelectClipRgn", 3},
    {"GetClipRgn", 2},
    {"GetCurrentPositionEx", 2},
    {"GetMapMode", 1},
    {"GetObjectType", 1},
    {"GetViewportExtEx", 2},
    {"GetWindowExtEx", 2},
    {"OffsetClipRgn", 3},
    {"OffsetViewportOrgEx", 4},
    {"OffsetWindowOrgEx", 4},
    {"PtVisible", 3},
    {"RectVisible", 2},
    {"ScaleViewportExtEx", 6},
    {"ScaleWindowExtEx", 6},
    {"SelectClipPath", 2},
    {"SetArcDirection", 2},
    {"SetColorAdjustment", 2},
    {"SetMapperFlags", 2},
    {"SetPixelFormat", 3},
    {"SetPolyFillMode", 2},
    {"SetRectRgn", 5},
    {"SetTextCharacterExtra", 2},
    {"SetTextJustification", 3},
    {"SetViewportExtEx", 4},
    {"SetViewportOrgEx", 4},
    {"SetWindowExtEx", 4},
    {"SetWindowOrgEx", 4},
    {"StartDocA", 2},
    {"PolyBezierTo", 3},
    {"PolyDraw", 4},
    {"PolylineTo", 3},
    {"PlayMetaFile", 2},
    {"PlayMetaFileRecord", 4},
    {"CommDlgExtendedError", 0},
    {"GetFileTitleA", 3},
    {"ClosePrinter", 1},
    {"mmioOpenA", 3},
    {"mmioClose", 2},
    {"mmioRead", 3},
    {"mmioSeek", 3},
    {"waveOutGetDevCapsA", 3},
};
#define NSIGS ((int)(sizeof(g_sigs) / sizeof(g_sigs[0])))

static int flags_for(const char *n) {
    if (!strcmp(n, "LoadIconA") || !strcmp(n, "LoadCursorA") || !strcmp(n, "LoadBitmapA") || !strcmp(n, "LoadMenuA") ||
        !strcmp(n, "LoadStringA") || !strcmp(n, "LoadAcceleratorsA")) return F_HINST0;
    if (!strcmp(n, "CreateDialogParamA") || !strcmp(n, "DialogBoxParamA") || !strcmp(n, "CreateDialogIndirectParamA") ||
        !strcmp(n, "DialogBoxIndirectParamA")) return F_HINST0 | F_DLGPROC3;
    if (!strcmp(n, "CreateWindowExA")) return F_HINST10;
    if (!strcmp(n, "SetTimer")) return F_TIMERPROC3;
    return 0;
}
static Shim *make_fwd(const char *dllname, const char *name, int nargs) {
    HMODULE m = LoadLibraryA(dllname);
    void *fn = m ? (void *)GetProcAddress(m, name) : NULL;
    if (!fn) return NULL;
    Shim *sh = (Shim *)calloc(1, sizeof(Shim));
    FInfo *fi = (FInfo *)calloc(1, sizeof(FInfo));
    fi->fn = fn; fi->flags = flags_for(name);
    sh->name = name; sh->nargs = nargs; sh->fn = fwd_call; sh->host = fi;
    return sh;
}

/* ------------------------------------------------------------ tabela de handles (recursos) */
typedef struct { void *h; void *aux; uint32_t low; } HEnt;
static HEnt g_ht[256]; static int g_nht;
static uint32_t ht_put(void *h) { if (g_nht >= 256) rt_fatal("tabela de handles cheia"); g_ht[g_nht].h = h; g_ht[g_nht].aux = NULL; g_ht[g_nht].low = 0; return 0x6000u + (uint32_t)g_nht++; }
static HEnt *ht_get(uint32_t t) { return (t >= 0x6000u && t < 0x6000u + (uint32_t)g_nht) ? &g_ht[t - 0x6000u] : NULL; }

SHIM(FindResourceA) {
    HRSRC r = FindResourceA(g_resmod, (LPCSTR)(uintptr_t)a[1], (LPCSTR)(uintptr_t)a[2]);
    return r ? ht_put(r) : 0;
}
SHIM(LoadResource) { HEnt *e = ht_get(a[1]); if (!e) return 0; e->aux = LoadResource(g_resmod, (HRSRC)e->h); return e->aux ? a[1] : 0; }
SHIM(LockResource) {
    HEnt *e = ht_get(a[0]); if (!e || !e->aux) return 0;
    if (!e->low) {
        void *p = LockResource((HGLOBAL)e->aux); DWORD sz = SizeofResource(g_resmod, (HRSRC)e->h);
        e->low = low_alloc(sz + 16); memcpy((void *)(uintptr_t)e->low, p, sz);
    }
    return e->low;
}
SHIM(FreeResource) { (void)a; return 1; }

/* ------------------------------------------------------------ modulos / GetProcAddress */
static const Shim *custom_find(const char *name);
SHIM(LoadLibraryA) {
    const char *n = (const char *)(uintptr_t)a[0];
    if (n && (strstr(n, "CTL3D") || strstr(n, "ctl3d"))) return 0;
    HMODULE h = n ? LoadLibraryA(n) : NULL;
    if (RT_TRACE_ON()) fprintf(stderr, "[api] LoadLibraryA(\"%s\") = %p\n", n ? n : "(null)", (void *)h);
    return (uint32_t)(uintptr_t)h;
}
SHIM(FreeLibrary) { (void)a; return 1; }
SHIM(GetModuleHandleA) {
    const char *n = (const char *)(uintptr_t)a[0];
    if (!n) return GUEST_IMAGE;
    HMODULE h = GetModuleHandleA(n);
    return h ? (uint32_t)(uintptr_t)h : 0x7c000001u;
}
SHIM(GetProcAddress) {
    const char *n = (const char *)(uintptr_t)a[1];
    if (a[0] == 0x7c000001u || a[0] == GUEST_IMAGE) return 0;
    HMODULE h = (HMODULE)(uintptr_t)a[0];
    FARPROC p;
    if ((uintptr_t)n < 0x10000) p = GetProcAddress(h, n);
    else {
        const Shim *cs = custom_find(n);
        if (cs) { p = (FARPROC)(uintptr_t)stub_register_dyn(cs->name, cs->nargs, cs->fn, cs->host); }
        else p = GetProcAddress(h, n);
    }
    if (RT_TRACE_ON()) { if ((uintptr_t)n < 0x10000) fprintf(stderr, "[api] GetProcAddress(%p, #%u) = %p\n", (void *)h, (unsigned)(uintptr_t)n, (void *)p); else fprintf(stderr, "[api] GetProcAddress(%p, \"%s\") = %p\n", (void *)h, n, (void *)p); }
    return (uint32_t)(uintptr_t)p;
}
SHIM(DplayUnavailable) { (void)a; (void)s; return 0x887700FAu; }
SHIM(GetModuleFileNameA) {
    char dir[MAX_PATH], full[MAX_PATH + 16];
    GetCurrentDirectoryA(MAX_PATH, dir);
    snprintf(full, sizeof(full), "%s\\HTruck.exe", dir);
    uint32_t n = (uint32_t)strlen(full);
    if (a[1] && a[2]) { uint32_t c = n < a[2] ? n : a[2] - 1; memcpy((void *)(uintptr_t)a[1], full, c); ((char *)(uintptr_t)a[1])[c] = 0; return c; }
    return n;
}

/* ------------------------------------------------------------ secoes criticas (guest single-thread por ora) */
SHIM(CsNop) { (void)a; return 0; }

/* ------------------------------------------------------------ registro */
SHIM(RegCreateKeyExA) {
    HKEY out = 0; DWORD disp = 0;
    LONG r = RegCreateKeyExA((HKEY)SX(0), (LPCSTR)(uintptr_t)a[1], 0, (LPSTR)(uintptr_t)a[3], a[4], a[5], NULL, &out, &disp);
    if (a[7]) M32(a[7]) = (uint32_t)(uintptr_t)out;
    if (a[8]) M32(a[8]) = disp;
    return (uint32_t)r;
}
SHIM(RegOpenKeyExA) {
    HKEY out = 0;
    LONG r = RegOpenKeyExA((HKEY)SX(0), (LPCSTR)(uintptr_t)a[1], a[2], a[3], &out);
    if (a[4]) M32(a[4]) = (uint32_t)(uintptr_t)out;
    return (uint32_t)r;
}

/* ------------------------------------------------------------ classes, janelas e mensagens */
SHIM(RegisterClassA) {
    uint32_t g = a[0]; WNDCLASSA wc; memset(&wc, 0, sizeof(wc));
    wc.style = M32(g); wc.lpfnWndProc = tramp_for(M32(g + 4)); wc.cbClsExtra = (int)M32(g + 8); wc.cbWndExtra = (int)M32(g + 12);
    wc.hInstance = g_hostexe;
    wc.hIcon = (HICON)(intptr_t)(int32_t)M32(g + 20); wc.hCursor = (HCURSOR)(intptr_t)(int32_t)M32(g + 24);
    wc.hbrBackground = (HBRUSH)(intptr_t)(int32_t)M32(g + 28);
    wc.lpszMenuName = (LPCSTR)(uintptr_t)M32(g + 32); wc.lpszClassName = (LPCSTR)(uintptr_t)M32(g + 36);
    return (uint32_t)RegisterClassA(&wc);
}
static void msg_to_guest(uint32_t g, const MSG *m) {
    M32(g) = (uint32_t)(uintptr_t)m->hwnd; M32(g + 4) = m->message; M32(g + 8) = (uint32_t)m->wParam; M32(g + 12) = (uint32_t)m->lParam;
    M32(g + 16) = m->time; M32(g + 20) = (uint32_t)m->pt.x; M32(g + 24) = (uint32_t)m->pt.y;
}
static void msg_from_guest(MSG *m, uint32_t g) {
    m->hwnd = (HWND)(intptr_t)(int32_t)M32(g); m->message = M32(g + 4); m->wParam = (WPARAM)M32(g + 8);
    m->lParam = (LPARAM)(intptr_t)(int32_t)M32(g + 12); m->time = M32(g + 16); m->pt.x = (LONG)M32(g + 20); m->pt.y = (LONG)M32(g + 24);
}
extern uint32_t mc_key(int vk, short real);
SHIM(GetKeyState) { return mc_key((int)a[0], GetKeyState((int)a[0])); }
SHIM(GetCursorPos) { POINT p; BOOL r = GetCursorPos(&p); if (r) { map_pt_screen(&p); M32(a[0]) = (uint32_t)p.x; M32(a[0] + 4) = (uint32_t)p.y; } return (uint32_t)r; }
SHIM(SetCursorPos) {
    int x = (int)a[0], y = (int)a[1];
    if (g_map_on && g_map_gw > 0 && g_map_gh > 0) { x = g_map_dl + (int)(((long long)(x - g_map_ox) * g_map_dw) / g_map_gw); y = g_map_dt + (int)(((long long)(y - g_map_oy) * g_map_dh) / g_map_gh); }
    return (uint32_t)SetCursorPos(x, y);
}
SHIM(GetMessageA) { MSG m; BOOL r = GetMessageA(&m, (HWND)SX(1), a[2], a[3]); if (r != -1) msg_to_guest(a[0], &m); return (uint32_t)r; }
SHIM(PeekMessageA) { MSG m; BOOL r = PeekMessageA(&m, (HWND)SX(1), a[2], a[3], a[4]); if (r) msg_to_guest(a[0], &m); return (uint32_t)r; }
SHIM(DispatchMessageA) { MSG m; msg_from_guest(&m, a[0]); return (uint32_t)DispatchMessageA(&m); }
SHIM(TranslateMessage) { MSG m; msg_from_guest(&m, a[0]); return (uint32_t)TranslateMessage(&m); }
SHIM(TranslateAcceleratorA) { MSG m; msg_from_guest(&m, a[2]); return (uint32_t)TranslateAcceleratorA((HWND)SX(0), (HACCEL)SX(1), &m); }
SHIM(IsDialogMessageA) { MSG m; msg_from_guest(&m, a[1]); return (uint32_t)IsDialogMessageA((HWND)SX(0), &m); }
SHIM(DefWindowProcA) { return (uint32_t)DefWindowProcA((HWND)SX(0), a[1], (WPARAM)a[2], lparam_to_host(a[3])); }
SHIM(CallWindowProcA) {
    LPARAM l = lparam_to_host(a[4]);
    if (a[0] >= 0x7d000000u && a[0] < 0x7d000000u + (uint32_t)g_nhostprocs)
        return (uint32_t)CallWindowProcA(g_hostprocs[a[0] - 0x7d000000u], (HWND)SX(1), a[2], (WPARAM)a[3], l);
    RegSave sv; regs_save(&sv);
    PUSH32(a[4]); PUSH32(a[3]); PUSH32(a[2]); PUSH32(a[1]); PUSH32(TRAMP_RET);
    call_guest(a[0]);
    uint32_t r = eax.u32; regs_restore(&sv); return r;
}
SHIM(SetWindowLongA) {
    if ((int32_t)a[1] == (-4)) {
        WNDPROC np = (a[2] >= 0x7d000000u && a[2] < 0x7d000000u + (uint32_t)g_nhostprocs) ? g_hostprocs[a[2] - 0x7d000000u] : tramp_for(a[2]);
        WNDPROC old = (WNDPROC)SetWindowLongPtrA((HWND)SX(0), GWLP_WNDPROC, (LONG_PTR)np);
        return host_proc_token(old);
    }
    return (uint32_t)SetWindowLongA((HWND)SX(0), (int)a[1], (LONG)a[2]);
}
SHIM(GetWindowLongA) {
    if ((int32_t)a[1] == (-4)) return host_proc_token((WNDPROC)GetWindowLongPtrA((HWND)SX(0), GWLP_WNDPROC));
    return (uint32_t)GetWindowLongA((HWND)SX(0), (int)a[1]);
}
SHIM(BeginPaint) {
    PAINTSTRUCT ps; HDC dc = BeginPaint((HWND)SX(0), &ps); uint32_t g = a[1];
    M32(g) = (uint32_t)(uintptr_t)dc; M32(g + 4) = ps.fErase; M32(g + 8) = (uint32_t)ps.rcPaint.left; M32(g + 12) = (uint32_t)ps.rcPaint.top;
    M32(g + 16) = (uint32_t)ps.rcPaint.right; M32(g + 20) = (uint32_t)ps.rcPaint.bottom; M32(g + 24) = ps.fRestore; M32(g + 28) = ps.fIncUpdate;
    return (uint32_t)(uintptr_t)dc;
}
SHIM(EndPaint) {
    PAINTSTRUCT ps; memset(&ps, 0, sizeof(ps)); uint32_t g = a[1];
    ps.hdc = (HDC)(intptr_t)(int32_t)M32(g); ps.fErase = M32(g + 4);
    ps.rcPaint.left = (LONG)M32(g + 8); ps.rcPaint.top = (LONG)M32(g + 12); ps.rcPaint.right = (LONG)M32(g + 16); ps.rcPaint.bottom = (LONG)M32(g + 20);
    return (uint32_t)EndPaint((HWND)SX(0), &ps);
}
SHIM(PtInRect) { POINT p; p.x = (LONG)a[1]; p.y = (LONG)a[2]; return (uint32_t)PtInRect((const RECT *)(uintptr_t)a[0], p); }
SHIM(WindowFromPoint) { POINT p; p.x = (LONG)a[0]; p.y = (LONG)a[1]; return (uint32_t)(uintptr_t)WindowFromPoint(p); }

/* ------------------------------------------------------------ hooks (HOOKPROC: 3 args) */
#define NHOOK 16
static uint32_t g_hook_guest[NHOOK]; static int g_hook_kind[NHOOK]; static int g_nhook;
static LRESULT hook_run(int slot, int code, WPARAM w, LPARAM l) {
    uint32_t guest = g_hook_guest[slot];
    guest_thread_init();
    RegSave sv; regs_save(&sv);
    uint32_t l32 = (uint32_t)l, tmp = 0; int kind = 0;
    if (g_hook_kind[slot] == 5 /*WH_CBT*/ && code == 3 /*HCBT_CREATEWND*/ && l) {
        CBT_CREATEWNDA *cw = (CBT_CREATEWNDA *)l; CREATESTRUCTA *c = cw->lpcs;
        tmp = low_alloc(64); kind = 3;
        uint32_t cs = tmp + 8;
        M32(cs + 0) = (uint32_t)(uintptr_t)c->lpCreateParams; M32(cs + 4) = GUEST_IMAGE; M32(cs + 8) = (uint32_t)(uintptr_t)c->hMenu;
        M32(cs + 12) = (uint32_t)(uintptr_t)c->hwndParent; M32(cs + 16) = (uint32_t)c->cy; M32(cs + 20) = (uint32_t)c->cx;
        M32(cs + 24) = (uint32_t)c->y; M32(cs + 28) = (uint32_t)c->x; M32(cs + 32) = (uint32_t)c->style;
        M32(cs + 36) = (uint32_t)(uintptr_t)c->lpszName; M32(cs + 40) = (uint32_t)(uintptr_t)c->lpszClass; M32(cs + 44) = c->dwExStyle;
        M32(tmp + 0) = cs; M32(tmp + 4) = (uint32_t)(uintptr_t)cw->hwndInsertAfter;
        l32 = tmp;
    }
    lmap_push(l32, l, kind);
    PUSH32(l32); PUSH32((uint32_t)w); PUSH32((uint32_t)code); PUSH32(TRAMP_RET);
    call_guest(guest);
    uint32_t r = eax.u32;
    if (kind == 3) { CBT_CREATEWNDA *cw = (CBT_CREATEWNDA *)l; cw->hwndInsertAfter = (HWND)(intptr_t)(int32_t)M32(tmp + 4); }
    lmap_pop();
    if (tmp) low_free(tmp);
    regs_restore(&sv);
    return (LRESULT)(int32_t)r;
}
static LRESULT CALLBACK hook_0(int code, WPARAM w, LPARAM l) { return hook_run(0, code, w, l); }
static LRESULT CALLBACK hook_1(int code, WPARAM w, LPARAM l) { return hook_run(1, code, w, l); }
static LRESULT CALLBACK hook_2(int code, WPARAM w, LPARAM l) { return hook_run(2, code, w, l); }
static LRESULT CALLBACK hook_3(int code, WPARAM w, LPARAM l) { return hook_run(3, code, w, l); }
static LRESULT CALLBACK hook_4(int code, WPARAM w, LPARAM l) { return hook_run(4, code, w, l); }
static LRESULT CALLBACK hook_5(int code, WPARAM w, LPARAM l) { return hook_run(5, code, w, l); }
static LRESULT CALLBACK hook_6(int code, WPARAM w, LPARAM l) { return hook_run(6, code, w, l); }
static LRESULT CALLBACK hook_7(int code, WPARAM w, LPARAM l) { return hook_run(7, code, w, l); }
static LRESULT CALLBACK hook_8(int code, WPARAM w, LPARAM l) { return hook_run(8, code, w, l); }
static LRESULT CALLBACK hook_9(int code, WPARAM w, LPARAM l) { return hook_run(9, code, w, l); }
static LRESULT CALLBACK hook_10(int code, WPARAM w, LPARAM l) { return hook_run(10, code, w, l); }
static LRESULT CALLBACK hook_11(int code, WPARAM w, LPARAM l) { return hook_run(11, code, w, l); }
static LRESULT CALLBACK hook_12(int code, WPARAM w, LPARAM l) { return hook_run(12, code, w, l); }
static LRESULT CALLBACK hook_13(int code, WPARAM w, LPARAM l) { return hook_run(13, code, w, l); }
static LRESULT CALLBACK hook_14(int code, WPARAM w, LPARAM l) { return hook_run(14, code, w, l); }
static LRESULT CALLBACK hook_15(int code, WPARAM w, LPARAM l) { return hook_run(15, code, w, l); }
static HOOKPROC g_hook_fn[NHOOK] = { hook_0, hook_1, hook_2, hook_3, hook_4, hook_5, hook_6, hook_7, hook_8, hook_9, hook_10, hook_11, hook_12, hook_13, hook_14, hook_15 };

SHIM(SetWindowsHookExA) {
    if (g_nhook >= NHOOK) rt_fatal("hooks esgotados");
    int slot = g_nhook++;
    g_hook_guest[slot] = a[1]; g_hook_kind[slot] = (int)a[0];
    HHOOK h = SetWindowsHookExA((int)a[0], g_hook_fn[slot], NULL, a[3]);
    return (uint32_t)(uintptr_t)h;
}
SHIM(CallNextHookEx) { return (uint32_t)CallNextHookEx((HHOOK)SX(0), (int)a[1], (WPARAM)a[2], lparam_to_host(a[3])); }
SHIM(GlobalHandle) { return a[0]; }
SHIM(RetZero) { (void)a; return 0; }
SHIM(RetNoDriver) { (void)a; return 6; /* MMSYSERR_NODRIVER */ }
SHIM(SetMessageQueue) { (void)a; return 1; }
SHIM(SetLastError) { SetLastError(a[0]); return 0; }
SHIM(GetClassInfoA) {
    WNDCLASSA wc; HINSTANCE hi = a[0] == GUEST_IMAGE ? g_hostexe : (HINSTANCE)SX(0);
    BOOL r = GetClassInfoA(hi, (LPCSTR)(uintptr_t)a[1], &wc);
    if (r && a[2]) {
        uint32_t g = a[2];
        M32(g) = wc.style; M32(g + 4) = host_proc_token(wc.lpfnWndProc); M32(g + 8) = (uint32_t)wc.cbClsExtra; M32(g + 12) = (uint32_t)wc.cbWndExtra;
        M32(g + 16) = wc.hInstance == g_hostexe ? GUEST_IMAGE : (uint32_t)(uintptr_t)wc.hInstance;
        M32(g + 20) = (uint32_t)(uintptr_t)wc.hIcon; M32(g + 24) = (uint32_t)(uintptr_t)wc.hCursor; M32(g + 28) = (uint32_t)(uintptr_t)wc.hbrBackground;
        M32(g + 32) = (uint32_t)(uintptr_t)wc.lpszMenuName; M32(g + 36) = (uint32_t)(uintptr_t)wc.lpszClassName;
    }
    return (uint32_t)r;
}
SHIM(UnregisterClassA) { return (uint32_t)UnregisterClassA((LPCSTR)(uintptr_t)a[0], a[1] == GUEST_IMAGE ? g_hostexe : (HINSTANCE)SX(1)); }

/* wsprintfA e cdecl com argumentos variaveis lidos da pilha do guest */
SHIM(wsprintfA) {
    char *out = (char *)(uintptr_t)M32(esp.u32 + 4); const char *f = (const char *)(uintptr_t)M32(esp.u32 + 8);
    uint32_t ap = esp.u32 + 12; char *o = out;
    while (*f) {
        if (*f != '%') { *o++ = *f++; continue; }
        char spec[32]; int k = 0; spec[k++] = *f++;
        while (*f && strchr("-+ #0123456789.", *f) && k < 20) spec[k++] = *f++;
        int longf = 0; while (*f == 'l' || *f == 'h') { if (*f == 'l') longf = 1; f++; }
        char t = *f ? *f++ : 0; (void)longf;
        if (t == '%') { *o++ = '%'; continue; }
        spec[k++] = t; spec[k] = 0;
        uint32_t v = M32(ap); ap += 4;
        if (t == 's') o += sprintf(o, spec, v ? (const char *)(uintptr_t)v : "(null)");
        else if (t == 'c') o += sprintf(o, spec, (int)v);
        else if (t == 'd' || t == 'i') o += sprintf(o, spec, (int)v);
        else o += sprintf(o, spec, (unsigned)v);
    }
    *o = 0; return (uint32_t)(o - out);
}

/* threads do guest */
typedef struct { uint32_t fn, param; } ThArg;
static DWORD WINAPI guest_thread(LPVOID p) {
    ThArg t = *(ThArg *)p; free(p);
    guest_thread_init();
    PUSH32(t.param); PUSH32(TRAMP_RET);
    call_guest(t.fn);
    return eax.u32;
}
SHIM(CreateThread) {
    ThArg *t = (ThArg *)malloc(sizeof(ThArg)); t->fn = a[2]; t->param = a[3]; DWORD id = 0;
    HANDLE h = CreateThread(NULL, 0, guest_thread, t, a[4], &id);
    if (a[5]) M32(a[5]) = id;
    return (uint32_t)(uintptr_t)h;
}

/* ------------------------------------------------------------ tabela de shims proprios */
typedef struct { const char *name; int nargs; ShimFn fn; } Custom;
static const Custom g_custom[] = {
    {"FindResourceA", 3, sh_FindResourceA}, {"LoadResource", 2, sh_LoadResource}, {"LockResource", 1, sh_LockResource}, {"FreeResource", 1, sh_FreeResource},
    {"LoadLibraryA", 1, sh_LoadLibraryA}, {"FreeLibrary", 1, sh_FreeLibrary}, {"GetModuleHandleA", 1, sh_GetModuleHandleA},
    {"GetProcAddress", 2, sh_GetProcAddress}, {"GetModuleFileNameA", 3, sh_GetModuleFileNameA},
    {"InitializeCriticalSection", 1, sh_CsNop}, {"DeleteCriticalSection", 1, sh_CsNop}, {"EnterCriticalSection", 1, sh_CsNop}, {"LeaveCriticalSection", 1, sh_CsNop},
    {"RegCreateKeyExA", 9, sh_RegCreateKeyExA}, {"RegOpenKeyExA", 5, sh_RegOpenKeyExA},
    {"RegisterClassA", 1, sh_RegisterClassA}, {"GetMessageA", 4, sh_GetMessageA}, {"PeekMessageA", 5, sh_PeekMessageA}, {"GetCursorPos", 1, sh_GetCursorPos}, {"GetKeyState", 1, sh_GetKeyState}, {"SetCursorPos", 2, sh_SetCursorPos},
    {"DispatchMessageA", 1, sh_DispatchMessageA}, {"TranslateMessage", 1, sh_TranslateMessage}, {"TranslateAcceleratorA", 3, sh_TranslateAcceleratorA},
    {"IsDialogMessageA", 2, sh_IsDialogMessageA}, {"DefWindowProcA", 4, sh_DefWindowProcA}, {"CallWindowProcA", 5, sh_CallWindowProcA},
    {"SetWindowLongA", 3, sh_SetWindowLongA}, {"GetWindowLongA", 2, sh_GetWindowLongA}, {"BeginPaint", 2, sh_BeginPaint}, {"EndPaint", 2, sh_EndPaint},
    {"PtInRect", 3, sh_PtInRect}, {"WindowFromPoint", 2, sh_WindowFromPoint}, {"wsprintfA", -1, sh_wsprintfA}, {"CreateThread", 6, sh_CreateThread},
    {"SetWindowsHookExA", 4, sh_SetWindowsHookExA}, {"CallNextHookEx", 4, sh_CallNextHookEx}, {"SetMessageQueue", 1, sh_SetMessageQueue}, {"GlobalHandle", 1, sh_GlobalHandle},
    {"mixerGetNumDevs", 0, sh_RetZero}, {"mixerGetDevCapsA", 3, sh_RetNoDriver}, {"mixerGetLineControlsA", 3, sh_RetNoDriver},
    {"mixerGetLineInfoA", 3, sh_RetNoDriver}, {"mixerOpen", 5, sh_RetNoDriver}, {"mixerSetControlDetails", 3, sh_RetNoDriver},
    {"SetLastError", 1, sh_SetLastError}, {"GetClassInfoA", 3, sh_GetClassInfoA}, {"UnregisterClassA", 2, sh_UnregisterClassA},
};
#define NCUSTOM ((int)(sizeof(g_custom) / sizeof(g_custom[0])))

const Shim *winshim_find(const char *dll, const char *name) {
    for (int i = 0; i < NCUSTOM; i++)
        if (!strcmp(g_custom[i].name, name)) {
            Shim *sh = (Shim *)calloc(1, sizeof(Shim));
            sh->name = g_custom[i].name; sh->nargs = g_custom[i].nargs; sh->fn = g_custom[i].fn; return sh;
        }
    if (!strcmp(name, "CreateWindowExA")) return make_fwd(dll, name, 12);
    if (!strcmp(name, "SetTimer")) return make_fwd(dll, name, 4);
    if (!strcmp(name, "CreateDialogParamA") || !strcmp(name, "DialogBoxParamA") || !strcmp(name, "CreateDialogIndirectParamA") || !strcmp(name, "DialogBoxIndirectParamA") ||
        !strcmp(name, "LoadIconA") || !strcmp(name, "LoadCursorA") || !strcmp(name, "LoadBitmapA") || !strcmp(name, "LoadMenuA") ||
        !strcmp(name, "LoadStringA") || !strcmp(name, "LoadAcceleratorsA")) {
        int n = !strcmp(name, "LoadStringA") ? 4 : (strstr(name, "Dialog") ? 5 : 2);
        return make_fwd(dll, name, n);
    }
    for (int i = 0; i < NSIGS; i++)
        if (!strcmp(g_sigs[i].name, name)) return make_fwd(dll, name, g_sigs[i].nargs);
    return NULL;
}

const Shim *winshim_generic(const char *dll, const char *name) {
    /* qualquer outra importacao: funcao real do host, chamada de forma generica (host de 32 bits) */
    {
        HMODULE m = LoadLibraryA(dll);
        void *fn = NULL;
        if (m) {
            if (!strncmp(name, "ord", 3) && name[3] >= '0' && name[3] <= '9') fn = (void *)GetProcAddress(m, (LPCSTR)(uintptr_t)atoi(name + 3));
            else fn = (void *)GetProcAddress(m, name);
        }
        if (fn) {
            Shim *sh = (Shim *)calloc(1, sizeof(Shim));
            sh->name = _strdup(name); sh->nargs = -2; sh->host = fn; return sh;
        }
        fprintf(stderr, "[winshim] aviso: %s!%s indisponivel neste Windows\n", dll, name);
        if (!_stricmp(dll, "DPLAYX.dll")) {           /* DirectPlay ausente: sem provedores / indisponivel */
            Shim *sh = (Shim *)calloc(1, sizeof(Shim));
            if (!strcmp(name, "ord1")) { sh->name = "DirectPlayCreate(ausente)"; sh->nargs = 3; sh->fn = sh_DplayUnavailable; return sh; }
            if (!strcmp(name, "ord2")) { sh->name = "DirectPlayEnumerate(ausente)"; sh->nargs = 2; sh->fn = sh_RetZero; return sh; }
        }
    }
    return NULL;
}
static const Shim *custom_find(const char *name) {
    for (int i = 0; i < NCUSTOM; i++) if (!strcmp(g_custom[i].name, name)) {
        static Shim pool[64]; static int np; if (np >= 64) return NULL;
        pool[np].name = g_custom[i].name; pool[np].nargs = g_custom[i].nargs; pool[np].fn = g_custom[i].fn; return &pool[np++];
    }
    return NULL;
}

void winshim_init(const char *exe_path) {
    GetFullPathNameA(exe_path, MAX_PATH, g_exe_path, NULL);
    g_hostexe = GetModuleHandleA(NULL);
    g_resmod = LoadLibraryExA(g_exe_path, NULL, LOAD_LIBRARY_AS_DATAFILE);
    if (!g_resmod) fprintf(stderr, "[winshim] aviso: nao consegui abrir recursos de %s\n", g_exe_path);
}
