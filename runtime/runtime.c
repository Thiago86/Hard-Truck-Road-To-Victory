/* Runtime: loader do PE original, despacho de chamadas, pilha/heap baixos e shims de API. */
#define _GNU_SOURCE
#ifdef _WIN32
#include <windows.h>
#include <intrin.h>
#undef ST
#else
#include <sys/mman.h>
#include <unistd.h>
#include <time.h>
#endif
#include "recomp.h"
#include "shim.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <math.h>

TLS Reg eax, ecx, edx, ebx, esp, ebp, esi, edi;
TLS uint8_t CF, ZF, SF, OF, PF, AF, DF;
TLS uint32_t FSBASE;
TLS uint32_t SEGSINK;
TLS uint32_t rt_hist[64]; TLS uint32_t rt_hi;
TLS double fpr[8]; TLS int ftop; TLS uint16_t FCW = 0x37f; TLS uint8_t C0, C1, C2, C3;

#define IMAGE_BASE   0x400000u
#define STUB_BASE    0x7e000000u
#define STUB_STRIDE  16u
#define STACK_BASE   0x30000000u
#define STACK_SIZE   (8u << 20)
#define FS_BASE_ADDR 0x2f000000u
#define HEAP_BASE    0x40000000u
#ifdef __i386__
#define HEAP_SIZE    (128u << 20)
#else
#define HEAP_SIZE    (256u << 20)
#endif

static int g_trace = 0;
static int g_api = 0; static unsigned g_api_n;   /* mapa de uso da API grafica */
static int g_dgv = 0;   /* DDraw.dll do dgVoodoo2 ao lado do exe: DirectX 11, chamadas passam direto */
static int g_force32 = 0, g_fullfix = 0, g_nosw = 0, g_ck = 0, g_ck_want = 0, g_ck_cur = 0, g_ck_applied = 0;
int RT_TRACE = 0;
int RT_TRACE_ON(void) { return g_trace; }
static int g_depth = 0;
void rt_chk_fail(uint32_t at, uint32_t exp, uint32_t got) { fprintf(stderr, "[chk] RET em 0x%x: esp esperado %x, atual %x (diff %d)\n", at, exp, got, (int)(got - exp)); }
static unsigned long long prof_now(void); static unsigned long long g_prof_freq;
static struct { uint32_t vp, bl, z, tex, di, n; } g_rt[64]; static int g_nrt;
static uint32_t g_rf_a[96]; static unsigned g_rf_n[96]; static int g_rf_c;
static uint32_t g_wa[512]; static unsigned g_wn[512];
static void w_add(uint32_t a) { uint32_t h = (a >> 2) & 511; for (int i = 0; i < 512; i++, h = (h + 1) & 511) { if (g_wa[h] == a) return; if (!g_wa[h]) { g_wa[h] = a; return; } } }
static uint32_t g_rw_base, g_rw_v; static int g_rw_after; static unsigned g_rw_ent;
static unsigned g_rw_n[8]; static unsigned long long g_rw_t; static uint32_t g_rw_obj[8]; static int g_rw_rep;
static const uint32_t g_rw_a[5] = {0x4ca810,0x4ca890,0x4caa10,0x4cab50,0x4cf9a0};
static struct { uint32_t kind, ret, fn; unsigned n; } g_cs[160]; static int g_ncs;
static void cs_add(uint32_t kind, uint32_t ret, uint32_t fn) { int i; for (i = 0; i < g_ncs; i++) if (g_cs[i].kind == kind && g_cs[i].ret == ret && g_cs[i].fn == fn) break; if (i == g_ncs) { if (g_ncs >= 160) return; g_ncs++; g_cs[i].kind = kind; g_cs[i].ret = ret; g_cs[i].fn = fn; g_cs[i].n = 0; } g_cs[i].n++; }
static void cs_dump(void) { fprintf(stderr, "  [quem-desenha] tipo(0=sprite-chave 1=blt-outro 2=3D-opaco 3=3D-transp) retorno ultima-funcao: vezes\n"); for (int k = 0; k < 28; k++) { int b = -1; for (int i = 0; i < g_ncs; i++) if (g_cs[i].n && (b < 0 || g_cs[i].n > g_cs[b].n)) b = i; if (b < 0) break; fprintf(stderr, "     %u ret=%x fn=%x: %u\n", g_cs[b].kind, g_cs[b].ret, g_cs[b].fn, g_cs[b].n); g_cs[b].n = 0; } g_ncs = 0; }
static void rain_report(unsigned long long n) {
    { static int en = -1; if (en < 0) en = getenv("HT_DIAG") != NULL; if (!en) return; }   /* v38: relatorio de diagnostico lia memoria do jogo sem checar e derrubava a corrida */
    if (!g_rw_t) { g_rw_t = n; return; }
    if (n - g_rw_t < 3 * g_prof_freq || g_rw_rep >= 40) return;
    g_rw_t = n; g_rw_rep++; if (g_rw_rep == 3 || g_rw_rep == 6 || g_rw_rep == 9) cs_dump();
    fprintf(stderr, "  [chuva] desenhos logo apos a funcao de chuva (%u chamadas):\n", g_rw_ent);
    fprintf(stderr, "  [chuva] funcoes da classe de chuva chamadas (endereco:vezes):");
    for (int k = 0; k < g_rf_c; k++) fprintf(stderr, " %x:%u", g_rf_a[k], g_rf_n[k]);
    fprintf(stderr, "\n");
    if (g_rw_base > 0x10000 && g_rw_base < 0x7fff0000u) { uint32_t b = g_rw_base;
        fprintf(stderr, "  [chuva] base=%x +2c94(modo)=%u +2c38=%u +2c98=%u +2c30=%u +2c2c=%x global5a4cf4=%d\n", b, M32(b + 0x2c94), M32(b + 0x2c38), M32(b + 0x2c98), M32(b + 0x2c30), M32(b + 0x2c2c), (int)M32(0x5a4cf4)); }
    if (!g_wa[0] && !g_wa[1]) { static const uint32_t L[] = {0x41c900,0x4d04f0,0x419db4,0x43be5c,0x43afa0,0x419ce8,0x4bbebc,0x51c69d,0x5184d2,0x50ecf0,0x5092b4,0x509294,0x50925c,0x4c6808,0x47c908,0x47b7b4,0x47b4a8,0x47b498,0x47b43c,0x47a8a0,0x478f2c,0x427064,0x4231c0,0x41a028,0x50eb16,0x50eb18}; for (unsigned i = 0; i < sizeof L / sizeof *L; i++) w_add(L[i]); }
    if (g_rw_base > 0x10000 && g_rw_base < 0x7fff0000u) { uint32_t vt = M32(g_rw_base + 8); if (vt > 0x10000 && vt < 0x7fff0000u) { uint32_t t1 = M32(vt + 0x70), t2 = M32(vt + 0x74); w_add(t1); w_add(t2); fprintf(stderr, "  [chuva] vtable=%x slot70=%x slot74=%x\n", vt, t1, t2); } }
    { uint32_t cam = M32(0x59cb0c), gs = M32(0x5a61fc), v = g_rw_v;
      if (cam > 0x10000 && gs > 0x10000 && v > 0x10000) {
        uint32_t o74 = M32(v + 0x74), o7c = M32(v + 0x7c);
        fprintf(stderr, "  [vista] cam+384=%u cam+388=%u gs+308=%u gs+348=%x 5a4c64=%x 5a4c60=%x 5a61f8+11c=%x flags94=%x v+98=%u vb0=%u obj74=%x(flag28=%x) obj7c=%x(flag28=%x) 5a4cf4=%d 5a61f4=%u\n", M32(cam + 0x384), M32(cam + 0x388), M32(gs + 0x308), M32(gs + 0x348), M32(0x5a4c64), M32(0x5a4c60), M32(M32(0x5a61f8) + 0x11c), M32(v + 0x94), M32(v + 0x98), M32(v + 0xb0), o74, o74 > 0x10000 ? *(uint8_t *)(uintptr_t)(o74 + 0x28) : 0, o7c, o7c > 0x10000 ? *(uint8_t *)(uintptr_t)(o7c + 0x28) : 0, (int)M32(0x5a4cf4), M32(0x5a61f4)); } }
    fprintf(stderr, "  [chuva] chamadas dos auxiliares (endereco:vezes):");
    for (int k = 0; k < 512; k++) if (g_wa[k]) fprintf(stderr, " %x:%u", g_wa[k], g_wn[k]);
    fprintf(stderr, "\n");
    fprintf(stderr, "  [chuva] chamadas acumuladas: ctor1=%u ctor2=%u ctor3=%u update(4cab50)=%u draw(4cf9a0)=%u\n", g_rw_n[0], g_rw_n[1], g_rw_n[2], g_rw_n[3], g_rw_n[4]);
    for (int i = 3; i < 5; i++) { uint32_t o = g_rw_obj[i]; if (o > 0x10000 && o < 0x7fff0000u) { double d; memcpy(&d, (void *)(uintptr_t)(o + 0x147c), 8);
        fprintf(stderr, "  [chuva] fn%d obj=%x modo(+1498)=%u +2c94=%x +1460=%x +0e5c=%x +147c=%g\n", i, o, M32(o + 0x1498), M32(o + 0x2c94), M32(o + 0x1460), M32(o + 0xe5c), d); } }
}
void rt_enter(uint32_t a) {
    if (RT_TRACE == 2) { { uint32_t h = (a >> 2) & 511; for (int i = 0; i < 8; i++, h = (h + 1) & 511) { if (g_wa[h] == a) { g_wn[h]++; break; } if (!g_wa[h]) break; } }
        if (a == 0x419db4 && (M32(esp.u32) == 0x4ce558 || M32(esp.u32) == 0x4ce61a)) { static unsigned c, pr; if (++c % 400 == 1 && pr < 60) { pr++; float *v = (float *)(uintptr_t)eax.u32; fprintf(stderr, "  [dist] ret=%x vec=(%g,%g,%g) comp100\n", M32(esp.u32), v[0], v[1], v[2]); if (g_rw_base) { float *r = (float *)(uintptr_t)(g_rw_base + 0x1d0); uint32_t cam = M32(0x59c7f0); float *cp = (float *)(uintptr_t)(cam + 0x230); fprintf(stderr, "  [dist] chuva=(%g,%g,%g) camera=(%g,%g,%g) [5a61fc+31c]=%u\n", r[0], r[1], r[2], cp[0], cp[1], cp[2], M32(M32(0x5a61fc) + 0x31c)); } } }
        if (a == 0x4cff10) g_rw_v = eax.u32;
        if (a == 0x4ce0c0) g_rw_base = eax.u32 - 0x54; if (a >= 0x4ca800 && a < 0x4d0000) { int k; for (k = 0; k < g_rf_c; k++) if (g_rf_a[k] == a) break; if (k == g_rf_c && g_rf_c < 96) g_rf_a[g_rf_c++] = a; if (k < 96) g_rf_n[k]++; } for (int i = 0; i < 5; i++) if (a == g_rw_a[i]) { g_rw_n[i]++; g_rw_obj[i] = eax.u32; if (i == 3) { g_rw_after = 0; g_rw_ent++; } } return; }
    fprintf(stderr, "[fn] %x  eax=%x edx=%x esp=%x ret=%x\n", a, eax.u32, edx.u32, esp.u32, M32(esp.u32));
}

void rt_fatal(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    fprintf(stderr, "\n[recomp] ERRO FATAL: "); vfprintf(stderr, fmt, ap); fprintf(stderr, "\n");
    va_end(ap);
    fflush(stderr); fflush(stdout);
    exit(1);                       /* sem MessageBox: o loop modal dele faria o guest continuar rodando */
}
void rt_divide_error(void) { rt_fatal("divisao por zero/overflow no guest"); }
void CPUID(void) { eax.u32 = 1; ebx.u32 = ecx.u32 = 0; edx.u32 = 0x0080; /* FPU + TSC? sem MMX/SSE */ }
void RDTSC(void) {
#ifdef _WIN32
    uint64_t t = __rdtsc();
#else
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); uint64_t t = (uint64_t)ts.tv_sec * 1000000000ull + ts.tv_nsec;
#endif
    eax.u32 = (uint32_t)t; edx.u32 = (uint32_t)(t >> 32);
}

/* ---------------------------------------------------------------- memoria baixa */
static void *map_fixed(uint32_t addr, size_t size) {
#ifdef _WIN32
    if (getenv("HT_CHILD")) {                      /* regiao ja reservada pelo processo pai (ver parent_launch) */
        MEMORY_BASIC_INFORMATION mi;
        if (VirtualQuery((void *)(uintptr_t)addr, &mi, sizeof mi) && mi.State == MEM_COMMIT && (uintptr_t)mi.AllocationBase == addr && mi.RegionSize >= size)
            return (void *)(uintptr_t)addr;
    }
    void *p = VirtualAlloc((void *)(uintptr_t)addr, size, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    if (!p) {
        DWORD err = GetLastError();
        MEMORY_BASIC_INFORMATION mi; memset(&mi, 0, sizeof mi);
        SIZE_T q = VirtualQuery((void *)(uintptr_t)addr, &mi, sizeof mi);
        fprintf(stderr, "[map] VirtualAlloc(0x%x, 0x%x) falhou: erro=%lu; consulta=%u base=%p allocbase=%p tam=0x%lx estado=0x%lx tipo=0x%lx; exe do host em %p\n",
                addr, (unsigned)size, (unsigned long)err, (unsigned)q, mi.BaseAddress, mi.AllocationBase, (unsigned long)mi.RegionSize,
                (unsigned long)mi.State, (unsigned long)mi.Type, (void *)GetModuleHandleA(NULL));
        fflush(stderr);
    }
    return p;
#else
    void *p = mmap((void *)(uintptr_t)addr, size, PROT_READ | PROT_WRITE | PROT_EXEC,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    return p == MAP_FAILED ? NULL : p;
#endif
}


#if defined(_WIN32) && defined(__i386__)
/* No host de 32 bits o mapa de memoria e sorteado (ASLR): se um endereco fixo do guest estiver ocupado,
   reinicia o processo (outro sorteio) em vez de falhar. */
static void map_fail(const char *what) {
    char buf[16]; DWORD n = GetEnvironmentVariableA("HT_TRY", buf, sizeof buf);
    int t = (n && n < sizeof buf) ? atoi(buf) : 0;
    if (t >= 5) rt_fatal("%s (mesmo apos %d tentativas)", what, t);
    snprintf(buf, sizeof buf, "%d", t + 1); SetEnvironmentVariableA("HT_TRY", buf);
    STARTUPINFOA si; PROCESS_INFORMATION pi; memset(&si, 0, sizeof si); si.cb = sizeof si;
    if (CreateProcessA(NULL, GetCommandLineA(), NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) {
        DWORD c = 1; WaitForSingleObject(pi.hProcess, INFINITE); GetExitCodeProcess(pi.hProcess, &c); ExitProcess(c);
    }
    rt_fatal("%s", what);
}
#else
#define map_fail(w) rt_fatal("%s", (w))
#endif

/* alocador simples (first-fit, lista livre) para o heap do guest */
typedef struct blk { uint32_t size; uint32_t free; } blk;
static uint32_t heap_top = HEAP_BASE;
uint32_t low_alloc(uint32_t n) {
    n = (n + 15) & ~15u;
    uint32_t a = HEAP_BASE;
    while (a < heap_top) {
        blk *b = (blk *)(uintptr_t)a;
        if (b->free && b->size >= n) { b->free = 0; return a + 16; }
        a += 16 + b->size;
    }
    if (heap_top + 16 + n > HEAP_BASE + HEAP_SIZE) return 0;
    blk *b = (blk *)(uintptr_t)heap_top; b->size = n; b->free = 0;
    uint32_t r = heap_top + 16; heap_top += 16 + n;
    memset((void *)(uintptr_t)r, 0, n);
    return r;
}
void low_free(uint32_t p) { if (p >= HEAP_BASE + 16 && p < heap_top) ((blk *)(uintptr_t)(p - 16))->free = 1; }

/* ---------------------------------------------------------------- PE loader */
static const char *g_exe_dir = ".";
static void load_image(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) rt_fatal("nao consegui abrir %s (coloque o HTruck original nesta pasta)", path);
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *pe = malloc(sz); if (fread(pe, 1, sz, f) != (size_t)sz) rt_fatal("leitura do exe falhou"); fclose(f);
    uint32_t lf = *(uint32_t *)(pe + 0x3c);
    uint16_t nsec = *(uint16_t *)(pe + lf + 6), optsz = *(uint16_t *)(pe + lf + 20);
    uint32_t image_size = *(uint32_t *)(pe + lf + 24 + 56);
    uint32_t base = *(uint32_t *)(pe + lf + 24 + 28);
    if (base != IMAGE_BASE) rt_fatal("ImageBase inesperado");
    if (!map_fixed(IMAGE_BASE, image_size + 0x10000)) map_fail("nao foi possivel reservar 0x400000 (mapa de memoria ocupado)");
    memset((void *)(uintptr_t)IMAGE_BASE, 0, image_size);
    uint8_t *sh = pe + lf + 24 + optsz;
    for (int i = 0; i < nsec; i++) {
        uint32_t va = *(uint32_t *)(sh + 40 * i + 12), rs = *(uint32_t *)(sh + 40 * i + 16), ro = *(uint32_t *)(sh + 40 * i + 20);
        if (ro && rs) memcpy((void *)(uintptr_t)(IMAGE_BASE + va), pe + ro, rs);
    }
    free(pe);
}

/* ---------------------------------------------------------------- shims de API */

static uint32_t g_lasterr;
static char g_cmdline[512] = "HTruck.exe";
static uint32_t g_env = 0;

#define SHIM(nm) static uint32_t sh_##nm(const uint32_t *a, const struct Shim *s)
SHIM(GetVersion) { (void)a; return 0x0a280005; }               /* reporta Windows 5.0 build */
SHIM(GetCommandLineA) { (void)a; static uint32_t p; if (!p) { p = low_alloc(512); strcpy((char *)(uintptr_t)p, g_cmdline); } return p; }
SHIM(GetModuleHandleA) { return a[0] == 0 ? IMAGE_BASE : 0; }
SHIM(GetModuleFileNameA) { const char *n = "C:\\Game\\HTruck.exe"; if (a[1]) { strncpy((char *)(uintptr_t)a[1], n, a[2]); } return (uint32_t)strlen(n); }
SHIM(GetStdHandle) { return 0x100 + (a[0] ? (uint32_t)(-(int32_t)a[0]) : 0); }
SHIM(GetFileType) { (void)a; return 2; /* FILE_TYPE_CHAR */ }
SHIM(GetCurrentProcess) { (void)a; return 0xffffffffu; }
SHIM(GetCurrentThread) { (void)a; return 0xfffffffeu; }
SHIM(GetCurrentThreadId) { (void)a; return 1; }
SHIM(GetCurrentProcessId) { (void)a; return 1; }
SHIM(GetLastError) { (void)a; return g_lasterr; }
SHIM(SetLastError) { g_lasterr = a[0]; return 0; }
static uint32_t tls_slots[64]; static int tls_n = 0;
SHIM(TlsAlloc) { (void)a; return tls_n < 64 ? (uint32_t)tls_n++ : 0xffffffffu; }
SHIM(TlsGetValue) { return a[0] < 64 ? tls_slots[a[0]] : 0; }
SHIM(TlsSetValue) { if (a[0] < 64) tls_slots[a[0]] = a[1]; return 1; }
SHIM(TlsFree) { (void)a; return 1; }
#define VA_BASE 0x50000000u
#ifdef __i386__
#define VA_SIZE (256u << 20)
#else
#define VA_SIZE (512u << 20)
#endif
static uint32_t va_top = VA_BASE;
uint32_t va_alloc(uint32_t size) {
    uint32_t n = (size + 4095) & ~4095u;
    if (va_top + n > VA_BASE + VA_SIZE) return 0;
    uint32_t r = va_top; va_top = (va_top + n + 0xffff) & ~0xffffu;   /* alinhado a 64 KB como no Windows */
    return r;
}
SHIM(VirtualAlloc) {
    if (a[0]) return a[0];                              /* reserva/commit em endereco ja mapeado: devolve o mesmo */
    return va_alloc(a[1]);
}
SHIM(VirtualFree) { (void)a; return 1; }
SHIM(GlobalAlloc) { return low_alloc(a[1]); }
SHIM(LocalAlloc) { return low_alloc(a[1]); }
SHIM(GlobalFree) { low_free(a[0]); return 0; }
SHIM(LocalFree) { low_free(a[0]); return 0; }
SHIM(GlobalLock) { return a[0]; }
SHIM(GlobalUnlock) { (void)a; return 1; }
SHIM(GetEnvironmentStrings) { (void)a; if (!g_env) { g_env = low_alloc(16); } return g_env; }
SHIM(GetCPInfo) { if (a[1]) { memset((void *)(uintptr_t)a[1], 0, 20); M32(a[1]) = 1; } return 1; }
SHIM(ExitProcess) { fflush(stdout); exit((int)a[0]); return 0; }
SHIM(CoInitialize) { (void)a; return 0; }
SHIM(CoUninitialize) { (void)a; return 0; }
SHIM(timeGetTime) { (void)a;
#ifdef _WIN32
    { static LARGE_INTEGER f, b; LARGE_INTEGER c; if (!f.QuadPart) { QueryPerformanceFrequency(&f); QueryPerformanceCounter(&b); }
      QueryPerformanceCounter(&c); return (uint32_t)(((c.QuadPart - b.QuadPart) * 1000LL) / f.QuadPart + 10000); }   /* ms exatos (GetTickCount so muda a cada ~15,6 ms => dt=0 => NaN na fisica) */
#else
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
#endif
}
SHIM(Sleep) { (void)a;
#ifdef _WIN32
    Sleep(a[0]);
#else
    usleep(a[0] * 1000);
#endif
    return 0; }
SHIM(lstrlenA) { return (uint32_t)strlen((const char *)(uintptr_t)a[0]); }
SHIM(lstrcpyA) { strcpy((char *)(uintptr_t)a[0], (const char *)(uintptr_t)a[1]); return a[0]; }
SHIM(lstrcatA) { strcat((char *)(uintptr_t)a[0], (const char *)(uintptr_t)a[1]); return a[0]; }
SHIM(lstrcmpA) { return (uint32_t)strcmp((const char *)(uintptr_t)a[0], (const char *)(uintptr_t)a[1]); }
SHIM(SetErrorMode) { (void)a; return 0; }
SHIM(GetLocalTime) { memset((void *)(uintptr_t)a[0], 0, 16); return 0; }
SHIM(GetTimeZoneInformation) { memset((void *)(uintptr_t)a[0], 0, 172); return 0; }
SHIM(SetConsoleCtrlHandler) { (void)a; return 1; }
SHIM(GetConsoleMode) { (void)a; return 0; }
SHIM(SetHandleCount) { return a[0]; }
SHIM(WriteFile) { if (a[3]) M32(a[3]) = a[2]; fwrite((void *)(uintptr_t)a[1], 1, a[2], stderr); return 1; }

static const Shim g_shims[] = {
    {"GetVersion", 0, sh_GetVersion}, {"GetCommandLineA", 0, sh_GetCommandLineA}, {"GetModuleHandleA", 1, sh_GetModuleHandleA},
    {"GetModuleFileNameA", 3, sh_GetModuleFileNameA}, {"GetStdHandle", 1, sh_GetStdHandle}, {"GetFileType", 1, sh_GetFileType},
    {"GetCurrentProcess", 0, sh_GetCurrentProcess}, {"GetCurrentThread", 0, sh_GetCurrentThread}, {"GetCurrentThreadId", 0, sh_GetCurrentThreadId},
    {"GetCurrentProcessId", 0, sh_GetCurrentProcessId}, {"GetLastError", 0, sh_GetLastError}, {"SetLastError", 1, sh_SetLastError},
    {"TlsAlloc", 0, sh_TlsAlloc}, {"TlsGetValue", 1, sh_TlsGetValue}, {"TlsSetValue", 2, sh_TlsSetValue}, {"TlsFree", 1, sh_TlsFree},
    {"VirtualAlloc", 4, sh_VirtualAlloc}, {"VirtualFree", 3, sh_VirtualFree}, {"GlobalAlloc", 2, sh_GlobalAlloc}, {"LocalAlloc", 2, sh_LocalAlloc},
    {"GlobalFree", 1, sh_GlobalFree}, {"LocalFree", 1, sh_LocalFree}, {"GlobalLock", 1, sh_GlobalLock}, {"GlobalUnlock", 1, sh_GlobalUnlock},
    {"GetEnvironmentStrings", 0, sh_GetEnvironmentStrings}, {"GetCPInfo", 2, sh_GetCPInfo}, {"ExitProcess", 1, sh_ExitProcess},
    {"CoInitialize", 1, sh_CoInitialize}, {"CoUninitialize", 0, sh_CoUninitialize}, {"timeGetTime", 0, sh_timeGetTime}, {"Sleep", 1, sh_Sleep},
    {"lstrlenA", 1, sh_lstrlenA}, {"lstrcpyA", 2, sh_lstrcpyA}, {"lstrcatA", 2, sh_lstrcatA}, {"lstrcmpA", 2, sh_lstrcmpA},
    {"SetErrorMode", 1, sh_SetErrorMode}, {"GetLocalTime", 1, sh_GetLocalTime}, {"GetTimeZoneInformation", 1, sh_GetTimeZoneInformation},
    {"SetConsoleCtrlHandler", 2, sh_SetConsoleCtrlHandler}, {"GetConsoleMode", 2, sh_GetConsoleMode}, {"WriteFile", 5, sh_WriteFile},
};
#define NSHIMS ((int)(sizeof(g_shims) / sizeof(g_shims[0])))

#define DYN_MAX 1024
static const Shim **g_stub_map;
static const char *g_stub_name[DYN_MAX + 4096];
static int g_ndyn = 0;
static Shim g_dyn_shims[DYN_MAX];

/* registra um stub em tempo de execucao (GetProcAddress, vtables COM, ...). Retorna o endereco guest. */
uint32_t stub_register_dyn(const char *name, int nargs, ShimFn fn, void *host) {
    if (g_ndyn >= DYN_MAX) rt_fatal("stubs dinamicos esgotados");
    Shim *sh = &g_dyn_shims[g_ndyn];
    sh->name = name; sh->nargs = nargs; sh->fn = fn; sh->host = host;
    int idx = g_nimports + g_ndyn++;
    g_stub_map[idx] = sh;
    return STUB_BASE + (uint32_t)idx * STUB_STRIDE;
}


/* ---------------------------------------------------------------- chamadas ao host (build de 32 bits)
   Funcoes do Windows/COM (DirectX etc.) sao chamadas diretamente com os argumentos da pilha do guest.
   O host de 32 bits tem os mesmos ponteiros e layouts do guest, entao nao ha traducao.
   Quantos bytes a funcao desempilhou (stdcall) ou nao (cdecl) e medido pelo ESP depois da chamada. */
#if defined(_WIN32) && defined(__i386__)
#define STR2(x) #x
#define STR(x) STR2(x)
#define US STR(__USER_LABEL_PREFIX__)
static int is_guest_fn(uint32_t addr) {
    int lo = 0, hi = g_nfuncs - 1;
    while (lo <= hi) { int mid = (lo + hi) / 2; if (g_funcs[mid].addr == addr) return 1; if (g_funcs[mid].addr < addr) lo = mid + 1; else hi = mid - 1; }
    return 0;
}
__attribute__((naked, noinline)) static uint32_t host_call_raw(uint32_t fn, const uint32_t *args, uint32_t *popped) {
    __asm__ volatile(
        "push %ebp\n\t mov %esp,%ebp\n\t push %ebx\n\t push %esi\n\t push %edi\n\t"
        "mov 12(%ebp),%esi\n\t and $-16,%esp\n\t sub $64,%esp\n\t mov %esp,%ebx\n\t mov %esp,%edi\n\t"
        "mov $16,%ecx\n\t cld\n\t rep movsl\n\t call *8(%ebp)\n\t"
        "mov %esp,%ecx\n\t sub %ebx,%ecx\n\t mov 16(%ebp),%edx\n\t mov %ecx,(%edx)\n\t"
        "lea -12(%ebp),%esp\n\t pop %edi\n\t pop %esi\n\t pop %ebx\n\t pop %ebp\n\t ret");
}
/* thunks host->guest: callbacks que o guest passa ao host (EnumDisplayModes, EnumDevices, ...) */
#define NCB 256
static uint32_t g_cb_guest[NCB]; static int g_ncb; static uint8_t *g_cb_code;

/* diagnostico de formatos de superficie/textura (primeiras ocorrencias) */
static void log_desc(const char *tag, uint32_t p) {
    static int n; if (n >= 400 || p < 0x10000 || IsBadReadPtr((void *)(uintptr_t)p, 128)) return;
    uint32_t sz = M32(p);
    if (sz == 32) {   /* DDPIXELFORMAT solto (EnumTextureFormats do D3D7) */
        n++; fprintf(stderr, "[fmt] %s pf flags=0x%x fourcc=0x%x bpp=%u R=%x G=%x B=%x A=%x\n", tag, M32(p + 4), M32(p + 8), M32(p + 12), M32(p + 16), M32(p + 20), M32(p + 24), M32(p + 28)); return;
    }
    if (sz != 108 && sz != 124) return;
    uint32_t fl = M32(p + 4), caps = M32(p + 104);
    if (!(fl & 1) && !(fl & 0x1000)) return;
    if (fl == 0x4100e) return;   /* lista de modos de video */
    n++;
    fprintf(stderr, "[fmt] %s desc flags=0x%x %ux%u mips=%u ckSrcBlt=%x-%x caps=0x%x", tag, fl, M32(p + 12), M32(p + 8), M32(p + 24), M32(p + 64), M32(p + 68), caps);
    if (fl & 0x1000) fprintf(stderr, " pf flags=0x%x fourcc=0x%x bpp=%u R=%x G=%x B=%x A=%x", M32(p + 76), M32(p + 80), M32(p + 84), M32(p + 88), M32(p + 92), M32(p + 96), M32(p + 100));
    fprintf(stderr, "\n"); fflush(stderr);
}
unsigned long long cb_dispatch(int idx, const uint32_t *args) {
    uint32_t fn = g_cb_guest[idx];
    if (!esp.u32) rt_fatal("callback do host em thread sem estado de guest (%s)", "cb");
    Reg sa = eax, sc = ecx, sd = edx, sb = ebx, sp = esp, sbp = ebp, ssi = esi, sdi = edi;
    uint32_t sp0 = esp.u32;
    for (int i = 7; i >= 0; i--) PUSH32(args[i]);
    PUSH32(0xCA11BACCu);
    call_guest(fn);
    uint32_t r = eax.u32, popped = esp.u32 - (sp0 - 32);
    log_desc("enum-cb", args[0]);
    if (g_trace) {
        fprintf(stderr, "[cb] guest f_%x(0x%x,0x%x,0x%x,0x%x,0x%x,0x%x) = 0x%x (pop %u)", fn, args[0], args[1], args[2], args[3], args[4], args[5], r, popped);
        if (args[0] > 0x10000 && !IsBadReadPtr((void *)(uintptr_t)args[0], 0x60) && M32(args[0]) >= 0x6c && M32(args[0]) <= 0x200)   /* DDSURFACEDESC? */
            fprintf(stderr, "  [desc size=%u flags=0x%x h=%u w=%u pitch=%u bpp=%u]", M32(args[0]), M32(args[0] + 4), M32(args[0] + 8), M32(args[0] + 12), M32(args[0] + 16), M32(args[0] + 0x54));
        if (fn == 0x410eb0 && args[1] > 0x10000) fprintf(stderr, "  [modo pedido: %ux%u tipo=%u (1=8bit 2=16bit 4=32bit) achou=%u]", M32(args[1]), M32(args[1] + 4), M32(args[1] + 8), M32(args[1] + 0x18));
        fprintf(stderr, "\n"); fflush(stderr);
    }
    eax = sa; ecx = sc; edx = sd; ebx = sb; esp = sp; ebp = sbp; esi = ssi; edi = sdi;
    return ((unsigned long long)popped << 32) | r;
}
__attribute__((naked, noinline)) static void cb_common(void) {
    __asm__ volatile(
        "push %ebp\n\t mov %esp,%ebp\n\t push %ebx\n\t push %esi\n\t push %edi\n\t"
        "lea 8(%ebp),%ecx\n\t push %ecx\n\t push %eax\n\t call " US "cb_dispatch\n\t add $8,%esp\n\t"
        "lea -12(%ebp),%esp\n\t pop %edi\n\t pop %esi\n\t pop %ebx\n\t pop %ebp\n\t"
        "pop %ecx\n\t add %edx,%esp\n\t jmp *%ecx");
}
static uint32_t cb_thunk(uint32_t guest) {
    for (int i = 0; i < g_ncb; i++) if (g_cb_guest[i] == guest) return (uint32_t)(uintptr_t)(g_cb_code + 16 * i);
    if (g_ncb >= NCB) rt_fatal("thunks de callback esgotados");
    if (!g_cb_code) g_cb_code = (uint8_t *)VirtualAlloc(NULL, NCB * 16, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    if (!g_cb_code) rt_fatal("VirtualAlloc dos thunks");
    int i = g_ncb++; g_cb_guest[i] = guest;
    uint8_t *t = g_cb_code + 16 * i;
    t[0] = 0xB8; *(uint32_t *)(t + 1) = (uint32_t)i;                      /* mov eax, i */
    t[5] = 0xE9; *(int32_t *)(t + 6) = (int32_t)((uint8_t *)cb_common - (t + 10));   /* jmp cb_common */
    return (uint32_t)(uintptr_t)t;
}

/* perfil leve: tempo gasto em chamadas ao Windows/DirectX (impresso a cada 3 s no log) */
static struct { uint32_t key; const char *nm; unsigned long long t; uint32_t n; uint32_t self; } g_prof[512];
static int g_nprof; static unsigned long long g_prof_last;
static unsigned long long prof_now(void) { LARGE_INTEGER c; QueryPerformanceCounter(&c); return (unsigned long long)c.QuadPart; }
static void blt_report(void);
static const char *host_name(uint32_t a, char *b, size_t n) {
    HMODULE m = NULL; char f[260] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)(uintptr_t)a, &m) && m) {
        GetModuleFileNameA(m, f, sizeof f); char *s = strrchr(f, '\\'); snprintf(b, n, "@%s+%x", s ? s + 1 : f, (unsigned)(a - (uint32_t)(uintptr_t)m));
    } else snprintf(b, n, "@%x", a);
    return b;
}
static int vt_index(uint32_t self, uint32_t fn) {
    if (self < 0x10000 || IsBadReadPtr((void *)(uintptr_t)self, 4)) return -1;
    uint32_t vt = M32(self); if (vt < 0x10000 || IsBadReadPtr((void *)(uintptr_t)vt, 4 * 80)) return -1;
    for (int i = 0; i < 80; i++) if (M32(vt + 4 * i) == fn) return i;
    return -1;
}
static void prof_report(unsigned long long now) {
    char hb[64];
    fprintf(stderr, "[perf] ultimos 3s (ms por API, chamadas):");
    for (int k = 0; k < 8; k++) {
        int b = -1; for (int i = 0; i < g_nprof; i++) if (g_prof[i].n && (b < 0 || g_prof[i].t > g_prof[b].t)) b = i;
        if (b < 0) break;
        fprintf(stderr, " %s%s[v%d]=%.0f/%u", g_prof[b].nm, !strcmp(g_prof[b].nm, "host") ? host_name(g_prof[b].key, hb, sizeof hb) : "", vt_index(g_prof[b].self, g_prof[b].key), 1000.0 * g_prof[b].t / g_prof_freq, g_prof[b].n);
        g_prof[b].n = 0; g_prof[b].t = 0;
    }
    for (int i = 0; i < g_nprof; i++) { g_prof[i].n = 0; g_prof[i].t = 0; }
    fprintf(stderr, "\n"); blt_report(); fflush(stderr); g_prof_last = now;
}
static void prof_add(uint32_t key, const char *nm, unsigned long long t0, uint32_t self) {
    unsigned long long now = prof_now();
    if (!g_prof_freq) { LARGE_INTEGER f; QueryPerformanceFrequency(&f); g_prof_freq = (unsigned long long)f.QuadPart; g_prof_last = t0; }
    int i; for (i = 0; i < g_nprof; i++) if (g_prof[i].key == key) break;
    if (i == g_nprof) { if (g_nprof >= 512) return; g_nprof++; g_prof[i].key = key; g_prof[i].nm = nm; g_prof[i].self = self; }
    g_prof[i].t += now - t0; g_prof[i].n++;
    if (now - g_prof_last > 3 * g_prof_freq) prof_report(now);
}
/* cache por funcao do host: indice na vtable e se pertence ao Direct3D (D3DIM) */
typedef struct { uint32_t fn; int8_t idx; int8_t d3d; } FnC;
static FnC g_fc[2048];
static FnC *fn_info(uint32_t fn, uint32_t self) {
    uint32_t h = (fn >> 2) & 2047;
    for (int k = 0; k < 2048; k++, h = (h + 1) & 2047) {
        if (g_fc[h].fn == fn) return &g_fc[h];
        if (!g_fc[h].fn) { char b[96]; g_fc[h].fn = fn; g_fc[h].idx = (int8_t)vt_index(self, fn); host_name(fn, b, sizeof b); g_fc[h].d3d = strstr(b, "D3DIM") != NULL; return &g_fc[h]; }
    }
    return NULL;
}
static void d3d_log(int kind, uint32_t a, uint32_t b, uint32_t c) {
    static uint32_t seen[512][4]; static int n;
    for (int i = 0; i < n; i++) if (seen[i][0] == (uint32_t)kind && seen[i][1] == a && seen[i][2] == b && seen[i][3] == c) return;
    if (n >= 512) return;
    seen[n][0] = kind; seen[n][1] = a; seen[n][2] = b; seen[n][3] = c; n++;
    if (kind == 1) fprintf(stderr, "[d3d] SetRenderState estado=%u valor=0x%x\n", a, b);
    else fprintf(stderr, "[d3d] SetTextureStageState estagio=%u estado=%u valor=0x%x\n", a, b, c);
}
static struct { uint32_t flags, n; unsigned long long t, area; } g_blt[64]; static int g_nblt;
static void blt_stat(const uint32_t *args, unsigned long long dt) {
    uint32_t fl = args[4]; int i; for (i = 0; i < g_nblt; i++) if (g_blt[i].flags == fl) break;
    if (i == g_nblt) { if (g_nblt >= 64) return; g_nblt++; g_blt[i].flags = fl; }
    uint32_t area = 0;
    if (args[1] > 0x10000 && !IsBadReadPtr((void *)(uintptr_t)args[1], 16)) area = (uint32_t)((int)(M32(args[1] + 8) - M32(args[1])) * (int)(M32(args[1] + 12) - M32(args[1] + 4)));
    g_blt[i].n++; g_blt[i].t += dt; g_blt[i].area += area;
}
static uint32_t g_lsz = 124; static uint32_t g_sw_ok, g_sw_fb[8]; static uint32_t g_sw_bad[64]; static int g_sw_nbad;
static void blt_report(void) {
    { static uint32_t last; if (g_sw_ok != last || g_sw_fb[0] + g_sw_fb[1] + g_sw_fb[2] + g_sw_fb[3] + g_sw_fb[4] + g_sw_fb[5] + g_sw_fb[6]) { last = g_sw_ok; fprintf(stderr, "  [sw-blt] feitos=%u recusados: igual=%u ruim=%u lock=%u src=%u dst=%u rect=%u ptr=%u lsz=%u\n", g_sw_ok, g_sw_fb[0], g_sw_fb[1], g_sw_fb[2], g_sw_fb[3], g_sw_fb[4], g_sw_fb[5], g_sw_fb[6], g_lsz); } }
    for (int k = 0; k < 3; k++) {
        int b = -1; for (int i = 0; i < g_nblt; i++) if (g_blt[i].n && (b < 0 || g_blt[i].t > g_blt[b].t)) b = i;
        if (b < 0) break;
        fprintf(stderr, "  [blt] flags=0x%x n=%u ms=%.0f area_media=%u\n", g_blt[b].flags, g_blt[b].n, 1000.0 * g_blt[b].t / g_prof_freq, (uint32_t)(g_blt[b].area / g_blt[b].n));
        g_blt[b].n = 0; g_blt[b].t = 0; g_blt[b].area = 0;
    }
}


/* ---- Blt com chave de cor (sprites/letras) feito por software ----
   Cada Blt com colorkey custa ~1,25 ms no Windows moderno (camada de compatibilidade de 16 bits), mas Lock/Unlock custam ~4 us.
   Entao, para superficies em memoria de sistema, copiamos os pixels nos mesmos (Lock -> copia -> Unlock). Qualquer duvida: usa o Blt real. */
static uint32_t com_call(uint32_t self, int idx, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4) {
    uint32_t a[16] = { self, a1, a2, a3, a4 }, pp = 0;
    return host_call_raw(M32(M32(self) + 4 * idx), a, &pp);
}
/* O custo (~1-2 ms) e por chamada e por superficie, nao por pixel. Entao: (1) o destino fica TRAVADO (Lock) durante uma sequencia de
   Blts por software e so e destravado antes da proxima chamada ao host; (2) as superficies-fonte pequenas (letras/icones) ficam em cache. */
static int sw_isbad(uint32_t p) { for (int i = 0; i < g_sw_nbad; i++) if (g_sw_bad[i] == p) return 1; return 0; }
static void sw_addbad(uint32_t p) { if (g_sw_nbad < 64 && !sw_isbad(p)) g_sw_bad[g_sw_nbad++] = p; }
static int sw_lock(uint32_t self, uint8_t *d, uint32_t fl) {
    uint32_t szs[2] = { g_lsz, g_lsz == 124 ? 108 : 124 };
    for (int k = 0; k < 2; k++) {
        memset(d, 0, 128); *(uint32_t *)d = szs[k];
        if (com_call(self, 25, 0, (uint32_t)(uintptr_t)d, fl, 0) == 0) { g_lsz = szs[k]; return 1; }
    }
    return 0;
}
static void sw_unlock(uint32_t self, const uint8_t *d) { com_call(self, 32, g_lsz == 124 ? 0 : *(const uint32_t *)(d + 36), 0, 0, 0); }
/* destino travado */
static struct { uint32_t self; uint8_t d[128]; } g_dl;
static void sw_flush(void) { if (g_dl.self) { uint32_t s = g_dl.self; g_dl.self = 0; sw_unlock(s, g_dl.d); } }
/* cache de fontes */
typedef struct { uint32_t self; int w, h, bpp; uint32_t key; uint8_t *px; } SrcC;
static SrcC g_sc[128]; static int g_nsc;
static void sw_drop(uint32_t p) {
    for (int i = 0; i < g_nsc; i++) if (g_sc[i].self == p) { free(g_sc[i].px); g_sc[i] = g_sc[--g_nsc]; return; }
}
static SrcC *sw_src(uint32_t src) {   /* devolve entrada de cache (cria se preciso) ou NULL */
    for (int i = 0; i < g_nsc; i++) if (g_sc[i].self == src) return &g_sc[i];
    uint8_t ds[128];
    if (!sw_lock(src, ds, 1 | 0x10 | 0x800)) { g_sw_fb[2]++; return NULL; }
    uint32_t sfl = *(uint32_t *)(ds + 4), scaps = *(uint32_t *)(ds + 104), bpp = *(uint32_t *)(ds + 84);
    int w = (int)*(uint32_t *)(ds + 12), h = (int)*(uint32_t *)(ds + 8), pit = *(int *)(ds + 16); uint8_t *sp = *(uint8_t **)(ds + 36);
    SrcC *r = NULL;
    if ((scaps & 0x200) || (scaps & 0x20000) || (scaps & 0x2000) || !(scaps & 0x800) || !(sfl & 0x10000) || !(sfl & 0x1000) || *(uint32_t *)(ds + 64) != *(uint32_t *)(ds + 68) ||
        (bpp != 16 && bpp != 32 && bpp != 8) || w <= 0 || h <= 0 || pit <= 0 || !sp || (size_t)w * h * (bpp / 8) > 262144 || g_nsc >= 128) {
        sw_unlock(src, ds); sw_addbad(src); g_sw_fb[3]++; return NULL;
    }
    uint8_t *px = (uint8_t *)malloc((size_t)w * h * (bpp / 8));
    if (!px) { sw_unlock(src, ds); return NULL; }
    for (int y = 0; y < h; y++) memcpy(px + (size_t)y * w * (bpp / 8), sp + (size_t)y * pit, (size_t)w * (bpp / 8));
    uint32_t key = *(uint32_t *)(ds + 64);
    sw_unlock(src, ds);
    r = &g_sc[g_nsc++]; r->self = src; r->w = w; r->h = h; r->bpp = (int)bpp; r->key = key; r->px = px;
    return r;
}
static int sw_ckblt(const uint32_t *args) {
    uint32_t dst = args[0], src = args[2];
    if (dst == src) { g_sw_fb[0]++; return 0; }
    if (sw_isbad(dst) || sw_isbad(src)) { g_sw_fb[1]++; return 0; }
    SrcC *sc = sw_src(src);
    if (!sc) return 0;
    if (g_dl.self != dst) {
        sw_flush();
        if (!sw_lock(dst, g_dl.d, 1 | 0x800)) { static int lf; g_sw_fb[2]++; if (++lf >= 3) sw_addbad(dst); return 0; }
        g_dl.self = dst;
        uint32_t dfl = *(uint32_t *)(g_dl.d + 4), dcaps = *(uint32_t *)(g_dl.d + 104), dbpp = *(uint32_t *)(g_dl.d + 84);
        if ((dcaps & 0x200) || (dcaps & 0x20000) || !(dfl & 0x1000) || (dbpp != 16 && dbpp != 32 && dbpp != 8)) { sw_flush(); sw_addbad(dst); g_sw_fb[4]++; return 0; }
    }
    uint8_t *dd = g_dl.d;
    if ((int)*(uint32_t *)(dd + 84) != sc->bpp) { sw_flush(); sw_addbad(dst); g_sw_fb[4]++; return 0; }
    int sw = sc->w, sh = sc->h, dw = (int)*(uint32_t *)(dd + 12), dh = (int)*(uint32_t *)(dd + 8);
    int dl = 0, dt = 0, dr = dw, db = dh, sl = 0, st = 0, sr = sw, sb = sh;
    if (args[1] > 0x10000) { const int *r = (const int *)(uintptr_t)args[1]; dl = r[0]; dt = r[1]; dr = r[2]; db = r[3]; }
    if (args[3] > 0x10000) { const int *r = (const int *)(uintptr_t)args[3]; sl = r[0]; st = r[1]; sr = r[2]; sb = r[3]; }
    if (dr - dl != sr - sl || db - dt != sb - st || dr <= dl || db <= dt || dl < 0 || dt < 0 || sl < 0 || st < 0 || dr > dw || db > dh || sr > sw || sb > sh) { g_sw_fb[5]++; return 0; }
    uint8_t *dp = *(uint8_t **)(dd + 36); int dpit = *(int *)(dd + 16);
    if (!dp || dpit <= 0) { g_sw_fb[6]++; return 0; }
    int bpp = sc->bpp, w = dr - dl, h = db - dt; uint32_t key = sc->key;
    for (int y = 0; y < h; y++) {
        const uint8_t *s0 = sc->px + ((size_t)(st + y) * sw + sl) * (bpp / 8); uint8_t *d0 = dp + (size_t)(dt + y) * dpit + (size_t)dl * (bpp / 8);
        if (bpp == 16) { const uint16_t *a = (const uint16_t *)s0; uint16_t *b = (uint16_t *)d0, k = (uint16_t)key; for (int x = 0; x < w; x++) if (a[x] != k) b[x] = a[x]; }
        else if (bpp == 32) { const uint32_t *a = (const uint32_t *)s0; uint32_t *b = (uint32_t *)d0, k = key & 0xffffffu; for (int x = 0; x < w; x++) if ((a[x] & 0xffffffu) != k) b[x] = a[x]; }
        else { for (int x = 0; x < w; x++) if (s0[x] != (uint8_t)key) d0[x] = s0[x]; }
    }
    sw_drop(dst);   /* o destino mudou: se tambem for fonte em cache, descarta */
    g_sw_ok++;
    return 1;
}


/* chave de cor por textura: o D3DIM moderno trata textura SEM chave como se tivesse chave preta quando COLORKEYENABLE=1 (buracos no terreno).
   Registramos quais superficies receberam SetColorKey e ligamos o estado 41 so quando a textura ligada tem chave. */
static uint32_t g_ckS[1024]; static int g_nckS;
static uint32_t g_t2s[2048][2]; static int g_nt2s;
static void ck_report(void) { static int last = -1, nrep; if (g_nckS != last && nrep < 6) { nrep++; last = g_nckS; fprintf(stderr, "  [ck] superficies com chave=%d texturas mapeadas=%d\n", g_nckS, g_nt2s); } }
static void ck_add(uint32_t s) { for (int i = 0; i < g_nckS; i++) if (g_ckS[i] == s) return; if (g_nckS < 1024) g_ckS[g_nckS++] = s; }
static void ck_forget(uint32_t p) {
    for (int i = 0; i < g_nckS; i++) if (g_ckS[i] == p) { g_ckS[i] = g_ckS[--g_nckS]; break; }
    for (int i = 0; i < g_nt2s; ) { if (g_t2s[i][0] == p || g_t2s[i][1] == p) { g_t2s[i][0] = g_t2s[g_nt2s - 1][0]; g_t2s[i][1] = g_t2s[g_nt2s - 1][1]; g_nt2s--; } else i++; }
}
static int ck_tex_keyed(uint32_t tex) {
    uint32_t s = tex;
    for (int i = 0; i < g_nt2s; i++) if (g_t2s[i][0] == tex) { s = g_t2s[i][1]; break; }
    for (int i = 0; i < g_nckS; i++) if (g_ckS[i] == s) return 1;
    return 0;
}
static int is_tex_iid(uint32_t p) {   /* IID_IDirect3DTexture / IID_IDirect3DTexture2 */
    if (p < 0x10000 || IsBadReadPtr((void *)(uintptr_t)p, 16)) return 0;
    uint32_t a = M32(p), b = M32(p + 4), c = M32(p + 8), d = M32(p + 12);
    return (a == 0x2CDCD9E0u && b == 0x11CF25A0u && c == 0xAA001AA3u && d == 0x5633B900u) || (a == 0x93281502u && b == 0x11D08CF8u && c == 0xA000AB89u && d == 0x294105C9u);
}

/* diagnostico de desenho 3D: agrupa os Draw* por (viewport, blend, z, textura) e imprime os mais frequentes (maximo 5 relatorios) */
static uint32_t g_rs[256], g_vp, g_tex0; static unsigned long long g_dg_last; static int g_dg_n;
static struct { uint32_t vp, bl, z, zw, zf, tex, di; uint32_t n, cnt; } g_dg[256]; static int g_ndg;
static void dg_draw(uint32_t idx, uint32_t count) {
    if (g_rw_after > 0) { g_rw_after--; uint32_t bl0 = g_rs[27] | (g_rs[15] << 1); int k; for (k = 0; k < g_nrt; k++) if (g_rt[k].vp == g_vp && g_rt[k].bl == bl0 && g_rt[k].z == g_rs[7] && g_rt[k].tex == g_tex0 && g_rt[k].di == idx) break;
        if (k == g_nrt && g_nrt < 64) { g_nrt++; g_rt[k].vp = g_vp; g_rt[k].bl = bl0; g_rt[k].z = g_rs[7]; g_rt[k].tex = g_tex0; g_rt[k].di = idx; g_rt[k].n = 0; } if (k < 64) g_rt[k].n++; }
    uint32_t bl = g_rs[27] | (g_rs[15] << 1), z = g_rs[7], zw = g_rs[14], zf = g_rs[23], tx = g_tex0; int i;
    for (i = 0; i < g_ndg; i++) if (g_dg[i].vp == g_vp && g_dg[i].bl == bl && g_dg[i].z == z && g_dg[i].zw == zw && g_dg[i].zf == zf && g_dg[i].tex == tx && g_dg[i].di == idx) break;
    if (i == g_ndg) { if (g_ndg >= 256) return; g_ndg++; g_dg[i].vp = g_vp; g_dg[i].bl = bl; g_dg[i].z = z; g_dg[i].zw = zw; g_dg[i].zf = zf; g_dg[i].tex = tx; g_dg[i].di = idx; g_dg[i].n = g_dg[i].cnt = 0; }
    g_dg[i].n++; g_dg[i].cnt += count;
}
static void dg_report(unsigned long long now) {
    if (!g_dg_last) { g_dg_last = now; return; }
    if (now - g_dg_last < 6 * g_prof_freq) return;
    g_dg_last = now; if (g_dg_n >= 5) { g_ndg = 0; return; } g_dg_n++;
    fprintf(stderr, "  [draw] relatorio %d (viewport blend z zwrite zfunc textura draw: chamadas/primitivas)\n", g_dg_n);
    for (int k = 0; k < 28; k++) {
        int b = -1; for (int i = 0; i < g_ndg; i++) if (g_dg[i].n && (b < 0 || g_dg[i].n > g_dg[b].n)) b = i;
        if (b < 0) break;
        fprintf(stderr, "    vp=%x bl=%u z=%u zw=%u zf=%u tex=%x%s v%u: %u/%u\n", g_dg[b].vp, g_dg[b].bl, g_dg[b].z, g_dg[b].zw, g_dg[b].zf, g_dg[b].tex, g_dg[b].tex && ck_tex_keyed(g_dg[b].tex) ? "(ck)" : "", g_dg[b].di, g_dg[b].n, g_dg[b].cnt);
        g_dg[b].n = 0;
    }
    g_ndg = 0;
}

/* ---- captura automatica (v27): telas BMP + lista de desenhos 3D de um quadro, na pasta capturas\ ---- */
static int g_cap_pend; static int g_cap_n, g_cap_dump, g_cap_lines; static unsigned long long g_cap_next; static unsigned g_cap_total; static FILE *g_cap_f;
static void cap_screen(int n) {
    int w = GetSystemMetrics(0), h = GetSystemMetrics(1); if (w <= 0 || h <= 0 || w > 8192 || h > 8192) return;
    HDC sdc = GetDC(NULL); HDC mdc = CreateCompatibleDC(sdc); HBITMAP bm = CreateCompatibleBitmap(sdc, w, h); HGDIOBJ old = SelectObject(mdc, bm);
    BitBlt(mdc, 0, 0, w, h, sdc, 0, 0, 0x00CC0020 | 0x40000000);
    BITMAPINFOHEADER bi; memset(&bi, 0, sizeof bi); bi.biSize = sizeof bi; bi.biWidth = w; bi.biHeight = h; bi.biPlanes = 1; bi.biBitCount = 24; bi.biCompression = 0;
    int stride = (w * 3 + 3) & ~3; unsigned char *px = (unsigned char *)malloc((size_t)stride * h);
    if (px && GetDIBits(mdc, bm, 0, h, px, (BITMAPINFO *)&bi, 0)) {
        char fn[64]; CreateDirectoryA("capturas", NULL); snprintf(fn, sizeof fn, "capturas\\tela_%d.bmp", n); FILE *f = fopen(fn, "wb");
        if (f) { unsigned char hd[14] = {'B','M'}; unsigned sz = 54 + stride * h; memcpy(hd + 2, &sz, 4); unsigned off = 54; memcpy(hd + 10, &off, 4); fwrite(hd, 1, 14, f); fwrite(&bi, 1, sizeof bi, f); fwrite(px, 1, (size_t)stride * h, f); fclose(f); fprintf(stderr, "[captura] %s gravada (%dx%d)\n", fn, w, h); }
    }
    free(px); SelectObject(mdc, old); DeleteObject(bm); DeleteDC(mdc); ReleaseDC(NULL, sdc);
}
static void cap_tick(unsigned long long now) {
    { static int en = -1; if (en < 0) en = getenv("HT_DIAG") != NULL; if (!en) return; }
    g_cap_total++;
    if (g_cap_total < 150000 || g_cap_n >= 6) return;
    if (!g_cap_next) g_cap_next = now + 3 * g_prof_freq;
    if (now >= g_cap_next && !g_cap_dump && !g_cap_pend) {
        g_cap_next = now + 4 * g_prof_freq; g_cap_n++; cap_screen(g_cap_n);
        g_cap_pend = 1;
    }
}
static void cap_draw(int idx, const uint32_t *a) {
    if (!g_cap_dump || !g_cap_f) return;
    if (g_cap_lines++ > 9000) return;
    float v[4] = {0, 0, 0, 0}; if (a[3] > 0x10000 && !IsBadReadPtr((void *)(uintptr_t)a[3], 16)) memcpy(v, (void *)(uintptr_t)a[3], 16);
    fprintf(g_cap_f, "v%d vp=%x tex=%x bl=%u z=%u zw=%u zf=%u ret=%x fn=%x | %x %x %x %u %x | %g %g %g %g\n", idx, g_vp, g_tex0, g_rs[27], g_rs[7], g_rs[14], g_rs[23], M32(esp.u32), rt_hist[(rt_hi - 1) & 63], a[1], a[2], a[3], a[4], a[5], v[0], v[1], v[2], v[3]);
}
static void cap_flip(void) {
    if (g_cap_dump && g_cap_f) { fclose(g_cap_f); g_cap_f = NULL; g_cap_dump = 0; return; }
    if (g_cap_pend) { g_cap_pend = 0; char fn[64]; CreateDirectoryA("capturas", NULL); snprintf(fn, sizeof fn, "capturas\\desenhos_%d.txt", g_cap_n); g_cap_f = fopen(fn, "w");
        if (g_cap_f) { g_cap_dump = 1; g_cap_lines = 0; fprintf(g_cap_f, "# um quadro completo: draw vp tex blend z zw zf ret fn | args(prim fvf ptr count flags) | primeiro vertice\n"); } }
}
static int g_hk[4]; static unsigned g_hk_n; static int g_hk_prev[4];
static void hk_poll(void) { static const int K[4] = {0x74, 0x75, 0x76, 0x77}; for (int i = 0; i < 4; i++) { int d = (GetAsyncKeyState(K[i]) & 0x8000) != 0; if (d && !g_hk_prev[i]) { g_hk[i] = !g_hk[i]; fprintf(stderr, "[tecla] F%d %s\n", 5 + i, g_hk[i] ? "LIGADA" : "desligada"); } g_hk_prev[i] = d; } }
/* ------------------------------------------------------------ opcoes do jogador (menu F5) */
volatile int g_opt_filter, g_opt_aa, g_opt_disp, g_opt_dx, g_opt_dxmode, g_opt_fx, g_opt_dxaa, g_opt_mcam, g_opt_mc_ih, g_opt_mc_iv, g_opt_mc_sw, g_opt_dxsh, g_opt_dxsc, g_opt_res, g_opt_mcv, g_opt_tex;
volatile int g_overlay, g_panel_vis, g_have3d; volatile unsigned g_frame_draws;   /* menus F1-F4/ESC abertos (estimado), painel F5 visivel, dispositivo 3D criado */                 /* filtro 0..5, aa 0..1, tela 0..3 */
volatile int g_map_on; int g_map_dl, g_map_dt, g_map_dw, g_map_dh, g_map_ox, g_map_oy, g_map_gw, g_map_gh, g_map_wl, g_map_wt;
static HWND g_gamewnd; static uint32_t g_primary; static int g_game_full = 1;
static char g_opt_path[MAX_PATH];
static void opt_load(void) {
    char *p; GetModuleFileNameA(NULL, g_opt_path, MAX_PATH); p = strrchr(g_opt_path, '\\'); if (p) p[1] = 0; else g_opt_path[0] = 0;
    strcat(g_opt_path, "recomp_opcoes.ini");
    g_opt_filter = (int)GetPrivateProfileIntA("OPCOES", "filtro", 0, g_opt_path); g_opt_aa = (int)GetPrivateProfileIntA("OPCOES", "aa", 0, g_opt_path);
    g_opt_disp = (int)GetPrivateProfileIntA("OPCOES", "tela", 0, g_opt_path);
    if (g_opt_filter < 0 || g_opt_filter > 5) g_opt_filter = 0; if (g_opt_aa < 0 || g_opt_aa > 1) g_opt_aa = 0; g_opt_disp = 0;
    g_opt_dx = (int)GetPrivateProfileIntA("OPCOES", "dx11", 0, g_opt_path); g_opt_dxmode = (int)GetPrivateProfileIntA("OPCOES", "dxtela", 0, g_opt_path); g_opt_fx = (int)GetPrivateProfileIntA("OPCOES", "dxefeito", 0, g_opt_path); g_opt_dxaa = (int)GetPrivateProfileIntA("OPCOES", "dxaa", 0, g_opt_path); g_opt_dxsh = (int)GetPrivateProfileIntA("OPCOES", "dxnitidez", 0, g_opt_path); g_opt_dxsc = (int)GetPrivateProfileIntA("OPCOES", "dxescala", 0, g_opt_path); g_opt_res = (int)GetPrivateProfileIntA("OPCOES", "dxres", 0, g_opt_path);
    if (g_opt_res) { char st[32]; GetPrivateProfileStringA("OPCOES", "dxres_estado", "", st, sizeof st, g_opt_path); if (!strcmp(st, "iniciando")) { g_opt_res = 0; WritePrivateProfileStringA("OPCOES", "dxres", "0", g_opt_path); WritePrivateProfileStringA("OPCOES", "dxres_estado", "falhou", g_opt_path); fprintf(stderr, "[resolucao] a ultima tentativa com resolucao interna alta nao chegou a mostrar imagem: voltando para o original\n"); } }
    g_opt_mcam = (int)GetPrivateProfileIntA("OPCOES", "mcam", 0, g_opt_path); g_opt_tex = (int)GetPrivateProfileIntA("OPCOES", "texalta", 0, g_opt_path); if (g_opt_tex < 0 || g_opt_tex > 2) g_opt_tex = 0;
    if (g_opt_tex) { char st[32]; GetPrivateProfileStringA("OPCOES", "tex_estado", "", st, sizeof st, g_opt_path); if (!strcmp(st, "iniciando")) { g_opt_tex = 0; WritePrivateProfileStringA("OPCOES", "texalta", "0", g_opt_path); WritePrivateProfileStringA("OPCOES", "tex_estado", "falhou", g_opt_path); fprintf(stderr, "[texturas] a ultima vez com texturas ampliadas nao terminou normalmente: opcao desligada\n"); } }
    g_opt_mcv = (int)GetPrivateProfileIntA("OPCOES", "mcam_vel", 2, g_opt_path); if (g_opt_mcv < 0 || g_opt_mcv > 3) g_opt_mcv = 2; g_opt_mc_ih = (int)GetPrivateProfileIntA("OPCOES", "mcam_ih", 0, g_opt_path) != 0; g_opt_mc_iv = (int)GetPrivateProfileIntA("OPCOES", "mcam_iv", 0, g_opt_path) != 0; g_opt_mc_sw = (int)GetPrivateProfileIntA("OPCOES", "mcam_sw", 0, g_opt_path) != 0; if (g_opt_mcam < 0 || g_opt_mcam > 2) g_opt_mcam = 0;
    if (g_opt_dxmode < 0 || g_opt_dxmode > 2) g_opt_dxmode = 0; if (g_opt_fx < 0 || g_opt_fx > 5) g_opt_fx = 0; if (g_opt_dxaa < 0) g_opt_dxaa = 0; if (g_opt_dxaa > 1) g_opt_dxaa = 1; if (g_opt_dxsh < 0 || g_opt_dxsh > 2) g_opt_dxsh = 0; if (g_opt_dxsc < 0 || g_opt_dxsc > 2) g_opt_dxsc = 0; g_opt_res = 0; WritePrivateProfileStringA("OPCOES", "dxres", "0", g_opt_path); WritePrivateProfileStringA("OPCOES", "dxres_estado", "", g_opt_path);   /* resolucao interna removida do painel (o DirectDraw antigo nao aceitou) */
    if (g_opt_dx) { char st[32]; GetPrivateProfileStringA("OPCOES", "dx11_estado", "", st, sizeof st, g_opt_path);
        if (!strcmp(st, "iniciando")) { g_opt_dx = 0; WritePrivateProfileStringA("OPCOES", "dx11", "0", g_opt_path); WritePrivateProfileStringA("OPCOES", "dx11_estado", "falhou", g_opt_path); fprintf(stderr, "[dx11] a ultima vez com DirectX 11 nao terminou normalmente: desligado de novo (ligue no menu F5 para tentar)\n"); }
 }
    /* tela escalada antiga desativada: o modo janela do jogo exige desktop de 256 cores (vira erro de paleta); fica para o DirectX 11 */
}
static void opt_save(void) {
    char b[16];
    snprintf(b, sizeof b, "%d", g_opt_filter); WritePrivateProfileStringA("OPCOES", "filtro", b, g_opt_path);
    snprintf(b, sizeof b, "%d", g_opt_aa); WritePrivateProfileStringA("OPCOES", "aa", b, g_opt_path);
    snprintf(b, sizeof b, "%d", g_opt_disp); WritePrivateProfileStringA("OPCOES", "tela", b, g_opt_path);
    snprintf(b, sizeof b, "%d", g_opt_dx); WritePrivateProfileStringA("OPCOES", "dx11", b, g_opt_path);
    snprintf(b, sizeof b, "%d", g_opt_dxmode); WritePrivateProfileStringA("OPCOES", "dxtela", b, g_opt_path);
    snprintf(b, sizeof b, "%d", g_opt_fx); WritePrivateProfileStringA("OPCOES", "dxefeito", b, g_opt_path); snprintf(b, sizeof b, "%d", g_opt_dxaa); WritePrivateProfileStringA("OPCOES", "dxaa", b, g_opt_path); snprintf(b, sizeof b, "%d", g_opt_dxsh); WritePrivateProfileStringA("OPCOES", "dxnitidez", b, g_opt_path); snprintf(b, sizeof b, "%d", g_opt_dxsc); WritePrivateProfileStringA("OPCOES", "dxescala", b, g_opt_path); snprintf(b, sizeof b, "%d", g_opt_res); WritePrivateProfileStringA("OPCOES", "dxres", b, g_opt_path);
    snprintf(b, sizeof b, "%d", g_opt_mcam); WritePrivateProfileStringA("OPCOES", "mcam", b, g_opt_path); snprintf(b, sizeof b, "%d", g_opt_mcv); WritePrivateProfileStringA("OPCOES", "mcam_vel", b, g_opt_path); snprintf(b, sizeof b, "%d", g_opt_tex); WritePrivateProfileStringA("OPCOES", "texalta", b, g_opt_path); snprintf(b, sizeof b, "%d", g_opt_mc_ih); WritePrivateProfileStringA("OPCOES", "mcam_ih", b, g_opt_path); snprintf(b, sizeof b, "%d", g_opt_mc_iv); WritePrivateProfileStringA("OPCOES", "mcam_iv", b, g_opt_path); snprintf(b, sizeof b, "%d", g_opt_mc_sw); WritePrivateProfileStringA("OPCOES", "mcam_sw", b, g_opt_path);
}
static HWND g_note; static HWND g_mw, g_cb[10], g_chk, g_ck2[3];
static const char *const L_TELA2[] = {"Proporcao original 4:3 (barras pretas)", "Esticada na tela toda", "Pixel perfeito (multiplo inteiro)"};
static const char *const L_FX[] = {"Nenhum", "Scanlines (linhas de varredura)", "CRT com curvatura de monitor", "CRT com curvatura + scanlines", "CRT plano (sem curvatura)", "CRT plano + scanlines"};
static const char *const L_MCAM[] = {"Desligada", "Com o botao direito do mouse pressionado", "Sempre durante a corrida"};
static const char *const L_DXAA[] = {"Desligada", "FXAA leve"};
static const char *const L_TEX[] = {"Desligado", "2x (mais nitida)", "4x (mais pesada)"};
static const char *const L_MCV[] = {"Lenta", "Normal", "Rapida", "Muito rapida"};
static const char *const L_RES[] = {"Original (800x600)", "2x (1600x1200)", "3x (2400x1800)", "4K (2880x2160)", "5x (4000x3000)", "8K (5760x4320) - muito pesado"};
static const char *const L_DXSH[] = {"Nenhuma", "Leve", "Forte"};
static const char *const L_DXSC[] = {"Linear (padrao)", "Bicubica nitida", "Bicubica equilibrada (Mitchell)"};
static const char *const L_FILTRO[] = {"Original do jogo", "Linear (suave)", "Anisotropico 2x", "Anisotropico 4x", "Anisotropico 8x", "Anisotropico 16x"};
static const char *const L_AA[] = {"Desligado", "Suavizar bordas (se o driver aceitar)"};
static LRESULT CALLBACK opt_wndproc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_COMMAND) {
        int id = LOWORD(w), ev = HIWORD(w);
        if (ev == CBN_SELCHANGE && ((id >= 101 && id <= 109) || id == 130)) {
            int sel = (int)SendMessageA(g_cb[id == 130 ? 9 : id - 101], CB_GETCURSEL, 0, 0);
            if (sel >= 0) { if (id == 101) g_opt_dxmode = sel; else if (id == 102) g_opt_fx = sel; else if (id == 103) g_opt_dxaa = sel; else if (id == 104) g_opt_filter = sel; else if (id == 105) g_opt_aa = sel; else if (id == 106) g_opt_mcam = sel; else if (id == 107) g_opt_dxsh = sel; else if (id == 108) g_opt_dxsc = sel; else if (id == 109) g_opt_mcv = sel; else if (id == 130) { g_opt_tex = sel; if (g_note) SetWindowTextA(g_note, "TEXTURAS salvas. Elas so mudam quando o jogo carrega as texturas: feche e abra o jogo (ou saia da corrida e entre de novo)."); } opt_save(); fprintf(stderr, "[opcoes] mudou: dxtela=%d efeito=%d dxaa=%d nitidez=%d escala=%d resolucao=%d filtro=%d aa=%d\n", g_opt_dxmode, g_opt_fx, g_opt_dxaa, g_opt_dxsh, g_opt_dxsc, g_opt_res, g_opt_filter, g_opt_aa); }
        } else if (id == 110) { g_opt_dx = (int)SendMessageA(g_chk, BM_GETCHECK, 0, 0) == BST_CHECKED; opt_save(); WritePrivateProfileStringA("OPCOES", "dx11_estado", "", g_opt_path); fprintf(stderr, "[opcoes] DirectX 11 %s (vale ao abrir o jogo de novo)\n", g_opt_dx ? "ligado" : "desligado"); }
        else if (id >= 111 && id <= 113) { int v = (int)SendMessageA(g_ck2[id - 111], BM_GETCHECK, 0, 0) == BST_CHECKED; if (id == 111) g_opt_mc_ih = v; else if (id == 112) g_opt_mc_iv = v; else g_opt_mc_sw = v; opt_save(); fprintf(stderr, "[opcoes] camera mouse: inverter_h=%d inverter_v=%d trocar_eixos=%d\n", g_opt_mc_ih, g_opt_mc_iv, g_opt_mc_sw); }
        else if (id == 120) { ShowWindow(h, SW_HIDE); g_panel_vis = 0; }
        return 0;
    }
    if (m == WM_CLOSE) { ShowWindow(h, SW_HIDE); g_panel_vis = 0; return 0; }
    if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    return DefWindowProcA(h, m, w, l);
}
static void opt_mk_combo(int k, const char *titulo, const char *const *itens, int n, int sel, int y, HFONT f) {
    int x = (k == 3 || k == 4 || k == 5 || k == 8) ? 474 : 14;   /* coluna da direita: filtros do jogo e camera */
    HWND s = CreateWindowExA(0, "STATIC", titulo, WS_CHILD | WS_VISIBLE, x, y, 420, 18, g_mw, NULL, NULL, NULL); SendMessageA(s, WM_SETFONT, (WPARAM)f, TRUE);
    g_cb[k] = CreateWindowExA(0, "COMBOBOX", "", WS_CHILD | WS_VISIBLE | WS_VSCROLL | CBS_DROPDOWNLIST, x, y + 20, 420, 200, g_mw, (HMENU)(intptr_t)(k == 9 ? 130 : 101 + k), NULL, NULL);
    SendMessageA(g_cb[k], WM_SETFONT, (WPARAM)f, TRUE);
    for (int i = 0; i < n; i++) SendMessageA(g_cb[k], CB_ADDSTRING, 0, (LPARAM)itens[i]);
    SendMessageA(g_cb[k], CB_SETCURSEL, (WPARAM)sel, 0);
}
static DWORD WINAPI opt_thread(LPVOID unused) {
    (void)unused;
    HFONT f = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    WNDCLASSA wc; memset(&wc, 0, sizeof wc); wc.lpfnWndProc = opt_wndproc; wc.hInstance = GetModuleHandleA(NULL); wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(intptr_t)(COLOR_BTNFACE + 1); wc.lpszClassName = "HTruckOpcoes"; RegisterClassA(&wc);
    int W = 920, H = 470, sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    g_mw = CreateWindowExA(WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, "HTruckOpcoes", "Opcoes (F5 abre/fecha)", WS_POPUP | WS_CAPTION, (sw - W) / 2, (sh - H) / 2, W, H, NULL, NULL, wc.hInstance, NULL);
    if (!g_mw) return 0;
    g_chk = CreateWindowExA(0, "BUTTON", "Usar DirectX 11 (vale ao abrir o jogo de novo)", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 14, 8, 420, 22, g_mw, (HMENU)(intptr_t)110, NULL, NULL); SendMessageA(g_chk, WM_SETFONT, (WPARAM)f, TRUE);
    SendMessageA(g_chk, BM_SETCHECK, g_opt_dx ? BST_CHECKED : BST_UNCHECKED, 0);
    opt_mk_combo(0, "Tela (so com DirectX 11):", L_TELA2, 3, g_opt_dxmode, 40, f);
    opt_mk_combo(1, "Efeito de tela (so com DirectX 11):", L_FX, 6, g_opt_fx, 100, f);
    opt_mk_combo(2, "Suavizacao da imagem - FXAA (so com DirectX 11):", L_DXAA, 2, g_opt_dxaa, 160, f);
    opt_mk_combo(3, "Filtro de texturas 3D (anisotropico):", L_FILTRO, 6, g_opt_filter, 40, f);
    opt_mk_combo(4, "Antisserrilhamento do 3D (se o driver aceitar):", L_AA, 2, g_opt_aa, 100, f);
    opt_mk_combo(5, "Camera pelo mouse - 3a pessoa (experimental):", L_MCAM, 3, g_opt_mcam, 160, f);
    opt_mk_combo(6, "Nitidez (so com DirectX 11):", L_DXSH, 3, g_opt_dxsh, 220, f);
    opt_mk_combo(7, "Escala da imagem (so com DirectX 11):", L_DXSC, 3, g_opt_dxsc, 280, f);
    opt_mk_combo(8, "Velocidade da camera pelo mouse:", L_MCV, 4, g_opt_mcv, 340, f);
    opt_mk_combo(9, "Texturas em alta resolucao (carrega junto com as texturas):", L_TEX, 3, g_opt_tex, 340, f);
    { static const char *const T[3] = {"Camera: inverter esquerda/direita", "Camera: inverter cima/baixo", "Camera: trocar os eixos (se mexer na direcao errada)"};
      for (int k = 0; k < 3; k++) { g_ck2[k] = CreateWindowExA(0, "BUTTON", T[k], WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 474, 222 + 22 * k, 420, 20, g_mw, (HMENU)(intptr_t)(111 + k), NULL, NULL); SendMessageA(g_ck2[k], WM_SETFONT, (WPARAM)f, TRUE); }
      SendMessageA(g_ck2[0], BM_SETCHECK, g_opt_mc_ih ? BST_CHECKED : BST_UNCHECKED, 0); SendMessageA(g_ck2[1], BM_SETCHECK, g_opt_mc_iv ? BST_CHECKED : BST_UNCHECKED, 0); SendMessageA(g_ck2[2], BM_SETCHECK, g_opt_mc_sw ? BST_CHECKED : BST_UNCHECKED, 0); }
    HWND b = CreateWindowExA(0, "BUTTON", "Fechar", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 800, 396, 94, 28, g_mw, (HMENU)(intptr_t)120, NULL, NULL); SendMessageA(b, WM_SETFONT, (WPARAM)f, TRUE);
    g_note = CreateWindowExA(0, "STATIC", "As escolhas ficam salvas em recomp_opcoes.ini. Se o DirectX 11 der problema, desmarque a caixa e abra o jogo de novo.", WS_CHILD | WS_VISIBLE, 14, 400, 770, 40, g_mw, NULL, NULL, NULL); SendMessageA(g_note, WM_SETFONT, (WPARAM)f, TRUE);
    int prev = 0;
    for (;;) {
        MSG msg; while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageA(&msg); }
        { static int pk[4]; static const int K[4] = {VK_F1, VK_F2, VK_F3, VK_ESCAPE}; static int last3d;
          int fg = g_gamewnd && GetForegroundWindow() == g_gamewnd;
          for (int i = 0; i < 4; i++) { int dn = (GetAsyncKeyState(K[i]) & 0x8000) != 0; if (dn && !pk[i] && fg) { g_overlay = !g_overlay; fprintf(stderr, "[efeitos] menu aberto (estimado pela tecla): %d\n", g_overlay); } pk[i] = dn; }
          if (g_have3d != last3d) { last3d = g_have3d; g_overlay = 0; } }
        int d = (GetAsyncKeyState(VK_F5) & 0x8000) != 0;
        if (d && !prev) { if (IsWindowVisible(g_mw)) { ShowWindow(g_mw, SW_HIDE); g_panel_vis = 0; } else { { RECT r; int cx = GetSystemMetrics(SM_CXSCREEN) / 2, cy = GetSystemMetrics(SM_CYSCREEN) / 2; if (g_gamewnd && IsWindow(g_gamewnd) && GetWindowRect(g_gamewnd, &r) && r.right - r.left > 100) { HMONITOR mo = MonitorFromWindow(g_gamewnd, MONITOR_DEFAULTTONEAREST); MONITORINFO mi; memset(&mi, 0, sizeof mi); mi.cbSize = sizeof mi; if (GetMonitorInfoA(mo, &mi)) { cx = (mi.rcMonitor.left + mi.rcMonitor.right) / 2; cy = (mi.rcMonitor.top + mi.rcMonitor.bottom) / 2; } } SetWindowPos(g_mw, HWND_TOPMOST, cx - W / 2, cy - H / 2, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE); ShowWindow(g_mw, SW_SHOWNOACTIVATE); g_panel_vis = 1; } } }
        prev = d;
        MsgWaitForMultipleObjects(0, NULL, FALSE, 30, QS_ALLINPUT);
    }
}
static void opt_init(void) {
    if (g_dgv) return;   /* com dgVoodoo2 as opcoes sao as do painel dele */
    opt_load();
    if (g_opt_disp) { BOOL ok = WritePrivateProfileStringA("ENV", "ddraw", "on", ".\\truck.ini"); fprintf(stderr, "[opcoes] modo janela do jogo: ddraw=on (gravou=%d)\n", (int)ok); }   /* telas escaladas usam o modo janela do proprio jogo */
    fprintf(stderr, "[opcoes] tela=%d filtro=%d aa=%d (arquivo %s)\n", g_opt_disp, g_opt_filter, g_opt_aa, g_opt_path);
    CreateThread(NULL, 0, opt_thread, NULL, 0, NULL);
    { extern void mc_start(void); mc_start(); }
}
/* aplica filtro/AA no dispositivo Direct3D quando a escolha muda (chamado a cada SetTexture do estagio 0) */
static uint32_t g_ap_dev, g_ap_aniso = 1, g_ap_aa, g_ap_filt;
static void opt_apply_dev(uint32_t dev) {
    static int nlog;
    if (dev != g_ap_dev) { g_ap_dev = dev; g_ap_aniso = 1; g_ap_aa = 0; g_ap_filt = 0; }
    uint32_t an = g_opt_filter >= 2 ? (2u << (g_opt_filter - 2)) : 1, aa = g_opt_aa ? 2u : 0u, ft = (uint32_t)g_opt_filter;
    if (ft != g_ap_filt) { uint32_t v = ft >= 2 ? 3u : 2u; uint32_t r1 = com_call(dev, 40, 0, 16, v, 0), r2 = com_call(dev, 40, 0, 17, v, 0); g_ap_filt = ft;
        if (nlog++ < 20) fprintf(stderr, "[opcoes] filtro %u: MAG=0x%x MIN=0x%x (0 = aceito)\n", ft, r1, r2); }
    if (an != g_ap_aniso) { uint32_t r = com_call(dev, 40, 0, 21, an, 0); g_ap_aniso = an; if (nlog++ < 20) fprintf(stderr, "[opcoes] anisotropia %ux: 0x%x (0 = aceito)\n", an, r); }
    if (aa != g_ap_aa) { uint32_t r = com_call(dev, 22, 2, aa, 0, 0); g_ap_aa = aa; if (nlog++ < 20) fprintf(stderr, "[opcoes] antisserrilhamento %u: 0x%x (0 = aceito)\n", aa, r); }
}
/* presentacao escalada: troca o retangulo de destino do Blt de quadro inteiro para a superficie primaria */
static RECT g_dr;
static void opt_blt_fix(uint32_t *args) {
    static unsigned n; static int fixes;
    if (g_opt_disp && args[0] > 0x10000 && !(args[4] & 0x400)) { static unsigned long long last; unsigned long long now = GetTickCount64(); if (now - last > 5000) { last = now; fprintf(stderr, "[tela] diag: modo=%d jogo_tela_cheia=%d janela=%p primaria=%x este_blt_na_primaria=%d\n", g_opt_disp, g_game_full, (void *)g_gamewnd, g_primary, args[0] == g_primary); } }
    if (!g_opt_disp || g_game_full || !g_gamewnd || !g_primary || args[0] != g_primary || !args[2] || !args[1] || (args[4] & 0x400)) return;
    if (IsBadReadPtr((void *)(uintptr_t)args[1], 16)) return;
    RECT o = *(const RECT *)(uintptr_t)args[1]; int gw = o.right - o.left, gh = o.bottom - o.top;
    if (gw < 640 || gh < 480) return;
    MONITORINFO mi; memset(&mi, 0, sizeof mi); mi.cbSize = sizeof mi;
    if (!GetMonitorInfoA(MonitorFromWindow(g_gamewnd, MONITOR_DEFAULTTONEAREST), &mi)) return;
    int ml = mi.rcMonitor.left, mt = mi.rcMonitor.top, mw = mi.rcMonitor.right - ml, mh = mi.rcMonitor.bottom - mt;
    if ((n++ % 30) == 0) {
        RECT wr; GetWindowRect(g_gamewnd, &wr);
        if ((wr.left != ml || wr.top != mt || wr.right - wr.left != mw || wr.bottom - wr.top != mh) && fixes < 40) {
            fixes++;
            SetClassLongA(g_gamewnd, GCL_HBRBACKGROUND, (LONG)(intptr_t)GetStockObject(BLACK_BRUSH));
            SetWindowLongA(g_gamewnd, GWL_STYLE, (LONG)(WS_POPUP | WS_VISIBLE));
            SetWindowPos(g_gamewnd, HWND_TOP, ml, mt, mw, mh, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
            InvalidateRect(g_gamewnd, NULL, TRUE); UpdateWindow(g_gamewnd);
            fprintf(stderr, "[tela] janela sem borda %dx%d em (%d,%d); jogo %dx%d\n", mw, mh, ml, mt, gw, gh);
        }
    }
    double sx = (double)mw / gw, sy = (double)mh / gh, s = sx < sy ? sx : sy; int dw, dh;
    if (g_opt_disp == 2) { dw = mw; dh = mh; }
    else { if (g_opt_disp == 3) { s = (double)(int)s; if (s < 1) s = 1; } dw = (int)(gw * s + 0.5); dh = (int)(gh * s + 0.5); }
    int dl = ml + (mw - dw) / 2, dt = mt + (mh - dh) / 2;
    g_dr.left = dl; g_dr.top = dt; g_dr.right = dl + dw; g_dr.bottom = dt + dh;
    args[1] = (uint32_t)(uintptr_t)&g_dr;
    RECT wr2; GetWindowRect(g_gamewnd, &wr2);
    g_map_dl = dl; g_map_dt = dt; g_map_dw = dw; g_map_dh = dh; g_map_ox = o.left; g_map_oy = o.top; g_map_gw = gw; g_map_gh = gh; g_map_wl = wr2.left; g_map_wt = wr2.top; g_map_on = 1;
}
#define DXFLAGS (g_opt_fx | (g_opt_dxaa << 8) | (g_opt_dxsh << 10) | (g_opt_dxsc << 12))
/* ------------------------------------------------------------ DirectX 11 (etapa 1): o jogo desenha numa superficie comum e cada quadro vai para uma janela DX11 */
#include "dx11.h"
static const char *if_of(uint32_t obj);
static void dx_resst(const char *s) { WritePrivateProfileStringA("OPCOES", "dxres_estado", s, g_opt_path); }
static int g_dx_prim_pending, g_dx_3d, g_isc = 10; static uint32_t g_dx_zb;
static int g_dx_on, g_dx_w = 640, g_dx_h = 480, g_dx_bpp = 8; static uint32_t g_dx_surf, g_dx_pal[256]; static unsigned *g_dx_buf; static size_t g_dx_cap; static unsigned long long g_dx_last; static unsigned g_dx_nfr;
static void dx_pal_set(uint32_t start, uint32_t count, uint32_t src) {
    if (src < 0x10000 || IsBadReadPtr((void *)(uintptr_t)src, count * 4) || start > 255) return;
    if (start + count > 256) count = 256 - start;
    for (uint32_t i = 0; i < count; i++) { const uint8_t *e = (const uint8_t *)(uintptr_t)(src + 4 * i); g_dx_pal[start + i] = 0xff000000u | ((uint32_t)e[0] << 16) | ((uint32_t)e[1] << 8) | e[2]; }
}
static DWORD WINAPI dx_watchdog(LPVOID p) {
    (void)p; Sleep(12000);
    if (g_dx_on && g_dx_nfr == 0) {
        WritePrivateProfileStringA("OPCOES", "dx11", "0", g_opt_path); WritePrivateProfileStringA("OPCOES", "dx11_estado", "falhou", g_opt_path);
        fprintf(stderr, "[dx11] nenhum quadro apareceu em 12 s: DirectX 11 desligado e jogo encerrado\n"); fflush(stderr);
        MessageBoxA(NULL, "O DirectX 11 nao conseguiu mostrar a imagem.\nEle foi desligado. Abra o jogo de novo (vai abrir pelo modo normal).\nEnvie o recomp_log.txt para o suporte.", "Hard Truck", MB_OK | MB_ICONWARNING | MB_TOPMOST | MB_SETFOREGROUND);
        TerminateProcess(GetCurrentProcess(), 3);
    }
    return 0;
}
static int dx_try_init(HWND h) {
    MONITORINFO mi; memset(&mi, 0, sizeof mi); mi.cbSize = sizeof mi;
    if (!GetMonitorInfoA(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi)) return 0;
    SetClassLongA(h, GCL_HBRBACKGROUND, (LONG)(intptr_t)GetStockObject(BLACK_BRUSH));
    SetWindowLongA(h, GWL_STYLE, (LONG)(WS_POPUP | WS_VISIBLE)); SetWindowLongA(h, GWL_EXSTYLE, GetWindowLongA(h, GWL_EXSTYLE) & ~(LONG)(WS_EX_WINDOWEDGE | WS_EX_CLIENTEDGE | WS_EX_DLGMODALFRAME | WS_EX_STATICEDGE));
    SetWindowPos(h, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    if (!dx11_init(h)) { fprintf(stderr, "[dx11] nao foi possivel iniciar; seguindo pelo modo antigo\n"); return 0; }
    g_dx_on = 1; for (int i = 0; i < 256; i++) g_dx_pal[i] = 0xff000000u | (uint32_t)(i * 0x010101);
    WritePrivateProfileStringA("OPCOES", "dx11_estado", "iniciando", g_opt_path); fprintf(stderr, "[dx11] ativo na janela %p\n", (void *)h); CreateThread(NULL, 0, dx_watchdog, NULL, 0, NULL); return 1;
}
static void dx_conv(uint32_t ptr, uint32_t pitch, uint32_t w, uint32_t h, uint32_t bpp, uint32_t gm, unsigned *g_dx_buf_) {
    unsigned *dst = g_dx_buf_;
    for (uint32_t y = 0; y < h; y++) {
        const uint8_t *sp = (const uint8_t *)(uintptr_t)(ptr + y * pitch); unsigned *dp = dst + (size_t)y * w;
        if (bpp == 8) for (uint32_t x = 0; x < w; x++) dp[x] = g_dx_pal[sp[x]];
        else if (bpp == 16) { const uint16_t *s16 = (const uint16_t *)sp; if (gm == 0x7e0) for (uint32_t x = 0; x < w; x++) { uint32_t v = s16[x]; uint32_t r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31; dp[x] = 0xff000000u | (((r << 3) | (r >> 2)) << 16) | (((g << 2) | (g >> 4)) << 8) | ((b << 3) | (b >> 2)); }
            else for (uint32_t x = 0; x < w; x++) { uint32_t v = s16[x]; uint32_t r = (v >> 10) & 31, g = (v >> 5) & 31, b = v & 31; dp[x] = 0xff000000u | (((r << 3) | (r >> 2)) << 16) | (((g << 3) | (g >> 2)) << 8) | ((b << 3) | (b >> 2)); } }
        else for (uint32_t x = 0; x < w; x++) dp[x] = ((const uint32_t *)sp)[x] | 0xff000000u;
    }
}
/* guarda a cena 3D antes dos desenhos 2D (menus, letras, HUD) para que os filtros nao os atinjam */
static unsigned *g_dx_scn; static size_t g_dx_scn_cap; static int g_snap_valid; static unsigned g_snap_draws;
static void dx_snap(void) {
    if (!g_dx_surf) return;
    uint8_t d[128]; memset(d, 0, sizeof d); *(uint32_t *)d = 124;
    if (com_call(g_dx_surf, 25, 0, (uint32_t)(uintptr_t)d, 0x11, 0) != 0) return;
    uint32_t h = *(uint32_t *)(d + 8), w = *(uint32_t *)(d + 12), pitch = *(uint32_t *)(d + 16), ptr = *(uint32_t *)(d + 36), bpp = *(uint32_t *)(d + 84), gm = *(uint32_t *)(d + 92);
    if (w >= 8 && h >= 8 && w <= 8192 && h <= 8192 && ptr && pitch) {
        if (g_dx_scn_cap < (size_t)w * h) { free(g_dx_scn); g_dx_scn_cap = (size_t)w * h; g_dx_scn = (unsigned *)malloc(g_dx_scn_cap * 4); }
        if (g_dx_scn) { dx_conv(ptr, pitch, w, h, bpp, gm, g_dx_scn); g_snap_valid = 1; g_snap_draws = g_frame_draws; }
    }
    com_call(g_dx_surf, 32, 0, 0, 0, 0);
}
/* le a superficie do jogo, converte para BGRA e manda para o DirectX 11 */
static void dx_present(int sync) {
    if (!g_dx_on || !g_dx_surf) return;
    unsigned long long now = GetTickCount64(); if (!sync && now - g_dx_last < 8) return; g_dx_last = now;
    static int dn; int dlog = g_dx_nfr == 0 && dn++ < 6;
    { static int l3; if (l3 != g_dx_3d) { l3 = g_dx_3d; g_overlay = 0; } }
    sw_flush();
    uint8_t d[128]; memset(d, 0, sizeof d); *(uint32_t *)d = 124;
    uint32_t lr = com_call(g_dx_surf, 25, 0, (uint32_t)(uintptr_t)d, 0x11, 0);
    if (lr != 0) { static int nl; if (nl++ < 5) fprintf(stderr, "[dx11] Lock da superficie falhou 0x%x\n", lr); return; }
    uint32_t h = *(uint32_t *)(d + 8), w = *(uint32_t *)(d + 12), pitch = *(uint32_t *)(d + 16), ptr = *(uint32_t *)(d + 36), bpp = *(uint32_t *)(d + 84), gm = *(uint32_t *)(d + 92);
    if (dlog) fprintf(stderr, "[dx11] diag Lock: %ux%u pitch=%u ptr=%x bpp=%u\n", w, h, pitch, ptr, bpp);
    if (w < 8 || h < 8 || w > 8192 || h > 8192 || !ptr || !pitch) { com_call(g_dx_surf, 32, 0, 0, 0, 0); return; }
    if (g_dx_cap < (size_t)w * h) { free(g_dx_buf); g_dx_cap = (size_t)w * h; g_dx_buf = (unsigned *)malloc(g_dx_cap * 4); }
    if (!g_dx_buf) { com_call(g_dx_surf, 32, 0, 0, 0, 0); return; }
    dx_conv(ptr, pitch, w, h, bpp, gm, g_dx_buf);
    com_call(g_dx_surf, 32, 0, 0, 0, 0);
    int rx = 0, ry = 0, rw = 0, rh = 0;
    { static unsigned fcnt; HWND hw = g_gamewnd;   /* o jogo redimensiona a janela para 640x480/800x600: mantem a janela sem borda cobrindo o monitor */
      if (hw && (fcnt++ % 4) == 0) {
        MONITORINFO mi; memset(&mi, 0, sizeof mi); mi.cbSize = sizeof mi; RECT wr;
        if (GetMonitorInfoA(MonitorFromWindow(hw, MONITOR_DEFAULTTONEAREST), &mi) && GetWindowRect(hw, &wr)) {
            int ml = mi.rcMonitor.left, mt = mi.rcMonitor.top, mw = mi.rcMonitor.right - ml, mh = mi.rcMonitor.bottom - mt;
            LONG st = GetWindowLongA(hw, GWL_STYLE);
            LONG ex = GetWindowLongA(hw, GWL_EXSTYLE); const LONG edges = (LONG)(WS_EX_WINDOWEDGE | WS_EX_CLIENTEDGE | WS_EX_DLGMODALFRAME | WS_EX_STATICEDGE);
            if (ex & edges) { SetWindowLongA(hw, GWL_EXSTYLE, ex & ~edges); SetWindowPos(hw, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED); }
            if (!g_dx_3d) {   /* menus: janela pequena do jogo, centralizada no monitor; a tela cheia so vale na corrida */
                int ww = (int)(wr.right - wr.left), wh = (int)(wr.bottom - wr.top);
                if (ww < mw && wh < mh && wr.left == ml && wr.top == mt) SetWindowPos(hw, HWND_TOP, ml + (mw - ww) / 2, mt + (mh - wh) / 2, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
            } else
            if (wr.left != ml || wr.top != mt || wr.right - wr.left != mw || wr.bottom - wr.top != mh || (st & WS_CAPTION)) {
                static int nfix; if (nfix++ < 8) fprintf(stderr, "[dx11] janela do jogo estava %dx%d; recolocada em tela cheia %dx%d\n", (int)(wr.right - wr.left), (int)(wr.bottom - wr.top), mw, mh);
                SetWindowLongA(hw, GWL_STYLE, (LONG)(WS_POPUP | WS_VISIBLE));
                SetWindowPos(hw, HWND_TOP, ml, mt, mw, mh, SWP_FRAMECHANGED | SWP_SHOWWINDOW | SWP_NOACTIVATE);
            }
        }
      } }
    static int scene, sep; static unsigned fd_tot;
    if (sync) { unsigned n = g_frame_draws; g_frame_draws = 0; fd_tot = n; int s = g_dx_3d && n >= 40; if (s != scene) { scene = s; fprintf(stderr, "[efeitos] quadro %s (desenhos 3D no quadro: %u)\n", s ? "de jogo: filtros ligados" : "de menu: filtros desligados", n); } }
    /* menus/HUD acima dos filtros: so quando a cena 3D terminou antes dos desenhos 2D (senao os filtros valem no quadro todo) */
    int sep_now = scene && g_snap_valid && g_dx_scn && g_dx_scn_cap >= (size_t)w * h && fd_tot <= g_snap_draws + 20;
    if (sep_now != sep) { sep = sep_now; fprintf(stderr, "[efeitos] menus e letras acima dos filtros: %s\n", sep ? "sim" : "nao (filtro no quadro todo)"); }
    int fok;
    if (sep_now) {
        for (size_t i = 0, n = (size_t)w * h; i < n; i++) g_dx_buf[i] = ((g_dx_buf[i] ^ g_dx_scn[i]) & 0xffffff) ? (g_dx_buf[i] & 0xffffff) : (g_dx_buf[i] | 0xff000000u);
        fok = dx11_frame2(g_dx_buf, g_dx_scn, (int)w, (int)h, g_opt_dxmode, DXFLAGS, sync, &rx, &ry, &rw, &rh);
    } else
        fok = dx11_frame(g_dx_buf, (int)w, (int)h, scene ? g_opt_dxmode : 0, scene ? (DXFLAGS) : 0, sync, &rx, &ry, &rw, &rh);
    if (sync) g_snap_valid = 0;
    if (dlog) fprintf(stderr, "[dx11] diag dx11_frame=%d\n", fok);
    if (fok) {
        RECT wr; if (g_gamewnd && GetWindowRect(g_gamewnd, &wr)) { g_map_wl = wr.left; g_map_wt = wr.top; g_map_dl = wr.left + rx; g_map_dt = wr.top + ry; g_map_dw = rw; g_map_dh = rh; g_map_ox = 0; g_map_oy = 0; g_map_gw = (int)(g_dx_3d ? w * 10 / g_isc : w); g_map_gh = (int)(g_dx_3d ? h * 10 / g_isc : h); g_map_on = 1; }
        if (g_isc > 10 && g_dx_3d && sync) { static int rk; if (!rk) { rk = 1; dx_resst("ok"); fprintf(stderr, "[resolucao] primeiro quadro 3D ampliado mostrado: %ux%u\n", w, h); } }
        if (g_dx_nfr++ == 0) fprintf(stderr, "[dx11] primeiro quadro: jogo %ux%u %u bits -> %dx%d em (%d,%d)\n", w, h, bpp, rw, rh, rx, ry);
    }
}
static int is_dd(uint32_t o) { const char *n = if_of(o); return !strcmp(n, "IDirectDraw") || !strcmp(n, "IDirectDraw2") || !strcmp(n, "IDirectDraw4") || !strcmp(n, "IDirectDraw7"); }
/* antes da chamada: devolve 1 se a chamada foi tratada aqui (nao chama o DirectDraw de verdade) */

/* ---- resolucao interna do 3D: a superficie do jogo, o buffer de profundidade, a viewport e os desenhos 2D sao ampliados por g_isc/10 ---- */
static const int RES_TAB[6] = {10, 20, 30, 36, 50, 72};
#define SCL(v) ((uint32_t)(((uint64_t)(uint32_t)(v) * (uint32_t)g_isc + 5) / 10))
static void dx_pre_d3d(const FnC *fc, uint32_t *args) {
    if (g_isc <= 10 || !g_dx_3d || !g_dx_on) return;
    if (strncmp(if_of(args[0]), "IDirect3DViewport", 17)) return;
    if ((fc->idx == 5 || fc->idx == 17) && args[1] > 0x10000 && !IsBadReadPtr((void *)(uintptr_t)args[1], 44)) {   /* SetViewport / SetViewport2 */
        static uint32_t vb[16]; uint32_t sz = M32(args[1]); if (sz < 20 || sz > 64) return; memcpy(vb, (void *)(uintptr_t)args[1], sz);
        for (int i = 1; i <= 4; i++) vb[i] = SCL(vb[i]);
        if (fc->idx == 5) { float *fv = (float *)vb; fv[5] *= (float)g_isc / 10.0f; fv[6] *= (float)g_isc / 10.0f; }
        static int nv; if (nv++ < 6) fprintf(stderr, "[resolucao] viewport %ux%u -> %ux%u\n", M32(args[1] + 12), M32(args[1] + 16), vb[3], vb[4]);
        args[1] = (uint32_t)(uintptr_t)vb;
    } else if ((fc->idx == 12 || fc->idx == 20) && args[1] > 0 && args[1] <= 16 && args[2] > 0x10000 && !IsBadReadPtr((void *)(uintptr_t)args[2], args[1] * 16)) {   /* Clear / Clear2 */
        static int32_t rb[64]; for (uint32_t i = 0; i < args[1] * 4; i++) rb[i] = (int32_t)SCL(((int32_t *)(uintptr_t)args[2])[i]);
        args[2] = (uint32_t)(uintptr_t)rb;
    }
}
static void dx_pre_blt(uint32_t *args) {   /* Blt: retangulos de destino/origem na superficie ampliada */
    if (g_isc <= 10 || !g_dx_3d) return;
    static int32_t db[4], sb[4];
    if ((args[0] == g_dx_surf || (g_dx_zb && args[0] == g_dx_zb)) && args[1] > 0x10000 && !IsBadReadPtr((void *)(uintptr_t)args[1], 16)) { for (int i = 0; i < 4; i++) db[i] = (int32_t)SCL(((int32_t *)(uintptr_t)args[1])[i]); args[1] = (uint32_t)(uintptr_t)db; }
    if (args[2] == g_dx_surf && args[2] && args[3] > 0x10000 && !IsBadReadPtr((void *)(uintptr_t)args[3], 16)) { for (int i = 0; i < 4; i++) sb[i] = (int32_t)SCL(((int32_t *)(uintptr_t)args[3])[i]); args[3] = (uint32_t)(uintptr_t)sb; }
}

/* ---- texturas ampliadas: a textura e criada com k vezes o tamanho; o jogo escreve a imagem original num buffer intermediario no Lock e, no Unlock, ela e ampliada (bicubica, com tratamento da chave de cor) para a textura real ---- */
typedef struct { uint32_t surf; int w0, h0, k; uint32_t mk[4]; uint32_t key; int haskey; uint8_t *shadow; uint32_t rptr, rpitch; } TX;
static TX g_tx[4096]; static int g_ntx; static struct { int valid, w0, h0, k; uint32_t mk[4]; } g_txp;
static TX *tx_find(uint32_t s) { if (!s) return NULL; for (int i = 0; i < g_ntx; i++) if (g_tx[i].surf == s) return &g_tx[i]; return NULL; }
static void tx_forget(uint32_t s) { for (int i = 0; i < g_ntx; i++) if (g_tx[i].surf == s) { free(g_tx[i].shadow); g_tx[i] = g_tx[--g_ntx]; return; } }
static void tx_upscale(const TX *t, const uint8_t *src, uint8_t *dst, uint32_t dpitch, const uint32_t *mk) {
    int w0 = t->w0, h0 = t->h0, k = t->k, W = w0 * k, H = h0 * k; int sh[4], mx[4]; uint32_t lowbit = 0;
    for (int c = 0; c < 4; c++) { uint32_t m = mk[c]; sh[c] = 0; mx[c] = 0; if (m) { while (!((m >> sh[c]) & 1)) sh[c]++; mx[c] = (int)(m >> sh[c]); if (!lowbit) lowbit = 1u << sh[c]; } }
    float *f = (float *)malloc((size_t)w0 * h0 * 4 * sizeof(float)); if (!f) return;
    for (int i = 0; i < w0 * h0; i++) { uint32_t p = ((const uint16_t *)src)[i]; for (int c = 0; c < 4; c++) f[i * 4 + c] = mx[c] ? (float)((p & mk[c]) >> sh[c]) / (float)mx[c] : 1.0f; }
    int *ix = (int *)malloc(sizeof(int) * 4 * (size_t)(W > H ? W : H)); float *wt = (float *)malloc(sizeof(float) * 4 * (size_t)(W > H ? W : H)); if (!ix || !wt) { free(f); free(ix); free(wt); return; }
    /* pesos Catmull-Rom por coluna (X) e por linha (Y), com repeticao nas bordas */
    int *iy = (int *)malloc(sizeof(int) * 4 * (size_t)H); float *wy = (float *)malloc(sizeof(float) * 4 * (size_t)H); if (!iy || !wy) { free(f); free(ix); free(wt); free(iy); free(wy); return; }
    for (int pass = 0; pass < 2; pass++) { int N = pass ? H : W, n0 = pass ? h0 : w0; int *I = pass ? iy : ix; float *Wt = pass ? wy : wt;
        for (int X = 0; X < N; X++) { float s = ((float)X + 0.5f) / (float)k - 0.5f; int b = (int)floorf(s); float u = s - (float)b; float u2 = u * u, u3 = u2 * u;
            Wt[X * 4] = -0.5f * u3 + u2 - 0.5f * u; Wt[X * 4 + 1] = 1.5f * u3 - 2.5f * u2 + 1.0f; Wt[X * 4 + 2] = -1.5f * u3 + 2.0f * u2 + 0.5f * u; Wt[X * 4 + 3] = 0.5f * u3 - 0.5f * u2;
            for (int j = 0; j < 4; j++) { int q = (b - 1 + j) % n0; if (q < 0) q += n0; I[X * 4 + j] = q; } } }
    for (int Y = 0; Y < H; Y++) { uint16_t *row = (uint16_t *)(dst + (size_t)Y * dpitch);
        for (int X = 0; X < W; X++) {
            int cx = (X / k), cy = (Y / k); uint16_t raw = ((const uint16_t *)src)[cy * w0 + cx]; int nearest = 0;
            if (t->haskey) { int xa = ix[X * 4 + 1], xb = ix[X * 4 + 2], ya = iy[Y * 4 + 1], yb = iy[Y * 4 + 2];
                if (((const uint16_t *)src)[ya * w0 + xa] == (uint16_t)t->key || ((const uint16_t *)src)[ya * w0 + xb] == (uint16_t)t->key || ((const uint16_t *)src)[yb * w0 + xa] == (uint16_t)t->key || ((const uint16_t *)src)[yb * w0 + xb] == (uint16_t)t->key) nearest = 1; }
            if (nearest) { row[X] = raw; continue; }
            float acc[4] = {0, 0, 0, 0};
            for (int j = 0; j < 4; j++) { float wyj = wy[Y * 4 + j]; const float *fr = f + (size_t)iy[Y * 4 + j] * w0 * 4; for (int i = 0; i < 4; i++) { float wv = wyj * wt[X * 4 + i]; const float *px = fr + ix[X * 4 + i] * 4; acc[0] += wv * px[0]; acc[1] += wv * px[1]; acc[2] += wv * px[2]; acc[3] += wv * px[3]; } }
            uint32_t o = 0; for (int c = 0; c < 4; c++) if (mx[c]) { float v = acc[c]; if (v < 0) v = 0; if (v > 1) v = 1; o |= ((uint32_t)(v * (float)mx[c] + 0.5f) << sh[c]) & mk[c]; }
            if (t->haskey && (uint16_t)o == (uint16_t)t->key) o ^= lowbit;
            row[X] = (uint16_t)o; } }
    free(f); free(ix); free(wt); free(iy); free(wy);
}
static int tx_pre(const FnC *fc, uint32_t *args, uint32_t *r, uint32_t *popped) {
    if (!fc || fc->d3d) return 0;
    if (fc->idx == 6 && g_opt_tex && is_dd(args[0]) && args[1] > 0x10000 && !IsBadReadPtr((void *)(uintptr_t)args[1], 112)) {   /* CreateSurface de textura 16 bits */
        uint32_t d = args[1], fl = M32(d + 4), caps = M32(d + 104); g_txp.valid = 0;
        if ((caps & 0x1000) && !(caps & (0x200 | 0x20000 | 0x4)) && (fl & 6) == 6 && (fl & 0x1000) && !(fl & 0x20000) && M32(d + 84) == 16 && M32(d + 88) && M32(d + 92)) {
            int k = g_opt_tex == 1 ? 2 : 4, w0 = (int)M32(d + 12), h0 = (int)M32(d + 8);
            if (w0 >= 4 && h0 >= 4 && (w0 > h0 ? w0 : h0) * k <= 1024) { g_txp.valid = 1; g_txp.w0 = w0; g_txp.h0 = h0; g_txp.k = k; for (int c = 0; c < 4; c++) g_txp.mk[c] = M32(d + 88 + 4 * c); M32(d + 12) = (uint32_t)(w0 * k); M32(d + 8) = (uint32_t)(h0 * k); } }
        return 0;
    }
    if (g_ntx == 0) return 0;
    if (fc->idx == 29 && args[2] > 0x10000 && !IsBadReadPtr((void *)(uintptr_t)args[2], 8)) { TX *t = tx_find(args[0]); if (t && (args[1] & 8)) { t->key = M32(args[2]); t->haskey = 1; } return 0; }
    if (fc->idx == 25 && args[2] > 0x10000 && !IsBadReadPtr((void *)(uintptr_t)args[2], 124)) {   /* Lock: o jogo recebe um buffer do tamanho original */
        TX *t = tx_find(args[0]); if (!t) return 0;
        uint32_t rr = com_call(args[0], 25, args[1], args[2], args[3], args[4]); *r = rr; *popped = 20; if (rr != 0) return 1;
        uint32_t d = args[2];
        if ((int)M32(d + 12) != t->w0 * t->k || (int)M32(d + 8) != t->h0 * t->k || M32(d + 84) != 16) { fprintf(stderr, "[texturas] entrada antiga descartada (superficie %x mudou)\n", t->surf); tx_forget(t->surf); return 1; }   /* o endereco foi reaproveitado por outro objeto */
        t->rptr = M32(d + 36); t->rpitch = M32(d + 16);
        if (!t->shadow) t->shadow = (uint8_t *)calloc((size_t)t->w0 * t->h0, 2);
        if (!t->shadow || !t->rptr) { M32(d + 8) = (uint32_t)(t->h0 * t->k); return 1; }
        M32(d + 36) = (uint32_t)(uintptr_t)t->shadow; M32(d + 16) = (uint32_t)(t->w0 * 2); M32(d + 8) = (uint32_t)t->h0; M32(d + 12) = (uint32_t)t->w0;
        return 1;
    }
    if (fc->idx == 32) {   /* Unlock: amplia o buffer do jogo para a textura real */
        TX *t = tx_find(args[0]); if (!t || !t->shadow || !t->rptr) return 0;
        tx_upscale(t, t->shadow, (uint8_t *)(uintptr_t)t->rptr, t->rpitch, t->mk);
        t->rptr = 0;
        *r = com_call(args[0], 32, args[1], 0, 0, 0); *popped = 8;
        { static int nn; if (nn++ < 3) fprintf(stderr, "[texturas] textura %dx%d ampliada %dx para %dx%d\n", t->w0, t->h0, t->k, t->w0 * t->k, t->h0 * t->k); }
        return 1;
    }
    return 0;
}
static void tx_post(const FnC *fc, const uint32_t *args, uint32_t r) {
    if (fc && !fc->d3d && fc->idx == 6 && r == 0 && g_ntx && args[2] > 0x10000 && !IsBadReadPtr((void *)(uintptr_t)args[2], 4)) tx_forget(M32(args[2]));   /* objeto novo neste endereco: a entrada antiga (se houver) e lixo */
    if (!fc || fc->d3d || fc->idx != 6 || !g_txp.valid) return;
    g_txp.valid = 0; uint32_t d = args[1];
    if (r != 0) { M32(d + 12) = (uint32_t)g_txp.w0; M32(d + 8) = (uint32_t)g_txp.h0; return; }
    uint32_t o = M32(args[2]); if (o < 0x10000 || g_ntx >= 4096) return;
    TX *t = &g_tx[g_ntx++]; memset(t, 0, sizeof *t); t->surf = o; t->w0 = g_txp.w0; t->h0 = g_txp.h0; t->k = g_txp.k; memcpy(t->mk, g_txp.mk, sizeof t->mk);
    static int first; if (!first) { first = 1; WritePrivateProfileStringA("OPCOES", "tex_estado", "iniciando", g_opt_path); fprintf(stderr, "[texturas] ampliacao ativa (%dx)\n", g_txp.k); }
}
static int dx_pre(const FnC *fc, uint32_t *args, uint32_t *r, uint32_t *popped) {
    if (tx_pre(fc, args, r, popped)) return 1;
    if (fc && fc->d3d) { dx_pre_d3d(fc, args); return 0; }
    if (!fc) return 0;
    if (fc->idx == 20 && is_dd(args[0]) && args[1] > 0x10000 && IsWindow((HWND)(uintptr_t)args[1])) {            /* SetCooperativeLevel */
        if (g_opt_dx && !g_dx_on) { static int tried; if (!tried) { tried = 1; dx_try_init((HWND)(uintptr_t)args[1]); } }
        if (g_dx_on && (args[2] & 0x11)) { fprintf(stderr, "[dx11] SetCooperativeLevel 0x%x -> normal\n", args[2]); args[2] = 0x8; }
        return 0;
    }
    if (!g_dx_on) return 0;
    if (fc->idx == 21 && is_dd(args[0])) {                                                                        /* SetDisplayMode: so anota */
        g_dx_w = (int)args[1]; g_dx_h = (int)args[2]; g_dx_bpp = (int)args[3];
        fprintf(stderr, "[dx11] SetDisplayMode %dx%d %d bits (simulado)\n", g_dx_w, g_dx_h, g_dx_bpp);
        *r = 0; *popped = strcmp(if_of(args[0]), "IDirectDraw") == 0 ? 16 : 24; return 1;
    }
    if (fc->idx == 5 && is_dd(args[0])) { dx_pal_set(0, 256, args[2]); return 0; }                                /* CreatePalette(flags, entradas, out) */
    if (fc->idx == 6 && !strcmp(if_of(args[0]), "IDirectDrawPalette")) { dx_pal_set(args[2], args[3], args[4]); return 0; }   /* SetEntries(flags, start, count, entradas) */
    if (fc->idx == 6 && is_dd(args[0]) && args[1] > 0x10000 && !IsBadReadPtr((void *)(uintptr_t)args[1], 112)) {  /* CreateSurface: a superficie primaria vira uma superficie comum */
        uint32_t d = args[1]; uint32_t fl = M32(d + 4), caps = M32(d + 104);
        if (g_dx_bpp == 8 && (fl & 1) && !(fl & 0x1000) && !(caps & (0x200 | 0x2000 | 0x1000 | 0x20000 | 0x4))) {   /* offscreen sem formato: com o modo simulado ela viria no formato do Windows; forca 8 bits como no modo original */
            M32(d + 4) = fl | 0x1000; M32(d + 72) = 32; M32(d + 76) = 0x60; M32(d + 80) = 0; M32(d + 84) = 8; M32(d + 88) = M32(d + 92) = M32(d + 96) = M32(d + 100) = 0;
            static int no; if (no++ < 4) fprintf(stderr, "[dx11] superficie fora da tela %ux%u forcada para 8 bits\n", M32(d + 12), M32(d + 8));
        }
        if (g_isc > 10 && g_dx_3d && (caps & 0x20000) && (fl & 6) == 6) { M32(d + 8) = SCL(M32(d + 8)); M32(d + 12) = SCL(M32(d + 12)); fprintf(stderr, "[resolucao] buffer de profundidade %ux%u\n", M32(d + 12), M32(d + 8)); }
        if ((fl & 1) && (caps & 0x200)) {
            int has3d = (caps & 0x2000) != 0; g_dx_prim_pending = 1; g_dx_3d = has3d;
            g_isc = (has3d && g_opt_res > 0 && g_opt_res < 6) ? RES_TAB[g_opt_res] : 10; if (has3d) fprintf(stderr, "[resolucao] opcao atual=%d (0 = original)\n", g_opt_res);
            if (g_isc > 10) { dx_resst("iniciando"); fprintf(stderr, "[resolucao] 3D em %d.%dx: superficie %ux%u\n", g_isc / 10, g_isc % 10, SCL(g_dx_w), SCL(g_dx_h)); }
            M32(d + 4) = 0x1 | 0x2 | 0x4 | 0x1000; M32(d + 8) = SCL(g_dx_h); M32(d + 12) = SCL(g_dx_w); M32(d + 20) = 0; M32(d + 24) = 0;
            M32(d + 72) = 32;
            if (g_dx_bpp == 8) { M32(d + 76) = 0x60; M32(d + 80) = 0; M32(d + 84) = 8; M32(d + 88) = M32(d + 92) = M32(d + 96) = M32(d + 100) = 0; }
            else if (g_dx_bpp == 16) { M32(d + 76) = 0x40; M32(d + 80) = 0; M32(d + 84) = 16; M32(d + 88) = 0xf800; M32(d + 92) = 0x7e0; M32(d + 96) = 0x1f; M32(d + 100) = 0; }
            else { M32(d + 76) = 0x40; M32(d + 80) = 0; M32(d + 84) = 32; M32(d + 88) = 0xff0000; M32(d + 92) = 0xff00; M32(d + 96) = 0xff; M32(d + 100) = 0; }
            M32(d + 104) = 0x40 | (has3d ? (0x2000 | 0x4000) : 0x800);
            fprintf(stderr, "[dx11] superficie primaria trocada por superficie comum %dx%d %d bits (3D=%d)\n", g_dx_w, g_dx_h, g_dx_bpp, has3d);
        }
        return 0;
    }
    if (fc->idx == 12 && g_dx_surf && args[0] == g_dx_surf && args[1] > 0x10000 && args[2] > 0x10000 && !IsBadReadPtr((void *)(uintptr_t)args[1], 4) && (M32(args[1]) & 0x4)) {   /* GetAttachedSurface(BACKBUFFER) -> a propria superficie */
        M32(args[2]) = g_dx_surf; com_call(g_dx_surf, 1, 0, 0, 0, 0); *r = 0; *popped = 12; return 1;
    }
    if (fc->idx == 5) dx_pre_blt(args);
    if (fc->idx == 5 && g_dx_3d && g_dx_surf && args[0] == g_dx_surf && (args[4] & 0x8000) && !g_snap_valid && g_frame_draws >= 40) dx_snap();   /* primeira letra/sprite depois da cena 3D */
    if (fc->idx == 5 && g_dx_surf && args[0] == g_dx_surf && (args[4] & 0x20000)) { args[4] &= ~0x20000u; args[5] = 0; }   /* Blt com ROP: o DirectDraw devolve E_NOTIMPL na superficie comum; vira copia simples */
    if (fc->idx == 11 && g_dx_surf && args[0] == g_dx_surf) { dx_present(1); *r = 0; *popped = 12; return 1; }       /* Flip */
    if (fc->idx == 18 && g_dx_surf && args[0] == g_dx_surf) { *r = 0; *popped = 8; return 1; }                          /* GetFlipStatus */
    return 0;
}
/* o DirectDraw recusa (E_NOTIMPL) alguns Blt na superficie comum: faz a copia/preenchimento aqui */
typedef struct { uint8_t *p; uint32_t pitch, w, h, bytes; } DxLock;
static int dx_lock(uint32_t surf, DxLock *L) {
    uint8_t d[128]; memset(d, 0, sizeof d); *(uint32_t *)d = 124;
    if (com_call(surf, 25, 0, (uint32_t)(uintptr_t)d, 0x11, 0) != 0) return 0;
    L->h = *(uint32_t *)(d + 8); L->w = *(uint32_t *)(d + 12); L->pitch = *(uint32_t *)(d + 16); uint32_t bpp = *(uint32_t *)(d + 84); L->p = (uint8_t *)(uintptr_t)*(uint32_t *)(d + 36); L->bytes = bpp / 8;
    if (!L->p || !L->pitch || !L->w || !L->h || !L->bytes || L->bytes > 4) { com_call(surf, 32, 0, 0, 0, 0); return 0; }
    return 1;
}
static int dx_soft_blt(const uint32_t *args) {
    uint32_t fl = args[4]; static int sd; int sl_ = sd++ < 6;
    if (fl & 0x8000) { if (sl_) fprintf(stderr, "[dx11] diag soft: colorkey flags=0x%x\n", fl); return 0; }
    if (!(fl & 0x400) && (!args[2] || args[2] == g_dx_surf)) { if (sl_) fprintf(stderr, "[dx11] diag soft: sem origem flags=0x%x src=%x\n", fl, args[2]); return 0; }
    DxLock D; if (!dx_lock(g_dx_surf, &D)) { if (sl_) fprintf(stderr, "[dx11] diag soft: Lock do destino falhou flags=0x%x\n", fl); return 0; }
    int dl = 0, dt = 0, dr = (int)D.w, db = (int)D.h;
    if (args[1] > 0x10000 && !IsBadReadPtr((void *)(uintptr_t)args[1], 16)) { const int32_t *q = (const int32_t *)(uintptr_t)args[1]; dl = q[0]; dt = q[1]; dr = q[2]; db = q[3]; }
    int ok = 0;
    if (fl & 0x400) {
        uint32_t c = (args[5] > 0x10000 && !IsBadReadPtr((void *)(uintptr_t)args[5], 100)) ? M32(args[5] + 80) : 0;
        int x0 = dl < 0 ? 0 : dl, y0 = dt < 0 ? 0 : dt, x1 = dr > (int)D.w ? (int)D.w : dr, y1 = db > (int)D.h ? (int)D.h : db;
        for (int y = y0; y < y1; y++) { uint8_t *row = D.p + (size_t)y * D.pitch; for (int x = x0; x < x1; x++) { if (D.bytes == 1) row[x] = (uint8_t)c; else if (D.bytes == 2) ((uint16_t *)row)[x] = (uint16_t)c; else ((uint32_t *)row)[x] = c; } }
        ok = 1;
    } else {
        DxLock S;
        if (!dx_lock(args[2], &S)) { if (sl_) fprintf(stderr, "[dx11] diag soft: Lock da origem %s falhou\n", if_of(args[2])); }
        else {
            int sl = 0, st = 0, sr = (int)S.w, sb = (int)S.h;
            if (args[3] > 0x10000 && !IsBadReadPtr((void *)(uintptr_t)args[3], 16)) { const int32_t *q = (const int32_t *)(uintptr_t)args[3]; sl = q[0]; st = q[1]; sr = q[2]; sb = q[3]; }
            int w = sr - sl, h = sb - st; if (dr - dl < w) w = dr - dl; if (db - dt < h) h = db - dt;
            if (sl_) fprintf(stderr, "[dx11] diag soft: dest %dx%d b=%u origem %ux%u b=%u rect src %d,%d,%d,%d dst %d,%d,%d,%d\n", D.w, D.h, D.bytes, S.w, S.h, S.bytes, sl, st, sr, sb, dl, dt, dr, db);
            if (S.bytes == D.bytes && w > 0 && h > 0 && sl >= 0 && st >= 0 && dl >= 0 && dt >= 0 && sl + w <= (int)S.w && st + h <= (int)S.h && dl + w <= (int)D.w && dt + h <= (int)D.h) {
                for (int y = 0; y < h; y++) memcpy(D.p + (size_t)(dt + y) * D.pitch + (size_t)dl * D.bytes, S.p + (size_t)(st + y) * S.pitch + (size_t)sl * S.bytes, (size_t)w * D.bytes);
                ok = 1;
            }
            com_call(args[2], 32, 0, 0, 0, 0);
        }
    }
    com_call(g_dx_surf, 32, 0, 0, 0, 0);
    if (!ok && sl_) fprintf(stderr, "[dx11] diag soft: nao copiou flags=0x%x\n", fl);
    return ok;
}
static uint32_t dx_post(const FnC *fc, const uint32_t *args, uint32_t r) {
    tx_post(fc, args, r);
    if (!g_dx_on || !fc || fc->d3d) return r;
    if (fc->idx == 6 && is_dd(args[0]) && r == 0 && args[1] > 0x10000 && args[2] > 0x10000 && !IsBadReadPtr((void *)(uintptr_t)args[1], 112) && (M32(args[1] + 104) & 0x20000)) g_dx_zb = M32(args[2]);
    if (g_dx_prim_pending && fc->idx == 6 && is_dd(args[0])) {
        g_dx_prim_pending = 0;
        if (r != 0 && g_isc > 10) { uint32_t d = args[1]; fprintf(stderr, "[resolucao] a superficie ampliada nao foi criada (0x%x): voltando para o original\n", r); g_isc = 10; dx_resst("falhou"); M32(d + 8) = (uint32_t)g_dx_h; M32(d + 12) = (uint32_t)g_dx_w; r = com_call(args[0], 6, d, args[2], args[3], 0); }
        if (r != 0 && g_dx_3d) { uint32_t d = args[1]; M32(d + 104) = 0x40 | 0x2000; r = com_call(args[0], 6, d, args[2], args[3], 0); fprintf(stderr, "[dx11] nova tentativa sem memoria de video fixa: 0x%x\n", r); }
        if (r == 0) { uint32_t o = M32(args[2]); if (o > 0x10000) { g_dx_surf = o; fprintf(stderr, "[dx11] superficie do jogo = %x\n", o); } }
        else fprintf(stderr, "[dx11] CreateSurface da superficie primaria falhou 0x%x\n", r);
        return r;
    }
    if (fc->idx == 5 && g_dx_surf && args[0] == g_dx_surf) { static int nb; if (g_dx_nfr == 0 && nb++ < 8) fprintf(stderr, "[dx11] diag Blt na superficie do jogo: r=0x%x flags=0x%x src=%x 3d=%d\n", r, args[4], args[2], g_dx_3d); }
    if (fc->idx == 5 && !g_dx_3d && g_dx_surf && args[0] == g_dx_surf && r != 0 && dx_soft_blt(args)) { static int ns; if (ns++ == 0) fprintf(stderr, "[dx11] Blt recusado (0x%x): copia feita pelo programa\n", r); r = 0; }
    if (fc->idx == 5 && !g_dx_3d && g_dx_surf && args[0] == g_dx_surf && r == 0) dx_present(0);       /* Blt para a "tela" (so nos menus) */
    return r;
}
/* camera pelo mouse (experimental): o movimento do mouse vira toques proporcionais nas teclas de camera do jogo (Del/PgDn = horizontal, Home/End = vertical) enviados como teclas de verdade */
uint32_t mc_key(int vk, short real) { (void)vk; return (uint32_t)(int)real; }
static void mc_send(int vk, int sc, int down) { INPUT in; memset(&in, 0, sizeof in); in.type = INPUT_KEYBOARD; in.ki.wVk = (WORD)vk; in.ki.wScan = (WORD)sc; in.ki.dwFlags = KEYEVENTF_EXTENDEDKEY | (down ? 0 : KEYEVENTF_KEYUP); SendInput(1, &in, sizeof in); }
static DWORD WINAPI mc_thread(LPVOID unused) {
    (void)unused;
    static const int VKS[4] = {0x2E, 0x22, 0x24, 0x23}; static const int SCS[4] = {0x53, 0x51, 0x47, 0x4F};   /* Del PgDn Home End */
    int down[4] = {0, 0, 0, 0}, armed = 0, nlog = 0; double acc[2] = {0, 0};
    for (;;) {
        Sleep(8);
        int mode = g_opt_mcam; HWND hw = g_gamewnd;
        int act = mode && hw && IsWindow(hw) && GetForegroundWindow() == hw && !g_panel_vis && !g_overlay && (g_have3d || g_dx_3d);
        if (act && mode == 1) act = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;
        int want[4] = {0, 0, 0, 0};
        if (act) {
            RECT cr; POINT c, p; GetClientRect(hw, &cr); c.x = (cr.left + cr.right) / 2; c.y = (cr.top + cr.bottom) / 2; ClientToScreen(hw, &c); GetCursorPos(&p);
            if (!armed) { armed = 1; SetCursorPos(c.x, c.y); acc[0] = acc[1] = 0; }
            else {
                int dx = p.x - c.x, dy = p.y - c.y; if (dx || dy) SetCursorPos(c.x, c.y);
                if (g_opt_mc_ih) dx = -dx; if (g_opt_mc_iv) dy = -dy;
                int h0 = g_opt_mc_sw ? 2 : 0, v0 = g_opt_mc_sw ? 0 : 2;     /* horizontal: Del(esq) PgDn(dir); vertical: Home(cima) End(baixo); trocar eixos inverte os pares */
                static const double TV[4] = {4.0, 2.5, 1.5, 1.0}; const double T = TV[g_opt_mcv & 3];                                      /* pixels por toque de 8 ms: movimento lento = toques espacados, rapido = tecla quase sempre pressionada */
                acc[0] += dx; acc[1] += dy;
                for (int ax = 0; ax < 2; ax++) {
                    int base = ax == 0 ? h0 : v0;
                    if (acc[ax] >= T) { want[base + 1] = 1; acc[ax] -= T; } else if (acc[ax] <= -T) { want[base] = 1; acc[ax] += T; } else acc[ax] *= 0.6;
                    if (acc[ax] > 6 * T) acc[ax] = 6 * T; if (acc[ax] < -6 * T) acc[ax] = -6 * T;
                }
            }
        } else armed = 0;
        { static int ls = -1; int st = (mode ? 1 : 0) | ((hw && GetForegroundWindow() == hw) ? 2 : 0) | (g_panel_vis ? 4 : 0) | (g_overlay ? 8 : 0) | (g_have3d ? 16 : 0) | (g_dx_3d ? 32 : 0) | (act ? 64 : 0); static int nl; if (mode && st != ls && nl++ < 40) { ls = st; fprintf(stderr, "[camera] estado: modo=%d janela_ativa=%d painel=%d menu_f=%d 3d=%d 3d_dx=%d ativo=%d\n", mode, (st >> 1) & 1, (st >> 2) & 1, (st >> 3) & 1, (st >> 4) & 1, (st >> 5) & 1, (st >> 6) & 1); } }
        { static int hold[4]; for (int i = 0; i < 4; i++) { if (down[i]) { hold[i]++; if (!want[i] && hold[i] < 4) want[i] = 1; } else hold[i] = 0; if (down[i] && want[i] && (hold[i] % (g_opt_mcv >= 2 ? 1 : 2)) == 0) mc_send(VKS[i], SCS[i], 1); } }   /* tecla segurada >= 32 ms e repetida (como o auto-repeat do teclado): o jogo pode ler por mensagem ou por estado */
        for (int i = 0; i < 4; i++) if (want[i] != down[i]) { mc_send(VKS[i], SCS[i], want[i]); down[i] = want[i]; if (nlog < 12 && want[i]) { nlog++; fprintf(stderr, "[camera] tecla enviada: %s\n", i == 0 ? "Del" : i == 1 ? "PgDn" : i == 2 ? "Home" : "End"); } }
    }
}
void mc_start(void) { CreateThread(NULL, 0, mc_thread, NULL, 0, NULL); }
/* ------------------------------------------------------------ mapa de uso do DirectDraw/Direct3D (para o futuro renderizador DX11) */
typedef struct { uint32_t d1; uint16_t d2, d3; uint8_t d4[8]; const char *nm; } GuidN;
static const GuidN k_guids[] = {
    {0x6C14DB80, 0xA733, 0x11CE, {0xA5,0x21,0x00,0x20,0xAF,0x0B,0xE5,0x60}, "IDirectDraw"},
    {0xB3A6F3E0, 0x2B43, 0x11CF, {0xA2,0xDE,0x00,0xAA,0x00,0xB9,0x33,0x56}, "IDirectDraw2"},
    {0x9C59509A, 0x39BD, 0x11D1, {0x8C,0x4A,0x00,0xC0,0x4F,0xD9,0x30,0xC5}, "IDirectDraw4"},
    {0x6C14DB81, 0xA733, 0x11CE, {0xA5,0x21,0x00,0x20,0xAF,0x0B,0xE5,0x60}, "IDirectDrawSurface"},
    {0x57805885, 0x6EEC, 0x11CF, {0x94,0x41,0xA8,0x23,0x03,0xC1,0x0E,0x27}, "IDirectDrawSurface2"},
    {0xDA044E00, 0x69B2, 0x11D0, {0xA1,0xD5,0x00,0xAA,0x00,0xB8,0xDF,0xBB}, "IDirectDrawSurface3"},
    {0x0B2B8630, 0xAD35, 0x11D0, {0x8E,0xA6,0x00,0x60,0x97,0x97,0xEA,0x5B}, "IDirectDrawSurface4"},
    {0x3BBA0080, 0x2421, 0x11CF, {0xA3,0x1A,0x00,0xAA,0x00,0xB9,0x33,0x56}, "IDirect3D"},
    {0x6AAE1EC1, 0x662A, 0x11D0, {0x88,0x9D,0x00,0xAA,0x00,0xBB,0xB7,0x6A}, "IDirect3D2"},
    {0xBB223240, 0xE72B, 0x11D0, {0xA9,0xB4,0x00,0xAA,0x00,0xC0,0x99,0x3E}, "IDirect3D3"},
    {0x2CDCD9E0, 0x25A0, 0x11CF, {0xA3,0x1A,0x00,0xAA,0x00,0xB9,0x33,0x56}, "IDirect3DTexture"},
    {0x93281502, 0x8CF8, 0x11D0, {0x89,0xAB,0x00,0xC0,0x4F,0xD9,0xCF,0xE0}, "IDirect3DTexture2"},
    {0xB0AB3B60, 0x33D7, 0x11D1, {0xA9,0x81,0x00,0xC0,0x4F,0xD7,0xB1,0x74}, "IDirect3DDevice3"},
    {0x93281501, 0x8CF8, 0x11D0, {0x89,0xAB,0x00,0xC0,0x4F,0xD9,0xCF,0xE0}, "IDirect3DDevice2"},
};
static const char *guid_name(uint32_t p, char *buf, size_t n) {
    if (p < 0x10000 || IsBadReadPtr((void *)(uintptr_t)p, 16)) return "?";
    for (size_t i = 0; i < sizeof k_guids / sizeof k_guids[0]; i++) if (!memcmp((void *)(uintptr_t)p, &k_guids[i], 16)) return k_guids[i].nm;
    const uint8_t *g = (const uint8_t *)(uintptr_t)p;
    snprintf(buf, n, "GUID{%08x-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x}", *(const uint32_t *)g, *(const uint16_t *)(g + 4), *(const uint16_t *)(g + 6), g[8], g[9], g[10], g[11], g[12], g[13], g[14], g[15]);
    return buf;
}
static struct { uint32_t vt; char nm[48]; } g_ifn[256]; static int g_nifn;
static const char *if_of(uint32_t obj) {
    if (obj < 0x10000 || IsBadReadPtr((void *)(uintptr_t)obj, 4)) return "?";
    uint32_t vt = M32(obj);
    for (int i = 0; i < g_nifn; i++) if (g_ifn[i].vt == vt) return g_ifn[i].nm;
    return "?";
}
static void if_set(uint32_t outp, const char *nm) {
    if (outp < 0x10000 || IsBadReadPtr((void *)(uintptr_t)outp, 4)) return;
    uint32_t obj = M32(outp); if (obj < 0x10000 || IsBadReadPtr((void *)(uintptr_t)obj, 4)) return;
    uint32_t vt = M32(obj);
    for (int i = 0; i < g_nifn; i++) if (g_ifn[i].vt == vt) { if (!strcmp(g_ifn[i].nm, "?") ) snprintf(g_ifn[i].nm, sizeof g_ifn[i].nm, "%s", nm); return; }
    if (g_nifn < 256) { g_ifn[g_nifn].vt = vt; snprintf(g_ifn[g_nifn].nm, sizeof g_ifn[g_nifn].nm, "%s", nm); g_nifn++; fprintf(stderr, "[api] objeto novo: %s (vtable %x)\n", nm, vt); if (!strcmp(nm, "IDirect3DDevice3")) g_have3d = 1; }
}
static const char *const N_UNK[] = {"QueryInterface", "AddRef", "Release"};
static const char *const N_DD[] = {"Compact", "CreateClipper", "CreatePalette", "CreateSurface", "DuplicateSurface", "EnumDisplayModes", "EnumSurfaces", "FlipToGDISurface", "GetCaps", "GetDisplayMode", "GetFourCCCodes", "GetGDISurface", "GetMonitorFrequency", "GetScanLine", "GetVerticalBlankStatus", "Initialize", "RestoreDisplayMode", "SetCooperativeLevel", "SetDisplayMode", "WaitForVerticalBlank", "GetAvailableVidMem", "GetSurfaceFromDC", "RestoreAllSurfaces", "TestCooperativeLevel", "GetDeviceIdentifier"};
static const char *const N_DS[] = {"AddAttachedSurface", "AddOverlayDirtyRect", "Blt", "BltBatch", "BltFast", "DeleteAttachedSurface", "EnumAttachedSurfaces", "EnumOverlayZOrders", "Flip", "GetAttachedSurface", "GetBltStatus", "GetCaps", "GetClipper", "GetColorKey", "GetDC", "GetFlipStatus", "GetOverlayPosition", "GetPalette", "GetPixelFormat", "GetSurfaceDesc", "Initialize", "IsLost", "Lock", "ReleaseDC", "Restore", "SetClipper", "SetColorKey", "SetOverlayPosition", "SetPalette", "Unlock", "UpdateOverlay", "UpdateOverlayDisplay", "UpdateOverlayZOrder", "GetDDInterface", "PageLock", "PageUnlock", "SetSurfaceDesc"};
static const char *const N_D3[] = {"EnumDevices", "CreateLight", "CreateMaterial", "CreateViewport", "FindDevice", "CreateDevice", "CreateVertexBuffer", "EnumZBufferFormats", "EvictManagedTextures"};
static const char *const N_DV[] = {"GetCaps", "GetStats", "AddViewport", "DeleteViewport", "NextViewport", "EnumTextureFormats", "BeginScene", "EndScene", "GetDirect3D", "SetCurrentViewport", "GetCurrentViewport", "SetRenderTarget", "GetRenderTarget", "Begin", "BeginIndexed", "Vertex", "Index", "End", "GetRenderState", "SetRenderState", "GetLightState", "SetLightState", "SetTransform", "GetTransform", "MultiplyTransform", "DrawPrimitive", "DrawIndexedPrimitive", "SetClipStatus", "GetClipStatus", "DrawPrimitiveStrided", "DrawIndexedPrimitiveStrided", "DrawPrimitiveVB", "DrawIndexedPrimitiveVB", "ComputeSphereVisibility", "GetTexture", "SetTexture", "GetTextureStageState", "SetTextureStageState", "ValidateDevice"};
static const char *const N_VP[] = {"Initialize", "GetViewport", "SetViewport", "TransformVertices", "LightElements", "SetBackground", "GetBackground", "SetBackgroundDepth", "GetBackgroundDepth", "Clear", "AddLight", "DeleteLight", "NextLight", "GetViewport2", "SetViewport2", "SetBackgroundDepth2", "GetBackgroundDepth2", "Clear2"};
static const char *const N_TX[] = {"GetHandle", "PaletteChanged", "Load"};
static const char *const N_MT[] = {"SetMaterial", "GetMaterial", "GetHandle"};
static const char *const N_PL[] = {"GetCaps", "GetEntries", "Initialize", "SetEntries"};
#define NAMES(arr) (sizeof(arr) / sizeof((arr)[0]))
static const char *api_method(const char *ifn, int idx) {
    if (idx < 0) return "?";
    if (idx < 3) return N_UNK[idx];
    const char *const *t = NULL; size_t n = 0; int i = idx - 3;
    if (!strncmp(ifn, "IDirectDrawSurface", 18)) { t = N_DS; n = NAMES(N_DS); }
    else if (!strncmp(ifn, "IDirectDrawPalette", 18)) { t = N_PL; n = NAMES(N_PL); }
    else if (!strncmp(ifn, "IDirectDraw", 11)) { t = N_DD; n = NAMES(N_DD); }
    else if (!strncmp(ifn, "IDirect3DDevice", 15)) { t = N_DV; n = NAMES(N_DV); }
    else if (!strncmp(ifn, "IDirect3DViewport", 17)) { t = N_VP; n = NAMES(N_VP); }
    else if (!strncmp(ifn, "IDirect3DTexture", 16)) { t = N_TX; n = NAMES(N_TX); }
    else if (!strncmp(ifn, "IDirect3DMaterial", 17)) { t = N_MT; n = NAMES(N_MT); }
    else if (!strncmp(ifn, "IDirect3D", 9)) { t = N_D3; n = NAMES(N_D3); }
    if (t && (size_t)i < n) return t[i];
    return "?";
}
typedef struct { uint32_t vt; int idx; uint32_t n; } ApiU;
static ApiU g_au[2048]; static int g_nau; static unsigned long long g_au_last;
static void api_summary(void) {
    fprintf(stderr, "[api-uso] interface.metodo [indice]: chamadas\n");
    for (int i = 0; i < g_nau; i++) {
        const char *in = "?"; for (int k = 0; k < g_nifn; k++) if (g_ifn[k].vt == g_au[i].vt) in = g_ifn[k].nm;
        fprintf(stderr, "  %s.%s [%d]: %u\n", in, api_method(in, g_au[i].idx), g_au[i].idx, g_au[i].n);
    }
    fflush(stderr);
}
/* antes da chamada: conta e registra a primeira vez de cada (vtable, metodo) com exemplo de argumentos */
static void api_pre(uint32_t self, int idx, const uint32_t *a, const char *nm) {
    if (idx < 0 || self < 0x10000 || IsBadReadPtr((void *)(uintptr_t)self, 4)) return;
    uint32_t vt = M32(self);
    for (int i = 0; i < g_nau; i++) if (g_au[i].vt == vt && g_au[i].idx == idx) { g_au[i].n++; return; }
    if (g_nau >= 2048) return;
    g_au[g_nau].vt = vt; g_au[g_nau].idx = idx; g_au[g_nau].n = 1; g_nau++;
    const char *in = if_of(self);
    fprintf(stderr, "[api] novo: %s.%s [%d] (%s) args=%x %x %x %x %x %x %x\n", in, api_method(in, idx), idx, nm, a[1], a[2], a[3], a[4], a[5], a[6], a[7]);
}
/* depois da chamada: descobre o tipo dos objetos devolvidos */
static void api_post(uint32_t self, int idx, const uint32_t *a, const char *nm, uint32_t r) {
    char gb[80];
    if (r != 0) { if (idx >= 0 && idx <= 2) return; }
    if (!strncmp(nm, "DirectDrawCreate", 16)) { if (r == 0) if_set(a[1], !strcmp(nm, "DirectDrawCreateEx") ? "IDirectDraw7" : "IDirectDraw"); return; }
    if (idx < 0 || r != 0) return;
    const char *in = if_of(self);
    if (idx == 0) { if_set(a[2], guid_name(a[1], gb, sizeof gb)); return; }
    if (!strncmp(in, "IDirectDraw", 11) && strncmp(in, "IDirectDrawSurface", 18) && strncmp(in, "IDirectDrawPalette", 18)) {
        if (idx == 6) if_set(a[2], !strcmp(in, "IDirectDraw4") ? "IDirectDrawSurface4" : "IDirectDrawSurface");
        else if (idx == 5) if_set(a[3], "IDirectDrawPalette");
        else if (idx == 4) if_set(a[2], "IDirectDrawClipper");
    } else if (!strncmp(in, "IDirectDrawSurface", 18)) {
        if (idx == 12) if_set(a[2], in);
    } else if (!strncmp(in, "IDirect3D", 9) && strncmp(in, "IDirect3DDevice", 15) && strncmp(in, "IDirect3DViewport", 17) && strncmp(in, "IDirect3DTexture", 16) && strncmp(in, "IDirect3DMaterial", 17)) {
        if (idx == 8) if_set(a[3], !strcmp(in, "IDirect3D3") ? "IDirect3DDevice3" : "IDirect3DDevice2");
        else if (idx == 6) if_set(a[1], "IDirect3DViewport3");
        else if (idx == 5) if_set(a[1], "IDirect3DMaterial3");
    }
}
static inline int idx_is_release(const FnC *f) { return f->idx == 2; }
static void host_generic(uint32_t fn, const char *nm) {
    uint32_t args[16], popped = 0, sp0 = esp.u32;
    for (int i = 0; i < 16; i++) { args[i] = M32(sp0 + 4 + 4 * i); if (args[i] >= IMAGE_BASE && args[i] < 0x600000u && is_guest_fn(args[i])) args[i] = cb_thunk(args[i]); }
    if (!strncmp(nm, "DirectInputCreate", 17) && args[0] == IMAGE_BASE) args[0] = (uint32_t)(uintptr_t)GetModuleHandleA(NULL);   /* hInstance do guest -> do host */
    if (g_dgv) { uint32_t r = host_call_raw(fn, args, &popped); esp.u32 = sp0; eax.u32 = r; RET(popped); return; }
    log_desc("chamada", args[1]);
    FnC *fc = fn_info(fn, args[0]);
    if (fc && g_api) { api_pre(args[0], fc->idx, args, nm); if ((++g_api_n & 0xfffff) == 0) { unsigned long long t = prof_now(); if (t - g_au_last > 30 * g_prof_freq) { g_au_last = t; api_summary(); } } }
    if (fc && fc->d3d) {
        if (fc->idx == 38 && args[1] == 0) opt_apply_dev(args[0]);
        if (fc->idx == 22 && args[1] < 256) g_rs[args[1]] = args[2];
        else if (fc->idx == 12) g_vp = args[1];
        else if (fc->idx == 38 && args[1] == 0) g_tex0 = args[2];
        else if (fc->idx == 28 || fc->idx == 29 || fc->idx == 32 || fc->idx == 33) { dg_draw((uint32_t)fc->idx, args[4]); cs_add(g_rs[27] ? 3 : 2, M32(esp.u32), rt_hist[(rt_hi - 1) & 63]); dg_report(prof_now()); rain_report(prof_now()); cap_tick(prof_now()); cap_draw((int)fc->idx, args); }
        if (fc->idx == 22 && args[1] == 41 && !g_ck) { g_ck_want = args[2]; args[2] = g_ck_want && g_ck_cur; g_ck_applied = (int)args[2]; }
        if (fc->idx == 38 && !g_ck && args[1] == 0) {   /* SetTexture(estagio 0): chave de cor so para texturas que receberam SetColorKey */
            ck_report();
            g_ck_cur = args[2] && ck_tex_keyed(args[2]);
            int want = g_ck_want && g_ck_cur;
            if (want != g_ck_applied) { com_call(args[0], 22, 41, (uint32_t)want, 0, 0); g_ck_applied = want; }
        }
        if (fc->idx == 22) { d3d_log(1, args[1], args[2], 0); if ((args[1] == 17 || args[1] == 18) && args[2] == 1) args[2] = 2; }          /* TEXTUREMAG/MIN: nearest -> linear */
        else if (fc->idx == 40) { d3d_log(2, args[1], args[2], args[3]); if ((args[2] == 16 || args[2] == 17) && args[3] == 1) args[3] = 2; if (g_opt_filter >= 2 && (args[2] == 16 || args[2] == 17) && args[3] >= 1) args[3] = 3; }   /* MAGFILTER/MINFILTER: point -> linear; anisotropico pelo menu */
    }
    if (fc && !fc->d3d && fc->idx == 20 && args[1] > 0x10000 && IsWindow((HWND)(uintptr_t)args[1])) { g_gamewnd = (HWND)(uintptr_t)args[1]; g_game_full = (args[2] & 1) != 0; }
    if (fc && !fc->d3d && fc->idx == 21 && g_force32 && args[3] == 16 && args[1] >= 640 && args[1] <= 1600 && args[2] >= 480 && args[2] <= 1200) {
        fprintf(stderr, "[fix] SetDisplayMode %ux%u 16 bits -> 32 bits\n", args[1], args[2]); args[3] = 32;
    }
    if (fc && !fc->d3d && fc->idx == 20 && g_fullfix && args[1] > 0x10000 && IsWindow((HWND)(uintptr_t)args[1]) && (args[2] & 0x11) && (args[2] & 0x8)) {
        fprintf(stderr, "[fix] SetCooperativeLevel 0x%x -> 0x%x\n", args[2], args[2] & ~0x8u); args[2] &= ~0x8u;
    }
    if (fc && !fc->d3d && fc->idx == 11) cap_flip();
    int hk_post = 0;
    if (fc && fc->d3d && (fc->idx == 28 || fc->idx == 29 || fc->idx == 32 || fc->idx == 33)) {
        if (g_hk[0] && !g_tex0) { com_call(args[0], 22, 7, 0, 0, 0); hk_post |= 1; }                  /* F5: sem teste de profundidade nos desenhos sem textura */
        if (g_hk[1] && g_tex0) { com_call(args[0], 22, 41, 1, 0, 0); hk_post |= 2; }                    /* F6: chave de cor em todas as texturas */
        if (g_hk[2]) { com_call(args[0], 22, 22, 1, 0, 0); hk_post |= 4; }                              /* F7: sem descarte de faces (cull none) */
        if (g_hk[3]) { com_call(args[0], 22, 7, 0, 0, 0); com_call(args[0], 22, 27, 1, 0, 0); hk_post |= 8; }   /* F8: sem profundidade + mistura alfa em tudo */
    }
    unsigned long long t0 = prof_now();
    uint32_t r;
    int dx_done = 0;
#if 1
    { uint32_t rr = 0, pp = 0; if (dx_pre(fc, args, &rr, &pp)) { dx_done = 1; r = rr; popped = pp; } }
#endif
    if (fc && !fc->d3d && fc->idx == 29 && args[2] > 0x10000 && !IsBadReadPtr((void *)(uintptr_t)args[2], 8)) {
        ck_add(args[0]);
        static int nck; if (nck < 80) { nck++; fprintf(stderr, "[ck] SetColorKey superficie=0x%x flags=0x%x low=0x%x high=0x%x\n", args[0], args[1], M32(args[2]), M32(args[2] + 4)); }
    }
    if (fc && !fc->d3d && fc->idx == 5 && args[0] > 0x10000) cs_add(((args[4] & ~0x1000000u) == 0x8000) ? 0 : 1, M32(esp.u32), rt_hist[(rt_hi - 1) & 63]);
    if (fc && !fc->d3d && fc->idx == 5) opt_blt_fix(args);
    if (fc && fc->d3d && (fc->idx == 28 || fc->idx == 32)) g_frame_draws++;
    int is_sw = !g_nosw && !(g_isc > 10 && g_dx_3d && args[0] == g_dx_surf) && fc && !fc->d3d && fc->idx == 5 && (args[4] & ~0x1000000u) == 0x8000 && args[0] > 0x10000 && args[2] > 0x10000;
    if (!is_sw) { sw_flush(); sw_drop(args[0]); sw_drop(args[1]); sw_drop(args[2]); }   /* qualquer outra chamada: destrava e invalida cache */
    if (dx_done) { /* tratado pela camada DX11 */ }
    else if (is_sw && sw_ckblt(args)) { r = 0; popped = 24; }
    else { if (is_sw) sw_flush(); r = host_call_raw(fn, args, &popped); }
    if (!dx_done) r = dx_post(fc, args, r);
    if (fc) api_post(args[0], fc->idx, args, nm, r);
    if (hk_post) { if (hk_post & 9) com_call(args[0], 22, 7, g_rs[7], 0, 0); if (hk_post & 2) com_call(args[0], 22, 41, (uint32_t)g_ck_applied, 0, 0); if (hk_post & 4) com_call(args[0], 22, 22, g_rs[22], 0, 0); if (hk_post & 8) com_call(args[0], 22, 27, g_rs[27], 0, 0); }
    if (fc && !fc->d3d && fc->idx == 5) blt_stat(args, prof_now() - t0);
    if (fc && !fc->d3d && fc->idx == 0 && r == 0 && args[2] > 0x10000 && is_tex_iid(args[1])) { uint32_t t = M32(args[2]); if (t && g_nt2s < 2048) { g_t2s[g_nt2s][0] = t; g_t2s[g_nt2s][1] = args[0]; g_nt2s++; } }
    if (fc && !fc->d3d && fc->idx == 6 && r == 0 && args[1] > 0x10000 && args[2] > 0x10000 && !IsBadReadPtr((void *)(uintptr_t)args[1], 112) && (M32(args[1] + 4) & 1) && (M32(args[1] + 104) & 0x200)) g_primary = M32(args[2]);
    if (fc && idx_is_release(fc) && r == 0) { ck_forget(args[0]); tx_forget(args[0]); }
    prof_add(fn, nm, t0, args[0]);
    esp.u32 = sp0; eax.u32 = r;
    if (g_trace) { fprintf(stderr, "[host] %s@0x%x(0x%x,0x%x,0x%x,0x%x) = 0x%x (pop %u)\n", nm, fn, args[0], args[1], args[2], args[3], r, popped); }
    RET(popped);
}
#endif

static void stub_dispatch(int idx) {
    const Shim *s = g_stub_map[idx];
#if defined(_WIN32) && defined(__i386__)
    if (s && s->nargs == -2) { host_generic((uint32_t)(uintptr_t)s->host, s->name); return; }
#endif
    if (!s || !s->fn) {
        if (idx < g_nimports) rt_fatal("API importada ainda nao implementada: %s!%s", g_imports[idx].dll, g_imports[idx].name);
        rt_fatal("funcao obtida via GetProcAddress ainda nao implementada: %s", s ? s->name : "?");
    }
    const char *nm = idx < g_nimports ? g_imports[idx].name : s->name;
    uint32_t args[16] = {0};
    int n = s->nargs < 0 ? 0 : s->nargs;
    for (int i = 0; i < n && i < 16; i++) args[i] = M32(esp.u32 + 4 + 4 * i);
    uint32_t sp0 = esp.u32;
    if ((g_trace || !strcmp(nm, "MessageBoxA")) && (!strcmp(nm, "ExitProcess") || !strcmp(nm, "MessageBoxA") || !strcmp(nm, "TerminateProcess") || !strcmp(nm, "FatalAppExitA"))) {
        fprintf(stderr, "[api-pre] %s(0x%x,0x%x,0x%x,0x%x)", nm, args[0], args[1], args[2], args[3]);
        if (!strcmp(nm, "MessageBoxA") && args[1] > 0x10000) fprintf(stderr, " texto=\"%s\" titulo=\"%s\"", (const char *)(uintptr_t)args[1], args[2] > 0x10000 ? (const char *)(uintptr_t)args[2] : "");
        fprintf(stderr, "\n  funcoes recentes:");
        for (uint32_t i = 32; i < 64; i++) fprintf(stderr, " %x", rt_hist[(rt_hi + i) & 63]);
        fprintf(stderr, "\n"); fflush(stderr);
    }
    unsigned long long t0 = prof_now();
    uint32_t r = s->fn(args, s);
    prof_add(0x70000000u + (uint32_t)idx, nm, t0, 0);
    esp.u32 = sp0;                                    /* callbacks aninhados podem ter mexido na pilha */
    eax.u32 = r;
    if (g_trace) { fprintf(stderr, "[api] %s(", nm); for (int i = 0; i < n && i < 6; i++) fprintf(stderr, "%s0x%x", i ? "," : "", args[i]); fprintf(stderr, ") = 0x%x\n", eax.u32); }
    RET(4 * n);                                       /* cdecl: so remove o endereco de retorno */
}

void call_guest(uint32_t addr) {
    if (addr >= STUB_BASE && addr < STUB_BASE + (uint32_t)(g_nimports + DYN_MAX) * STUB_STRIDE) {
        stub_dispatch((int)((addr - STUB_BASE) / STUB_STRIDE));
        return;
    }
    int lo = 0, hi = g_nfuncs - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (g_funcs[mid].addr == addr) { g_funcs[mid].fn(); return; }
        if (g_funcs[mid].addr < addr) lo = mid + 1; else hi = mid - 1;
    }
#if defined(_WIN32) && defined(__i386__)
    if (addr >= 0x01000000u) { host_generic(addr, "host"); return; }       /* ponteiro de funcao do host / metodo COM */
    { HMODULE hm = NULL;   /* DLL do Windows carregada em endereco baixo (o ASLR muda a cada abertura; ex.: apphelp.dll em 0x900000) */
      if (addr >= 0x00010000u && GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)(uintptr_t)addr, &hm) && hm) { host_generic(addr, "host"); return; } }
#endif
    rt_fatal("chamada para endereco nao recompilado: 0x%x", addr);
}



#if defined(_WIN32) && defined(__i386__)
extern const unsigned char *ht_embed_data(size_t *n);
/* devolve o caminho do exe original: o embutido (gravado numa pasta temporaria) ou o indicado/arquivo ao lado */
static const char *resolve_exe(int argc, char **argv) {
    static char path[MAX_PATH];
    if (argc > 1 && strcmp(argv[1], "--jogo") != 0) return argv[1];
    size_t n = 0; const unsigned char *d = ht_embed_data(&n);
    if (!d || !n) return "HTruck_original.exe";
    char tmp[MAX_PATH]; GetTempPathA(MAX_PATH, tmp);
    snprintf(path, sizeof path, "%shtruck_recomp_%lu.bin", tmp, (unsigned long)n);
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (GetFileAttributesExA(path, GetFileExInfoStandard, &a) && a.nFileSizeLow == (DWORD)n && !a.nFileSizeHigh) return path;
    FILE *f = fopen(path, "wb");
    if (!f) { fprintf(stderr, "[embed] nao consegui gravar %s\n", path); return "HTruck_original.exe"; }
    fwrite(d, 1, n, f); fclose(f); return path;
}
#endif

#if defined(_WIN32) && defined(__i386__)
/* O Windows costuma colocar mapeamentos do sistema em 0x400000 assim que o processo inicia (o exe fica em outro
   endereco). Por isso o processo pai cria o filho SUSPENSO, reserva nele as areas fixas do guest e so entao o libera. */
static int parent_launch(int argc, char **argv) {
    const char *exe = resolve_exe(argc, argv);
    uint32_t image_size = 0x270000;
    FILE *f = fopen(exe, "rb");
    if (f) { uint8_t h[0x200]; size_t n = fread(h, 1, sizeof h, f); fclose(f); if (n >= 0x100) { uint32_t lf = *(uint32_t *)(h + 0x3c); if (lf + 80 < n) image_size = *(uint32_t *)(h + lf + 24 + 56); } }
    SetEnvironmentVariableA("HT_CHILD", "1");
    STARTUPINFOA si; PROCESS_INFORMATION pi; memset(&si, 0, sizeof si); si.cb = sizeof si;
    if (!CreateProcessA(NULL, GetCommandLineA(), NULL, NULL, TRUE, CREATE_SUSPENDED, NULL, NULL, &si, &pi)) {
        fprintf(stderr, "[launch] CreateProcess falhou (%lu)\n", (unsigned long)GetLastError()); return 1;
    }
    struct { uint32_t a; size_t n; const char *w; } R[] = {
        { IMAGE_BASE, (size_t)image_size + 0x10000, "imagem" }, { STACK_BASE, STACK_SIZE + 0x1000, "pilha" }, { FS_BASE_ADDR, 0x10000, "fs" },
        { HEAP_BASE, HEAP_SIZE, "heap" }, { VA_BASE, VA_SIZE, "VirtualAlloc" } };
    for (int i = 0; i < 5; i++) {
        if (!VirtualAllocEx(pi.hProcess, (void *)(uintptr_t)R[i].a, R[i].n, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE)) {
            fprintf(stderr, "[launch] nao consegui reservar %s em 0x%x (erro %lu)\n", R[i].w, R[i].a, (unsigned long)GetLastError());
            TerminateProcess(pi.hProcess, 1); return 1;
        }
    }
    ResumeThread(pi.hThread);
    DWORD c = 1; WaitForSingleObject(pi.hProcess, INFINITE); GetExitCodeProcess(pi.hProcess, &c);
    return (int)c;
}
#endif


#if defined(_WIN32) && defined(__i386__)
static LONG WINAPI crash_filter(EXCEPTION_POINTERS *ep) {
    CONTEXT *c = ep->ContextRecord; EXCEPTION_RECORD *r = ep->ExceptionRecord;
    char mod[MAX_PATH] = "?"; HMODULE hm = NULL;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)r->ExceptionAddress, &hm)) GetModuleFileNameA(hm, mod, sizeof mod);
    fprintf(stderr, "\n[crash] excecao 0x%lx em %p (modulo %s base %p, offset 0x%lx)\n", (unsigned long)r->ExceptionCode, r->ExceptionAddress, mod, (void *)hm,
            (unsigned long)((uintptr_t)r->ExceptionAddress - (uintptr_t)hm));
    if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2)
        fprintf(stderr, "[crash] acesso invalido: %s endereco 0x%lx\n", r->ExceptionInformation[0] == 0 ? "leitura" : r->ExceptionInformation[0] == 1 ? "escrita" : "execucao", (unsigned long)r->ExceptionInformation[1]);
    fprintf(stderr, "[crash] host: eip=%08lx esp=%08lx ebp=%08lx eax=%08lx ebx=%08lx ecx=%08lx edx=%08lx esi=%08lx edi=%08lx\n", c->Eip, c->Esp, c->Ebp, c->Eax, c->Ebx, c->Ecx, c->Edx, c->Esi, c->Edi);
    fprintf(stderr, "[crash] guest: eax=%08x ecx=%08x edx=%08x ebx=%08x esp=%08x ebp=%08x esi=%08x edi=%08x\n", eax.u32, ecx.u32, edx.u32, ebx.u32, esp.u32, ebp.u32, esi.u32, edi.u32);
    fprintf(stderr, "[crash] retornos na pilha do guest:");
    int k = 0;
    if (esp.u32 >= STACK_BASE && esp.u32 < STACK_BASE + STACK_SIZE - 512)
        for (int i = 0; i < 512 && k < 40; i++) { uint32_t v = M32(esp.u32 + 4 * i); if (v >= 0x401000u && v < 0x540000u) { fprintf(stderr, " %x", v); k++; } }
    fprintf(stderr, "\n");
    { /* funcao gerada que estava executando: maior g_funcs[].fn <= eip */
        uintptr_t best = 0; uint32_t ba = 0;
        for (int i = 0; i < g_nfuncs; i++) { uintptr_t f = (uintptr_t)g_funcs[i].fn; if (f <= c->Eip && f > best) { best = f; ba = g_funcs[i].addr; } }
        fprintf(stderr, "[crash] funcao gerada em execucao: f_%x (+0x%lx)\n", ba, (unsigned long)(c->Eip - best));
    }
    fprintf(stderr, "[crash] ultimas funcoes do guest (mais recente por ultimo):");
    for (uint32_t i = 0; i < 64; i++) fprintf(stderr, " %x", rt_hist[(rt_hi + i) & 63]);
    fprintf(stderr, "\n[crash] dados: [56238a]=%x [56238e]=%x [562386]=%x [562380]=%x [562378]=%x\n", M32(0x56238a), M32(0x56238e), M32(0x562386), M32(0x562380), M32(0x562378));
    fprintf(stderr, "[crash] topo da pilha do guest:");
    if (esp.u32 >= STACK_BASE && esp.u32 < STACK_BASE + STACK_SIZE - 64) for (int i = 0; i < 24; i++) fprintf(stderr, " %x", M32(esp.u32 + 4 * i));
    fprintf(stderr, "\n"); fflush(stderr);
    return EXCEPTION_EXECUTE_HANDLER;
}
static void at_exit_msg(void) { if (g_opt_tex) WritePrivateProfileStringA("OPCOES", "tex_estado", "ok", g_opt_path); if (g_dx_on) { WritePrivateProfileStringA("OPCOES", "dx11_estado", "ok", g_opt_path); dx11_shutdown(); } if (g_api) api_summary(); fprintf(stderr, "[exit] processo encerrando normalmente (exit/ExitProcess)\n"); fflush(stderr); }
#endif

/* ---------------------------------------------------------------- main */
static void stack_dump(void) {
    fprintf(stderr, "  retornos:");
    int c = 0; uint32_t sp = esp.u32;
    for (uint32_t p = sp; p < sp + 0x1000 && c < 16; p += 4) { uint32_t v = M32(p); if (v >= 0x410000 && v < 0x540000 && M8(v - 5) == 0xe8) { fprintf(stderr, " %x", v); c++; } }
    fprintf(stderr, "\n");
}
void nanld_note(uint32_t a) {
    static int n; if (n >= 4) return; n++;
    fprintf(stderr, "[nan-ld] NaN LIDO de 0x%x; funcoes recentes:", a);
    for (uint32_t i = 48; i < 64; i++) fprintf(stderr, " %x", rt_hist[(rt_hi + i) & 63]);
    fprintf(stderr, "\n"); stack_dump(); fflush(stderr);
}
void nan_note(uint32_t a, double d) {
    static int n; if (n >= 6) return; n++;
    fprintf(stderr, "[nan] NaN gravado em 0x%x; funcoes recentes:", a);
    for (uint32_t i = 40; i < 64; i++) fprintf(stderr, " %x", rt_hist[(rt_hi + i) & 63]);
    fprintf(stderr, "\n"); stack_dump(); fflush(stderr);
}
#if defined(_WIN32) && defined(__i386__)
/* abrir htruck_recomp.exe direto (sem argumentos): age como iniciador - prepara tudo e relanca a si mesmo com o jogo, gravando recomp_log.txt */
#include <tlhelp32.h>
static void kill_old_instances(void) {
    char self[MAX_PATH]; GetModuleFileNameA(NULL, self, MAX_PATH); const char *base = strrchr(self, '\\'); base = base ? base + 1 : self;
    HANDLE sn = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); if (sn == INVALID_HANDLE_VALUE) return;
    PROCESSENTRY32 pe; memset(&pe, 0, sizeof pe); pe.dwSize = sizeof pe; DWORD me = GetCurrentProcessId(); int k = 0;
    if (Process32First(sn, &pe)) do { if (pe.th32ProcessID != me && !_stricmp(pe.szExeFile, base)) { HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, pe.th32ProcessID); if (h) { TerminateProcess(h, 0); WaitForSingleObject(h, 3000); CloseHandle(h); k++; } } } while (Process32Next(sn, &pe));
    CloseHandle(sn); if (k) Sleep(500);
}
static int launcher_mode(void) {
    kill_old_instances();
    char root[MAX_PATH], self[MAX_PATH], orig[MAX_PATH], game[MAX_PATH], ini[MAX_PATH], logp[MAX_PATH], outp[MAX_PATH], linha[2 * MAX_PATH + 8], msg[400];
    GetModuleFileNameA(NULL, self, MAX_PATH); snprintf(root, sizeof root, "%s", self); { char *q = strrchr(root, '\\'); if (q) *q = 0; }
    snprintf(orig, sizeof orig, "%s\\HTruck_original.exe", root); snprintf(game, sizeof game, "%s\\Game", root); snprintf(ini, sizeof ini, "%s\\Game\\truck.ini", root);
    snprintf(logp, sizeof logp, "%s\\recomp_log.txt", root); snprintf(outp, sizeof outp, "%s\\recomp_stdout.txt", root);
    size_t en = 0; ht_embed_data(&en);
    if ((!en && GetFileAttributesA(orig) == INVALID_FILE_ATTRIBUTES) || GetFileAttributesA(game) == INVALID_FILE_ATTRIBUTES) {
        snprintf(msg, sizeof msg, "Faltam arquivos nesta pasta (a pasta Game).\nCopie a pasta inteira do jogo, sem separar os arquivos.");
        MessageBoxA(NULL, msg, "Hard Truck", MB_OK | MB_ICONERROR); return 1;
    }
    { HKEY k; if (RegCreateKeyExA(HKEY_CURRENT_USER, "Software\\Microsoft\\Windows NT\\CurrentVersion\\AppCompatFlags\\Layers", 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL) == ERROR_SUCCESS) { const char *v = "~ 16BITCOLOR"; RegSetValueExA(k, self, 0, REG_SZ, (const BYTE *)v, (DWORD)strlen(v) + 1); RegCloseKey(k); } }
    if (GetFileAttributesA(ini) != INVALID_FILE_ATTRIBUTES) { UINT eff = GetPrivateProfileIntA("EFFECTS", "eff", 1023, ini) | 2u; char b[16]; snprintf(b, sizeof b, "%u", eff); WritePrivateProfileStringA("ENV", "ddraw", "full", ini); WritePrivateProfileStringA("EFFECTS", "eff", b, ini); }
    SECURITY_ATTRIBUTES sa; STARTUPINFOA si; PROCESS_INFORMATION pi; memset(&sa, 0, sizeof sa); sa.nLength = sizeof sa; sa.bInheritHandle = TRUE;
    HANDLE hl = CreateFileA(logp, GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL), ho = CreateFileA(outp, GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    memset(&si, 0, sizeof si); si.cb = sizeof si; si.dwFlags = STARTF_USESTDHANDLES; si.hStdInput = GetStdHandle(STD_INPUT_HANDLE); si.hStdOutput = ho; si.hStdError = hl;
    if (en) snprintf(linha, sizeof linha, "\"%s\" --jogo", self); else snprintf(linha, sizeof linha, "\"%s\" \"%s\"", self, orig); memset(&pi, 0, sizeof pi);
    if (!CreateProcessA(self, linha, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, game, &si, &pi)) { MessageBoxA(NULL, "Nao foi possivel iniciar o jogo.", "Hard Truck", MB_OK | MB_ICONERROR); return 1; }
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess); return 0;
}
#endif
int main(int argc, char **argv) {
#if defined(_WIN32) && defined(__i386__)
    if (argc < 2) return launcher_mode();
#endif
#if defined(_WIN32) && defined(__i386__)
    const char *exe = resolve_exe(argc, argv);
#else
    const char *exe = argc > 1 ? argv[1] : "HTruck_original.exe";
#endif
#if defined(_WIN32) && defined(__i386__)
    if (!getenv("HT_CHILD")) return parent_launch(argc, argv);
#endif
#if defined(_WIN32) && defined(__i386__)
    SetUnhandledExceptionFilter(crash_filter); atexit(at_exit_msg); timeBeginPeriod(1); fprintf(stderr, "[recomp] v56b iniciado\n"); fflush(stderr);
#endif
#if defined(_WIN32) && defined(__i386__)
    opt_init();
#endif
    if (getenv("HT_API")) g_api = 1;
    if (getenv("RECOMP_TRACE")) g_trace = 1;
    if (getenv("HT_FORCE32")) g_force32 = 1;
    if (getenv("HT_FULLFIX")) g_fullfix = 1;
    if (getenv("HT_NOSW")) g_nosw = 1;
    if (getenv("HT_CK")) g_ck = 1;
    if (getenv("RECOMP_TRACE_FN")) RT_TRACE = 1;
    if (!RT_TRACE) RT_TRACE = 2;
    load_image(exe);
    g_stub_map = calloc((size_t)g_nimports + DYN_MAX, sizeof(*g_stub_map));
    for (int i = 0; i < g_nimports; i++) {
        M32(g_imports[i].slot) = STUB_BASE + (uint32_t)i * STUB_STRIDE;
#ifdef _WIN32
        g_stub_map[i] = winshim_find(g_imports[i].dll, g_imports[i].name);
#endif
        if (!g_stub_map[i])
            for (int k = 0; k < NSHIMS; k++) if (!strcmp(g_shims[k].name, g_imports[i].name)) g_stub_map[i] = &g_shims[k];
#if defined(_WIN32) && defined(__i386__)
        if (!g_stub_map[i]) g_stub_map[i] = winshim_generic(g_imports[i].dll, g_imports[i].name);
#endif
    }
#ifdef _WIN32
    winshim_init(exe);
#endif
    if (!map_fixed(STACK_BASE, STACK_SIZE + 0x1000)) map_fail("pilha do guest");
    if (!map_fixed(FS_BASE_ADDR, 0x10000)) map_fail("fs base");
    if (!map_fixed(HEAP_BASE, HEAP_SIZE)) map_fail("heap do guest");
    if (!map_fixed(VA_BASE, VA_SIZE)) map_fail("area do VirtualAlloc");
    FSBASE = FS_BASE_ADDR;
    esp.u32 = STACK_BASE + STACK_SIZE - 64;
    ebp.u32 = 0;
    FINIT();
    PUSH32(0xdeadbeefu);                 /* retorno ficticio do entry point */
    call_guest(g_entry);
    return (int)eax.u32;
}
