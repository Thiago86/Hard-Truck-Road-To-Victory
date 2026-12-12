/* Camada de apresentacao DirectX 11 (etapa 1): recebe o quadro pronto do jogo (BGRA 32 bits) e mostra na janela
   com escala, upscale, scanlines e filtro CRT. */
#ifndef HT_DX11_H
#define HT_DX11_H
int  dx11_init(void *hwnd);          /* 1 = ok */
/* modo: 0 = proporcao original, 1 = esticada, 2 = inteiro (pixel perfeito). fx (bits 0-7): 0 nada, 1 scanlines, 2 CRT curvo, 3 CRT curvo+scanlines, 4 CRT plano, 5 CRT plano+scanlines; bits 8-9: FXAA (0 nada, 1 leve, 2 normal, 3 forte); bits 10-11: nitidez (0/1/2); bits 12-13: escala (0 linear, 1 bicubica nitida, 2 bicubica Mitchell).
   devolve o retangulo usado (em pixels da area cliente da janela) */
int  dx11_frame(const unsigned *bgra, int w, int h, int mode, int fx, int sync, int *rx, int *ry, int *rw, int *rh);
int  dx11_frame2(const unsigned *final_, const unsigned *cena, int w, int h, int mode, int fx, int sync, int *rx, int *ry, int *rw, int *rh);
void dx11_shutdown(void);
#endif
