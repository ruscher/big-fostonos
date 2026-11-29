/* bigblocks.c — Big Blocks, os blocos que caem do instalador do BigLinux (BigBlocks.qml), no
 * FOSTON (docs/jogos-nativos/02-big-blocks.md).
 *
 * As mesmas regras do original: tabuleiro 10×20, as 7 peças das distribuições (a cruz BigLinux
 * mais rara), fila de 5, peça guardada, rotação com 6 encaixes, pontos 100/300/500/800 × nível
 * com combo (+50 % por combo), queda de 1000 a 100 ms, nível a cada 10 linhas, limpeza perfeita
 * (+1000 × nível) e o Poder BigLinux (15 % por linha; cheio, apaga as 3 linhas de baixo,
 * +500 × nível). A mais: 0,4 s antes de a peça travar (mover ou girar renova, até 8 vezes),
 * controles de toque e recordes gravados no cartão.
 *
 * O desenho é por diferença: só as células do tabuleiro que mudaram (peça, fantasma, linhas,
 * partículas por cima) e só os painéis cujo valor mudou.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "game.h"
#include "../core/theme.h"
#include <stdio.h>
#include <string.h>

#define GW 10
#define GH 20
#define CS 22                                       /* célula */
#define BX 290                                      /* tabuleiro */
#define BY 20
#define BW (GW * CS)
#define BHT (GH * CS)
#define LOCK_MS 400
#define LOCK_RESETS 8
#define DAS_MS 170                                   /* segurar para repetir */
#define ARR_MS 50
#define SOFT_MS 40
#define NPART 96
#define NTEXT 4

/* cores: fundo e as 7 distribuições (a ordem das peças) */
#define C_BG1 HEX565(0x0a0e27)
#define C_BG2 HEX565(0x151933)
#define C_BOARD HEX565(0x080a17)
#define C_GRID HEX565(0x111633)
#define C_PANEL HEX565(0x0e1330)
#define C_EDGE HEX565(0x2a3360)
#define C_DIM HEX565(0x8a93b8)
#define C_GOLD HEX565(0xffd700)

static const struct { uint32_t color; char sym; const char *name; } distro[7] = {
    { 0xE95420, 'U', "Ubuntu" }, { 0xD70A53, 'D', "Debian" }, { 0x3c6eb4, 'F', "Fedora" }, { 0x1793D1, 'A', "Arch" },
    { 0x87CF3E, 'M', "Mint" },   { 0x73BA25, 'S', "openSUSE" }, { 0xFFD700, 'B', "BigLinux" },
};

/* as peças (BigBlocks.qml, pieceShapes) em matrizes 4×4 com o tamanho n */
static const struct { int n; uint8_t m[4][4]; } shapes[7] = {
    { 3, { { 1, 0, 0 }, { 1, 1, 1 }, { 0, 0, 0 } } },                 /* Ubuntu: L */
    { 3, { { 1, 1, 0 }, { 0, 1, 1 }, { 0, 0, 0 } } },                 /* Debian: Z */
    { 3, { { 0, 1, 0 }, { 1, 1, 1 }, { 0, 0, 0 } } },                 /* Fedora: T */
    { 4, { { 0, 0, 0, 0 }, { 1, 1, 1, 1 }, { 0, 0, 0, 0 }, { 0, 0, 0, 0 } } },   /* Arch: linha */
    { 3, { { 0, 1, 1 }, { 1, 1, 0 }, { 0, 0, 0 } } },                 /* Mint: S */
    { 2, { { 1, 1 }, { 1, 1 } } },                                    /* openSUSE: quadrado */
    { 3, { { 0, 1, 0 }, { 1, 1, 1 }, { 0, 1, 0 } } },                 /* BigLinux: cruz */
};
static const int weights[7] = { 15, 15, 15, 15, 15, 15, 5 };

enum { ST_TITLE, ST_PLAY, ST_OVER };

typedef struct { int n; uint8_t m[4][4]; } piece_t;

static struct {
    int st;
    uint8_t grid[GH][GW];                            /* 0 vazio, 1..7 a distribuição */
    piece_t cur;
    int type, px, py, ghost;
    int next[5], hold;
    bool hold_used;
    int score, level, lines, combo, power;
    int drop_ms;
    uint32_t grav_acc, lock_acc;
    int lock_resets;
    bool on_ground;
    /* estatísticas da partida */
    int pieces, perfect, max_combo, super_uses;
    /* efeitos */
    uint32_t flash_rows;                             /* bit por linha que acabou de sumir */
    uint32_t flash_ms, super_ms;
    struct { int x, y, vx, vy, life; uint16_t c; } part[NPART];
    struct { char txt[40]; uint16_t c; int y, life; } ftxt[NTEXT];
    /* repetição dos direcionais (controle e botões de toque) */
    uint32_t rep_l, rep_r, rep_d;
    /* toque */
    int btn_down;                                    /* botão de toque apertado, -1 nenhum */
    bool drag_board;
    int drag_cells;
    int rank;                                        /* posição no recorde no fim (0 fora) */
} G;

/* o que está desenhado na tela: célula a célula e cada painel */
static uint8_t shown[GH][GW];
static uint8_t force[GH][GW];
static struct { int score, level, lines, combo, power, hold, next[5], btn; bool init; } panel;

/* ------------------------------------------------------------ botões de toque */

enum { TB_LEFT, TB_SOFT, TB_RIGHT, TB_ROT, TB_DROP, TB_HOLD, TB_POWER, TB__N };
static const lv_area_t tbtn[TB__N] = {
    { 16, 352, 95, 464 }, { 104, 352, 183, 464 }, { 192, 352, 271, 464 },
    { 528, 304, 651, 380 }, { 660, 304, 783, 380 }, { 528, 388, 651, 464 }, { 660, 388, 783, 464 },
};

static bool in_area(int x, int y, const lv_area_t *a) { return x >= a->x1 && x <= a->x2 && y >= a->y1 && y <= a->y2; }

/* ------------------------------------------------------------ regras */

static int rand_piece(void)
{
    int r = game_rand_range(0, 89), acc = 0;
    for(int i = 0; i < 7; i++) { acc += weights[i]; if(r < acc) return i; }
    return 0;
}

static bool valid(int x, int y, const piece_t *p)
{
    for(int r = 0; r < p->n; r++)
        for(int c = 0; c < p->n; c++) {
            if(!p->m[r][c]) continue;
            int bx = x + c, by = y + r;
            if(bx < 0 || bx >= GW || by >= GH) return false;
            if(by >= 0 && G.grid[by][bx]) return false;
        }
    return true;
}

static void update_ghost(void)
{
    G.ghost = G.py;
    while(valid(G.px, G.ghost + 1, &G.cur)) G.ghost++;
}

static void float_text(const char *txt, uint16_t c, int y)
{
    int i = 0;
    while(i < NTEXT && G.ftxt[i].life > 0) i++;
    if(i == NTEXT) i = 0;
    snprintf(G.ftxt[i].txt, sizeof G.ftxt[i].txt, "%s", txt);
    G.ftxt[i].c = c;
    G.ftxt[i].y = y << 8;
    G.ftxt[i].life = 1000;
}

static void explode(int px, int py, uint16_t c, int n)
{
    for(int k = 0; k < n; k++) {
        int i = 0;
        while(i < NPART && G.part[i].life > 0) i++;
        if(i == NPART) return;
        G.part[i].x = px << 8;
        G.part[i].y = py << 8;
        G.part[i].vx = game_rand_range(-640, 640);
        G.part[i].vy = game_rand_range(-640, 640);
        G.part[i].life = game_rand_range(350, 700);
        G.part[i].c = c;
    }
}

static void end_game(void)
{
    G.st = ST_OVER;
    G.rank = game_score_add(G.score);
}

static void spawn(void)
{
    G.type = G.next[0];
    G.cur.n = shapes[G.type].n;
    memcpy(G.cur.m, shapes[G.type].m, sizeof G.cur.m);
    G.px = (GW - G.cur.n) / 2;
    G.py = 0;
    G.grav_acc = G.lock_acc = 0;
    G.lock_resets = 0;
    G.on_ground = false;
    if(!valid(G.px, G.py, &G.cur)) { end_game(); return; }
    memmove(G.next, G.next + 1, sizeof G.next[0] * 4);
    G.next[4] = rand_piece();
    update_ghost();
    G.pieces++;
}

static void touched_ground_reset(void)             /* mover/girar no chão renova a espera */
{
    if(G.on_ground && G.lock_resets < LOCK_RESETS) { G.lock_acc = 0; G.lock_resets++; }
}

static bool move(int dx)
{
    if(!valid(G.px + dx, G.py, &G.cur)) return false;
    G.px += dx;
    update_ghost();
    touched_ground_reset();
    return true;
}

static void rotate(void)
{
    piece_t r = { G.cur.n, { { 0 } } };
    for(int i = 0; i < r.n; i++)
        for(int j = 0; j < r.n; j++) r.m[i][j] = G.cur.m[r.n - 1 - j][i];
    static const int kicks[6][2] = { { 0, 0 }, { -1, 0 }, { 1, 0 }, { 0, -1 }, { -1, -1 }, { 1, -1 } };
    for(int k = 0; k < 6; k++)
        if(valid(G.px + kicks[k][0], G.py + kicks[k][1], &r)) {
            G.cur = r;
            G.px += kicks[k][0];
            G.py += kicks[k][1];
            update_ghost();
            touched_ground_reset();
            return;
        }
}

static bool grid_empty(void)
{
    for(int r = 0; r < GH; r++)
        for(int c = 0; c < GW; c++) if(G.grid[r][c]) return false;
    return true;
}

static void place(void)
{
    for(int r = 0; r < G.cur.n; r++)
        for(int c = 0; c < G.cur.n; c++)
            if(G.cur.m[r][c] && G.py + r >= 0) G.grid[G.py + r][G.px + c] = (uint8_t)(G.type + 1);
    int full[GH], nf = 0;
    for(int r = 0; r < GH; r++) {
        bool f = true;
        for(int c = 0; c < GW && f; c++) f = G.grid[r][c] != 0;
        if(f) full[nf++] = r;
    }
    char t[40];
    if(nf) {
        G.flash_rows = 0;
        for(int i = 0; i < nf; i++) {
            G.flash_rows |= 1u << full[i];
            for(int c = 0; c < GW; c++)
                explode(BX + c * CS + CS / 2, BY + full[i] * CS + CS / 2, HEX565(distro[G.grid[full[i]][c] - 1].color), 1);
        }
        G.flash_ms = 260;
        for(int i = 0; i < nf; i++) {                /* tira as linhas, de cima para baixo */
            memmove(&G.grid[1], &G.grid[0], sizeof G.grid[0] * (size_t)full[i]);
            memset(&G.grid[0], 0, sizeof G.grid[0]);
        }
        static const int base[5] = { 0, 100, 300, 500, 800 };
        int ls = base[nf > 4 ? 4 : nf] * G.level;
        if(G.combo > 0) ls = ls * (2 + G.combo) / 2;    /* × (1 + 0,5 × combo) */
        G.score += ls;
        G.lines += nf;
        G.combo++;
        if(G.combo > G.max_combo) G.max_combo = G.combo;
        G.power = G.power + nf * 15 > 100 ? 100 : G.power + nf * 15;
        snprintf(t, sizeof t, tr(S_BB_FT_LINES), nf);
        float_text(t, HEX565(0xffe066), BY + full[0] * CS);
        if(G.combo > 1) {
            snprintf(t, sizeof t, tr(S_BB_FT_COMBO), G.combo);
            float_text(t, HEX565(0xff9f43), BY + full[0] * CS + 28);
        }
        if(grid_empty()) {
            G.score += 1000 * G.level;
            G.perfect++;
            float_text(tr(S_BB_FT_PERFECT), C_GOLD, BY + BHT / 2 - 40);
        }
        if(G.lines >= G.level * 10) {
            G.level++;
            G.drop_ms = 1000 - (G.level - 1) * 100 < 100 ? 100 : 1000 - (G.level - 1) * 100;
            float_text(tr(S_BB_FT_LEVEL), HEX565(0x7dff7d), BY + BHT / 2);
        }
    } else G.combo = 0;
    G.hold_used = false;
    spawn();
}

static void hard_drop(void)
{
    int d = 0;
    while(valid(G.px, G.py + 1, &G.cur)) { G.py++; d++; }
    G.score += d * 2;
    for(int c = 0; c < G.cur.n; c++)                 /* um rastro de luz onde a peça caiu */
        for(int r = G.cur.n - 1; r >= 0; r--)
            if(G.cur.m[r][c]) { explode(BX + (G.px + c) * CS + CS / 2, BY + (G.py + r) * CS + CS, 0xFFFF, 1); break; }
    place();
}

static bool step_down(void)
{
    if(valid(G.px, G.py + 1, &G.cur)) { G.py++; G.on_ground = false; G.lock_acc = 0; return true; }
    G.on_ground = true;
    return false;
}

/* guardar: a peça que cai vai para a reserva e volta a guardada (ou vem a próxima da fila);
 * uma vez por peça. O original guardava a próxima da fila e a peça que caía sumia. */
static void do_hold(void)
{
    if(G.hold_used) return;
    int t = G.hold;
    G.hold = G.type;
    G.hold_used = true;
    if(t < 0) { spawn(); return; }
    G.type = t;
    G.cur.n = shapes[t].n;
    memcpy(G.cur.m, shapes[t].m, sizeof G.cur.m);
    G.px = (GW - G.cur.n) / 2;
    G.py = 0;
    G.grav_acc = G.lock_acc = 0;
    G.lock_resets = 0;
    G.on_ground = false;
    if(!valid(G.px, G.py, &G.cur)) { end_game(); return; }
    update_ghost();
}

static void use_power(void)
{
    if(G.power < 100) return;
    G.power = 0;
    G.super_ms = 1000;
    G.super_uses++;
    for(int r = GH - 3; r < GH; r++)
        for(int c = 0; c < GW; c++) {
            if(G.grid[r][c]) explode(BX + c * CS + CS / 2, BY + r * CS + CS / 2, C_GOLD, 3);
            G.grid[r][c] = 0;
        }
    G.score += 500 * G.level;
    update_ghost();
    float_text(tr(S_BB_FT_POWER), C_GOLD, BY + BHT / 2 - 20);
}

static void start(void)
{
    memset(&G, 0, sizeof G);
    G.st = ST_TITLE;
    G.level = 1;
    G.drop_ms = 1000;
    G.hold = -1;
    G.btn_down = -1;
    for(int i = 0; i < 5; i++) G.next[i] = rand_piece();
    panel.init = false;
}

static void new_game(void)
{
    int keep_hold_btn = G.btn_down;
    memset(&G, 0, sizeof G);
    G.st = ST_PLAY;
    G.level = 1;
    G.drop_ms = 1000;
    G.hold = -1;
    G.btn_down = keep_hold_btn;
    for(int i = 0; i < 5; i++) G.next[i] = rand_piece();
    spawn();
    panel.init = false;
}

/* ------------------------------------------------------------ entrada */

/* repetição: true no aperto e depois a cada ARR_MS após DAS_MS */
static bool repeat(bool held, uint32_t *acc, uint32_t dt, uint32_t das, uint32_t arr)
{
    if(!held) { *acc = 0; return false; }
    if(*acc == 0) { *acc = 1; return true; }
    uint32_t before = *acc;
    *acc += dt;
    if(*acc < das) return false;
    uint32_t a = before < das ? 0 : (before - das) / arr, b = (*acc - das) / arr + 1;
    return b > a;
}

static void play_input(uint32_t dt, const gin_t *in)
{
    /* botões de toque: o apertado agora */
    int bd = -1;
    if(in->touching && !G.drag_board)
        for(int i = 0; i < TB__N; i++) if(in_area(in->tx, in->ty, &tbtn[i]) && in_area(in->sx, in->sy, &tbtn[i])) bd = i;
    bool tl = bd == TB_LEFT, tr_ = bd == TB_RIGHT, ts = bd == TB_SOFT;
    if(in->began && bd >= 0) {
        if(bd == TB_ROT) rotate();
        else if(bd == TB_DROP) { hard_drop(); return; }
        else if(bd == TB_HOLD) do_hold();
        else if(bd == TB_POWER) use_power();
    }
    G.btn_down = bd;
    /* arrastar no tabuleiro: uma célula por CS pixels; toque gira; deslizar para baixo, cai */
    lv_area_t board = { BX, BY, BX + BW - 1, BY + BHT - 1 };
    if(in->began && in_area(in->sx, in->sy, &board)) { G.drag_board = true; G.drag_cells = 0; }
    if(G.drag_board && in->touching) {
        int want = (in->tx - in->sx) / CS;
        while(G.drag_cells < want && move(1)) G.drag_cells++;
        while(G.drag_cells > want && move(-1)) G.drag_cells--;
        if(G.drag_cells != want) G.drag_cells = want;   /* bateu na parede: segue o dedo daí */
    }
    if(G.drag_board && in->ended) {
        G.drag_board = false;
        int dy = in->ty - in->sy, dx = in->tx - in->sx;
        if(in->tap) rotate();
        else if(dy > 70 && dy > 2 * LV_ABS(dx)) { hard_drop(); return; }
    }
    /* controle */
    if(repeat(in->held[GB_LEFT] || tl, &G.rep_l, dt, DAS_MS, ARR_MS)) move(-1);
    if(repeat(in->held[GB_RIGHT] || tr_, &G.rep_r, dt, DAS_MS, ARR_MS)) move(1);
    if(repeat(in->held[GB_DOWN] || ts, &G.rep_d, dt, SOFT_MS, SOFT_MS)) {
        if(step_down()) G.grav_acc = 0;
    }
    if(in->pressed[GB_A]) rotate();
    if(in->pressed[GB_UP] || in->pressed[GB_B]) { hard_drop(); return; }
    if(in->pressed[GB_X] || in->pressed[GB_L] || in->pressed[GB_R]) do_hold();
    if(in->pressed[GB_Y]) use_power();
}

static void update(uint32_t dt, const gin_t *in)
{
    /* efeitos andam em qualquer estado */
    for(int i = 0; i < NPART; i++) {
        if(G.part[i].life <= 0) continue;
        G.part[i].x += G.part[i].vx * (int)dt / 64;
        G.part[i].y += G.part[i].vy * (int)dt / 64;
        G.part[i].vy += (int)dt * 3;                 /* um pouco de gravidade */
        G.part[i].life -= (int)dt;
    }
    for(int i = 0; i < NTEXT; i++) {
        if(G.ftxt[i].life <= 0) continue;
        G.ftxt[i].life -= (int)dt;
        G.ftxt[i].y -= (int)dt * 10;                 /* sobe 40 px por segundo */
    }
    G.flash_ms = G.flash_ms > dt ? G.flash_ms - dt : 0;
    if(!G.flash_ms) G.flash_rows = 0;
    G.super_ms = G.super_ms > dt ? G.super_ms - dt : 0;

    if(G.st != ST_PLAY) {
        if(in->pressed[GB_A] || in->tap) new_game();
        return;
    }
    play_input(dt, in);
    if(G.st != ST_PLAY) return;
    /* gravidade e a espera para travar */
    G.grav_acc += dt;
    while(G.st == ST_PLAY && G.grav_acc >= (uint32_t)G.drop_ms) {
        G.grav_acc -= (uint32_t)G.drop_ms;
        step_down();
    }
    if(G.st == ST_PLAY && !valid(G.px, G.py + 1, &G.cur)) {
        G.on_ground = true;
        G.lock_acc += dt;
        if(G.lock_acc >= LOCK_MS) place();
    } else G.on_ground = false;
}

/* ------------------------------------------------------------ desenho */

static void draw_cell_px(gsurf_t *s, int x, int y, int v)
{
    if(v == 0) {
        g_fill(s, x, y, CS, CS, C_BOARD);
        g_fill(s, x + CS - 1, y, 1, CS, C_GRID);
        g_fill(s, x, y + CS - 1, CS, 1, C_GRID);
        return;
    }
    int t = (v & 15) - 1;
    if(v & 0x40) {                                   /* fantasma: contorno claro */
        g_fill(s, x, y, CS, CS, C_BOARD);
        g_frame(s, x + 2, y + 2, CS - 4, CS - 4, 2, g_mix(C_BOARD, HEX565(distro[t].color), 140));
        return;
    }
    uint16_t c = HEX565(distro[t].color);
    g_fill(s, x, y, CS, CS, C_BOARD);
    g_block(s, x + 1, y + 1, CS - 2, c);
    char sym[2] = { distro[t].sym, 0 };
    g_blocks_text(s, x + CS / 2 + 1, y + 5, 2, 1, g_mix(c, 0x0000, 150), sym);
    if(v & 0x20) g_frame(s, x + 1, y + 1, CS - 2, CS - 2, 1, 0xFFFF);   /* a peça que cai */
    else if(t == 6) g_frame(s, x + 1, y + 1, CS - 2, CS - 2, 1, HEX565(0xfff2a8));
}

static void draw_mini(gsurf_t *s, int cx, int cy, int t, int cs)
{
    if(t < 0) return;
    int n = shapes[t].n, minr = 4, maxr = -1, minc = 4, maxc = -1;
    for(int r = 0; r < n; r++)
        for(int c = 0; c < n; c++)
            if(shapes[t].m[r][c]) { minr = LV_MIN(minr, r); maxr = LV_MAX(maxr, r); minc = LV_MIN(minc, c); maxc = LV_MAX(maxc, c); }
    int w = (maxc - minc + 1) * cs, h = (maxr - minr + 1) * cs;
    for(int r = minr; r <= maxr; r++)
        for(int c = minc; c <= maxc; c++)
            if(shapes[t].m[r][c]) g_block(s, cx - w / 2 + (c - minc) * cs, cy - h / 2 + (r - minr) * cs, cs - 1, HEX565(distro[t].color));
}

static void panel_box(gsurf_t *s, int x, int y, int w, int h)
{
    g_round(s, x, y, w, h, 10, C_PANEL, 256);
    g_frame(s, x + 4, y, w - 8, 1, 1, C_EDGE);
}

static void draw_bg(gsurf_t *s)
{
    g_vgrad(s, 0, 0, GAME_W, GAME_H / 2, C_BG1, C_BG2);
    g_vgrad(s, 0, GAME_H / 2, GAME_W, GAME_H / 2, C_BG2, C_BG1);
    for(int i = 0; i < 40; i++) {                    /* estrelas fixas (mesma semente sempre) */
        uint32_t h = (uint32_t)i * 2654435761u;
        int x = (int)(h % GAME_W), y = (int)((h >> 12) % GAME_H);
        if(x > BX - 8 && x < BX + BW + 8) continue;
        g_fill_a(s, x, y, 2, 2, HEX565(0x9fb6ff), 60 + (int)(h >> 24) % 120);
    }
    g_frame(s, BX - 4, BY - 4, BW + 8, BHT + 8, 2, C_EDGE);
    g_frame(s, BX - 2, BY - 2, BW + 4, BHT + 4, 2, HEX565(0x05070f));
}

static void draw_title_logo(gsurf_t *s, int x, int y, int scale)
{
    static const char *word = "BIG BLOCKS";
    int cx = x;
    for(int i = 0; word[i]; i++) {
        char ch[2] = { word[i], 0 };
        uint16_t c = word[i] == ' ' ? 0 : HEX565(distro[i % 7].color);
        g_blocks_text(s, cx + scale, y + scale, scale, 0, 0x0000, ch);   /* sombra */
        g_blocks_text(s, cx, y, scale, 0, c, ch);
        cx += 6 * scale;
    }
}

static void draw_button(gsurf_t *s, int i, bool down)
{
    static const bf_str_t lbl[TB__N] = { 0, 0, 0, S_BB_ROTATE, S_BB_DROP, S_BB_HOLDBTN, S_BB_POWERBTN };
    const lv_area_t *a = &tbtn[i];
    int w = a->x2 - a->x1 + 1, h = a->y2 - a->y1 + 1, cx = a->x1 + w / 2, cy = a->y1 + h / 2;
    bool power_ready = i == TB_POWER && G.power >= 100;
    uint16_t face = down ? HEX565(0x6a3df0) : power_ready ? HEX565(0x6b5a12) : HEX565(0x1b2246);
    g_round(s, a->x1, a->y1, w, h, 14, face, 256);
    g_frame(s, a->x1 + 6, a->y1, w - 12, 2, 1, down ? HEX565(0xb69cff) : power_ready ? C_GOLD : HEX565(0x313b70));
    if(i <= TB_RIGHT) {                              /* seta: triângulo cheio */
        for(int k = 0; k < 18; k++) {
            if(i == TB_SOFT) g_fill(s, cx - 18 + k, cy - 9 + k, 2 * (18 - k), 1, 0xFFFF);
            else if(i == TB_LEFT) g_fill(s, cx - 9 + k, cy - k, 1, 2 * k + 1, 0xFFFF);
            else g_fill(s, cx + 9 - k, cy - k, 1, 2 * k + 1, 0xFFFF);
        }
    } else g_text(s, BF_FONT_M, cx, cy - 12, 1, power_ready ? C_GOLD : 0xFFFF, tr(lbl[i]));
}

static void draw_panels(gsurf_t *s, bool full)
{
    char t[48];
    if(full || !panel.init) {
        panel_box(s, 16, 60, 256, 146);
        panel_box(s, 16, 214, 256, 128);
        panel_box(s, 528, 14, 204, 214);
        panel_box(s, 528, 236, 256, 60);
        draw_title_logo(s, 18, 18, 4);
        g_text(s, BF_FONT_S, 32, 70, 0, C_DIM, tr(S_BB_SCORE));
        g_text(s, BF_FONT_S, 32, 140, 0, C_DIM, tr(S_BB_LEVEL));
        g_text(s, BF_FONT_S, 112, 140, 0, C_DIM, tr(S_BB_LINES));
        g_text(s, BF_FONT_S, 192, 140, 0, C_DIM, tr(S_BB_COMBO));
        g_text(s, BF_FONT_S, 32, 222, 0, C_DIM, tr(S_BB_HOLD));
        g_text(s, BF_FONT_S, 542, 22, 0, C_DIM, tr(S_BB_NEXT));
        g_text(s, BF_FONT_S, 542, 242, 0, C_GOLD, tr(S_BB_POWER));
        for(int i = 0; i < TB__N; i++) draw_button(s, i, false);
        panel.score = panel.level = panel.lines = panel.combo = panel.power = panel.hold = -2;
        for(int i = 0; i < 5; i++) panel.next[i] = -2;
        panel.btn = -1;
        panel.init = true;
    }
    if(panel.score != G.score) {
        g_fill(s, 28, 90, 236, 40, C_PANEL);
        snprintf(t, sizeof t, "%d", G.score);
        g_blocks_text(s, 32, 96, 4, 0, 0xFFFF, t);
        panel.score = G.score;
    }
    if(panel.level != G.level || panel.lines != G.lines || panel.combo != G.combo) {
        g_fill(s, 28, 160, 236, 36, C_PANEL);
        snprintf(t, sizeof t, "%d", G.level);
        g_blocks_text(s, 32, 166, 3, 0, HEX565(0xffe066), t);
        snprintf(t, sizeof t, "%d", G.lines);
        g_blocks_text(s, 112, 166, 3, 0, HEX565(0x7fe9ff), t);
        snprintf(t, sizeof t, "x%d", G.combo);
        g_blocks_text(s, 192, 166, 3, 0, G.combo > 1 ? HEX565(0xff9f43) : C_DIM, t);
        panel.level = G.level; panel.lines = G.lines; panel.combo = G.combo;
    }
    if(panel.hold != G.hold * 2 + G.hold_used) {
        g_fill(s, 28, 244, 236, 92, C_PANEL);
        draw_mini(s, 144, 290, G.hold, 22);
        if(G.hold >= 0 && G.hold_used) g_fill_a(s, 28, 244, 236, 92, C_PANEL, 150);
        panel.hold = G.hold * 2 + G.hold_used;
    }
    for(int i = 0; i < 5; i++) {
        if(panel.next[i] == G.next[i]) continue;
        if(i == 0) { g_fill(s, 536, 44, 188, 70, C_PANEL); draw_mini(s, 630, 80, G.next[0], 20); }
        else {
            int y = 120 + (i - 1) * 26;
            g_fill(s, 536, y, 188, 26, C_PANEL);
            draw_mini(s, 630, y + 13, G.next[i], 10);
        }
        panel.next[i] = G.next[i];
    }
    if(panel.power != G.power) {
        bool was_ready = panel.power >= 100, ready = G.power >= 100;
        g_round(s, 542, 264, 228, 20, 8, HEX565(0x232a4d), 256);
        int w = 228 * G.power / 100;
        if(w > 0) {
            g_round(s, 542, 264, w, 20, 8, ready ? C_GOLD : HEX565(0xffa500), 256);
            g_fill_a(s, 546, 266, w > 8 ? w - 8 : 0, 4, 0xFFFF, 90);
        }
        panel.power = G.power;
        if(was_ready != ready) draw_button(s, TB_POWER, G.btn_down == TB_POWER);
    }
    if(panel.btn != G.btn_down) {
        if(panel.btn >= 0) draw_button(s, panel.btn, false);
        if(G.btn_down >= 0) draw_button(s, G.btn_down, true);
        panel.btn = G.btn_down;
    }
}

static void mark_rect_cells(int x, int y, int w, int h)
{
    int c0 = (x - BX) / CS, c1 = (x + w - 1 - BX) / CS, r0 = (y - BY) / CS, r1 = (y + h - 1 - BY) / CS;
    if(x + w - 1 < BX || y + h - 1 < BY || x >= BX + BW || y >= BY + BHT) return;
    if(c0 < 0) c0 = 0;
    if(r0 < 0) r0 = 0;
    if(c1 >= GW) c1 = GW - 1;
    if(r1 >= GH) r1 = GH - 1;
    for(int r = r0; r <= r1; r++)
        for(int c = c0; c <= c1; c++) force[r][c] = 1;
}

static void draw_board(gsurf_t *s, bool full)
{
    uint8_t want[GH][GW];
    for(int r = 0; r < GH; r++)
        for(int c = 0; c < GW; c++) want[r][c] = G.grid[r][c];
    if(G.st == ST_PLAY) {
        for(int r = 0; r < G.cur.n; r++)
            for(int c = 0; c < G.cur.n; c++) {
                if(!G.cur.m[r][c]) continue;
                int gy = G.ghost + r, cy = G.py + r, x = G.px + c;
                if(gy >= 0 && gy < GH && !want[gy][x]) want[gy][x] = (uint8_t)(0x40 | (G.type + 1));
                if(cy >= 0 && cy < GH) want[cy][x] = (uint8_t)(0x20 | (G.type + 1));
            }
    }
    /* só as células que mudaram, ou que algo desenhou por cima no quadro anterior (force) */
    for(int r = 0; r < GH; r++)
        for(int c = 0; c < GW; c++) {
            if(!full && !force[r][c] && shown[r][c] == want[r][c]) continue;
            draw_cell_px(s, BX + c * CS, BY + r * CS, want[r][c]);
            shown[r][c] = want[r][c];
        }
    memset(force, 0, sizeof force);
    /* o que vai por cima neste quadro marca as células embaixo para a próxima volta */
    /* faixas brancas onde as linhas sumiram */
    if(G.flash_ms)
        for(int r = 0; r < GH; r++)
            if((G.flash_rows >> r) & 1) {
                g_fill_a(s, BX, BY + r * CS, BW, CS, 0xFFFF, (int)(G.flash_ms * 230 / 260));
                force[r][0] = 1;                     /* a próxima volta redesenha a linha */
                for(int c = 1; c < GW; c++) force[r][c] = 1;
            }
    /* modo especial: dourado por cima de tudo */
    if(G.super_ms) {
        g_fill_a(s, BX, BY, BW, BHT, C_GOLD, 40);
        g_blocks_text(s, BX + BW / 2, BY + 150, 3, 1, C_GOLD, "SUPER");
        g_blocks_text(s, BX + BW / 2, BY + 180, 3, 1, C_GOLD, "MODE!");
        memset(force, 1, sizeof force);
    }
    /* partículas */
    for(int i = 0; i < NPART; i++) {
        if(G.part[i].life <= 0) continue;
        int x = G.part[i].x >> 8, y = G.part[i].y >> 8, sz = G.part[i].life > 400 ? 4 : 3;
        if(x < BX || y < BY || x + sz > BX + BW || y + sz > BY + BHT) continue;
        g_fill_a(s, x, y, sz, sz, G.part[i].c, G.part[i].life > 200 ? 256 : G.part[i].life * 256 / 200);
        mark_rect_cells(x, y, sz, sz);
    }
    /* textos que sobem */
    for(int i = 0; i < NTEXT; i++) {
        if(G.ftxt[i].life <= 0) continue;
        int y = G.ftxt[i].y >> 8, a = G.ftxt[i].life > 300 ? 256 : G.ftxt[i].life * 256 / 300;
        if(y < BY || y > BY + BHT - 24) continue;
        g_text(s, BF_FONT_M, BX + BW / 2 + 1, y + 1, 1, 0x0000, G.ftxt[i].txt);
        g_text(s, BF_FONT_M, BX + BW / 2, y, 1, g_mix(C_BOARD, G.ftxt[i].c, a), G.ftxt[i].txt);
        mark_rect_cells(BX, y, BW, 26);
    }
}

static void draw_center_box(gsurf_t *s)
{
    g_fill_a(s, 0, 0, GAME_W, GAME_H, 0x0000, 150);
    g_round(s, 150, 40, 500, 400, 20, HEX565(0x101634), 256);
    g_frame(s, 150, 40, 500, 400, 2, C_EDGE);
}

static void draw_title(gsurf_t *s)
{
    draw_center_box(s);
    draw_title_logo(s, GAME_W / 2 - g_blocks_w(7, "BIG BLOCKS") / 2, 64, 7);
    g_text(s, BF_FONT_S, GAME_W / 2, 124, 1, C_DIM, tr(S_BB_CREDIT));
    for(int i = 0; i < 7; i++) {                     /* as distribuições */
        int x = 170 + i * 66;
        g_block(s, x + 10, 158, 30, HEX565(distro[i].color));
        char sym[2] = { distro[i].sym, 0 };
        g_blocks_text(s, x + 25, 165, 2, 1, g_mix(HEX565(distro[i].color), 0, 150), sym);
        g_text(s, BF_FONT_S, x + 25, 194, 1, 0xFFFF, distro[i].name);
    }
    g_text(s, BF_FONT_S, GAME_W / 2, 238, 1, 0xFFFF, tr(S_BB_HELP_PAD));
    g_text(s, BF_FONT_S, GAME_W / 2, 262, 1, 0xFFFF, tr(S_BB_HELP_TOUCH));
    int sc[5];
    game_scores(sc);
    g_text(s, BF_FONT_S, GAME_W / 2, 298, 1, C_GOLD, tr(S_BB_TOP));
    char t[64];
    for(int i = 0; i < 5; i++) {
        snprintf(t, sizeof t, "%d. %d", i + 1, sc[i]);
        g_text(s, BF_FONT_S, 210 + i * 95, 322, 1, sc[i] ? 0xFFFF : C_DIM, t);
    }
    g_round(s, 210, 366, 380, 48, 14, HEX565(0x6a3df0), 256);
    g_text(s, BF_FONT_S, GAME_W / 2, 380, 1, 0xFFFF, tr(S_BB_START));
}

static void draw_over(gsurf_t *s)
{
    draw_center_box(s);
    g_blocks_text(s, GAME_W / 2, 64, 6, 1, HEX565(0xff5570), tr(S_BB_GAMEOVER));
    char t[96];
    snprintf(t, sizeof t, "%d", G.score);
    g_blocks_text(s, GAME_W / 2, 124, 6, 1, 0xFFFF, t);
    if(G.rank) {
        snprintf(t, sizeof t, tr(S_BB_RECORD), G.rank);
        g_text(s, BF_FONT_M, GAME_W / 2, 178, 1, C_GOLD, t);
    }
    snprintf(t, sizeof t, tr(S_BB_STATS), G.level, G.lines, G.max_combo);
    g_text(s, BF_FONT_S, GAME_W / 2, 216, 1, 0xFFFF, t);
    snprintf(t, sizeof t, tr(S_BB_STATS2), G.pieces, G.perfect, G.super_uses);
    g_text(s, BF_FONT_S, GAME_W / 2, 240, 1, C_DIM, t);
    int sc[5];
    game_scores(sc);
    g_text(s, BF_FONT_S, GAME_W / 2, 282, 1, C_GOLD, tr(S_BB_TOP));
    for(int i = 0; i < 5; i++) {
        snprintf(t, sizeof t, "%d. %d", i + 1, sc[i]);
        g_text(s, BF_FONT_S, 210 + i * 95, 306, 1, G.rank == i + 1 ? C_GOLD : sc[i] ? 0xFFFF : C_DIM, t);
    }
    g_round(s, 210, 366, 380, 48, 14, HEX565(0x6a3df0), 256);
    g_text(s, BF_FONT_S, GAME_W / 2, 380, 1, 0xFFFF, tr(S_BB_AGAIN));
}

static void draw(gsurf_t *s, bool full)
{
    static int drawn_st = -1;
    if(G.st != drawn_st) full = true;                /* entrou num estado novo: tudo de novo */
    if(G.st != ST_PLAY && !full) return;             /* título e fim: a tela parada até mudar */
    if(full) {
        draw_bg(s);
        panel.init = false;
        memset(shown, 0xFF, sizeof shown);
    }
    draw_panels(s, full);
    draw_board(s, full);
    if(G.st == ST_TITLE) draw_title(s);
    if(G.st == ST_OVER) draw_over(s);
    drawn_st = G.st;
}

const game_def_t game_bigblocks = { "big-blocks", S_GAME_BIGBLOCKS, start, update, draw, NULL, NULL };
