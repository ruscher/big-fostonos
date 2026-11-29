/* game.h — o motor dos jogos nativos (docs/jogos-nativos/01-motor.md).
 *
 * A tela SCR_GAME cobre os 800×480 por cima da barra de status. O jogo desenha num buffer RGB565
 * (gfx.h) que é o de um lv_canvas; a cada quadro o motor chama update e draw e copia para a tela
 * só o que foi marcado como sujo. O controle (em captura, sem mexer na interface) e o toque
 * chegam juntos num gin_t; Start, o botão central ou o ⏸ no canto abrem a pausa (Continuar,
 * Recomeçar, Sair), desenhada pelo motor.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef BF_GAMES_GAME_H
#define BF_GAMES_GAME_H
#include "gfx.h"
#include "../core/i18n.h"
#include <stdbool.h>
#include <stdint.h>

#define GAME_W 800
#define GAME_H 480

enum { GB_UP, GB_DOWN, GB_LEFT, GB_RIGHT, GB_A, GB_B, GB_X, GB_Y, GB_L, GB_R, GB_START, GB_SELECT, GB__N };

typedef struct {
    bool held[GB__N];                 /* apertado agora (direcional: também o analógico) */
    bool pressed[GB__N];              /* acabou de apertar (uma troca por quadro, nunca perdida) */
    int ax, ay;                       /* analógico esquerdo, -1000..1000 */
    bool pad;                         /* há um controle conectado */
    /* toque */
    bool touching;                    /* dedo na tela */
    int tx, ty;                       /* onde está */
    bool began, ended;                /* tocou / soltou neste quadro */
    int sx, sy;                       /* onde começou */
    uint32_t held_ms;                 /* há quanto tempo o dedo está na tela */
    bool tap;                         /* toque curto e parado, ao soltar */
    int swipe;                        /* ao soltar: 0, ou GB_LEFT/GB_RIGHT/GB_UP/GB_DOWN */
} gin_t;

typedef struct {
    const char *id;                   /* recordes: <dados>/jogos/<id>.txt */
    bf_str_t title;
    void (*start)(void);              /* partida nova (também em Recomeçar) */
    void (*update)(uint32_t dt_ms, const gin_t *in);
    void (*draw)(gsurf_t *s, bool full);   /* full: redesenhar tudo (entrou, saiu da pausa) */
    void (*leave)(void);              /* opcional: saiu do jogo */
    void (*cmd)(const char *c);       /* opcional: comandos de teste do jogo (game_demo) */
} game_def_t;

/* os jogos (SCR_GAME, argumento) */
enum { GAME_BIGBLOCKS, GAME_BIGPULSE, GAME_NEURO, GAME__N };
extern const game_def_t game_bigblocks, game_bigpulse, game_neuro;

/* recordes: os 5 melhores, do maior ao menor; game_score_add devolve a posição (1..5) ou 0 */
void game_scores(int out[5]);
int  game_score_add(int score);

/* aleatório rápido e repetível por partida */
uint32_t game_rand(void);
int      game_rand_range(int lo, int hi);    /* lo..hi, inclusive */

/* tempo do jogo (ms desde o começo da partida, parado na pausa) */
uint32_t game_time(void);

/* o framebuffer, para quem escreve direto o que mudou (a arena do NeuroDefender): NULL fora do
 * aparelho ou quando o LVGL está desenhando (algo por cima); stride em pixels. Quem escreve nele
 * escreve também no buffer do jogo, que continua sendo a imagem da tela */
uint16_t *game_fb(int *stride_px);

/* o jogo pede para pausar (ex.: fim de partida com menu próprio não precisa) */
void game_pause(void);
/* testes (capturas e ctl "game ..."): "seed N", "tap X Y", "btn A|B|X|Y|L|R|UP|DOWN|LEFT|RIGHT|START",
 * "pause"; o toque e o botão valem para o próximo quadro; o resto vai para o cmd do jogo */
void game_demo(const char *cmd);
#endif
