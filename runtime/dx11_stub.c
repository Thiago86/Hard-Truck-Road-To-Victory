/* usado quando dx11.c nao compila: o jogo segue pelo caminho antigo */
#include "dx11.h"
int dx11_init(void *hwnd) { (void)hwnd; return 0; }
int dx11_frame(const unsigned *b, int w, int h, int m, int fx, int s, int *rx, int *ry, int *rw, int *rh) { (void)b; (void)w; (void)h; (void)m; (void)fx; (void)s; (void)rx; (void)ry; (void)rw; (void)rh; return 0; }
void dx11_shutdown(void) {}
int dx11_frame2(const unsigned *f, const unsigned *c, int w, int h, int m, int fx, int s, int *rx, int *ry, int *rw, int *rh) { (void)f; (void)c; (void)w; (void)h; (void)m; (void)fx; (void)s; (void)rx; (void)ry; (void)rw; (void)rh; return 0; }
