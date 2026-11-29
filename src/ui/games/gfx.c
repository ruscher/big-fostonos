/* gfx.c — ver gfx.h.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "gfx.h"
#include <string.h>

static lv_obj_t *canvas;

void g_set_canvas(lv_obj_t *c) { canvas = c; }

/* recorta x, y, w, h no buffer; false se não sobra nada */
static bool clip(const gsurf_t *s, int *x, int *y, int *w, int *h)
{
    if(*x < 0) { *w += *x; *x = 0; }
    if(*y < 0) { *h += *y; *y = 0; }
    if(*x + *w > s->w) *w = s->w - *x;
    if(*y + *h > s->h) *h = s->h - *y;
    return *w > 0 && *h > 0;
}

static int isqrt(int v)
{
    if(v <= 0) return 0;
    int r = 0, b = 1 << 30;
    while(b > v) b >>= 2;
    while(b) {
        if(v >= r + b) { v -= r + b; r = (r >> 1) + b; }
        else r >>= 1;
        b >>= 2;
    }
    return r;
}

static uint16_t shade(uint16_t c, int amt)          /* amt > 0 clareia, < 0 escurece (0..256) */
{
    return amt >= 0 ? g_mix(c, 0xFFFF, amt) : g_mix(c, 0x0000, -amt);
}

void g_copy(gsurf_t *dst, const gsurf_t *src, int x, int y, int w, int h)
{
    if(!clip(dst, &x, &y, &w, &h)) return;
    for(int j = 0; j < h; j++) memcpy(dst->px + (y + j) * dst->w + x, src->px + (y + j) * src->w + x, (size_t)w * 2);
    g_count_copy(w * h * 2);
    g_dirty(x, y, w, h);
}

void g_fill(gsurf_t *s, int x, int y, int w, int h, uint16_t c)
{
    if(!clip(s, &x, &y, &w, &h)) return;
    for(int j = 0; j < h; j++) {
        uint16_t *p = s->px + (y + j) * s->w + x;
        for(int i = 0; i < w; i++) p[i] = c;
    }
    g_dirty(x, y, w, h);
}

void g_fill_a(gsurf_t *s, int x, int y, int w, int h, uint16_t c, int a)
{
    if(a >= 256) { g_fill(s, x, y, w, h, c); return; }
    if(a <= 0 || !clip(s, &x, &y, &w, &h)) return;
    for(int j = 0; j < h; j++) {
        uint16_t *p = s->px + (y + j) * s->w + x;
        for(int i = 0; i < w; i++) p[i] = g_mix(p[i], c, a);
    }
    g_dirty(x, y, w, h);
}

/* degradê com pontilhado ordenado (Bayer 4×4): em RGB565 dois tons escuros próximos viram faixas,
 * porque cada canal arredonda numa linha diferente */
void g_vgrad(gsurf_t *s, int x, int y, int w, int h, uint16_t top, uint16_t bottom)
{
    static const uint8_t bayer[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
    if(h <= 0) return;
    int r0 = (top >> 11) << 3, g0 = ((top >> 5) & 63) << 2, b0 = (top & 31) << 3;
    int r1 = (bottom >> 11) << 3, g1 = ((bottom >> 5) & 63) << 2, b1 = (bottom & 31) << 3;
    int xx = x, yy = y, ww = w, hh = h;
    if(!clip(s, &xx, &yy, &ww, &hh)) return;
    for(int j = yy - y; j < yy - y + hh; j++) {
        int a = h > 1 ? j * 256 / (h - 1) : 0;
        int r = r0 + (r1 - r0) * a / 256, g = g0 + (g1 - g0) * a / 256, b = b0 + (b1 - b0) * a / 256;
        uint16_t *p = s->px + (y + j) * s->w + xx;
        const uint8_t *row = bayer[(y + j) & 3];
        for(int i = 0; i < ww; i++) {
            int d = row[(xx + i) & 3];                       /* 0..15 */
            int rr = (r + d / 2) >> 3, gg = (g + d / 4) >> 2, bb = (b + d / 2) >> 3;
            if(rr > 31) rr = 31;
            if(gg > 63) gg = 63;
            if(bb > 31) bb = 31;
            p[i] = (uint16_t)(rr << 11 | gg << 5 | bb);
        }
    }
    g_dirty(xx, yy, ww, hh);
}

void g_frame(gsurf_t *s, int x, int y, int w, int h, int t, uint16_t c)
{
    g_fill(s, x, y, w, t, c);
    g_fill(s, x, y + h - t, w, t, c);
    g_fill(s, x, y + t, t, h - 2 * t, c);
    g_fill(s, x + w - t, y + t, t, h - 2 * t, c);
}

void g_round(gsurf_t *s, int x, int y, int w, int h, int r, uint16_t c, int a)
{
    if(r * 2 > h) r = h / 2;
    if(r * 2 > w) r = w / 2;
    for(int j = 0; j < h; j++) {
        /* dy: quantas linhas faltam para o fim da curva do canto (0 no meio) */
        int dy = j < r ? r - j : j >= h - r ? j - (h - r - 1) : 0;
        int inset = dy ? r - isqrt(r * r - (dy - 1) * (dy - 1)) : 0;
        g_fill_a(s, x + inset, y + j, w - 2 * inset, 1, c, a);
    }
}

void g_disc(gsurf_t *s, int cx, int cy, int r, uint16_t c, int a)
{
    if(r <= 0) { g_fill_a(s, cx, cy, 1, 1, c, a); return; }
    for(int dy = -r; dy <= r; dy++) {
        int hw = isqrt(r * r - dy * dy);
        g_fill_a(s, cx - hw, cy + dy, 2 * hw + 1, 1, c, a);
    }
}

void g_ring(gsurf_t *s, int cx, int cy, int r, int t, uint16_t c, int a)
{
    int ri = r - t;
    for(int dy = -r; dy <= r; dy++) {
        int ho = isqrt(r * r - dy * dy);
        int hi = dy > -ri && dy < ri ? isqrt(ri * ri - dy * dy) : -1;
        if(hi < 0) g_fill_a(s, cx - ho, cy + dy, 2 * ho + 1, 1, c, a);
        else {
            g_fill_a(s, cx - ho, cy + dy, ho - hi, 1, c, a);
            g_fill_a(s, cx + hi + 1, cy + dy, ho - hi, 1, c, a);
        }
    }
}

void g_glow(gsurf_t *s, int cx, int cy, int r, uint16_t c, int a)
{
    if(r <= 0) return;
    int r2 = r * r;
    int x = cx - r, y = cy - r, w = 2 * r + 1, h = 2 * r + 1;
    if(!clip(s, &x, &y, &w, &h)) return;
    for(int j = 0; j < h; j++) {
        int dy = y + j - cy;
        uint16_t *p = s->px + (y + j) * s->w + x;
        for(int i = 0; i < w; i++) {
            int dx = x + i - cx, d2 = dx * dx + dy * dy;
            if(d2 >= r2) continue;
            int k = a * (r2 - d2) / r2;                  /* mais forte no centro */
            p[i] = g_mix(p[i], c, k * k / 256);
        }
    }
    g_dirty(x, y, w, h);
}

void g_line(gsurf_t *s, int x0, int y0, int x1, int y1, int t, uint16_t c, int a)
{
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y1 - y0 : y0 - y1;
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx - dy, r = t / 2;
    for(;;) {
        if(t <= 1) g_fill_a(s, x0, y0, 1, 1, c, a);
        else if(t == 2) g_fill_a(s, x0, y0, 2, 2, c, a);
        else g_fill_a(s, x0 - r, y0 - r, t, t, c, a);
        if(x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if(e2 > -dy) { err -= dy; x0 += sx; }
        if(e2 < dx) { err += dx; y0 += sy; }
    }
}

void g_block(gsurf_t *s, int x, int y, int size, uint16_t c)
{
    int b = size >= 20 ? 3 : 2;
    g_fill(s, x, y, size, size, c);
    g_fill(s, x, y, size, b, shade(c, 110));             /* luz por cima e pela esquerda */
    g_fill(s, x, y, b, size, shade(c, 80));
    g_fill(s, x, y + size - b, size, b, shade(c, -110));  /* sombra embaixo e à direita */
    g_fill(s, x + size - b, y, b, size, shade(c, -80));
    g_fill(s, x + b + 1, y + b + 1, size / 5, size / 5, shade(c, 170));   /* brilho */
}

/* ------------------------------------------------------------ texto do sistema */

int g_text_w(const lv_font_t *f, const char *txt)
{
    lv_point_t sz;
    lv_text_get_size(&sz, txt, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return sz.x;
}

void g_text(gsurf_t *s, const lv_font_t *f, int x, int y, int align, uint16_t c, const char *txt)
{
    if(!canvas || !txt || !*txt) return;
    int w = g_text_w(f, txt), h = lv_font_get_line_height(f);
    if(align == 1) x -= w / 2;
    else if(align == 2) x -= w;
    lv_layer_t layer;
    lv_canvas_init_layer(canvas, &layer);
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.font = f;
    d.color = lv_color_make((uint8_t)((c >> 8) & 0xF8), (uint8_t)((c >> 3) & 0xFC), (uint8_t)(c << 3));
    d.text = txt;
    lv_area_t a = { x, y, x + w, y + h - 1 };
    lv_draw_label(&layer, &d, &a);
    lv_canvas_finish_layer(canvas, &layer);
    int dx = x, dy = y, dw = w + 1, dh = h;
    if(clip(s, &dx, &dy, &dw, &dh)) g_dirty(dx, dy, dw, dh);
}

/* ------------------------------------------------------------ texto de blocos 5x7 */

/* cada caractere: 7 linhas de 5 bits (bit 4 à esquerda) */
static const struct { char ch; uint8_t row[7]; } glyphs[] = {
    { 'A', { 0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 } }, { 'B', { 0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E } },
    { 'C', { 0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E } }, { 'D', { 0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E } },
    { 'E', { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F } }, { 'F', { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10 } },
    { 'G', { 0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F } }, { 'H', { 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 } },
    { 'I', { 0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E } }, { 'J', { 0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C } },
    { 'K', { 0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11 } }, { 'L', { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F } },
    { 'M', { 0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11 } }, { 'N', { 0x11, 0x11, 0x19, 0x15, 0x13, 0x11, 0x11 } },
    { 'O', { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E } }, { 'P', { 0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10 } },
    { 'Q', { 0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D } }, { 'R', { 0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11 } },
    { 'S', { 0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E } }, { 'T', { 0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 } },
    { 'U', { 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E } }, { 'V', { 0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04 } },
    { 'W', { 0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A } }, { 'X', { 0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11 } },
    { 'Y', { 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04 } }, { 'Z', { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F } },
    { '0', { 0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E } }, { '1', { 0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E } },
    { '2', { 0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F } }, { '3', { 0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E } },
    { '4', { 0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02 } }, { '5', { 0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E } },
    { '6', { 0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E } }, { '7', { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 } },
    { '8', { 0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E } }, { '9', { 0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C } },
    { '!', { 0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04 } }, { '?', { 0x0E, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04 } },
    { '.', { 0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C } }, { ',', { 0x00, 0x00, 0x00, 0x00, 0x0C, 0x04, 0x08 } },
    { ':', { 0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00 } }, { '-', { 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00 } },
    { '+', { 0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00 } }, { 'x', { 0x00, 0x00, 0x11, 0x0A, 0x04, 0x0A, 0x11 } },
    { '/', { 0x01, 0x01, 0x02, 0x04, 0x08, 0x10, 0x10 } }, { '%', { 0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03 } },
    { '\'', { 0x04, 0x04, 0x08, 0x00, 0x00, 0x00, 0x00 } }, { '#', { 0x0A, 0x0A, 0x1F, 0x0A, 0x1F, 0x0A, 0x0A } },
    { '<', { 0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02 } }, { '>', { 0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08 } },
};

static const uint8_t *glyph(char ch)
{
    if(ch >= 'a' && ch <= 'z' && ch != 'x') ch = (char)(ch - 'a' + 'A');
    for(size_t i = 0; i < sizeof glyphs / sizeof glyphs[0]; i++) if(glyphs[i].ch == ch) return glyphs[i].row;
    return NULL;                                         /* espaço e o que não tem desenho */
}

int g_blocks_w(int scale, const char *txt)
{
    int n = (int)strlen(txt);
    return n ? n * 6 * scale - scale : 0;
}

void g_blocks_text(gsurf_t *s, int x, int y, int scale, int align, uint16_t c, const char *txt)
{
    int w = g_blocks_w(scale, txt);
    if(align == 1) x -= w / 2;
    else if(align == 2) x -= w;
    for(const char *p = txt; *p; p++, x += 6 * scale) {
        const uint8_t *g = glyph(*p);
        if(!g) continue;
        for(int r = 0; r < 7; r++)
            for(int b = 0; b < 5; b++)
                if(g[r] & (0x10 >> b)) g_fill(s, x + b * scale, y + r * scale, scale, scale, c);
    }
}
