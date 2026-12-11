#ifndef SHIM_H
#define SHIM_H
#include "recomp.h"
struct Shim;
typedef uint32_t (*ShimFn)(const uint32_t *a, const struct Shim *s);
/* nargs < 0: cdecl/varargs (o shim le a pilha); host: contexto do shim */
typedef struct Shim { const char *name; int nargs; ShimFn fn; void *host; } Shim;
uint32_t low_alloc(uint32_t n);
void low_free(uint32_t p);
uint32_t va_alloc(uint32_t n);
uint32_t stub_register_dyn(const char *name, int nargs, ShimFn fn, void *host);
const Shim *winshim_find(const char *dll, const char *name);
void winshim_init(const char *exe_path);
#endif

#ifdef _WIN32
const Shim *winshim_generic(const char *dll, const char *name);
#endif
