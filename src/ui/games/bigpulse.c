/* bigpulse.c — BigPulse, o jogo de reflexo do instalador do BigLinux (BigPulse.qml, versão do
 * Pulse de https://pulse.talesam.org), no FOSTON (docs/jogos-nativos/03-bigpulse.md).
 *
 * Um ponteiro corre pelo contorno de uma forma (círculo, hexágono, pentágono, quadrado,
 * triângulo); tocar quando ele está dentro do tubo de luz inverte o sentido e acelera. As
 * constantes são as do original (velocidade, fases, tubo que encolhe, especiais, perfeito,
 * compensação de atraso). Sem o tremor da tela (no FOSTON seria a tela inteira por quadro): no
 * lugar dele, um clarão no contorno.
 *
 * Camadas: base (fundo, estrelas, ecos da forma), cena (base + contorno + tubos, refeita só
 * quando muda) e a tela (cena + ponteiro, partículas e textos). Por quadro, apaga o que se
 * moveu copiando da cena e desenha de novo: poucos milhares de pixels.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "game.h"
#include "../core/theme.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* constantes do original */
static const int shapes_sides[5] = { 96, 6, 5, 4, 3 };      /* círculo, hexágono, pentágono, quadrado, triângulo */
#define SHAPE_EVERY     8
#define HITS_PER_PHASE  40
#define START_LAPS      0.5f
#define MAX_LAPS        (1.0f / 0.6f)
#define LAPS_GROWTH     1.015f
#define PHASE_SPEED     1.15f
#define ZONE_STEP_DEG   3.0f
#define ZONE_START_DEG  32.0f
#define ZONE_MIN_DEG    13.0f
#define ZONE_SHRINK     0.18f
#define TAP_GRACE       0.04f
#define LAT_COMP        0.12f
#define PERFECT_FRAC    0.28f
#define SPECIAL_AFTER   8
#define GHOST_VISIBLE   0.6f
#define NPART           64
#define NFB             4

#define CX 400
#define CY 240
#define RADIUS 140

#define C_BG1 HEX565(0x070a18)
#define C_BG2 HEX565(0x131a33)
#define C_RING HEX565(0xe6edf3)
#define C_ACCENT HEX565(0x00e5ff)
#define C_GOLD HEX565(0xffc857)
#define C_DOUBLE HEX565(0x4ade80)
#define C_GHOST HEX565(0xb57bff)
#define C_SHIELD HEX565(0x7dd3fc)
#define C_MISS HEX565(0xff5570)
#define C_DIM HEX565(0x8a93a6)

enum { ST_DEMO, ST_PLAY, ST_OVER };
enum { T_NORMAL, T_GOLD, T_DOUBLE, T_GHOST, T_SHIELD };

static struct {
    int st;
    int score, phase, perfect_streak, shape;
    float laps, dir, ptr;                           /* ptr: posição no perímetro */
    float zone_half;
    struct { float c; int t; float at; } tg[2];
    int ntg, ti;
    bool shield, was_inside;
    float ready, clock, over_since;
    float flash;                                    /* contorno aceso até zerar (JÁ!, fim) */
    float glow, gx, gy;                             /* o clarão no ponto do acerto */
    uint16_t glow_c;
    float demo_tap_wait;
    struct { float x, y, vx, vy, life, total; uint16_t c; int sz; } part[NPART];
    struct { char txt[32]; uint16_t c; float t; } fb[NFB];
    int rank;
} P;

/* a forma */
static float vx_[96], vy_[96], cum[97], perim = 1;
static int nverts;

/* camadas */
static uint16_t *base_px, *scene_px;
static gsurf_t base, scene;
static bool scene_dirty, base_dirty;
/* o que está desenhado na tela por cima da cena (para apagar no próximo quadro) */
static lv_area_t drawn[NPART + 8];
static int ndrawn;
static int shown_score = -1, shown_phase = -1, shown_best = -1, shown_shield = -1, shown_st = -1;
static float ghost_hidden_at = -1;
static int best_cache = -1;                         /* o maior recorde (o arquivo só na entrada e ao gravar) */

static float fmodp(float a, float m) { float r = fmodf(a, m); return r < 0 ? r + m : r; }
static float frand(void) { return (float)(game_rand() & 0xFFFF) / 65536.0f; }

static void build_shape(int idx)
{
    P.shape = idx;
    int n = shapes_sides[idx];
    nverts = n;
    for(int i = 0; i < n; i++) {
        float a = -3.14159265f / 2 + (float)i / (float)n * 6.2831853f;
        vx_[i] = CX + cosf(a) * RADIUS;
        vy_[i] = CY + sinf(a) * RADIUS;
    }
    cum[0] = 0;
    for(int i = 0; i < n; i++) {
        int j = (i + 1) % n;
        float dx = vx_[j] - vx_[i], dy = vy_[j] - vy_[i];
        cum[i + 1] = cum[i] + sqrtf(dx * dx + dy * dy);
    }
    perim = cum[n];
    base_dirty = scene_dirty = true;
}

static void point_at(float s, float *x, float *y)
{
    s = fmodp(s, perim);
    for(int i = 0; i < nverts; i++)
        if(s < cum[i + 1]) {
            float seg = cum[i + 1] - cum[i], t = seg <= 0 ? 0 : (s - cum[i]) / seg;
            int j = (i + 1) % nverts;
            *x = vx_[i] + (vx_[j] - vx_[i]) * t;
            *y = vy_[i] + (vy_[j] - vy_[i]) * t;
            return;
        }
    *x = vx_[0];
    *y = vy_[0];
}

static void tangent_at(float s, float *tx, float *ty)
{
    s = fmodp(s, perim);
    for(int i = 0; i < nverts; i++)
        if(s < cum[i + 1]) {
            int j = (i + 1) % nverts;
            float dx = vx_[j] - vx_[i], dy = vy_[j] - vy_[i], l = sqrtf(dx * dx + dy * dy);
            if(l < 0.001f) l = 1;
            *tx = dx / l;
            *ty = dy / l;
            return;
        }
    *tx = 1;
    *ty = 0;
}

static float dist_on(float a, float b)
{
    float d = fmodp(a - b, perim);
    return d < perim - d ? d : perim - d;
}

static float tolerance(void) { return P.zone_half + perim * P.laps * TAP_GRACE; }

/* distância ao centro do tubo, perdoando do lado "atrasado" o que o vídeo rouba do jogador */
static float late_dist(void)
{
    float ahead = fmodp((P.tg[P.ti].c - P.ptr) * P.dir, perim);
    if(ahead <= perim / 2) return ahead;
    float d = (perim - ahead) - perim * P.laps * LAT_COMP;
    return d > 0 ? d : 0;
}

static uint16_t tube_color(int t)
{
    static const uint16_t c[5] = { C_ACCENT, C_GOLD, C_DOUBLE, C_GHOST, C_SHIELD };
    return c[t];
}

static void feedback(const char *txt, uint16_t c)
{
    if(P.fb[NFB - 1].t > 0) memmove(&P.fb[0], &P.fb[1], sizeof P.fb[0] * (NFB - 1));
    int i = 0;
    while(i < NFB - 1 && P.fb[i].t > 0) i++;
    snprintf(P.fb[i].txt, sizeof P.fb[i].txt, "%s", txt);
    P.fb[i].c = c;
    P.fb[i].t = 1.0f;
}

static void burst(uint16_t c, int count, float vmin, float vmax, float life)
{
    float px, py;
    point_at(P.ptr, &px, &py);
    for(int k = 0; k < count; k++) {
        int i = 0;
        while(i < NPART && P.part[i].life > 0) i++;
        if(i == NPART) return;
        float a = frand() * 6.2831853f, sp = vmin + frand() * (vmax - vmin);
        P.part[i].x = px;
        P.part[i].y = py;
        P.part[i].vx = cosf(a) * sp;
        P.part[i].vy = sinf(a) * sp;
        P.part[i].life = P.part[i].total = life;
        P.part[i].c = c;
        P.part[i].sz = 3 + (int)(game_rand() % 4);
    }
}

static void shrink_zone(void)
{
    int in_phase = P.score % HITS_PER_PHASE;
    float start = ZONE_START_DEG - ZONE_STEP_DEG * (float)(P.phase - 1);
    float deg = start - (float)in_phase * ZONE_SHRINK;
    if(deg < ZONE_MIN_DEG) deg = ZONE_MIN_DEG;
    P.zone_half = perim * deg / 360.0f * 0.5f;
    scene_dirty = true;
}

static void spawn_targets(void)
{
    P.ti = 0;
    int kind = T_NORMAL;
    if(P.score >= SPECIAL_AFTER) {
        float r = frand();
        if(r < 0.12f) kind = T_GOLD;
        else if(r < 0.20f && P.score >= 14) kind = T_DOUBLE;
        else if(r < 0.28f && P.score >= 22) kind = T_GHOST;
        else if(r < 0.34f && !P.shield && P.score >= 10) kind = T_SHIELD;
    }
    float first = fmodp(P.ptr + P.dir * (0.35f + frand() * 0.30f) * perim, perim);
    P.tg[0].c = first;
    P.tg[0].t = kind;
    P.tg[0].at = P.clock;
    P.ntg = 1;
    if(kind == T_DOUBLE) {
        P.tg[1].c = fmodp(first + P.dir * (0.20f + frand() * 0.15f) * perim, perim);
        P.tg[1].t = T_DOUBLE;
        P.tg[1].at = P.clock;
        P.ntg = 2;
    }
    P.was_inside = false;
    ghost_hidden_at = -1;
    scene_dirty = true;
}

static void reset_run(bool play)
{
    P.score = 0;
    P.phase = 1;
    P.laps = START_LAPS;
    P.dir = 1;
    P.ptr = 0;
    P.perfect_streak = 0;
    P.flash = 0;
    P.shield = false;
    memset(P.fb, 0, sizeof P.fb);
    P.st = play ? ST_PLAY : ST_DEMO;
    P.ready = play ? 1.2f : 0;
    P.rank = 0;
    build_shape(0);
    shrink_zone();
    spawn_targets();
    if(play) feedback(tr(S_BP_READY), C_GOLD);
}

static void die(void)
{
    if(P.st != ST_PLAY) { spawn_targets(); return; }       /* a demonstração nunca perde */
    burst(C_MISS, 32, 150, 400, 0.6f);
    P.st = ST_OVER;
    P.over_since = P.clock;
    P.flash = 0.25f;
    scene_dirty = true;
    P.rank = game_score_add(P.score);
    best_cache = -1;
}

static void lose_or_shield(void)
{
    if(P.st == ST_PLAY && P.shield) {                       /* o escudo segura um erro */
        P.shield = false;
        feedback(tr(S_BP_SHIELD_FB), C_SHIELD);
        P.was_inside = false;
        spawn_targets();
        return;
    }
    die();
}

static void finalize_hit(float dist, int t)
{
    char b[40];
    P.score++;
    bool perfect = dist <= P.zone_half * PERFECT_FRAC;
    if(perfect) {
        P.perfect_streak++;
        snprintf(b, sizeof b, tr(S_BP_PERFECT), P.perfect_streak + 1 > 9 ? 9 : P.perfect_streak + 1);
        feedback(b, C_GOLD);
        burst(C_GOLD, 40, 180, 460, 0.7f);
    } else {
        P.perfect_streak = 0;
        burst(t == T_GOLD ? C_GOLD : C_ACCENT, 22, 120, 320, 0.5f);
    }
    if(t == T_GOLD) feedback(tr(S_BP_GOLD), C_GOLD);
    if(t == T_SHIELD && !P.shield) { P.shield = true; feedback(tr(S_BP_SHIELD_FB), C_SHIELD); }
    P.laps = P.laps * LAPS_GROWTH > MAX_LAPS ? MAX_LAPS : P.laps * LAPS_GROWTH;
    P.dir = -P.dir;
    /* o clarão fica no ponto do acerto: acender o contorno inteiro refazia a área da forma duas
     * vezes por acerto (1,1 MB copiado), medido */
    P.glow = 0.25f;
    P.glow_c = perfect || t == T_GOLD ? C_GOLD : C_RING;
    point_at(P.ptr, &P.gx, &P.gy);
    if(P.score % HITS_PER_PHASE == 0) {
        P.phase++;
        float l = START_LAPS * powf(PHASE_SPEED, (float)(P.phase - 1));
        P.laps = l > MAX_LAPS ? MAX_LAPS : l;
        snprintf(b, sizeof b, tr(S_BP_PHASE_FB), P.phase);
        feedback(b, C_ACCENT);
        burst(C_ACCENT, 40, 180, 460, 0.7f);
    }
    int next_shape = (P.score / SHAPE_EVERY) % 5;
    if(next_shape != P.shape) {
        float keep = P.ptr / perim;
        build_shape(next_shape);
        P.ptr = keep * perim;
    }
    shrink_zone();
    spawn_targets();
}

static void do_tap(bool autom)
{
    int t = P.tg[P.ti].t;
    float dist = autom ? dist_on(P.ptr, P.tg[P.ti].c) : late_dist();
    if(dist > tolerance()) { lose_or_shield(); return; }
    if(!autom) P.ptr = fmodp(P.ptr - perim * P.laps * LAT_COMP * P.dir, perim);   /* volta ao que o jogador viu */
    if(P.ti < P.ntg - 1) {                                   /* o primeiro de um duplo */
        P.ti++;
        P.was_inside = false;
        feedback("1/2", C_DOUBLE);
        burst(C_DOUBLE, 14, 120, 320, 0.5f);
        scene_dirty = true;
        return;
    }
    finalize_hit(dist, t);
}

static void tap(void)
{
    if(P.st == ST_OVER) { if(P.clock - P.over_since > 0.7f) reset_run(true); return; }
    if(P.st == ST_DEMO) { reset_run(true); return; }         /* o jogador assume a demonstração */
    if(P.ready > 0) return;
    do_tap(false);
}

static void start(void)
{
    memset(&P, 0, sizeof P);
    if(!base_px) base_px = malloc((size_t)GAME_W * GAME_H * 2);
    if(!scene_px) scene_px = malloc((size_t)GAME_W * GAME_H * 2);
    base = (gsurf_t){ base_px, GAME_W, GAME_H };
    scene = (gsurf_t){ scene_px, GAME_W, GAME_H };
    reset_run(false);
    shown_st = -1;
    best_cache = -1;
}

static void leave(void)
{
    free(base_px);
    free(scene_px);
    base_px = scene_px = NULL;
}

static void update(uint32_t dt_ms, const gin_t *in)
{
    float dt = (float)dt_ms / 1000.0f;
    if(dt > 0.05f) dt = 0.05f;
    P.clock += dt;
    /* o toque vale quando o dedo encosta, como no celular (não ao soltar) */
    if(in->began || in->pressed[GB_A] || in->pressed[GB_B] || in->pressed[GB_X] || in->pressed[GB_Y] ||
       in->pressed[GB_L] || in->pressed[GB_R]) tap();
    if(P.st != ST_OVER && P.ready > 0) {
        P.ready -= dt;
        if(P.ready <= 0) { feedback(tr(S_BP_GO), C_ACCENT); P.flash = 0.25f; }
    } else if(P.st != ST_OVER) {
        P.ptr = fmodp(P.ptr + perim * P.laps * P.dir * dt, perim);
        float d = P.st == ST_PLAY ? late_dist() : dist_on(P.ptr, P.tg[P.ti].c);
        bool inside = d <= tolerance();
        if(P.st == ST_DEMO) {
            if(inside && dist_on(P.ptr, P.tg[P.ti].c) < P.zone_half * 0.6f && frand() < 0.35f) do_tap(true);
            else if(P.was_inside && !inside) spawn_targets();
        } else if(P.was_inside && !inside) lose_or_shield();
        P.was_inside = inside && P.st != ST_OVER;
    }
    if(P.flash > 0) { P.flash -= dt; if(P.flash <= 0) scene_dirty = true; }
    if(P.glow > 0) P.glow -= dt;
    for(int i = 0; i < NFB; i++) if(P.fb[i].t > 0) P.fb[i].t -= dt * 1.1f;
    for(int i = 0; i < NPART; i++) {
        if(P.part[i].life <= 0) continue;
        P.part[i].life -= dt;
        P.part[i].x += P.part[i].vx * dt;
        P.part[i].y += P.part[i].vy * dt;
    }
    /* o tubo fantasma some depois de 0,6 s */
    if(P.st != ST_OVER && P.tg[0].t == T_GHOST && ghost_hidden_at < 0 && P.clock - P.tg[0].at >= GHOST_VISIBLE) {
        ghost_hidden_at = P.clock;
        scene_dirty = true;
    }
}

/* ------------------------------------------------------------ desenho */

static void stroke_path(gsurf_t *s, float from, float len, int r, uint16_t c, int a)
{
    int steps = (int)(len / 2.0f) + 1;
    for(int i = 0; i <= steps; i++) {
        float x, y;
        point_at(from + len * (float)i / (float)steps, &x, &y);
        g_disc(s, (int)x, (int)y, r, c, a);
    }
}

static void draw_polyline_ring(gsurf_t *s, float scale, int t, uint16_t c, int a)
{
    for(int i = 0; i < nverts; i++) {
        int j = (i + 1) % nverts;
        g_line(s, CX + (int)((vx_[i] - CX) * scale), CY + (int)((vy_[i] - CY) * scale),
               CX + (int)((vx_[j] - CX) * scale), CY + (int)((vy_[j] - CY) * scale), t, c, a);
    }
}

static void render_base(void)
{
    g_dirty_mute(true);
    g_vgrad(&base, 0, 0, GAME_W, GAME_H * 55 / 100, C_BG1, C_BG2);
    g_vgrad(&base, 0, GAME_H * 55 / 100, GAME_W, GAME_H - GAME_H * 55 / 100, C_BG2, C_BG1);
    for(int i = 0; i < 60; i++) {                            /* estrelas fixas */
        uint32_t h = (uint32_t)(i + 11) * 2654435761u;
        int x = (int)(h % GAME_W), y = (int)((h >> 11) % GAME_H), sz = i % 3 == 0 ? 2 : 1;
        g_fill_a(&base, x, y, sz, sz, HEX565(0xe6edf3), 52);
    }
    draw_polyline_ring(&base, 1.18f, 3, C_ACCENT, 18);       /* ecos da forma */
    draw_polyline_ring(&base, 1.38f, 2, C_ACCENT, 10);
    g_dirty_mute(false);
    base_dirty = false;
}

/* a área da forma (contorno, tubos e ecos): fora dela a cena é sempre igual à base */
#define RING_X (CX - RADIUS * 14 / 10 - 8)
#define RING_Y (CY - RADIUS * 14 / 10 - 8)
#define RING_W (2 * (RADIUS * 14 / 10 + 8))

/* Os tubos em retângulos: num acerto só eles mudam de lugar, e refazer o quadrado inteiro da
 * forma (333 KB copiados da base e 215 KB mandados para a tela) a cada acerto custava 41 % da CPU
 * do shell na demonstração, medido. O quadrado inteiro fica para quando muda o contorno (clarão,
 * escudo, fim) ou a forma. */
static lv_area_t tube_box[2], upd_box[4];
static int ntube_box, nupd, last_style = -1;          /* nupd < 0: a área da forma inteira */
static uint32_t n_scene_full, n_scene_ring, n_scene_tubes, n_flash;   /* "bp stat" */

static lv_area_t tube_area(float c)
{
    lv_area_t a = { GAME_W, GAME_H, -1, -1 };
    int steps = (int)(2 * P.zone_half / 6.0f) + 1;
    for(int i = 0; i <= steps; i++) {
        float x, y;
        point_at(c - P.zone_half + 2 * P.zone_half * (float)i / (float)steps, &x, &y);
        if((int)x < a.x1) a.x1 = (int)x;
        if((int)x > a.x2) a.x2 = (int)x;
        if((int)y < a.y1) a.y1 = (int)y;
        if((int)y > a.y2) a.y2 = (int)y;
    }
    a.x1 -= 20; a.y1 -= 20; a.x2 += 20; a.y2 += 20;
    return a;
}

static void render_scene(void)
{
    g_dirty_mute(true);
    int style = (P.flash > 0) * 2 + (P.shield ? 1 : 0) + (P.st == ST_OVER) * 4;
    if(base_dirty) {                                     /* forma nova: a cena inteira de novo */
        render_base();
        g_dirty_mute(true);
        memcpy(scene_px, base_px, (size_t)GAME_W * GAME_H * 2);
        nupd = -1;
        n_scene_full++;
    } else if(style != last_style) {
        g_copy(&scene, &base, RING_X, RING_Y, RING_W, RING_W);   /* o contorno mudou: a área da forma */
        nupd = -1;
        n_scene_ring++;
        if((style & 2) && !(last_style & 2)) n_flash++;
    } else {                                             /* só os tubos: apaga os antigos */
        nupd = 0;
        n_scene_tubes++;
        for(int i = 0; i < ntube_box; i++) {
            lv_area_t b = tube_box[i];
            g_copy(&scene, &base, b.x1, b.y1, b.x2 - b.x1 + 1, b.y2 - b.y1 + 1);
            upd_box[nupd++] = b;
        }
    }
    last_style = style;
    ntube_box = 0;
    /* contorno: claro, mais forte no clarão; azulado com escudo */
    uint16_t oc = P.shield ? C_SHIELD : C_RING;
    int oa = P.flash > 0 ? 250 : P.shield ? 130 : 95;
    stroke_path(&scene, 0, perim, 4, g_mix(C_BG2, oc, oa), 256);
    if(P.st != ST_OVER) {
        for(int k = 0; k < P.ntg; k++) {
            bool ghost_gone = P.tg[k].t == T_GHOST && ghost_hidden_at >= 0;
            if(ghost_gone) continue;
            uint16_t c = k == 1 ? C_DOUBLE : tube_color(P.tg[k].t);
            bool dim = k == 0 && P.ti > 0;                   /* o primeiro de um duplo, já acertado */
            uint16_t glow = g_mix(C_BG2, c, dim ? 24 : 72), core = dim ? g_mix(C_BG2, c, 64) : c;
            stroke_path(&scene, P.tg[k].c - P.zone_half, 2 * P.zone_half, 17, glow, 256);
            stroke_path(&scene, P.tg[k].c - P.zone_half, 2 * P.zone_half, 8, core, 256);
            lv_area_t b = tube_area(P.tg[k].c);
            tube_box[ntube_box++] = b;
            if(nupd >= 0 && nupd < 4) upd_box[nupd++] = b;
        }
    }
    g_dirty_mute(false);
    scene_dirty = false;
}

static bool overlaps(const lv_area_t *a, int x, int y, int w, int h)
{
    return !(a->x2 < x || a->x1 >= x + w || a->y2 < y || a->y1 >= y + h);
}

static bool invite_hit;                              /* uma partícula apagou parte do convite */

/* apaga o que se moveu copiando da cena; os textos da tela (placar, título, convite) não estão na
 * cena: se o apagado passou por eles, redesenha */
/* as mensagens acima da forma: cada uma no seu lugar, redesenhada só quando muda (em 8 degraus
 * de esmaecimento) ou quando algo apagado passou por cima; por quadro custavam 32 KB copiados */
#define FB_Y(i) (6 + (i) * 24)                   /* acima do contorno (y = 100) */
static int fb_level[NFB] = { -1, -1, -1, -1 };
static bool fb_dirty[NFB];
static char fb_shown[NFB][32];
#define INVITE_Y 414                                     /* abaixo do alcance do ponteiro (406) */
/* o placar do canto: termina antes das mensagens (x = 240); mais largo, cada mensagem o refazia */
#define HUD_X 16
#define HUD_Y 12
#define HUD_W 220
#define HUD_H 90

static void erase_drawn(gsurf_t *s)
{
    for(int i = 0; i < ndrawn; i++) {
        lv_area_t *a = &drawn[i];
        g_copy(s, &scene, a->x1, a->y1, a->x2 - a->x1 + 1, a->y2 - a->y1 + 1);
        if(overlaps(a, CX - 90, CY - 52, 180, 100)) shown_score = -1;
        if(overlaps(a, HUD_X, HUD_Y, HUD_W, HUD_H)) shown_best = -1;
        if(overlaps(a, 160, INVITE_Y, 480, 58)) invite_hit = true;
        for(int k = 0; k < NFB; k++) if(overlaps(a, CX - 160, FB_Y(k), 320, 26)) fb_dirty[k] = true;
    }
    ndrawn = 0;
}

static void remember(int x, int y, int w, int h)
{
    if(ndrawn < (int)(sizeof drawn / sizeof drawn[0])) drawn[ndrawn++] = (lv_area_t){ x, y, x + w - 1, y + h - 1 };
}

static void draw_hud(gsurf_t *s, bool force)
{
    char b[48];
    if(best_cache < 0) { int all[5]; game_scores(all); best_cache = all[0]; }
    int sc[1] = { best_cache };
    int best = P.st == ST_PLAY && P.score > sc[0] ? P.score : sc[0];   /* a demonstração não conta */
    if(force || best != shown_best || P.shield != shown_shield) {
        g_copy(s, &scene, HUD_X, HUD_Y, HUD_W, HUD_H);
        g_blocks_text(s, 24, 18, 4, 0, C_ACCENT, "BIGPULSE");
        if(best > 0) { snprintf(b, sizeof b, tr(S_BP_BEST), best); g_text(s, BF_FONT_S, 24, 54, 0, C_DIM, b); }
        if(P.shield) g_text(s, BF_FONT_S, 24, 76, 0, C_SHIELD, tr(S_BP_SHIELD));
        shown_best = best;
        shown_shield = P.shield;
    }
    if(P.st != ST_OVER && (force || P.score != shown_score || P.phase != shown_phase)) {
        g_copy(s, &scene, CX - 90, CY - 52, 180, 100);
        snprintf(b, sizeof b, "%d", P.score);
        g_blocks_text(s, CX + 3, CY - 40, 8, 1, HEX565(0x0a0e20), b);   /* contorno escuro */
        g_blocks_text(s, CX, CY - 43, 8, 1, C_RING, b);
        snprintf(b, sizeof b, tr(S_BP_PHASE), P.phase);
        g_text(s, BF_FONT_S, CX, CY + 22, 1, P.phase > 1 ? C_GOLD : C_DIM, b);
        shown_score = P.score;
        shown_phase = P.phase;
    }
}

static void draw_pointer(gsurf_t *s)
{
    float x, y, tx, ty;
    point_at(P.ptr, &x, &y);
    tangent_at(P.ptr, &tx, &ty);
    int nx = (int)(-ty * 26), ny = (int)(tx * 26);           /* a barra atravessa o contorno */
    int px = (int)x, py = (int)y;
    g_line(s, px - nx, py - ny, px + nx, py + ny, 8, C_RING, 256);
    g_disc(s, px, py, 7, C_RING, 256);
    remember(px - 32, py - 32, 64, 64);
}

static void draw_dynamic(gsurf_t *s)
{
    for(int i = 0; i < NFB; i++) {                       /* mensagens acima da forma */
        int t8 = (int)(8 * (P.fb[i].t > 1 ? 1 : P.fb[i].t) + 0.999f), level = P.fb[i].t > 0 ? (t8 < 1 ? 1 : t8) : 0;
        const char *txt = level ? P.fb[i].txt : "";
        if(level == fb_level[i] && (!fb_dirty[i] || !level) && !strcmp(txt, fb_shown[i])) continue;   /* vazia: o apagado já basta */
        g_copy(s, &scene, CX - 160, FB_Y(i), 320, 26);
        if(level) g_text(s, BF_FONT_M, CX, FB_Y(i), 1, g_mix(C_BG1, P.fb[i].c, level * 32), txt);
        fb_level[i] = level;
        fb_dirty[i] = false;
        snprintf(fb_shown[i], sizeof fb_shown[i], "%s", txt);
    }
    bool demo = P.st == ST_DEMO;                         /* nada passa por cima do convite */
    if(P.glow > 0) {                                     /* o clarão do acerto */
        int gx = (int)P.gx, gy = (int)P.gy, r = 30;
        if(!demo || gy + r < INVITE_Y) {
            g_glow(s, gx, gy, r, P.glow_c, (int)(220 * P.glow / 0.25f));
            remember(gx - r, gy - r, 2 * r + 1, 2 * r + 1);
        }
    }
    /* partículas */
    for(int i = 0; i < NPART; i++) {
        if(P.part[i].life <= 0) continue;
        int x = (int)P.part[i].x, y = (int)P.part[i].y, sz = P.part[i].sz;
        int a = (int)(256 * P.part[i].life / P.part[i].total);
        /* as partículas passam por trás dos textos: apagadas por cima deles, obrigavam a refazer o
         * placar do centro 30 vezes por segundo (medido) */
        if(demo && y + sz >= INVITE_Y && x + sz >= 160 && x - sz < 640) continue;
        if(x + sz >= CX - 90 && x - sz < CX + 90 && y + sz >= CY - 52 && y - sz < CY + 48) continue;
        if(x + sz >= CX - 160 && x - sz < CX + 160 && y - sz < FB_Y(NFB)) continue;
        if(x - sz < HUD_X + HUD_W && y - sz < HUD_Y + HUD_H) continue;
        g_fill_a(s, x - sz / 2, y - sz / 2, sz, sz, P.part[i].c, a);
        remember(x - sz / 2, y - sz / 2, sz, sz);
    }
    if(P.st != ST_OVER) draw_pointer(s);
}

static void draw_over(gsurf_t *s)
{
    g_fill_a(s, 0, 0, GAME_W, GAME_H, HEX565(0x080a1a), 200);
    g_blocks_text(s, GAME_W / 2, 92, 6, 1, C_MISS, tr(S_BB_GAMEOVER));
    char b[64];
    snprintf(b, sizeof b, "%d", P.score);
    g_blocks_text(s, GAME_W / 2, 150, 10, 1, C_RING, b);
    int sc[5];
    game_scores(sc);
    snprintf(b, sizeof b, tr(S_BP_OVER), P.phase, sc[0]);
    g_text(s, BF_FONT_M, GAME_W / 2, 236, 1, C_DIM, b);
    if(P.rank) { snprintf(b, sizeof b, tr(S_BB_RECORD), P.rank); g_text(s, BF_FONT_M, GAME_W / 2, 268, 1, C_GOLD, b); }
    g_text(s, BF_FONT_S, GAME_W / 2, 306, 1, C_GOLD, tr(S_BB_TOP));
    for(int i = 0; i < 5; i++) {
        snprintf(b, sizeof b, "%d. %d", i + 1, sc[i]);
        g_text(s, BF_FONT_S, 210 + i * 95, 330, 1, P.rank == i + 1 ? C_GOLD : sc[i] ? 0xFFFF : C_DIM, b);
    }
    g_round(s, 210, 380, 380, 48, 14, HEX565(0x0e6b7a), 256);
    g_text(s, BF_FONT_S, GAME_W / 2, 394, 1, 0xFFFF, tr(S_BB_AGAIN));
}

static void draw_invite(gsurf_t *s)
{
    int y = INVITE_Y;
    g_round(s, 160, y, 480, 58, 22, g_mix(C_BG1, C_ACCENT, 40), 256);
    g_frame(s, 182, y, 436, 1, 1, g_mix(C_BG1, C_ACCENT, 120));
    g_text(s, BF_FONT_S, GAME_W / 2, y + 8, 1, HEX565(0xdff8ff), tr(S_BP_INVITE));
    g_text(s, BF_FONT_S, GAME_W / 2, y + 31, 1, C_DIM, tr(S_BP_HOWTO));
}

static void draw(gsurf_t *s, bool full)
{
    if(!base_px || !scene_px) {                          /* sem memória para as camadas */
        if(full) g_fill(s, 0, 0, GAME_W, GAME_H, C_BG1);
        return;
    }
    if(P.st != shown_st) full = true;
    if(P.st == ST_OVER && !full) {                           /* a tela do fim fica parada */
        return;
    }
    if(scene_dirty || full) {
        bool was_dirty = scene_dirty;
        render_scene();
        if(full) {
            g_copy(s, &scene, 0, 0, GAME_W, GAME_H);
            ndrawn = 0;
            for(int k = 0; k < NFB; k++) fb_level[k] = -1;
        } else if(was_dirty && nupd >= 0) {
            for(int i = 0; i < nupd; i++)                /* só os tubos, o antigo e o novo */
                g_copy(s, &scene, upd_box[i].x1, upd_box[i].y1, upd_box[i].x2 - upd_box[i].x1 + 1, upd_box[i].y2 - upd_box[i].y1 + 1);
        } else if(was_dirty) {
            /* o contorno mudou: a área da forma */
            g_copy(s, &scene, CX - RADIUS - 24, CY - RADIUS - 24, 2 * RADIUS + 48, 2 * RADIUS + 48);
        }
        if(full || nupd < 0) shown_score = shown_phase = shown_best = shown_shield = -1;   /* o placar estava embaixo */
    }
    erase_drawn(s);
    draw_hud(s, full);
    if(P.st == ST_OVER) {
        draw_over(s);
    } else {
        draw_dynamic(s);
        if(P.st == ST_DEMO && (full || shown_st != ST_DEMO || invite_hit)) draw_invite(s);
        invite_hit = false;
    }
    shown_st = P.st;
}

/* testes: "bp stat" escreve no log do shell quantas vezes a cena foi refeita, por tipo */
static void bp_cmd(const char *c)
{
    if(!strcmp(c, "bp stat")) {
        fprintf(stderr, "bigpulse: cena inteira %u, área da forma %u (clarões %u), só tubos %u\n", n_scene_full, n_scene_ring, n_flash, n_scene_tubes);
        n_scene_full = n_scene_ring = n_scene_tubes = n_flash = 0;
    }
}

const game_def_t game_bigpulse = { "big-pulse", S_GAME_BIGPULSE, start, update, draw, leave, bp_cmd };
