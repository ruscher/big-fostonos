/* game.c — ver game.h.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "game.h"
#include "../core/gamepad.h"
#include "../core/nav.h"
#include "../core/perf.h"
#include "../core/settings.h"
#include "../core/theme.h"
#include "../core/perfui.h"
#include "../screens/screens.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#define FRAME_MS   16                   /* 60 quadros por segundo no máximo */
#define MAX_DT_MS  100                  /* uma travada não vira um salto no jogo */
#define TAP_MS     300
#define TAP_SLOP   24
#define SWIPE_MIN  60
#define NDIRTY     128
#define PAUSE_BTN  (lv_area_t){ GAME_W - 58, 6, GAME_W - 8, 56 }   /* ⏸ no canto, área de toque */

static const game_def_t *const games[GAME__N] = { &game_bigblocks, &game_bigpulse, &game_neuro };

static const game_def_t *g;             /* o jogo aberto */
static uint16_t *buf;
static gsurf_t surf;
static lv_obj_t *canvas;
static lv_timer_t *frame_t;
static uint64_t last_us, play_us;       /* play_us: tempo de jogo, parado na pausa */
static bool paused, full_next;
static int pause_sel;
static bool prev_held[GB__N];
static uint32_t rng = 0x2545F491;
static struct { bool tap; int x, y, btn; } inj = { false, 0, 0, -1 };   /* game_demo */

/* toque, juntado entre um quadro e outro */
static struct {
    bool touching, began, ended, tap;
    int x, y, sx, sy, swipe;
    uint64_t t0_us;
} tch;

/* ------------------------------------------------------------ áreas sujas */

static lv_area_t dirty[NDIRTY];
static int ndirty;
static uint64_t st_present, st_copy, st_frames;      /* "game stat": bytes para a tela e entre camadas */

static int32_t area_sz(const lv_area_t *a) { return (a->x2 - a->x1 + 1) * (a->y2 - a->y1 + 1); }

static bool dirty_muted;

static void (*mute_hook)(int x, int y, int w, int h);

void g_dirty_mute(bool on) { dirty_muted = on; }
void g_dirty_hook(void (*fn)(int x, int y, int w, int h)) { mute_hook = fn; }
void g_count_copy(int bytes) { st_copy += (uint64_t)bytes; }

void g_dirty(int x, int y, int w, int h)
{
    if(w <= 0 || h <= 0) return;
    if(dirty_muted) { if(mute_hook) mute_hook(x, y, w, h); return; }
    lv_area_t a = { x, y, x + w - 1, y + h - 1 };
    /* junta com uma que já está perto, se a união não crescer demais */
    for(int i = 0; i < ndirty; i++) {
        lv_area_t u = { LV_MIN(a.x1, dirty[i].x1), LV_MIN(a.y1, dirty[i].y1), LV_MAX(a.x2, dirty[i].x2), LV_MAX(a.y2, dirty[i].y2) };
        if(area_sz(&u) <= (area_sz(&a) + area_sz(&dirty[i])) * 5 / 4 + 256) { dirty[i] = u; return; }
    }
    if(ndirty < NDIRTY) { dirty[ndirty++] = a; return; }
    int best = 0;                                        /* cheia: junta com a que cresce menos */
    int32_t grow = INT32_MAX;
    for(int i = 0; i < ndirty; i++) {
        lv_area_t u = { LV_MIN(a.x1, dirty[i].x1), LV_MIN(a.y1, dirty[i].y1), LV_MAX(a.x2, dirty[i].x2), LV_MAX(a.y2, dirty[i].y2) };
        int32_t gr = area_sz(&u) - area_sz(&dirty[i]);
        if(gr < grow) { grow = gr; best = i; }
    }
    dirty[best] = (lv_area_t){ LV_MIN(a.x1, dirty[best].x1), LV_MIN(a.y1, dirty[best].y1), LV_MAX(a.x2, dirty[best].x2), LV_MAX(a.y2, dirty[best].y2) };
}

void g_dirty_all(void) { ndirty = 1; dirty[0] = (lv_area_t){ 0, 0, GAME_W - 1, GAME_H - 1 }; }

/* Modo direto (no aparelho): as áreas sujas vão do buffer para o framebuffer, e o LVGL não
 * desenha enquanto o jogo está na tela (o toque continua chegando por ele). Pelo canvas, cada área
 * custava redesenhar também a tela de baixo: medido no BigPulse, 22,6 qps com 65 % da CPU do shell
 * e 26 ms por redesenho. Sem o framebuffer (simulador, capturas), vai pelo canvas. */
static uint8_t *fb_mem;
static int fb_line;
static bool direct, inv_off;

#ifdef BIGFOSTON_TARGET
static bool fb_map(void)
{
    if(fb_mem) return true;
    int fd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
    if(fd < 0) return false;
    struct fb_fix_screeninfo fi;
    struct fb_var_screeninfo vi;
    if(ioctl(fd, FBIOGET_FSCREENINFO, &fi) || ioctl(fd, FBIOGET_VSCREENINFO, &vi) || vi.bits_per_pixel != 16 ||
       vi.xres < GAME_W || vi.yres < GAME_H) {
        close(fd);
        return false;
    }
    /* o framebuffer do FS-707DC começa 0x30 bytes dentro da página e o mmap mapeia do começo
     * dela (o mesmo ajuste do lv_linux_fbdev.c): sem isso a imagem saía 24 pixels à esquerda */
    size_t page_off = fi.smem_start & (unsigned long)(sysconf(_SC_PAGESIZE) - 1);
    void *m = mmap(NULL, fi.smem_len + page_off, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if(m == MAP_FAILED) return false;
    fb_mem = (uint8_t *)m + page_off + (size_t)vi.yoffset * fi.line_length + (size_t)vi.xoffset * 2;
    fb_line = (int)fi.line_length;
    return true;
}
#endif

/* o LVGL desenha ou não por baixo do jogo (o contador dele: um lado por vez) */
static void lvgl_draw(bool on)
{
    if(on == !inv_off) return;
    inv_off = !on;
    lv_display_enable_invalidation(lv_display_get_default(), on);
    if(on) lv_obj_invalidate(lv_screen_active());
}

static void present(void)
{
    for(int i = 0; i < ndirty; i++) {
        const lv_area_t *a = &dirty[i];
        if(direct) {
            int w = a->x2 - a->x1 + 1;
            for(int y = a->y1; y <= a->y2; y++)
                memcpy(fb_mem + (size_t)y * fb_line + (size_t)a->x1 * 2, buf + y * GAME_W + a->x1, (size_t)w * 2);
            st_present += (uint64_t)w * (uint64_t)(a->y2 - a->y1 + 1) * 2;
        } else lv_obj_invalidate_area(canvas, a);
    }
    ndirty = 0;
}

uint16_t *game_fb(int *stride_px)
{
    if(!direct || !inv_off || !fb_mem) return NULL;
    *stride_px = fb_line / 2;
    return (uint16_t *)(void *)fb_mem;
}

/* algo do sistema por cima do jogo (diálogo, aviso, chamada): pausa e o LVGL volta a desenhar */
static bool something_on_top(void)
{
    lv_obj_t *top = lv_layer_top();
    for(uint32_t i = 0; i < lv_obj_get_child_count(top); i++) {
        lv_obj_t *c = lv_obj_get_child(top, (int32_t)i);
        if(c != canvas && c != perfui_tag_obj() && !lv_obj_has_flag(c, LV_OBJ_FLAG_HIDDEN)) return true;
    }
    return false;
}

/* ------------------------------------------------------------ utilidades */

uint32_t game_rand(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}

int game_rand_range(int lo, int hi) { return hi <= lo ? lo : lo + (int)(game_rand() % (uint32_t)(hi - lo + 1)); }

uint32_t game_time(void) { return (uint32_t)(play_us / 1000); }

void game_pause(void) { if(g && !paused) { paused = true; pause_sel = 0; full_next = true; } }

static void scores_path(char *out, size_t n)
{
    char dir[256];
    data_path(dir, sizeof dir, "jogos");
    mkdir(dir, 0755);
    snprintf(out, n, "%s/%s.txt", dir, g ? g->id : "jogo");
}

void game_scores(int out[5])
{
    memset(out, 0, sizeof(int) * 5);
    char p[300];
    scores_path(p, sizeof p);
    FILE *f = fopen(p, "r");
    if(!f) return;
    for(int i = 0; i < 5 && fscanf(f, "%d", &out[i]) == 1; i++) {}
    fclose(f);
}

int game_score_add(int score)
{
    if(score <= 0) return 0;
    int s[5];
    game_scores(s);
    int pos = 5;
    while(pos > 0 && score > s[pos - 1]) pos--;
    if(pos >= 5) return 0;
    memmove(&s[pos + 1], &s[pos], sizeof(int) * (size_t)(4 - pos));
    s[pos] = score;
    char p[300], tmp[310];
    scores_path(p, sizeof p);
    snprintf(tmp, sizeof tmp, "%s.tmp", p);
    FILE *f = fopen(tmp, "w");
    if(!f) return pos + 1;
    for(int i = 0; i < 5; i++) fprintf(f, "%d\n", s[i]);
    if(fclose(f) == 0) rename(tmp, p);
    return pos + 1;
}

/* ------------------------------------------------------------ entrada */

static bool in_area(int x, int y, lv_area_t a);
static bool want_pause;

static void read_input(gin_t *in)
{
    memset(in, 0, sizeof *in);
    gp_info_t gi;
    bool pb[PC__NBTN] = { 0 };
    if(gamepad_count() > 0 && gamepad_info(0, &gi)) {
        in->pad = true;
        gamepad_buttons_take(0, pb);                     /* uma troca por quadro: nenhuma perdida */
        in->ax = gi.ax[PC_LEFTX - PC__NBTN];
        in->ay = gi.ax[PC_LEFTY - PC__NBTN];
        static const struct { int pc, gb; } m[] = {
            { PC_A, GB_A }, { PC_B, GB_B }, { PC_X, GB_X }, { PC_Y, GB_Y }, { PC_LSHOULDER, GB_L }, { PC_RSHOULDER, GB_R },
            { PC_START, GB_START }, { PC_BACK, GB_SELECT }, { PC_DPUP, GB_UP }, { PC_DPDOWN, GB_DOWN },
            { PC_DPLEFT, GB_LEFT }, { PC_DPRIGHT, GB_RIGHT } };
        for(unsigned i = 0; i < sizeof m / sizeof m[0]; i++) in->held[m[i].gb] = pb[m[i].pc];
        if(pb[PC_GUIDE]) in->held[GB_START] = true;      /* o botão central também pausa */
        if(gi.ax[PC_LTRIGGER - PC__NBTN] > 600) in->held[GB_L] = true;
        if(gi.ax[PC_RTRIGGER - PC__NBTN] > 600) in->held[GB_R] = true;
        if(in->ax < -500) in->held[GB_LEFT] = true;     /* o analógico também é direcional */
        if(in->ax > 500) in->held[GB_RIGHT] = true;
        if(in->ay < -500) in->held[GB_UP] = true;
        if(in->ay > 500) in->held[GB_DOWN] = true;
    }
    if(inj.btn >= 0) { in->held[inj.btn] = true; inj.btn = -1; }
    for(int b = 0; b < GB__N; b++) {
        in->pressed[b] = in->held[b] && !prev_held[b];
        prev_held[b] = in->held[b];
    }
    /* um toque que começa no ⏸ é do motor: não chega ao jogo e pausa ao soltar */
    static bool on_pause_btn;
    if(tch.began && in_area(tch.sx, tch.sy, PAUSE_BTN)) on_pause_btn = true;
    if(on_pause_btn) {
        if(tch.ended) { if(tch.tap) want_pause = true; on_pause_btn = false; }
        tch.began = tch.ended = tch.tap = false;
        tch.swipe = 0;
        in->touching = false;
        return;
    }
    in->touching = tch.touching;
    in->tx = tch.x;
    in->ty = tch.y;
    in->began = tch.began;
    in->ended = tch.ended;
    in->sx = tch.sx;
    in->sy = tch.sy;
    in->held_ms = tch.touching ? (uint32_t)((perf_now_us() - tch.t0_us) / 1000) : 0;
    in->tap = tch.tap;
    in->swipe = tch.swipe;
    tch.began = tch.ended = tch.tap = false;
    tch.swipe = 0;
    if(inj.tap) {                                        /* um toque curto inteiro neste quadro */
        in->began = in->ended = in->tap = true;
        in->tx = in->sx = inj.x;
        in->ty = in->sy = inj.y;
        inj.tap = false;
    }
}

void game_demo(const char *cmd)
{
    static const char *names[GB__N] = { "UP", "DOWN", "LEFT", "RIGHT", "A", "B", "X", "Y", "L", "R", "START", "SELECT" };
    int a, b;
    if(sscanf(cmd, "seed %d", &a) == 1) rng = a ? (uint32_t)a : 1;
    else if(sscanf(cmd, "tap %d %d", &a, &b) == 2) { inj.tap = true; inj.x = a; inj.y = b; }
    else if(!strncmp(cmd, "btn ", 4)) {
        for(int i = 0; i < GB__N; i++) if(!strcmp(cmd + 4, names[i])) inj.btn = i;
    }
    else if(!strcmp(cmd, "pause")) game_pause();
    else if(!strcmp(cmd, "stat")) {                      /* no log do shell: por segundo, desde o último */
        static uint64_t t0, p0, c0, f0;
        uint64_t now = perf_now_us();
        if(t0 && now > t0) {
            double sec = (double)(now - t0) / 1e6;
            fprintf(stderr, "jogo: %.1f quadros/s, %.0f KB/s para a tela, %.0f KB/s entre camadas\n", (double)(st_frames - f0) / sec,
                    (double)(st_present - p0) / 1024.0 / sec, (double)(st_copy - c0) / 1024.0 / sec);
        }
        t0 = now; p0 = st_present; c0 = st_copy; f0 = st_frames;
    }
    else if(g && g->cmd) g->cmd(cmd);
}

static bool in_area(int x, int y, lv_area_t a) { return x >= a.x1 && x <= a.x2 && y >= a.y1 && y <= a.y2; }

static void on_touch(lv_event_t *e)
{
    lv_event_code_t c = lv_event_get_code(e);
    lv_indev_t *in = lv_indev_active();
    lv_point_t p = { tch.x, tch.y };
    if(in) lv_indev_get_point(in, &p);
    if(c == LV_EVENT_PRESSED) {
        tch.touching = tch.began = true;
        tch.x = tch.sx = p.x;
        tch.y = tch.sy = p.y;
        tch.t0_us = perf_now_us();
    } else if(c == LV_EVENT_PRESSING) {
        tch.x = p.x;
        tch.y = p.y;
    } else if(c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST) {
        if(!tch.touching) return;
        tch.touching = false;
        tch.ended = true;
        int dx = tch.x - tch.sx, dy = tch.y - tch.sy, adx = LV_ABS(dx), ady = LV_ABS(dy);
        uint32_t ms = (uint32_t)((perf_now_us() - tch.t0_us) / 1000);
        if(ms < TAP_MS && adx < TAP_SLOP && ady < TAP_SLOP) tch.tap = true;
        else if(LV_MAX(adx, ady) >= SWIPE_MIN) tch.swipe = adx > ady ? (dx < 0 ? GB_LEFT : GB_RIGHT) : (dy < 0 ? GB_UP : GB_DOWN);
    }
}

/* ------------------------------------------------------------ pausa */

static const bf_str_t pause_items[] = { S_GAME_CONTINUE, S_GAME_RESTART, S_GAME_EXIT };
#define NPAUSE 3

static lv_area_t pause_btn_area(int i) { return (lv_area_t){ 270, 196 + i * 70, 530, 252 + i * 70 }; }

static void draw_pause_icon(void)
{
    lv_area_t a = PAUSE_BTN;
    int cx = (a.x1 + a.x2) / 2, cy = (a.y1 + a.y2) / 2;
    g_disc(&surf, cx, cy, 19, 0x0000, 110);
    g_fill_a(&surf, cx - 7, cy - 9, 5, 18, 0xFFFF, 220);
    g_fill_a(&surf, cx + 2, cy - 9, 5, 18, 0xFFFF, 220);
}

static void draw_pause(void)
{
    g_fill_a(&surf, 0, 0, GAME_W, GAME_H, 0x0000, 170);
    g_round(&surf, 240, 110, 320, 300, 18, HEX565(0x161b2e), 256);
    g_frame(&surf, 240, 110, 320, 300, 2, HEX565(0x2f3a63));
    g_blocks_text(&surf, GAME_W / 2, 136, 5, 1, HEX565(0xffd166), tr(S_GAME_PAUSED));
    for(int i = 0; i < NPAUSE; i++) {
        lv_area_t a = pause_btn_area(i);
        bool sel = i == pause_sel;
        g_round(&surf, a.x1, a.y1, a.x2 - a.x1 + 1, a.y2 - a.y1 + 1, 12, sel ? HEX565(0x6a3df0) : HEX565(0x232a45), 256);
        if(sel) g_frame(&surf, a.x1, a.y1, a.x2 - a.x1 + 1, a.y2 - a.y1 + 1, 2, HEX565(0xb69cff));
        g_text(&surf, BF_FONT_M, (a.x1 + a.x2) / 2, (a.y1 + a.y2) / 2 - 12, 1, 0xFFFF, tr(pause_items[i]));
    }
}

static void pause_choose(int i)
{
    paused = false;
    full_next = true;
    if(i == 1) { play_us = 0; g->start(); }
    else if(i == 2) nav_back();
}

static void pause_input(const gin_t *in)
{
    int sel = pause_sel;
    if(in->pressed[GB_UP]) sel = (sel + NPAUSE - 1) % NPAUSE;
    if(in->pressed[GB_DOWN]) sel = (sel + 1) % NPAUSE;
    if(sel != pause_sel) { pause_sel = sel; draw_pause(); }
    if(in->pressed[GB_A]) { pause_choose(pause_sel); return; }
    if(in->pressed[GB_B] || in->pressed[GB_START]) { pause_choose(0); return; }
    if(in->tap) {
        for(int i = 0; i < NPAUSE; i++) if(in_area(in->tx, in->ty, pause_btn_area(i))) { pause_choose(i); return; }
    }
}

/* ------------------------------------------------------------ quadro */

static void frame(lv_timer_t *t)
{
    (void)t;
    if(!g) return;
    uint64_t now = perf_now_us();
    uint32_t dt = (uint32_t)((now - last_us) / 1000);
    last_us = now;
    if(dt > MAX_DT_MS) dt = MAX_DT_MS;
    if(direct) {                                         /* algo do sistema por cima: pausa e mostra */
        bool top = something_on_top();
        if(top && !inv_off) return;                      /* já está mostrando: espera sumir */
        if(top) { game_pause(); lvgl_draw(true); return; }
        if(!inv_off) { lvgl_draw(false); full_next = true; }   /* sumiu: o jogo volta à tela */
    }
    gin_t in;
    read_input(&in);
    if(paused) {
        want_pause = false;                              /* o ⏸ tocado na pausa não pausa de novo */
        if(full_next) { full_next = false; g->draw(&surf, true); draw_pause(); }
        pause_input(&in);
        if(!paused && g) { full_next = false; g->draw(&surf, true); draw_pause_icon(); }
        present();
        return;
    }
    if(in.pressed[GB_START] || want_pause) {
        want_pause = false;
        game_pause();
        g->draw(&surf, true);
        draw_pause();
        full_next = false;
        present();
        return;
    }
    play_us += (uint64_t)dt * 1000;
    g->update(dt, &in);
    if(!g) return;                                       /* o jogo saiu */
    st_frames++;
    bool full = full_next;
    full_next = false;
    g->draw(&surf, full);
    /* o ⏸ por cima do que o jogo redesenhou embaixo dele */
    lv_area_t pa = PAUSE_BTN;
    bool over = full;
    for(int i = 0; i < ndirty && !over; i++)
        over = !(dirty[i].x2 < pa.x1 || dirty[i].x1 > pa.x2 || dirty[i].y2 < pa.y1 || dirty[i].y1 > pa.y2);
    if(over) draw_pause_icon();
    present();
}

/* ------------------------------------------------------------ tela */

static void create(lv_obj_t *parent, int arg)
{
    lv_obj_set_style_bg_color(parent, lv_color_black(), 0);
    if(arg < 0 || arg >= GAME__N) arg = 0;
    buf = malloc((size_t)GAME_W * GAME_H * 2);
    if(!buf) { nav_back(); return; }
    memset(buf, 0, (size_t)GAME_W * GAME_H * 2);
    surf = (gsurf_t){ buf, GAME_W, GAME_H };
    canvas = lv_canvas_create(lv_layer_top());
    lv_canvas_set_buffer(canvas, buf, GAME_W, GAME_H, LV_COLOR_FORMAT_RGB565);
    lv_obj_set_pos(canvas, 0, 0);
    lv_obj_add_flag(canvas, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(canvas, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_SCROLL_CHAIN);
    lv_obj_add_event_cb(canvas, on_touch, LV_EVENT_ALL, NULL);
    g_set_canvas(canvas);
    memset(&tch, 0, sizeof tch);
    memset(prev_held, 0, sizeof prev_held);
    paused = false;
    ndirty = 0;
    rng ^= (uint32_t)perf_now_us();
    if(!rng) rng = 0x2545F491;
#ifdef BIGFOSTON_TARGET
    direct = fb_map();
#else
    direct = false;
#endif
    if(direct) lvgl_draw(false);
    gamepad_capture(true, NULL);                         /* o controle é do jogo, não da interface */
    g = games[arg];
    play_us = 0;
    g->start();
    full_next = true;
    last_us = perf_now_us();
    frame_t = lv_timer_create(frame, FRAME_MS, NULL);
    frame(frame_t);
}

static void destroy(void)
{
    if(frame_t) { lv_timer_delete(frame_t); frame_t = NULL; }
    if(g && g->leave) g->leave();
    g = NULL;
    gamepad_capture(false, NULL);
    lvgl_draw(true);                                     /* a interface volta a desenhar */
    direct = false;
    g_set_canvas(NULL);
    if(canvas) { lv_obj_delete(canvas); canvas = NULL; }
    free(buf);
    buf = NULL;
}

static const char *title_of(int arg) { return arg >= 0 && arg < GAME__N ? tr(games[arg]->title) : ""; }

const bf_screen_def_t scr_game_def = { create, destroy, S_GAME_BIGBLOCKS, title_of };
