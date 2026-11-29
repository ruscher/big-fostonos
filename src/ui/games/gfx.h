/* gfx.h — desenho dos jogos num buffer RGB565 (o de um lv_canvas, games/game.c).
 *
 * Tudo recorta na borda do buffer e marca a área desenhada como suja (g_dirty): o motor copia
 * para a tela só o que mudou. Sem ponto flutuante nas rotinas de pixel (o ARM1176 não tem FPU).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef BF_GAMES_GFX_H
#define BF_GAMES_GFX_H
#include "lvgl.h"
#include <stdbool.h>
#include <stdint.h>

#define RGB565(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
#define HEX565(h) RGB565(((h) >> 16) & 0xFF, ((h) >> 8) & 0xFF, (h) & 0xFF)

typedef struct {
    uint16_t *px;
    int w, h;
} gsurf_t;

/* a área suja do quadro: o motor junta e copia para a tela */
void g_dirty(int x, int y, int w, int h);
void g_dirty_all(void);
/* desenhando numa camada fora da tela (a cena do BigPulse): nada vira área suja */
void g_dirty_mute(bool on);
/* com a área suja desligada, quem quer saber o que foi desenhado (os ladrilhos da arena do
 * NeuroDefender) recebe cada retângulo aqui; NULL desliga */
void g_dirty_hook(void (*fn)(int x, int y, int w, int h));
/* conta bytes copiados entre camadas ("game stat") */
void g_count_copy(int bytes);
/* copia um retângulo de outra camada do mesmo tamanho (apagar o que se moveu) */
void g_copy(gsurf_t *dst, const gsurf_t *src, int x, int y, int w, int h);

/* mistura RGB565: a (0..256) de c sobre d */
static inline uint16_t g_mix(uint16_t d, uint16_t c, int a)
{
    if(a >= 256) return c;
    if(a <= 0) return d;
    /* os três canais afastados em 32 bits (verde em cima): c·a + d·(32−a) cabe sem invadir */
    uint32_t a5 = (uint32_t)a >> 3;
    uint32_t dd = (d | ((uint32_t)d << 16)) & 0x07E0F81F, cc = (c | ((uint32_t)c << 16)) & 0x07E0F81F;
    uint32_t r = ((cc * a5 + dd * (32 - a5)) >> 5) & 0x07E0F81F;
    return (uint16_t)(r | (r >> 16));
}

void g_fill(gsurf_t *s, int x, int y, int w, int h, uint16_t c);
void g_fill_a(gsurf_t *s, int x, int y, int w, int h, uint16_t c, int a);     /* a: 0..256 */
void g_vgrad(gsurf_t *s, int x, int y, int w, int h, uint16_t top, uint16_t bottom);
void g_frame(gsurf_t *s, int x, int y, int w, int h, int t, uint16_t c);       /* contorno, espessura t */
void g_round(gsurf_t *s, int x, int y, int w, int h, int r, uint16_t c, int a); /* retângulo arredondado */
void g_line(gsurf_t *s, int x0, int y0, int x1, int y1, int t, uint16_t c, int a);
void g_disc(gsurf_t *s, int cx, int cy, int r, uint16_t c, int a);
void g_ring(gsurf_t *s, int cx, int cy, int r, int t, uint16_t c, int a);
void g_glow(gsurf_t *s, int cx, int cy, int r, uint16_t c, int a);              /* disco que esmaece na borda */
/* bloco das peças: face, borda clara, sombra escura e um brilho no canto */
void g_block(gsurf_t *s, int x, int y, int size, uint16_t c);

/* texto com as fontes do sistema (bf_font_*): align 0 esquerda, 1 centro, 2 direita */
void g_text(gsurf_t *s, const lv_font_t *f, int x, int y, int align, uint16_t c, const char *txt);
int  g_text_w(const lv_font_t *f, const char *txt);
/* texto de blocos 5x7 (títulos, placares grandes), escala em pixels por ponto */
void g_blocks_text(gsurf_t *s, int x, int y, int scale, int align, uint16_t c, const char *txt);
int  g_blocks_w(int scale, const char *txt);

/* o lv_canvas que desenha o texto (game.c) */
void g_set_canvas(lv_obj_t *canvas);
#endif
