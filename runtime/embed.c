/* Embute o exe original dentro do htruck_recomp.exe (so se HT_EMBED estiver definido na compilacao). */
#include <stddef.h>
#ifdef HT_EMBED
#define HT_S2(x) #x
#define HT_S(x) HT_S2(x)
#define HT_U HT_S(__USER_LABEL_PREFIX__)
__asm__(".section .rdata,\"dr\"\n.balign 16\n.globl " HT_U "ht_embed_start\n" HT_U "ht_embed_start:\n.incbin \"HTruck_original.exe\"\n.globl " HT_U "ht_embed_end\n" HT_U "ht_embed_end:\n.byte 0\n.text\n");
extern const unsigned char ht_embed_start[], ht_embed_end[];
const unsigned char *ht_embed_data(size_t *n) { *n = (size_t)(ht_embed_end - ht_embed_start); return ht_embed_start; }
#else
const unsigned char *ht_embed_data(size_t *n) { *n = 0; return 0; }
#endif
