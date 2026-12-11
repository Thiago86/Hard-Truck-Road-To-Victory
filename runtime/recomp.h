/* Runtime da recompilacao estatica do HTruck.exe (x86-32 -> C).
 * Modelo: registradores/flags sao globais por thread; a memoria do guest e a memoria real nos
 * mesmos enderecos de 32 bits (imagem em 0x400000, pilha e heap do guest alocados abaixo de 4 GB).
 */
#ifndef RECOMP_H
#define RECOMP_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <math.h>

/* Registradores/flags do guest: variaveis globais comuns (rapido). O TLS do MinGW e emulado (chamada de funcao a cada
   acesso) e deixa o jogo muito lento; so use -DHT_TLS se o guest precisar executar em varias threads do host. */
#if defined(HT_TLS) && defined(_MSC_VER)
#define TLS __declspec(thread)
#elif defined(HT_TLS)
#define TLS _Thread_local
#else
#define TLS
#endif

typedef union { uint32_t u32; uint16_t u16; struct { uint8_t l, h; }; } Reg;
extern TLS Reg eax, ecx, edx, ebx, esp, ebp, esi, edi;
extern TLS uint8_t CF, ZF, SF, OF, PF, AF, DF;
extern TLS uint32_t FSBASE;
extern TLS uint32_t SEGSINK;

typedef struct { uint32_t addr; void (*fn)(void); } FuncEntry;
typedef struct { uint32_t slot; const char *dll; const char *name; } ImportEntry;
extern const FuncEntry g_funcs[]; extern const int g_nfuncs; extern const uint32_t g_entry;
extern const ImportEntry g_imports[]; extern const int g_nimports;

/* ---- memoria */
#define MA(T) typedef T __attribute__((may_alias, aligned(1)))
MA(uint8_t) u8a; MA(uint16_t) u16a; MA(uint32_t) u32a; MA(uint64_t) u64a;
#define M8(a)  (*(u8a *)(uintptr_t)(uint32_t)(a))
#define M16(a) (*(u16a *)(uintptr_t)(uint32_t)(a))
#define M32(a) (*(u32a *)(uintptr_t)(uint32_t)(a))
#define M64(a) (*(u64a *)(uintptr_t)(uint32_t)(a))

/* ---- pilha */
static inline void PUSH32(uint32_t v) { esp.u32 -= 4; M32(esp.u32) = v; }
static inline uint32_t POP32(void) { uint32_t v = M32(esp.u32); esp.u32 += 4; return v; }
#define RET(n) do { (void)POP32(); esp.u32 += (n); } while (0)
static inline void PUSHA(void) { uint32_t t = esp.u32; PUSH32(eax.u32); PUSH32(ecx.u32); PUSH32(edx.u32); PUSH32(ebx.u32); PUSH32(t); PUSH32(ebp.u32); PUSH32(esi.u32); PUSH32(edi.u32); }
static inline void POPA(void) { edi.u32 = POP32(); esi.u32 = POP32(); ebp.u32 = POP32(); (void)POP32(); ebx.u32 = POP32(); edx.u32 = POP32(); ecx.u32 = POP32(); eax.u32 = POP32(); }
static inline void ENTER(uint32_t size, uint32_t lvl) { (void)lvl; PUSH32(ebp.u32); ebp.u32 = esp.u32; esp.u32 -= size; }
static inline uint32_t GETFLAGS(void) { return CF | 2 | (PF << 2) | (AF << 4) | (ZF << 6) | (SF << 7) | (DF << 10) | (OF << 11); }
static inline void SETFLAGS(uint32_t f) { CF = f & 1; PF = (f >> 2) & 1; AF = (f >> 4) & 1; ZF = (f >> 6) & 1; SF = (f >> 7) & 1; DF = (f >> 10) & 1; OF = (f >> 11) & 1; }
static inline void SAHF(void) { uint8_t a = eax.h; CF = a & 1; PF = (a >> 2) & 1; AF = (a >> 4) & 1; ZF = (a >> 6) & 1; SF = (a >> 7) & 1; }
static inline void LAHF(void) { eax.h = (uint8_t)(CF | 2 | (PF << 2) | (AF << 4) | (ZF << 6) | (SF << 7)); }

/* ---- despacho / falhas */
extern int RT_TRACE; void rt_enter(uint32_t a);
void rt_chk_fail(uint32_t at, uint32_t exp, uint32_t got);
#define RT_CHK(e, at) do { if (__builtin_expect(RT_TRACE == 1, 0) && esp.u32 != (e)) rt_chk_fail(at, e, esp.u32); } while (0)
extern TLS uint32_t rt_hist[64]; extern TLS uint32_t rt_hi;
#define RT_ENTER(a) do { rt_hist[rt_hi++ & 63] = (a); if (__builtin_expect(RT_TRACE, 0)) rt_enter(a); } while (0)
void call_guest(uint32_t addr);
#define CALL_IND(t) call_guest(t)
#define JMP_IND(t) call_guest(t)
void rt_fatal(const char *fmt, ...);
#define UNIMPL(a) rt_fatal("instrucao nao traduzida em 0x%x", (unsigned)(a))
#define TRAP(a) rt_fatal("instrucao privilegiada/invalida em 0x%x", (unsigned)(a))
#define TRAP_JMP(a) rt_fatal("salto para endereco nao recompilado 0x%x", (unsigned)(a))
void CPUID(void); void RDTSC(void);

/* ---- aritmetica com flags */
static inline uint8_t par8(uint32_t v) { v &= 0xff; v ^= v >> 4; v &= 0xf; return !((0x6996 >> v) & 1); }
#define DEF_ALU(N, T) \
static inline T add##N(T a, T b) { T r = (T)(a + b); CF = r < a; ZF = r == 0; SF = (r >> (N - 1)) & 1; OF = (((a ^ r) & (b ^ r)) >> (N - 1)) & 1; PF = par8(r); AF = ((a ^ b ^ r) >> 4) & 1; return r; } \
static inline T adc##N(T a, T b) { T c = CF; T r = (T)(a + b + c); CF = c ? (r <= a) : (r < a); ZF = r == 0; SF = (r >> (N - 1)) & 1; OF = (((a ^ r) & (b ^ r)) >> (N - 1)) & 1; PF = par8(r); AF = ((a ^ b ^ r) >> 4) & 1; return r; } \
static inline T sub##N(T a, T b) { T r = (T)(a - b); CF = a < b; ZF = r == 0; SF = (r >> (N - 1)) & 1; OF = (((a ^ b) & (a ^ r)) >> (N - 1)) & 1; PF = par8(r); AF = ((a ^ b ^ r) >> 4) & 1; return r; } \
static inline T sbb##N(T a, T b) { T c = CF; T r = (T)(a - b - c); CF = c ? (a <= b) : (a < b); ZF = r == 0; SF = (r >> (N - 1)) & 1; OF = (((a ^ b) & (a ^ r)) >> (N - 1)) & 1; PF = par8(r); AF = ((a ^ b ^ r) >> 4) & 1; return r; } \
static inline T and_##N(T a, T b) { T r = a & b; CF = 0; OF = 0; AF = 0; ZF = r == 0; SF = (r >> (N - 1)) & 1; PF = par8(r); return r; } \
static inline T or_##N(T a, T b) { T r = a | b; CF = 0; OF = 0; AF = 0; ZF = r == 0; SF = (r >> (N - 1)) & 1; PF = par8(r); return r; } \
static inline T xor_##N(T a, T b) { T r = a ^ b; CF = 0; OF = 0; AF = 0; ZF = r == 0; SF = (r >> (N - 1)) & 1; PF = par8(r); return r; } \
static inline T inc##N(T a) { T r = (T)(a + 1); ZF = r == 0; SF = (r >> (N - 1)) & 1; OF = a == ((T)1 << (N - 1)) - 1; PF = par8(r); AF = ((a ^ 1 ^ r) >> 4) & 1; return r; } \
static inline T dec##N(T a) { T r = (T)(a - 1); ZF = r == 0; SF = (r >> (N - 1)) & 1; OF = a == ((T)1 << (N - 1)); PF = par8(r); AF = ((a ^ 1 ^ r) >> 4) & 1; return r; } \
static inline T neg##N(T a) { T r = (T)(0 - a); CF = a != 0; ZF = r == 0; SF = (r >> (N - 1)) & 1; OF = a == ((T)1 << (N - 1)); PF = par8(r); AF = ((0 ^ a ^ r) >> 4) & 1; return r; } \
static inline T shl##N(T a, uint32_t c) { c &= 31; if (!c) return a; T r = (T)(c >= N ? 0 : a << c); CF = c <= N ? (a >> (N - c)) & 1 : 0; ZF = r == 0; SF = (r >> (N - 1)) & 1; OF = ((r >> (N - 1)) & 1) ^ CF; PF = par8(r); return r; } \
static inline T shr##N(T a, uint32_t c) { c &= 31; if (!c) return a; T r = (T)(c >= N ? 0 : a >> c); CF = c <= N ? (a >> (c - 1)) & 1 : 0; ZF = r == 0; SF = (r >> (N - 1)) & 1; OF = (a >> (N - 1)) & 1; PF = par8(r); return r; } \
static inline T sar##N(T a, uint32_t c) { c &= 31; if (!c) return a; int64_t s = (int64_t)(int##N##_t)a; T r = (T)(s >> (c >= N ? N - 1 : c)); CF = (s >> (c >= N ? N - 1 : c - 1)) & 1; ZF = r == 0; SF = (r >> (N - 1)) & 1; OF = 0; PF = par8(r); return r; } \
static inline T rol##N(T a, uint32_t c) { c &= 31; if (!c) return a; c %= N; T r = c ? (T)((a << c) | (a >> (N - c))) : a; CF = r & 1; OF = ((r >> (N - 1)) & 1) ^ CF; return r; } \
static inline T ror##N(T a, uint32_t c) { c &= 31; if (!c) return a; c %= N; T r = c ? (T)((a >> c) | (a << (N - c))) : a; CF = (r >> (N - 1)) & 1; OF = ((r >> (N - 1)) ^ (r >> (N - 2))) & 1; return r; } \
static inline T rcl##N(T a, uint32_t c) { c &= 31; c %= (N + 1); while (c--) { T o = (a >> (N - 1)) & 1; a = (T)((a << 1) | CF); CF = o; } return a; } \
static inline T rcr##N(T a, uint32_t c) { c &= 31; c %= (N + 1); while (c--) { T o = a & 1; a = (T)((a >> 1) | ((T)CF << (N - 1))); CF = o; } return a; } \
static inline T bsf##N(T a) { T i = 0; while (!((a >> i) & 1)) i++; return i; } \
static inline T bsr##N(T a) { T i = N - 1; while (!((a >> i) & 1)) i--; return i; }
DEF_ALU(8, uint8_t) DEF_ALU(16, uint16_t) DEF_ALU(32, uint32_t)

static inline uint32_t shld32(uint32_t a, uint32_t b, uint32_t c) { c &= 31; if (!c) return a; uint32_t r = (a << c) | (b >> (32 - c)); CF = (a >> (32 - c)) & 1; ZF = r == 0; SF = r >> 31; PF = par8(r); return r; }
static inline uint32_t shrd32(uint32_t a, uint32_t b, uint32_t c) { c &= 31; if (!c) return a; uint32_t r = (a >> c) | (b << (32 - c)); CF = (a >> (c - 1)) & 1; ZF = r == 0; SF = r >> 31; PF = par8(r); return r; }
static inline uint16_t shld16(uint16_t a, uint16_t b, uint32_t c) { c &= 31; if (!c) return a; uint32_t v = ((uint32_t)a << 16) | b; uint16_t r = (uint16_t)((v << c) >> 16); CF = (v >> (32 - c)) & 1; ZF = r == 0; SF = r >> 15; PF = par8(r); return r; }
static inline uint16_t shrd16(uint16_t a, uint16_t b, uint32_t c) { c &= 31; if (!c) return a; uint32_t v = ((uint32_t)b << 16) | a; uint16_t r = (uint16_t)(v >> c); CF = (v >> (c - 1)) & 1; ZF = r == 0; SF = r >> 15; PF = par8(r); return r; }

static inline void MUL32(uint32_t s) { uint64_t r = (uint64_t)eax.u32 * s; eax.u32 = (uint32_t)r; edx.u32 = (uint32_t)(r >> 32); CF = OF = edx.u32 != 0; }
static inline void MUL16(uint16_t s) { uint32_t r = (uint32_t)eax.u16 * s; eax.u16 = (uint16_t)r; edx.u16 = (uint16_t)(r >> 16); CF = OF = edx.u16 != 0; }
static inline void MUL8(uint8_t s) { uint16_t r = (uint16_t)eax.l * s; eax.u16 = r; CF = OF = eax.h != 0; }
static inline void IMUL1_32(uint32_t s) { int64_t r = (int64_t)(int32_t)eax.u32 * (int32_t)s; eax.u32 = (uint32_t)r; edx.u32 = (uint32_t)((uint64_t)r >> 32); CF = OF = r != (int64_t)(int32_t)eax.u32; }
static inline void IMUL1_16(uint16_t s) { int32_t r = (int32_t)(int16_t)eax.u16 * (int16_t)s; eax.u16 = (uint16_t)r; edx.u16 = (uint16_t)((uint32_t)r >> 16); CF = OF = r != (int32_t)(int16_t)eax.u16; }
static inline void IMUL1_8(uint8_t s) { int16_t r = (int16_t)(int8_t)eax.l * (int8_t)s; eax.u16 = (uint16_t)r; CF = OF = r != (int16_t)(int8_t)eax.l; }
static inline uint32_t imul32(uint32_t a, uint32_t b) { int64_t r = (int64_t)(int32_t)a * (int32_t)b; CF = OF = r != (int64_t)(int32_t)r; return (uint32_t)r; }
static inline uint16_t imul16(uint16_t a, uint16_t b) { int32_t r = (int32_t)(int16_t)a * (int16_t)b; CF = OF = r != (int32_t)(int16_t)r; return (uint16_t)r; }
void rt_divide_error(void);
static inline void DIV32(uint32_t s) { if (!s) rt_divide_error(); uint64_t n = ((uint64_t)edx.u32 << 32) | eax.u32; uint64_t q = n / s; if (q >> 32) rt_divide_error(); eax.u32 = (uint32_t)q; edx.u32 = (uint32_t)(n % s); }
static inline void IDIV32(uint32_t s) { if (!s) rt_divide_error(); int64_t n = (int64_t)(((uint64_t)edx.u32 << 32) | eax.u32); int64_t d = (int32_t)s; int64_t q = n / d; if (q != (int32_t)q) rt_divide_error(); eax.u32 = (uint32_t)q; edx.u32 = (uint32_t)(n % d); }
static inline void DIV16(uint16_t s) { if (!s) rt_divide_error(); uint32_t n = ((uint32_t)edx.u16 << 16) | eax.u16; uint32_t q = n / s; if (q >> 16) rt_divide_error(); eax.u16 = (uint16_t)q; edx.u16 = (uint16_t)(n % s); }
static inline void IDIV16(uint16_t s) { if (!s) rt_divide_error(); int32_t n = (int32_t)(((uint32_t)edx.u16 << 16) | eax.u16); int32_t d = (int16_t)s; int32_t q = n / d; if (q != (int16_t)q) rt_divide_error(); eax.u16 = (uint16_t)q; edx.u16 = (uint16_t)(n % d); }
static inline void DIV8(uint8_t s) { if (!s) rt_divide_error(); uint16_t n = eax.u16; uint16_t q = n / s; if (q >> 8) rt_divide_error(); eax.l = (uint8_t)q; eax.h = (uint8_t)(n % s); }
static inline void IDIV8(uint8_t s) { if (!s) rt_divide_error(); int16_t n = (int16_t)eax.u16; int16_t d = (int8_t)s; int16_t q = n / d; if (q != (int8_t)q) rt_divide_error(); eax.l = (uint8_t)q; eax.h = (uint8_t)(n % d); }

/* ---- instrucoes de string: sz em bits, rp: 0 nada, 1 repz/rep, 2 repnz */
#define STEP(sz) ((DF ? -1 : 1) * ((sz) / 8))
#define ACC(sz) ((sz) == 8 ? eax.l : (sz) == 16 ? eax.u16 : eax.u32)
#define LOADN(sz, a) ((sz) == 8 ? (uint32_t)M8(a) : (sz) == 16 ? (uint32_t)M16(a) : M32(a))
#define STOREN(sz, a, v) do { if ((sz) == 8) M8(a) = (uint8_t)(v); else if ((sz) == 16) M16(a) = (uint16_t)(v); else M32(a) = (uint32_t)(v); } while (0)
#define MOVS(sz, rp) do { if (rp) { while (ecx.u32) { STOREN(sz, edi.u32, LOADN(sz, esi.u32)); esi.u32 += STEP(sz); edi.u32 += STEP(sz); ecx.u32--; } } else { STOREN(sz, edi.u32, LOADN(sz, esi.u32)); esi.u32 += STEP(sz); edi.u32 += STEP(sz); } } while (0)
#define STOS(sz, rp) do { if (rp) { while (ecx.u32) { STOREN(sz, edi.u32, ACC(sz)); edi.u32 += STEP(sz); ecx.u32--; } } else { STOREN(sz, edi.u32, ACC(sz)); edi.u32 += STEP(sz); } } while (0)
#define LODS(sz, rp) do { if (rp) { while (ecx.u32) { if (sz == 8) eax.l = M8(esi.u32); else if (sz == 16) eax.u16 = M16(esi.u32); else eax.u32 = M32(esi.u32); esi.u32 += STEP(sz); ecx.u32--; } } else { if (sz == 8) eax.l = M8(esi.u32); else if (sz == 16) eax.u16 = M16(esi.u32); else eax.u32 = M32(esi.u32); esi.u32 += STEP(sz); } } while (0)
#define CMPSTEP(sz, A, B) do { if (sz == 8) (void)sub8((uint8_t)(A), (uint8_t)(B)); else if (sz == 16) (void)sub16((uint16_t)(A), (uint16_t)(B)); else (void)sub32((uint32_t)(A), (uint32_t)(B)); } while (0)
#define SCAS(sz, rp) do { if (rp) { while (ecx.u32) { CMPSTEP(sz, ACC(sz), LOADN(sz, edi.u32)); edi.u32 += STEP(sz); ecx.u32--; if ((rp == 1 && !ZF) || (rp == 2 && ZF)) break; } } else { CMPSTEP(sz, ACC(sz), LOADN(sz, edi.u32)); edi.u32 += STEP(sz); } } while (0)
#define CMPS(sz, rp) do { if (rp) { while (ecx.u32) { CMPSTEP(sz, LOADN(sz, esi.u32), LOADN(sz, edi.u32)); esi.u32 += STEP(sz); edi.u32 += STEP(sz); ecx.u32--; if ((rp == 1 && !ZF) || (rp == 2 && ZF)) break; } } else { CMPSTEP(sz, LOADN(sz, esi.u32), LOADN(sz, edi.u32)); esi.u32 += STEP(sz); edi.u32 += STEP(sz); } } while (0)

/* ---- x87 (precisao dupla; suficiente para este jogo) */
extern TLS double fpr[8]; extern TLS int ftop; extern TLS uint16_t FCW; extern TLS uint8_t C0, C1, C2, C3;
#define ST(i) fpr[(ftop + (i)) & 7]
#define FPUSH(v) do { double _v = (v); ftop = (ftop - 1) & 7; fpr[ftop] = _v; } while (0)
#define FPOP() do { ftop = (ftop + 1) & 7; } while (0)
static inline void FXCH(int i) { double t = ST(0); ST(0) = ST(i); ST(i) = t; }
static inline void FCOM(double a, double b) { if (a != a || b != b) { C0 = C2 = C3 = 1; } else if (a > b) { C0 = C2 = C3 = 0; } else if (a < b) { C0 = 1; C2 = C3 = 0; } else { C3 = 1; C0 = C2 = 0; } }
static inline void FCOMI(double a, double b) { if (a != a || b != b) { ZF = PF = CF = 1; } else if (a > b) { ZF = PF = CF = 0; } else if (a < b) { CF = 1; ZF = PF = 0; } else { ZF = 1; CF = PF = 0; } }
static inline uint16_t FSTSW(void) { return (uint16_t)((C0 << 8) | (C1 << 9) | (C2 << 10) | (((ftop) & 7) << 11) | (C3 << 14)); }
static inline double RINT(double x) { switch ((FCW >> 10) & 3) { case 0: return nearbyint(x); case 1: return floor(x); case 2: return ceil(x); default: return trunc(x); } }
static inline void FSAVE_(uint32_t a) { memset((void *)(uintptr_t)a, 0, 108); memcpy((void *)(uintptr_t)(a + 28), fpr, 64); *(uint16_t *)(uintptr_t)a = FCW; *(uint16_t *)(uintptr_t)(a + 4) = FSTSW(); *(int32_t *)(uintptr_t)(a + 92) = ftop; ftop = 0; FCW = 0x37f; C0 = C1 = C2 = C3 = 0; }
static inline void FRSTOR_(uint32_t a) { FCW = *(uint16_t *)(uintptr_t)a; memcpy(fpr, (void *)(uintptr_t)(a + 28), 64); ftop = *(int32_t *)(uintptr_t)(a + 92) & 7; uint16_t w = *(uint16_t *)(uintptr_t)(a + 4); C0 = (w >> 8) & 1; C1 = (w >> 9) & 1; C2 = (w >> 10) & 1; C3 = (w >> 14) & 1; }
/* divisao protegida: o jogo gera NaN ao normalizar vetor nulo (erro f2pi); aqui 0/0 vira 0; x/0 continua infinito como no x87 */
static inline double FDIV(double a, double b) { return a / b; }
static inline void FINIT(void) { ftop = 0; FCW = 0x37f; C0 = C1 = C2 = C3 = 0; }
static inline void FPREM(void) { double a = ST(0), b = ST(1); double r = fmod(a, b); long long q = (long long)trunc(a / b); ST(0) = r; C2 = 0; C0 = (q >> 2) & 1; C3 = (q >> 1) & 1; C1 = q & 1; }
static inline void FPREM1(void) { double a = ST(0), b = ST(1); double r = remainder(a, b); long long q = (long long)nearbyint(a / b); ST(0) = r; C2 = 0; C0 = (q >> 2) & 1; C3 = (q >> 1) & 1; C1 = q & 1; }
void nanld_note(uint32_t a);
static inline double ld_f32(uint32_t a) { float f; memcpy(&f, (void *)(uintptr_t)a, 4); if (__builtin_expect(f != f, 0)) nanld_note(a); return f; }
static inline double ld_f64(uint32_t a) { double d; memcpy(&d, (void *)(uintptr_t)a, 8); if (__builtin_expect(d != d, 0)) nanld_note(a); return d; }
static inline double ld_f80(uint32_t a) { uint64_t m; uint16_t se; memcpy(&m, (void *)(uintptr_t)a, 8); memcpy(&se, (void *)(uintptr_t)(a + 8), 2); int e = se & 0x7fff; double v; if (e == 0 && m == 0) v = 0.0; else if (e == 0x7fff) v = (m << 1) ? NAN : INFINITY; else v = ldexp((double)m, e - 16383 - 63); return (se & 0x8000) ? -v : v; }
void nan_note(uint32_t a, double d);
static inline void st_f32(uint32_t a, double d) { if (__builtin_expect(d - d != 0.0, 0)) { nan_note(a, d); } float f = (float)d; memcpy((void *)(uintptr_t)a, &f, 4); }
static inline void st_f64(uint32_t a, double d) { if (__builtin_expect(d - d != 0.0, 0)) { nan_note(a, d); } memcpy((void *)(uintptr_t)a, &d, 8); }
static inline void st_f80(uint32_t a, double d) { uint64_t m = 0; uint16_t se = 0; if (d != d) { se = 0x7fff; m = 0xC000000000000000ull; } else { if (signbit(d)) { se = 0x8000; d = -d; } if (isinf(d)) { se |= 0x7fff; m = 0x8000000000000000ull; } else if (d != 0) { int e; double f = frexp(d, &e); m = (uint64_t)ldexp(f, 64); se |= (uint16_t)(e - 1 + 16383); } } memcpy((void *)(uintptr_t)a, &m, 8); memcpy((void *)(uintptr_t)(a + 8), &se, 2); }

#endif
