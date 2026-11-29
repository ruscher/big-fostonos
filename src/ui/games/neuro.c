/* neuro.c — NeuroDefender: Nanobot Crisis, o tiro vertical do instalador do Big WindowMaker
 * (neurodefender/engine.js, config.js, render.js), no FOSTON (docs/jogos-nativos/04-neurodefender.md).
 *
 * O motor é o do original, portado linha a linha: passo fixo de 1/60 s, gerador mulberry32,
 * pools fixos, a máquina de estados dos nanobots (entrando, formação, atacando, voltando), os
 * caminhos em Bézier, os 7 comportamentos (divisão, escudo frontal, camuflagem, teletransporte,
 * mergulho, ataque coordenado, regeneração), as ondas, os 9 chefes com os padrões de tiro, o
 * desafio neural, o combo, o quase acerto e a dificuldade que se adapta. Os números são os do
 * config.js.
 *
 * A arena é a do original, 320×240, desenhada a 30 quadros por segundo e ampliada 2× no centro
 * da tela (640×480); nas laterais, o painel e o botão de bomba. Como no modo leve do original:
 * 70 partículas, o fundo parado e sem o tremor da tela. Só os ladrilhos de 8×8 que mudaram vão
 * para a tela. Sem som (o original também segue em silêncio quando o áudio não está disponível).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "game.h"
#include "neuro_art.h"
#include "../core/theme.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ================================================================ configuração (config.js) */

#define AW 320
#define AH 240
#define STEP (1.0f / 60.0f)
#define MAX_STEPS 4
#define MAX_PSHOTS 40
#define MAX_ESHOTS 72
#define MAX_ENEMIES 40
#define MAX_PARTS 70                                /* o modo leve do original (MAX_PARTICLES_LOWFX) */
#define MAX_PICKUPS 6
#define MAX_TEXTS 10
#define PI_F 3.14159265f

/* jogador */
#define P_SPEED 118.0f
#define P_ZONE_TOP 0.75f
#define P_MARGIN 8.0f
#define P_HIT_R 3.0f
#define P_ENERGY 100.0f
#define P_LIVES 3
#define P_MAX_LIVES 5
#define P_BOMBS 2
#define P_MAX_BOMBS 5
#define P_INV 2.0f
#define P_RESPAWN 1.1f
#define P_SHOT_SPEED 270.0f
#define P_FIRE_CD 0.21f
#define P_RAPID_CD 0.105f
#define P_BULLET_HIT 25.0f
#define P_RAM_HIT 40.0f
#define P_BOSS_RAM_HIT 55.0f
#define P_NEAR_R 9.0f
#define P_NEAR_SCORE 25
/* armas */
#define W_RAPID 10.0f
#define W_LASER 7.0f
#define W_LASER_DPS 7.0f
#define W_LASER_W 3.0f
#define W_SHIELD 8.0f
#define W_REPAIR 45.0f
#define W_BOMB_R 92.0f
#define W_BOMB_T 0.55f
#define W_BOMB_DMG 3.0f
#define W_BOMB_BOSS 9.0f
/* cápsulas */
#define PK_FALL 34.0f
#define PK_DROP 0.10f
#define PK_CARRIERS 2
enum { PU_SPREAD, PU_RAPID, PU_LASER, PU_SHIELD, PU_BOMB, PU_REPAIR, PU_LIFE, PU__N };
static const int pu_weight[PU__N] = { 26, 22, 14, 14, 11, 10, 3 };
static const char pu_glyph[PU__N] = { 'S', 'R', 'L', 'O', 'B', '+', '1' };
static const uint32_t pu_color[PU__N] = { 0x00E5FF, 0xFFD166, 0xFF6EC7, 0x39FF88, 0xA855F7, 0xFFFFFF, 0xFF405C };
static const bf_str_t pu_name[PU__N] = { S_ND_P_SPREAD, S_ND_P_RAPID, S_ND_P_LASER, S_ND_P_SHIELD, S_ND_P_BOMB, S_ND_P_REPAIR, S_ND_P_LIFE };
/* combo */
#define CB_WINDOW 1.25f
#define CB_STEP 5
#define CB_MAX 4.0f
/* dificuldade */
#define DF_MIN 0.85f
#define DF_MAX 1.15f
#define DF_DEATH -0.05f
#define DF_PERFECT 0.03f
/* tipos de nanobot */
enum { K_DRONE, K_BRUTE, K_MITE };
static const struct { int hp; float r; int score; } kinds[3] = { { 1, 5, 50 }, { 3, 6, 120 }, { 1, 3, 30 } };
/* comportamentos (a ordem da evolução) */
enum { T_SPLIT, T_SHIELD, T_CLOAK, T_TELEPORT, T_DIVE, T_COORD, T_REGEN, T__N, T_HIVE = 100, T_NONE = -1 };
static const int trait_score[T__N] = { 30, 40, 40, 60, 50, 50, 50 };
#define SHIELD_HP 3
#define CLOAK_VISIBLE 3.0f
#define CLOAK_WARN 0.7f
#define CLOAK_HIDDEN 2.2f
#define TP_COOLDOWN 2.6f
#define TP_WARN 0.12f
#define TP_MINJ 26.0f
#define TP_MAXJ 44.0f
#define TP_MAXJUMPS 4
#define TP_SENSE 56.0f
#define COORD_BUBBLE 2
#define COORD_REGEN 4.0f
#define COORD_LINK 46.0f
#define REGEN_DELAY 1.0f
#define REGEN_EVERY 1.4f
/* tiro inimigo */
#define EF_BASE 0.13f
#define EF_FORM 0.018f
#define EF_GROWTH 0.012f
#define EF_SPEED 72.0f
#define EF_SPEED_GROWTH 3.5f
#define EF_AIMED_FROM 2
/* formação */
#define FM_SWAY 22.0f
#define FM_SWAY_SPEED 0.55f
#define FM_CELL_W 26.0f
#define FM_CELL_H 18.0f
#define FM_TOP 30.0f
#define FM_ENTRY_GAP 0.075f
#define FM_GROUP_GAP 0.55f
#define FM_ATTACK_EVERY 2.4f
#define FM_ATTACK_MIN 1.0f
/* fluxo */
#define FL_INTRO 2.4f
#define FL_READY 1.2f
#define FL_WAVE_CLEAR 1.5f
#define FL_WARNING 2.4f
#define FL_BONUS_RESULT 2.6f
#define FL_VICTORY 6.0f
#define WAVES_PER_SECTOR 3
#define BONUS_ENEMIES 24
#define BONUS_KILL 100
#define BONUS_PERFECT 5000
#define SC_BOSS_PART 300
#define SC_BOSS_CORE 5000
#define SC_PERFECT_WAVE 1000
#define SC_SECTOR_CLEAR 2000

/* os 9 setores do cérebro: paleta, comportamento novo e chefe */
enum { B_WARDEN, B_MITOSIS, B_BASTION, B_WEAVER, B_SHIFTER, B_HIVE, B_LEGION, B_HEALER, B_OVERMIND };
static const struct {
    const char *name;
    int trait, boss;
    uint32_t bg, grid, glow, a, b;
} sectors[9] = {
    { "Neural Gateway", T_NONE, B_WARDEN, 0x080B18, 0x1A3A8A, 0x3D7BFF, 0x5C8DFF, 0xC8D8FF },
    { "Synaptic Fields", T_SPLIT, B_MITOSIS, 0x041418, 0x0E4A55, 0x00E5FF, 0x00E5FF, 0xB8FBFF },
    { "Memory Cortex", T_SHIELD, B_BASTION, 0x0E0818, 0x3E1F6B, 0xA855F7, 0xA855F7, 0xE2C8FF },
    { "Dream Network", T_CLOAK, B_WEAVER, 0x170816, 0x5A1E50, 0xFF6EC7, 0xFF6EC7, 0xFFD3EE },
    { "Electric Labyrinth", T_TELEPORT, B_SHIFTER, 0x141205, 0x5A4C0E, 0xFFD166, 0xFFD166, 0xFFF1C8 },
    { "Phantom Neurons", T_DIVE, B_HIVE, 0x03050F, 0x14204A, 0x2E5BFF, 0x6E8BFF, 0xC9D2FF },
    { "Cortex Inferno", T_COORD, B_LEGION, 0x170506, 0x5E1418, 0xFF405C, 0xFF405C, 0xFFC2C9 },
    { "Quantum Synapse", T_REGEN, B_HEALER, 0x03140A, 0x0F4D2A, 0x39FF88, 0x39FF88, 0xC6FFDD },
    { "The Neural Core", T_HIVE, B_OVERMIND, 0x0A0A12, 0x3A2A5A, 0xFFFFFF, 0x00E5FF, 0xFFD166 },
};
static const int bonus_after[4] = { 2, 4, 6, 8 };   /* um desafio depois destes chefes */

/* chefes: peças (núcleo, torre, gerador) e padrões de tiro */
enum { PT_CORE, PT_TURRET, PT_GEN };
enum { PA_FAN, PA_AIMED, PA_BURST, PA_RAIN, PA_SPIRAL, PA_CROSSFIRE, PA_SUMMON, PA_LAUNCH, PA_REGENGEN, PA_CLOAK, PA_TELEPORT, PA_HEAL };
typedef struct { int kind; float x, y; int hp; float r; } partdef_t;
typedef struct { int id; float every; int count; float spread, rest, amount, delay, rebuild; int burst, trait; } patdef_t;
typedef struct {
    float hp_scale, speed;
    bool shielded, final;
    int nparts;
    partdef_t parts[5];
    int npats;
    patdef_t pats[4];
    /* fases do final: acima de "above" da energia do núcleo */
    int nphases;
    struct { float above; int npats; patdef_t pats[4]; } phases[3];
} bossdef_t;

#define FAN(e, c, s) { PA_FAN, e, c, s, 0, 0, 0, 0, 0, T_NONE }
#define AIMED(e) { PA_AIMED, e, 0, 0, 0, 0, 0, 0, 0, T_NONE }
#define BURST(e, c) { PA_BURST, e, c, 0, 0, 0, 0, 0, 0, T_NONE }
#define RAIN(e, c) { PA_RAIN, e, c, 0, 0, 0, 0, 0, 0, T_NONE }
#define SPIRAL(e, b, r) { PA_SPIRAL, e, 0, 0, r, 0, 0, 0, b, T_NONE }
#define CROSS(e) { PA_CROSSFIRE, e, 0, 0, 0, 0, 0, 0, 0, T_NONE }
#define SUMMON(e, c, t) { PA_SUMMON, e, c, 0, 0, 0, 0, 0, 0, t }
#define LAUNCH(e, c) { PA_LAUNCH, e, c, 0, 0, 0, 0, 0, 0, T_NONE }
#define REGENGEN(e, rb) { PA_REGENGEN, e, 0, 0, 0, 0, 0, rb, 0, T_NONE }
#define CLOAKP(e) { PA_CLOAK, e, 0, 0, 0, 0, 0, 0, 0, T_NONE }
#define TELEP(e) { PA_TELEPORT, e, 0, 0, 0, 0, 0, 0, 0, T_NONE }
#define HEAL(e, a, d) { PA_HEAL, e, 0, 0, 0, a, d, 0, 0, T_NONE }

static const bossdef_t bosses[9] = {
    [B_WARDEN] = { 1.0f, 26, false, false, 3, { { PT_CORE, 0, 0, 40, 9 }, { PT_TURRET, -24, 4, 14, 6 }, { PT_TURRET, 24, 4, 14, 6 } },
                   2, { FAN(2.6f, 5, 0.9f), AIMED(1.7f) }, 0, { { 0 } } },
    [B_MITOSIS] = { 1.05f, 30, false, false, 3, { { PT_CORE, 0, 0, 46, 9 }, { PT_TURRET, -26, 2, 15, 6 }, { PT_TURRET, 26, 2, 15, 6 } },
                    3, { SUMMON(5.5f, 2, T_SPLIT), AIMED(1.8f), FAN(3.2f, 6, 1.1f) }, 0, { { 0 } } },
    [B_BASTION] = { 1.1f, 22, true, false, 3, { { PT_CORE, 0, 0, 50, 10 }, { PT_GEN, -30, -2, 18, 6 }, { PT_GEN, 30, -2, 18, 6 } },
                    3, { RAIN(2.2f, 4), FAN(2.8f, 7, 1.2f), REGENGEN(0.5f, 14.0f) }, 0, { { 0 } } },
    [B_WEAVER] = { 1.15f, 28, false, false, 3, { { PT_CORE, 0, 0, 54, 10 }, { PT_TURRET, -26, 6, 16, 6 }, { PT_TURRET, 26, 6, 16, 6 } },
                   3, { SPIRAL(0.16f, 16, 2.4f), CLOAKP(6.0f), AIMED(2.0f) }, 0, { { 0 } } },
    [B_SHIFTER] = { 1.2f, 0, false, false, 3, { { PT_CORE, 0, 0, 58, 10 }, { PT_TURRET, -24, 2, 17, 6 }, { PT_TURRET, 24, 2, 17, 6 } },
                    3, { TELEP(3.4f), BURST(1.6f, 3), FAN(3.0f, 5, 0.8f) }, 0, { { 0 } } },
    [B_HIVE] = { 1.25f, 24, false, false, 3, { { PT_CORE, 0, 0, 62, 11 }, { PT_TURRET, -30, 0, 18, 6 }, { PT_TURRET, 30, 0, 18, 6 } },
                 3, { LAUNCH(3.6f, 2), AIMED(1.5f), RAIN(3.0f, 5) }, 0, { { 0 } } },
    [B_LEGION] = { 1.3f, 30, false, false, 5,
                   { { PT_CORE, 0, 0, 64, 11 }, { PT_TURRET, -34, 4, 18, 6 }, { PT_TURRET, -14, 10, 14, 5 }, { PT_TURRET, 14, 10, 14, 5 }, { PT_TURRET, 34, 4, 18, 6 } },
                   3, { CROSS(2.0f), FAN(3.4f, 7, 1.3f), SUMMON(7.0f, 2, T_COORD) }, 0, { { 0 } } },
    [B_HEALER] = { 1.35f, 26, false, false, 3, { { PT_CORE, 0, 0, 66, 11 }, { PT_TURRET, -28, 4, 18, 6 }, { PT_TURRET, 28, 4, 18, 6 } },
                   3, { HEAL(1.0f, 1.0f, 2.0f), SPIRAL(0.2f, 12, 2.6f), AIMED(1.6f) }, 0, { { 0 } } },
    [B_OVERMIND] = { 1.0f, 22, true, true, 5,
                     { { PT_CORE, 0, 0, 120, 13 }, { PT_GEN, -36, -6, 20, 6 }, { PT_GEN, 36, -6, 20, 6 }, { PT_TURRET, -20, 12, 18, 6 }, { PT_TURRET, 20, 12, 18, 6 } },
                     0, { { 0 } }, 3,
                     { { 0.66f, 3, { FAN(2.2f, 7, 1.2f), AIMED(1.4f), RAIN(2.6f, 5) } },
                       { 0.33f, 3, { SUMMON(5.0f, 3, T_SPLIT), REGENGEN(0.5f, 12.0f), SPIRAL(0.15f, 14, 2.2f) } },
                       { 0.0f, 4, { TELEP(2.8f), CROSS(1.9f), LAUNCH(4.0f, 2), BURST(1.7f, 3) } } } },
};

/* ================================================================ estado (engine.js) */

enum { SPAWNING, FORMATION, ATTACKING, RETREATING, DESTROYED };
enum { AT_NONE, AT_SWOOP, AT_DIVE, AT_PINCER };
enum { PH_IDLE, PH_INTRO, PH_READY, PH_WAVE, PH_WAVECLEAR, PH_WARNING, PH_BOSS, PH_BOSSDOWN, PH_BONUSRESULT, PH_DYING, PH_GAMEOVER, PH_VICTORY, PH_WON };
enum { BN_NONE, BN_SECTOR, BN_READY, BN_WAVE, BN_WAVECLEAR, BN_WARNING, BN_SECTORCLEAR, BN_PHASE, BN_SHIELD, BN_BONUS, BN_BONUSRES, BN_BONUSPERF, BN_VICTORY };
enum { ACH_FIRST, ACH_HUNTER, ACH_PERFECT, ACH_SHIELD, ACH_COMBO, ACH_HERO, ACH__N };

typedef struct { float s[9]; } seg_t;                /* Bézier cúbica: x0 y0 x1 y1 x2 y2 x3 y3 duração */
typedef struct { bool on; float x, y, vx, vy; int kind; bool near, near_done; } shot_t;
typedef struct { bool on; float x, y, vx, vy, life, max; uint16_t c; int size; } particle_t;
typedef struct { bool on; float x, y, t; int type; } pickup_t;
typedef struct { bool on; float x, y, life; char txt[16]; uint16_t c; } ftext_t;
typedef struct {
    bool on;
    int kind, maxhp, score;
    float hp;
    float r;
    bool tr[T__N];
    int state;
    float slot_x, slot_y, x, y, off_x, delay;
    seg_t segs[3];
    int nsegs, seg;
    float seg_t;
    int attack;
    bool kamikaze, bonus, minion, carrier;
    float shield_hp;
    int shield_max, cloak_phase;
    float cloak_t, tp_cool, tp_warn, tp_target;
    int tp_count;
    float last_hit, regen_t, bubble_t;
    int bubble, link, gen, bomb_mark;
    float flash, fire_cool, wobble;
} enemy_t;
typedef struct { int kind; float ox, oy, hp, maxhp, r; bool alive; float flash; int bomb_mark; } part_t;
typedef struct { const patdef_t *d; float t; int left; float angle; } pat_t;

static struct {
    uint32_t rng;
    bool demo;
    float time, acc;
    int phase;
    float phase_t;
    int sector, wave;
    bool bonus_wave, pending_bonus;
    int score;
    float skill;
    int combo;
    float combo_t, mult;
    struct {
        float x, y;
        bool alive;
        float energy;
        int lives, bombs;
        float inv, cool;
        int spread;
        float rapid, laser, shield, flash, dead_t, tilt, laser_top;
        bool laser_on;
    } p;
    shot_t shots[MAX_PSHOTS], eshots[MAX_ESHOTS];
    enemy_t en[MAX_ENEMIES];
    particle_t part[MAX_PARTS];
    pickup_t pk[MAX_PICKUPS];
    ftext_t tx[MAX_TEXTS];
    struct {
        bool on;
        int id;
        const bossdef_t *def;
        float x, y, t, dir;
        part_t parts[5];
        int nparts;
        pat_t pats[4];
        int npats, phase_idx;
        float cloak_t, tele_t, tele_x, last_hit, dying, entering, rebuild_t;
    } boss;
    struct { bool on; float x, y, t, r; int mark; } bomb;
    float attack_t, wave_t;
    bool wave_damaged;
    int spawn_left;
    int bonus_kills, bonus_total;
    struct { int shots, hits, kills, max_combo, boss_kills, shield_blocks, near_misses; } st;
    bool achieved[ACH__N];
    int banner, banner_arg, banner_arg2;
    float banner_t;
    int ach_show;
    float ach_t;
    float shake, flash_t;
} G;

typedef struct { bool left, right, up, down, fire, bomb, pointer; float px, py; float ax, ay; } input_t;

/* ================================================================ aleatório (mulberry32) */

static float rnd(void)
{
    uint32_t t = (G.rng += 0x6D2B79F5u);
    t = (t ^ (t >> 15)) * (t | 1u);
    t ^= t + (t ^ (t >> 7)) * (t | 61u);
    return (float)((t ^ (t >> 14)) >> 8) / 16777216.0f;
}
static float rnd_range(float a, float b) { return a + (b - a) * rnd(); }
static int rnd_int(int n) { int v = (int)(rnd() * (float)n); return v >= n ? n - 1 : v; }
static float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }

/* ================================================================ pools e efeitos */

static enemy_t *take_enemy(void) { for(int i = 0; i < MAX_ENEMIES; i++) if(!G.en[i].on) return &G.en[i]; return NULL; }

static void set_banner(int key, int arg, int arg2, float t) { G.banner = key; G.banner_arg = arg; G.banner_arg2 = arg2; G.banner_t = t; }

static void explode(float x, float y, uint32_t color, int n)
{
    for(int i = 0; i < MAX_PARTS && n > 0; i++) {
        particle_t *q = &G.part[i];
        if(q->on) continue;
        float a = rnd() * 6.283f, sp = rnd_range(20, 90);
        q->on = true;
        q->x = x; q->y = y;
        q->vx = cosf(a) * sp; q->vy = sinf(a) * sp;
        q->max = q->life = rnd_range(0.25f, 0.7f);
        q->c = rnd() < 0.3f ? 0xFFFF : HEX565(color);
        q->size = rnd() < 0.25f ? 2 : 1;
        n--;
    }
}

static void float_text(float x, float y, const char *txt, uint32_t color)
{
    for(int i = 0; i < MAX_TEXTS; i++) {
        ftext_t *t = &G.tx[i];
        if(t->on) continue;
        t->on = true; t->x = x; t->y = y; t->life = 0.9f; t->c = HEX565(color);
        snprintf(t->txt, sizeof t->txt, "%s", txt);
        return;
    }
}

static void add_score(int pts, bool show, float x, float y, uint32_t color)
{
    G.score += pts;
    if(show) { char b[16]; snprintf(b, sizeof b, "+%d", pts); float_text(x, y, b, color); }
}

static void achieve(int id)
{
    if(G.demo || G.achieved[id]) return;
    G.achieved[id] = true;
    G.ach_show = id;
    G.ach_t = 2.4f;
}

/* ================================================================ fluxo */

static void clear_field(void)
{
    for(int i = 0; i < MAX_ENEMIES; i++) G.en[i].on = false;
    for(int i = 0; i < MAX_ESHOTS; i++) G.eshots[i].on = false;
    for(int i = 0; i < MAX_PSHOTS; i++) G.shots[i].on = false;
    for(int i = 0; i < MAX_PICKUPS; i++) G.pk[i].on = false;
    G.boss.on = false;
}

static void begin_sector(void)
{
    G.wave = 0;
    G.bonus_wave = false;
    clear_field();
    G.phase = PH_INTRO;
    G.phase_t = FL_INTRO;
    set_banner(BN_SECTOR, G.sector + 1, 0, FL_INTRO);
}

static void start_game(bool demo, uint32_t seed, int sector)
{
    bool ach[ACH__N];
    memcpy(ach, G.achieved, sizeof ach);
    memset(&G, 0, sizeof G);
    memcpy(G.achieved, ach, sizeof ach);
    G.rng = seed ? seed : 1;
    G.demo = demo;
    G.sector = sector;
    G.skill = 1.0f;
    G.mult = 1;
    G.p.lives = P_LIVES;
    G.p.bombs = P_BOMBS;
    G.p.energy = P_ENERGY;
    G.p.alive = true;
    G.p.x = AW / 2;
    G.p.y = AH - 26;
    G.attack_t = 2;
    G.boss.x = AW / 2;
    G.boss.y = -40;
    begin_sector();
}

static void start_wave(void);
static void build_bonus(void);
static void start_boss(void);

static void advance_sector(void)
{
    G.sector = G.sector + 1 > 8 ? 8 : G.sector + 1;
    begin_sector();
}

static void start_bonus(void)
{
    G.bonus_wave = true;
    G.bonus_kills = 0;
    G.bonus_total = BONUS_ENEMIES;
    G.phase = PH_READY;
    G.phase_t = FL_READY;
    set_banner(BN_BONUS, 0, 0, FL_READY);
    G.pending_bonus = true;
}

static void after_boss(void)
{
    if(sectors[G.sector].boss == B_OVERMIND) {
        G.phase = PH_VICTORY;
        G.phase_t = FL_VICTORY;
        set_banner(BN_VICTORY, 0, 0, FL_VICTORY);
        achieve(ACH_HERO);
        return;
    }
    for(int i = 0; i < 4; i++) if(bonus_after[i] == G.sector + 1) { start_bonus(); return; }
    advance_sector();
}

static void finish_bonus(void)
{
    G.bonus_wave = false;
    bool perfect = G.bonus_kills >= G.bonus_total;
    if(perfect) add_score(BONUS_PERFECT, true, AW / 2, 110, 0xFFD166);
    G.phase = PH_BONUSRESULT;
    G.phase_t = FL_BONUS_RESULT;
    set_banner(perfect ? BN_BONUSPERF : BN_BONUSRES, G.bonus_kills, G.bonus_total, FL_BONUS_RESULT);
}

static void next_phase(void)
{
    switch(G.phase) {
    case PH_INTRO: G.phase = PH_READY; G.phase_t = FL_READY; set_banner(BN_READY, 0, 0, FL_READY); break;
    case PH_READY: start_wave(); break;
    case PH_WAVECLEAR:
        if(G.bonus_wave) { finish_bonus(); break; }
        G.wave++;
        if(G.wave >= WAVES_PER_SECTOR) { G.phase = PH_WARNING; G.phase_t = FL_WARNING; set_banner(BN_WARNING, 0, 0, FL_WARNING); }
        else { G.phase = PH_READY; G.phase_t = FL_READY; set_banner(BN_WAVE, G.wave + 1, 0, FL_READY); }
        break;
    case PH_WARNING: start_boss(); break;
    case PH_BOSSDOWN: after_boss(); break;
    case PH_BONUSRESULT: advance_sector(); break;
    case PH_DYING: G.phase = PH_GAMEOVER; G.phase_t = 0; break;
    case PH_VICTORY: G.phase = PH_WON; G.phase_t = 0; break;
    }
}

/* ================================================================ caminhos */

static seg_t mkseg(float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3, float d)
{
    return (seg_t){ { x0, y0, x1, y1, x2, y2, x3, y3, d } };
}

static float bez(float a, float b, float c, float d, float t)
{
    float u = 1 - t;
    return u * u * u * a + 3 * u * u * t * b + 3 * u * t * t * c + t * t * t * d;
}

static float formation_x(const enemy_t *e) { return e->slot_x + sinf(G.time * FM_SWAY_SPEED) * FM_SWAY; }
static float formation_y(const enemy_t *e) { return e->slot_y + sinf(G.time * 1.3f + e->slot_x * 0.05f) * 2; }

static bool follow_path(enemy_t *e, float dt)
{
    if(e->seg >= e->nsegs) return true;
    const float *s = e->segs[e->seg].s;
    e->seg_t += dt / s[8];
    if(e->seg_t >= 1) {
        e->seg++;
        e->seg_t = 0;
        if(e->seg >= e->nsegs) { e->x = s[6]; e->y = s[7]; return true; }
        s = e->segs[e->seg].s;
    }
    e->x = bez(s[0], s[2], s[4], s[6], e->seg_t);
    e->y = bez(s[1], s[3], s[5], s[7], e->seg_t);
    return false;
}

static void retreat(enemy_t *e)
{
    float tx = formation_x(e), ty = formation_y(e), sx = clampf(e->x, 10, AW - 10);
    e->segs[0] = mkseg(sx, -14, sx, 30, tx, ty - 30, tx, ty, 1.3f);
    e->nsegs = 1; e->seg = 0; e->seg_t = 0;
    e->x = sx; e->y = -14;
    e->state = RETREATING;
}

/* ================================================================ ondas */

static void give_trait(enemy_t *e, int t)
{
    e->tr[t] = true;
    e->score += trait_score[t];
    if(t == T_SHIELD) { e->shield_max = SHIELD_HP + G.sector / 4; e->shield_hp = (float)e->shield_max; }
    if(t == T_REGEN) { e->maxhp += 1; e->hp = (float)e->maxhp; }
    if(t == T_CLOAK) { e->cloak_phase = 0; e->cloak_t = rnd_range(0.5f, CLOAK_VISIBLE); }
}

static void reset_enemy(enemy_t *e, int kind)
{
    memset(e, 0, sizeof *e);
    e->on = true;
    e->kind = kind;
    e->maxhp = kinds[kind].hp;
    e->hp = (float)e->maxhp;
    e->r = kinds[kind].r;
    e->score = kinds[kind].score;
    e->state = SPAWNING;
    e->last_hit = 9;
    e->link = -1;
    e->wobble = rnd() * 6.28f;
}

static void start_wave(void)
{
    if(G.pending_bonus) { build_bonus(); return; }
    G.phase = PH_WAVE; G.phase_t = 0; G.wave_t = 0; G.wave_damaged = false;
    G.attack_t = 2.5f;
    int s = G.sector, w = G.wave;
    int rows = 2 + (s + w + 1) / 3, cols = 6 + (w >= 1 ? 1 : 0) + (s >= 4 ? 1 : 0);
    if(rows > 4) rows = 4;
    if(cols > 8) cols = 8;
    float brute = s >= 2 ? 0.12f + 0.03f * (float)s : 0;
    int cur = sectors[s].trait;
    bool hive = cur == T_HIVE;
    enemy_t *made[MAX_ENEMIES];
    int nm = 0;
    for(int r = 0; r < rows; r++)
        for(int c = 0; c < cols; c++) {
            enemy_t *e = take_enemy();
            if(!e) break;
            reset_enemy(e, rnd() < brute && r == 0 ? K_BRUTE : K_DRONE);
            e->slot_x = AW / 2 + ((float)c - (float)(cols - 1) / 2) * FM_CELL_W;
            e->slot_y = FM_TOP + (float)r * FM_CELL_H;
            if(hive) {                                   /* inteligência coletiva: zero a dois comportamentos */
                int n = rnd() < 0.3f + 0.12f * (float)w ? 2 : (rnd() < 0.8f ? 1 : 0);
                for(int q = 0; q < n; q++) { int t = rnd_int(T__N); if(!e->tr[t]) give_trait(e, t); }
            } else if(cur >= 0) {
                for(int j = 0; j < cur; j++) if(rnd() < 0.09f) give_trait(e, j);   /* os anteriores, menos */
                if(rnd() < 0.38f + 0.1f * (float)w) give_trait(e, cur);
            }
            made[nm++] = e;
        }
    for(int k = 0; k < PK_CARRIERS && nm; k++) made[rnd_int(nm)]->carrier = true;
    int group = 0;
    float delay = 0.2f;
    for(int i = 0; i < nm; i++) {
        if(i > 0 && i % 8 == 0) { group++; delay += FM_GROUP_GAP; }
        enemy_t *e = made[i];
        float side = group % 2 == 0 ? -1 : 1, sx = side < 0 ? -16 : AW + 16;
        e->segs[0] = mkseg(sx, 40 + 10 * (float)(group % 2), AW / 2 - side * 40, 150, e->slot_x + side * 70, e->slot_y + 80, e->slot_x, e->slot_y, 1.6f);
        e->nsegs = 1;
        e->x = sx; e->y = -20;
        e->delay = delay + (float)(i % 8) * FM_ENTRY_GAP;
    }
    G.spawn_left = nm;
}

static void build_bonus(void)
{
    G.phase = PH_WAVE; G.phase_t = 0; G.wave_t = 0; G.wave_damaged = false;
    G.pending_bonus = false;
    int per = BONUS_ENEMIES / 4;
    for(int grp = 0; grp < 4; grp++) {
        bool left = grp % 2 == 0;
        for(int i = 0; i < per; i++) {
            enemy_t *e = take_enemy();
            if(!e) break;
            reset_enemy(e, grp == 3 ? K_BRUTE : K_DRONE);
            e->maxhp = 1; e->hp = 1;                        /* um tiro cada: vale a precisão */
            e->bonus = true;
            e->state = ATTACKING;
            float x0 = left ? -14 : AW + 14, mid = left ? AW * 0.7f : AW * 0.3f, ly = 60 + (float)grp * 18;
            e->segs[0] = mkseg(x0, 20 + (float)grp * 10, AW / 2, -10, mid, ly + 90, AW / 2, ly + 60, 1.8f);
            e->segs[1] = mkseg(AW / 2, ly + 60, AW - mid, ly + 30, AW - mid + (left ? 40 : -40), ly - 50, left ? AW + 16 : -16, 30, 1.9f);
            e->nsegs = 2;
            e->x = x0; e->y = -20;
            e->delay = 0.3f + (float)grp * 1.7f + (float)i * 0.16f;
        }
    }
    G.spawn_left = BONUS_ENEMIES;
}

/* ================================================================ chefes */

static void set_patterns(const patdef_t *list, int n)
{
    G.boss.npats = n;
    for(int i = 0; i < n; i++) {
        G.boss.pats[i].d = &list[i];
        G.boss.pats[i].t = list[i].every * (0.6f + 0.3f * (float)i);
        G.boss.pats[i].left = 0;
        G.boss.pats[i].angle = 0;
    }
}

static part_t *boss_core(void) { return &G.boss.parts[0]; }

static bool core_shielded(void)
{
    if(!G.boss.def->shielded) return false;
    for(int i = 1; i < G.boss.nparts; i++) if(G.boss.parts[i].alive && G.boss.parts[i].kind == PT_GEN) return true;
    return false;
}

static bool has_gens(void)
{
    for(int i = 1; i < G.boss.nparts; i++) if(G.boss.parts[i].kind == PT_GEN) return true;
    return false;
}

static bool revive_gens(void)
{
    bool any = false;
    if(boss_core()->hp <= 0) return false;
    for(int i = 1; i < G.boss.nparts; i++) {
        part_t *pt = &G.boss.parts[i];
        if(pt->kind == PT_GEN && !pt->alive) { pt->alive = true; pt->hp = roundf(pt->maxhp * 0.5f); any = true; }
    }
    return any;
}

static void start_boss(void)
{
    int id = sectors[G.sector].boss;
    const bossdef_t *def = &bosses[id];
    G.boss.on = true; G.boss.id = id; G.boss.def = def;
    G.boss.x = AW / 2; G.boss.y = -40; G.boss.t = 0; G.boss.dir = 1;
    G.boss.entering = 2.2f; G.boss.dying = 0; G.boss.cloak_t = 0; G.boss.tele_t = 0; G.boss.last_hit = 9;
    G.boss.phase_idx = 0; G.boss.rebuild_t = 0;
    float scale = def->hp_scale * (0.9f + 0.1f * G.skill);
    G.boss.nparts = def->nparts;
    for(int i = 0; i < 5; i++) {
        part_t *pt = &G.boss.parts[i];
        if(i < def->nparts) {
            const partdef_t *d = &def->parts[i];
            pt->kind = d->kind; pt->ox = d->x; pt->oy = d->y; pt->r = d->r;
            pt->maxhp = roundf((float)d->hp * scale); pt->hp = pt->maxhp; pt->alive = true; pt->flash = 0; pt->bomb_mark = 0;
        } else pt->alive = false;
    }
    if(def->nphases) set_patterns(def->phases[0].pats, def->phases[0].npats);
    else set_patterns(def->pats, def->npats);
    G.phase = PH_BOSS; G.phase_t = 0; G.wave_damaged = false;
}

static void enemy_shot(float x, float y, float vx, float vy, int kind)
{
    if(G.bonus_wave) return;
    for(int i = 0; i < MAX_ESHOTS; i++) {
        shot_t *s = &G.eshots[i];
        if(s->on) continue;
        s->on = true; s->x = x; s->y = y; s->vx = vx; s->vy = vy; s->kind = kind; s->near = s->near_done = false;
        return;
    }
}

static void aim_shot(float x, float y, float speed, float off)
{
    float a = atan2f(G.p.y - y, G.p.x - x) + off;
    if(sinf(a) < 0.25f) a = PI_F / 2 + (G.p.x < x ? 0.6f : -0.6f);   /* nunca para cima: tiros legíveis */
    enemy_shot(x, y, cosf(a) * speed, sinf(a) * speed, 0);
}

static void summon_minion(int trait, int i, int n)
{
    enemy_t *e = take_enemy();
    if(!e) return;
    reset_enemy(e, K_DRONE);
    if(trait >= 0) give_trait(e, trait);
    e->minion = true;
    e->slot_x = clampf(G.boss.x + ((float)i - (float)(n - 1) / 2) * 40, 24, AW - 24);
    e->slot_y = 98 + (float)(i % 2) * 12;
    e->x = G.boss.x; e->y = G.boss.y;
    e->segs[0] = mkseg(G.boss.x, G.boss.y, G.boss.x, G.boss.y + 30, e->slot_x, e->slot_y - 30, e->slot_x, e->slot_y, 0.9f);
    e->nsegs = 1;
    e->state = SPAWNING;
}

static void launch_diver(int i)
{
    enemy_t *e = take_enemy();
    if(!e) return;
    reset_enemy(e, K_MITE);
    give_trait(e, T_DIVE);
    e->kamikaze = true;
    e->state = ATTACKING; e->attack = AT_DIVE;
    float sx = G.boss.x + (i == 0 ? -24 : 24), tx = clampf(G.p.x + (i == 0 ? -12 : 12), 10, AW - 10);
    e->x = sx; e->y = G.boss.y;
    e->segs[0] = mkseg(sx, G.boss.y, sx + (i == 0 ? -60 : 60), G.boss.y + 40, tx, G.p.y - 50, tx, AH + 20, 1.9f);
    e->nsegs = 1;
}

static float part_x(const part_t *pt) { return G.boss.x + pt->ox; }
static float part_y(const part_t *pt) { return G.boss.y + pt->oy; }

static void fire_pattern(pat_t *pat)
{
    const patdef_t *d = pat->d;
    float speed = (EF_SPEED + EF_SPEED_GROWTH * (float)G.sector) * G.skill, a;
    pat->t = d->every;
    switch(d->id) {
    case PA_FAN:
        for(int i = 0; i < d->count; i++) {
            a = PI_F / 2 + ((float)i - (float)(d->count - 1) / 2) * (d->spread / (float)(d->count > 1 ? d->count - 1 : 1));
            enemy_shot(G.boss.x, G.boss.y + 8, cosf(a) * speed, sinf(a) * speed, 1);
        }
        break;
    case PA_AIMED:
        for(int i = 1; i < G.boss.nparts; i++) {
            part_t *pt = &G.boss.parts[i];
            if(pt->alive && pt->kind == PT_TURRET) aim_shot(part_x(pt), part_y(pt) + 4, speed * 1.1f, 0);
        }
        break;
    case PA_BURST:
        for(int i = 0; i < d->count; i++) aim_shot(G.boss.x, G.boss.y + 8, speed * 1.2f, ((float)i - (float)(d->count - 1) / 2) * 0.12f);
        break;
    case PA_RAIN:
        for(int i = 0; i < d->count; i++) enemy_shot(G.boss.x + rnd_range(-50, 50), G.boss.y + 6, rnd_range(-12, 12), speed * 0.75f, 2);
        break;
    case PA_SPIRAL:
        if(pat->left <= 0) pat->left = d->burst;
        a = pat->angle;
        enemy_shot(G.boss.x, G.boss.y, cosf(a) * speed * 0.8f, fabsf(sinf(a)) * speed * 0.8f + 18, 0);
        pat->angle += 0.55f;
        pat->left--;
        if(pat->left <= 0) pat->t = d->rest;
        break;
    case PA_CROSSFIRE:
        for(int i = 1; i < G.boss.nparts; i++) {
            part_t *pt = &G.boss.parts[i];
            if(!pt->alive || pt->kind != PT_TURRET) continue;
            float side = pt->ox < 0 ? -1 : 1, tx = G.p.x + side * (fabsf(pt->ox) > 20 ? 28 : -4);
            float dx = tx - part_x(pt), dy = G.p.y - part_y(pt), len = sqrtf(dx * dx + dy * dy);
            if(len < 0.001f) len = 1;
            enemy_shot(part_x(pt), part_y(pt), dx / len * speed, dy / len * speed, 0);
        }
        break;
    case PA_SUMMON:
        for(int i = 0; i < d->count; i++) summon_minion(d->trait, i, d->count);
        break;
    case PA_LAUNCH:
        for(int i = 0; i < d->count; i++) launch_diver(i);
        break;
    case PA_REGENGEN:
        /* com os geradores no chão, uma contagem visível antes de voltarem pela metade */
        if(!core_shielded() && has_gens()) {
            if(G.boss.rebuild_t <= 0) G.boss.rebuild_t = d->rebuild;
            else {
                G.boss.rebuild_t -= d->every;
                if(G.boss.rebuild_t <= 0 && revive_gens()) { G.boss.rebuild_t = 0; set_banner(BN_SHIELD, 0, 0, 1.2f); }
            }
        }
        break;
    case PA_CLOAK: G.boss.cloak_t = 2.6f; break;
    case PA_TELEPORT: {
        float nx;
        do nx = rnd_range(70, AW - 70); while(fabsf(nx - G.boss.x) < 50);
        G.boss.tele_t = 0.45f;
        G.boss.tele_x = nx;
        break;
    }
    case PA_HEAL:
        if(G.boss.last_hit > d->delay)
            for(int i = 0; i < G.boss.nparts; i++) {
                part_t *pt = &G.boss.parts[i];
                if(pt->alive && pt->hp < pt->maxhp) pt->hp = fminf(pt->maxhp, pt->hp + d->amount);
            }
        break;
    }
}

static void update_boss(float dt)
{
    if(!G.boss.on) return;
    G.boss.t += dt;
    G.boss.last_hit += dt;
    for(int i = 0; i < G.boss.nparts; i++) if(G.boss.parts[i].flash > 0) G.boss.parts[i].flash -= dt;
    if(G.boss.dying > 0) {
        G.boss.dying -= dt;
        if(rnd() < 0.35f) explode(G.boss.x + rnd_range(-30, 30), G.boss.y + rnd_range(-12, 12), sectors[G.sector].glow, 10);
        if(G.boss.dying <= 0) {
            G.boss.on = false;
            explode(G.boss.x, G.boss.y, 0xFFFFFF, 40);
            G.shake = 0.6f;
            G.phase = PH_BOSSDOWN; G.phase_t = 1.6f;
            set_banner(BN_SECTORCLEAR, G.sector + 1, 0, 1.6f);
            add_score(SC_SECTOR_CLEAR, true, G.boss.x, G.boss.y + 20, 0xFFD166);
        }
        return;
    }
    if(G.boss.entering > 0) {
        G.boss.entering -= dt;
        G.boss.y += (52 - G.boss.y) * fminf(1, dt * 2.2f);
        return;
    }
    const bossdef_t *def = G.boss.def;
    if(def->nphases) {                                   /* o final: as fases seguem a energia do núcleo */
        float frac = boss_core()->hp / boss_core()->maxhp;
        int want = 0;
        while(want < def->nphases - 1 && frac <= def->phases[want].above) want++;
        if(want != G.boss.phase_idx) {
            G.boss.phase_idx = want;
            set_patterns(def->phases[want].pats, def->phases[want].npats);
            set_banner(BN_PHASE, want + 1, 0, 1.6f);
            G.flash_t = 0.3f;
            if(want == 1) revive_gens();
        }
    }
    if(G.boss.tele_t > 0) {
        G.boss.tele_t -= dt;
        if(G.boss.tele_t <= 0) { explode(G.boss.x, G.boss.y, 0xFFFFFF, 8); G.boss.x = G.boss.tele_x; }
    } else if(def->speed > 0) {
        G.boss.x += G.boss.dir * def->speed * dt;
        if(G.boss.x < 70) { G.boss.x = 70; G.boss.dir = 1; }
        if(G.boss.x > AW - 70) { G.boss.x = AW - 70; G.boss.dir = -1; }
    }
    G.boss.y = 52 + sinf(G.boss.t * 0.9f) * 6;
    if(G.boss.cloak_t > 0) G.boss.cloak_t -= dt;
    for(int i = 0; i < G.boss.npats; i++) {
        pat_t *pat = &G.boss.pats[i];
        pat->t -= dt;
        if(pat->t <= 0) fire_pattern(pat);
    }
}

/* ================================================================ tiro do jogador */

static void player_fire(void)
{
    static const float ang1[1] = { 0 }, ang2[2] = { -0.10f, 0.10f }, ang3[3] = { -0.20f, 0, 0.20f };
    static const float *const angs[3] = { ang1, ang2, ang3 };
    int n = G.p.spread + 1;
    for(int i = 0; i < n; i++) {
        shot_t *s = NULL;
        for(int k = 0; k < MAX_PSHOTS; k++) if(!G.shots[k].on) { s = &G.shots[k]; break; }
        if(!s) break;
        s->on = true;
        s->x = G.p.x + (n == 2 ? (i == 0 ? -3 : 3) : 0);
        s->y = G.p.y - 7;
        s->vx = sinf(angs[G.p.spread][i]) * P_SHOT_SPEED;
        s->vy = -cosf(angs[G.p.spread][i]) * P_SHOT_SPEED;
        s->kind = G.p.spread;
        G.st.shots++;
    }
    G.p.cool = G.p.rapid > 0 ? P_RAPID_CD : P_FIRE_CD;
}

/* ================================================================ dano */

static void drop_pickup(float x, float y);
static void kill_enemy(enemy_t *e);

static void split_enemy(enemy_t *e)
{
    /* dois clones menores e mais rápidos; clones não se dividem de novo */
    float x = e->x, y = e->y, sx = e->slot_x, sy = e->slot_y;
    int st = e->state, score = e->score;
    bool minion = e->minion;
    e->on = false; e->state = DESTROYED;
    explode(x, y, sectors[G.sector].a, 6);
    for(int i = 0; i < 2; i++) {
        enemy_t *c = take_enemy();
        if(!c) break;
        reset_enemy(c, K_MITE);
        c->gen = 1;
        c->slot_x = clampf(sx + (i == 0 ? -7 : 7), 10, AW - 10); c->slot_y = sy;
        c->x = x + (i == 0 ? -4 : 4); c->y = y;
        c->minion = minion;
        if(st == FORMATION || st == SPAWNING) c->state = FORMATION;
        else {
            c->state = ATTACKING; c->attack = AT_SWOOP;
            c->segs[0] = mkseg(c->x, c->y, c->x + (i ? 40 : -40), c->y + 30, c->x + (i ? 20 : -20), c->y + 70, c->x, AH + 20, 1.6f);
            c->nsegs = 1; c->seg = 0; c->seg_t = 0;
        }
    }
    G.st.kills++;
    add_score((int)roundf((float)score * G.mult), true, x, y - 6, sectors[G.sector].b);
}

/* devolve true quando o tiro acaba (bloqueado ou acertou) */
static bool damage_enemy(enemy_t *e, float dmg, float svx, float svy, bool laser)
{
    if(e->state == DESTROYED || !e->on) return false;
    if(e->bubble > 0 && !laser) {                        /* a bolha do coordenador absorve tiros inteiros */
        e->bubble--; e->flash = 0.08f;
        explode(e->x, e->y, 0xFFFFFF, 3);
        return true;
    }
    if(e->tr[T_SHIELD] && e->shield_hp > 0) {            /* escudo frontal: bloqueia o tiro reto de baixo */
        bool straight = laser || fabsf(svx) < fabsf(svy) * 0.35f;
        if(straight && (laser || svy < 0)) {
            e->shield_hp -= laser ? dmg * 2 : dmg;
            e->flash = 0.06f;
            if(e->shield_hp <= 0) { e->shield_hp = 0; explode(e->x, e->y + 5, sectors[G.sector].b, 8); }
            return true;
        }
    }
    e->last_hit = 0;
    e->regen_t = 0;
    e->flash = 0.08f;
    if(e->tr[T_SPLIT] && e->gen == 0) { split_enemy(e); return true; }
    e->hp -= dmg;
    if(e->hp <= 0) kill_enemy(e);
    return true;
}

static void kill_enemy(enemy_t *e)
{
    bool diving = e->state == ATTACKING && e->attack == AT_DIVE;
    e->state = DESTROYED;
    e->on = false;
    explode(e->x, e->y, e->carrier ? 0xFFD166 : sectors[G.sector].a, e->kind == K_BRUTE ? 16 : 10);
    if(G.combo_t > 0) G.combo++; else G.combo = 1;
    G.combo_t = CB_WINDOW;
    G.mult = fminf(CB_MAX, 1 + (float)(G.combo / CB_STEP) * 0.5f);
    if(G.combo > G.st.max_combo) G.st.max_combo = G.combo;
    if(G.mult >= CB_MAX) achieve(ACH_COMBO);
    int pts = e->score * (diving ? 2 : 1);               /* abatido no meio do mergulho: dobro */
    if(e->bonus) { pts = BONUS_KILL; G.bonus_kills++; }
    add_score((int)roundf((float)pts * G.mult), true, e->x, e->y - 6, e->carrier ? 0xFFD166 : sectors[G.sector].b);
    G.st.kills++;
    achieve(ACH_FIRST);
    if(G.st.kills >= 100) achieve(ACH_HUNTER);
    if(!e->bonus && (e->carrier || rnd() < PK_DROP)) drop_pickup(e->x, e->y);
}

static bool damage_part(part_t *pt, float dmg)
{
    if(!pt->alive || G.boss.dying > 0 || G.boss.entering > 0) return false;
    if(pt->kind == PT_CORE && core_shielded()) { pt->flash = 0.05f; return true; }
    pt->hp -= dmg;
    pt->flash = 0.06f;
    G.boss.last_hit = 0;
    if(pt->hp <= 0) {
        pt->hp = 0;
        pt->alive = false;
        explode(part_x(pt), part_y(pt), sectors[G.sector].glow, 18);
        if(pt->kind == PT_CORE) {
            G.boss.dying = 1.6f;
            G.st.boss_kills++;
            add_score(SC_BOSS_CORE, true, G.boss.x, G.boss.y, 0xFFD166);
            for(int i = 0; i < MAX_ESHOTS; i++) G.eshots[i].on = false;
            for(int j = 0; j < MAX_ENEMIES; j++) if(G.en[j].on) kill_enemy(&G.en[j]);
        } else add_score(SC_BOSS_PART, true, part_x(pt), part_y(pt), 0xFFD166);
    }
    return true;
}

/* ================================================================ cápsulas */

static void drop_pickup(float x, float y)
{
    pickup_t *u = NULL;
    for(int i = 0; i < MAX_PICKUPS; i++) if(!G.pk[i].on) { u = &G.pk[i]; break; }
    if(!u) return;
    int total = 0, i;
    for(i = 0; i < PU__N; i++) total += pu_weight[i];
    float r = rnd() * (float)total;
    for(i = 0; i < PU__N; i++) { r -= (float)pu_weight[i]; if(r <= 0) break; }
    u->on = true; u->x = x; u->y = y; u->t = 0;
    u->type = i < PU__N ? i : PU__N - 1;
}

static void collect(pickup_t *u)
{
    u->on = false;
    switch(u->type) {
    case PU_SPREAD: if(G.p.spread < 2) G.p.spread++; else add_score(500, true, G.p.x, G.p.y - 12, 0xFFD166); break;
    case PU_RAPID: G.p.rapid = W_RAPID; break;
    case PU_LASER: G.p.laser = W_LASER; break;
    case PU_SHIELD: G.p.shield = W_SHIELD; break;
    case PU_BOMB: if(G.p.bombs < P_MAX_BOMBS) G.p.bombs++; else add_score(500, true, G.p.x, G.p.y - 12, 0xFFD166); break;
    case PU_REPAIR: G.p.energy = fminf(P_ENERGY, G.p.energy + W_REPAIR); break;
    case PU_LIFE: if(G.p.lives < P_MAX_LIVES) G.p.lives++; else add_score(2000, true, G.p.x, G.p.y - 12, 0xFFD166); break;
    }
    float_text(G.p.x, G.p.y - 14, tr(pu_name[u->type]), 0x39FF88);
}

/* ================================================================ jogador */

static void lose_life(void)
{
    G.p.energy = 0;
    G.p.alive = false;
    G.p.lives--;
    G.p.dead_t = P_RESPAWN;
    G.p.spread = G.p.spread > 0 ? G.p.spread - 1 : 0;
    G.p.rapid = G.p.laser = G.p.shield = 0;
    G.p.laser_on = false;
    G.skill = clampf(G.skill + DF_DEATH, DF_MIN, DF_MAX);
    G.combo = 0; G.mult = 1; G.combo_t = 0;
    explode(G.p.x, G.p.y, 0x00E5FF, 30);
    explode(G.p.x, G.p.y, 0xFFFFFF, 12);
    G.shake = 0.5f;
    if(G.p.lives <= 0) { G.phase = PH_DYING; G.phase_t = 1.6f; }
}

static void hurt_player(float dmg)
{
    if(!G.p.alive || G.p.inv > 0) return;
    if(G.p.shield > 0) {
        G.st.shield_blocks++;
        if(G.st.shield_blocks >= 10) achieve(ACH_SHIELD);
        explode(G.p.x, G.p.y, 0x00E5FF, 4);
        return;
    }
    G.p.energy -= dmg;
    G.p.flash = 0.25f;
    G.shake = 0.2f;
    G.wave_damaged = true;
    if(G.p.energy <= 0) lose_life();
}

static void use_bomb(void)
{
    if(!G.p.alive || G.p.bombs <= 0 || G.bomb.on) return;
    G.p.bombs--;
    G.bomb.on = true; G.bomb.x = G.p.x; G.bomb.y = G.p.y; G.bomb.t = 0; G.bomb.r = 0; G.bomb.mark++;
    G.flash_t = 0.15f;
}

static void update_player(float dt, input_t *in)
{
    if(G.p.inv > 0) G.p.inv -= dt;
    if(G.p.flash > 0) G.p.flash -= dt;
    if(G.p.rapid > 0) G.p.rapid -= dt;
    if(G.p.laser > 0) G.p.laser -= dt;
    if(G.p.shield > 0) G.p.shield -= dt;
    if(G.p.cool > 0) G.p.cool -= dt;
    if(!G.p.alive) {
        if(G.phase == PH_DYING) return;
        G.p.dead_t -= dt;
        if(G.p.dead_t <= 0) {
            G.p.alive = true; G.p.energy = P_ENERGY; G.p.inv = P_INV;
            G.p.x = AW / 2; G.p.y = AH - 26;
        }
        return;
    }
    float dx = (float)in->right - (float)in->left, dy = (float)in->down - (float)in->up;
    if(in->ax != 0 || in->ay != 0) { dx = in->ax; dy = in->ay; }   /* analógico: velocidade proporcional */
    if(in->pointer) {                                    /* toque: rumo ao dedo */
        float tx = in->px - G.p.x, ty = in->py - G.p.y;
        dx = fabsf(tx) > 2 ? (tx > 0 ? 1 : -1) * fminf(1, fabsf(tx) / 12) : 0;
        dy = fabsf(ty) > 2 ? (ty > 0 ? 1 : -1) * fminf(1, fabsf(ty) / 12) : 0;
    }
    float len = sqrtf(dx * dx + dy * dy);
    if(len > 1) { dx /= len; dy /= len; }                /* diagonal não é mais rápida */
    G.p.x = clampf(G.p.x + dx * P_SPEED * dt, P_MARGIN, AW - P_MARGIN);
    G.p.y = clampf(G.p.y + dy * P_SPEED * dt, AH * P_ZONE_TOP, AH - P_MARGIN);
    G.p.tilt += (dx - G.p.tilt) * fminf(1, dt * 10);
    bool firing = in->fire && G.phase != PH_INTRO;
    G.p.laser_on = firing && G.p.laser > 0;
    if(firing && !G.p.laser_on && G.p.cool <= 0) player_fire();
    if(in->bomb) use_bomb();
}

static void update_bomb(float dt)
{
    if(!G.bomb.on) return;
    G.bomb.t += dt;
    float f = G.bomb.t / W_BOMB_T;
    G.bomb.r = W_BOMB_R * fminf(1, f);
    float r2 = G.bomb.r * G.bomb.r, dx, dy;
    for(int i = 0; i < MAX_ESHOTS; i++) {
        shot_t *s = &G.eshots[i];
        if(!s->on) continue;
        dx = s->x - G.bomb.x; dy = s->y - G.bomb.y;
        if(dx * dx + dy * dy < r2) { s->on = false; add_score(5, false, 0, 0, 0); }
    }
    for(int i = 0; i < MAX_ENEMIES; i++) {
        enemy_t *e = &G.en[i];
        if(!e->on || e->bomb_mark == G.bomb.mark || e->delay > 0) continue;
        dx = e->x - G.bomb.x; dy = e->y - G.bomb.y;
        if(dx * dx + dy * dy < r2) {
            e->bomb_mark = G.bomb.mark;
            e->shield_hp = 0; e->bubble = 0;
            damage_enemy(e, W_BOMB_DMG, 0, -1, false);
        }
    }
    if(G.boss.on)
        for(int i = 0; i < G.boss.nparts; i++) {
            part_t *pt = &G.boss.parts[i];
            if(!pt->alive || pt->bomb_mark == G.bomb.mark) continue;
            dx = part_x(pt) - G.bomb.x; dy = part_y(pt) - G.bomb.y;
            if(dx * dx + dy * dy < r2) { pt->bomb_mark = G.bomb.mark; damage_part(pt, W_BOMB_BOSS); }
        }
    if(f >= 1) G.bomb.on = false;
}

/* ================================================================ nanobots */

static void launch_attack(enemy_t *e, int kind, float side)
{
    float x = e->x, y = e->y, px = G.p.x, py = G.p.y;
    e->state = ATTACKING; e->attack = kind; e->seg = 0; e->seg_t = 0;
    e->fire_cool = rnd_range(0.3f, 1.2f);
    if(kind == AT_DIVE) {                                /* mergulho em curva que passa pela nave */
        float tx = clampf(px + rnd_range(-16, 16), 10, AW - 10), away = x < AW / 2 ? 1 : -1;
        e->segs[0] = mkseg(x, y, x - away * 50, y - 26, tx + away * 60, py - 70, tx, py - 10, 1.2f);
        e->segs[1] = mkseg(tx, py - 10, tx - away * 20, py + 20, tx - away * 30, AH, tx - away * 30, AH + 20, 0.5f);
        e->nsegs = 2;
    } else if(kind == AT_PINCER) {
        float qx = clampf(px + side * 34, 10, AW - 10), sx = side < 0 ? 10 : AW - 10;
        e->segs[0] = mkseg(x, y, sx, y + 40, sx, py - 60, qx, py - 22, 1.5f);
        e->segs[1] = mkseg(qx, py - 22, qx - side * 16, py + 4, px, AH, px - side * 20, AH + 20, 0.9f);
        e->nsegs = 2;
    } else {                                             /* zigue-zague acima da nave e de volta */
        float dir = rnd() < 0.5f ? -1 : 1;
        float x1 = clampf(x + dir * 46, 14, AW - 14), x2 = clampf(x - dir * 40, 14, AW - 14);
        e->segs[0] = mkseg(x, y, x + dir * 10, y + 30, x1, y + 30, x1, y + 62, 0.9f);
        e->segs[1] = mkseg(x1, y + 62, x1, y + 90, x2, y + 70, x2, y + 108, 0.9f);
        e->segs[2] = mkseg(x2, y + 108, x2, y + 140, x, y + 70, formation_x(e), formation_y(e), 1.2f);
        e->nsegs = 3;
    }
}

static void schedule_attack(void)
{
    enemy_t *cands[MAX_ENEMIES];
    int n = 0;
    for(int i = 0; i < MAX_ENEMIES; i++) {
        enemy_t *e = &G.en[i];
        if(e->on && e->state == FORMATION && !e->bonus && e->tp_warn <= 0) cands[n++] = e;
    }
    if(!n) return;
    enemy_t *e = cands[rnd_int(n)];
    for(int i = 0; i < n; i++) if(cands[i]->gen > 0 && rnd() < 0.5f) { e = cands[i]; break; }   /* clones primeiro */
    if(e->tr[T_COORD]) {                                 /* pinça coordenada: um segundo ataca o outro flanco */
        enemy_t *mate = NULL;
        for(int i = 0; i < n; i++) if(cands[i] != e && (cands[i]->tr[T_COORD] || rnd() < 0.3f)) { mate = cands[i]; break; }
        launch_attack(e, AT_PINCER, -1);
        if(mate) launch_attack(mate, AT_PINCER, 1);
        return;
    }
    launch_attack(e, e->tr[T_DIVE] ? AT_DIVE : AT_SWOOP, 0);
}

static float enemy_fire_rate(const enemy_t *e)
{
    bool atk = e->state == ATTACKING;
    float rate = atk ? EF_BASE : EF_FORM;
    rate += EF_GROWTH * (float)G.sector * (atk ? 1 : 0.3f);
    return rate * G.skill;
}

static void update_cloak(enemy_t *e, float dt)
{
    e->cloak_t -= dt;
    if(e->cloak_t > 0) return;
    e->cloak_phase = (e->cloak_phase + 1) % 3;           /* 0 visível, 1 tremendo, 2 escondido */
    e->cloak_t = e->cloak_phase == 0 ? CLOAK_VISIBLE : e->cloak_phase == 1 ? CLOAK_WARN : CLOAK_HIDDEN;
}

static void update_teleport(enemy_t *e, float dt)
{
    if(e->tp_cool > 0) e->tp_cool -= dt;
    if(e->tp_warn > 0) {
        e->tp_warn -= dt;
        if(e->tp_warn <= 0) {
            explode(e->x, e->y, 0xFFFFFF, 5);
            e->off_x += e->tp_target - e->x;
            if(e->state != ATTACKING) e->x = e->tp_target;
        }
        return;
    }
    if(e->tp_cool > 0 || e->tp_count >= TP_MAXJUMPS || e->state == SPAWNING || e->state == RETREATING) return;
    for(int i = 0; i < MAX_PSHOTS; i++) {                /* sente o tiro chegando logo abaixo */
        shot_t *s = &G.shots[i];
        if(!s->on) continue;
        float dy = s->y - e->y;
        if(dy > 0 && dy < TP_SENSE && fabsf(s->x - e->x) < e->r + 3) {
            float dir = s->x < e->x ? 1 : -1;
            if(e->x + dir * TP_MAXJ > AW - 10 || e->x + dir * TP_MAXJ < 10) dir = -dir;
            e->tp_target = clampf(e->x + dir * rnd_range(TP_MINJ, TP_MAXJ), 10, AW - 10);
            e->tp_warn = TP_WARN;
            e->tp_cool = TP_COOLDOWN;
            e->tp_count++;
            return;
        }
    }
}

static void shield_ally(enemy_t *e)
{
    enemy_t *best = NULL;
    float bd = COORD_LINK * COORD_LINK;
    e->link = -1;
    for(int i = 0; i < MAX_ENEMIES; i++) {
        enemy_t *o = &G.en[i];
        if(!o->on || o == e || o->bubble > 0 || o->bonus) continue;
        float dx = o->x - e->x, dy = o->y - e->y, d = dx * dx + dy * dy;
        if(d < bd) { bd = d; best = o; e->link = i; }
    }
    if(best) best->bubble = COORD_BUBBLE;
}

static int update_enemies(float dt)
{
    float shot_speed = (EF_SPEED + EF_SPEED_GROWTH * (float)G.sector) * G.skill;
    int alive = 0;
    for(int i = 0; i < MAX_ENEMIES; i++) {
        enemy_t *e = &G.en[i];
        if(!e->on) continue;
        alive++;
        if(e->flash > 0) e->flash -= dt;
        e->last_hit += dt;
        e->wobble += dt * (e->gen > 0 ? 9 : 4);
        if(e->delay > 0) { e->delay -= dt; if(e->delay <= 0) G.spawn_left--; continue; }
        switch(e->state) {
        case SPAWNING:
        case RETREATING:
            if(follow_path(e, dt)) e->state = FORMATION;
            break;
        case FORMATION: {
            float tx = formation_x(e) + e->off_x + (e->gen > 0 ? sinf(e->wobble) * 3 : 0), ty = formation_y(e);
            float k = fminf(1, dt * 8);
            e->x += (tx - e->x) * k;
            e->y += (ty - e->y) * k;
            break;
        }
        case ATTACKING: {
            bool done = follow_path(e, dt);
            e->x += e->off_x;
            if(done) {
                if(e->bonus || e->kamikaze) { e->on = false; e->state = DESTROYED; continue; }
                if(e->y > AH) retreat(e); else e->state = FORMATION;
            }
            break;
        }
        }
        if(e->off_x != 0 && e->state != ATTACKING) e->off_x *= fmaxf(0, 1 - dt * 0.6f);
        if(e->state == ATTACKING && e->off_x != 0) { e->x -= e->off_x; e->off_x *= fmaxf(0, 1 - dt * 0.8f); e->x += e->off_x; }
        if(e->bonus) continue;
        if(e->tr[T_CLOAK]) update_cloak(e, dt);
        if(e->tr[T_TELEPORT]) update_teleport(e, dt);
        if(e->tr[T_REGEN] && e->hp < (float)e->maxhp && e->last_hit > REGEN_DELAY) {
            e->regen_t += dt;
            if(e->regen_t >= REGEN_EVERY) {
                e->regen_t = 0;
                e->hp = fminf((float)e->maxhp, e->hp + 1);
                float_text(e->x, e->y - 8, "+", 0x39FF88);
            }
        }
        if(e->tr[T_COORD]) {
            e->bubble_t -= dt;
            if(e->bubble_t <= 0) { e->bubble_t = COORD_REGEN; shield_ally(e); }
        }
        /* o escondido segura o tiro: jogo limpo */
        if(e->state != SPAWNING && e->state != RETREATING && !(e->tr[T_CLOAK] && e->cloak_phase == 2) && G.p.alive) {
            e->fire_cool -= dt;
            if(e->fire_cool <= 0) {
                e->fire_cool = 0.5f;
                if(rnd() < enemy_fire_rate(e) * 0.5f && e->y < G.p.y - 30) {
                    if(G.sector + 1 >= EF_AIMED_FROM && e->state == ATTACKING) aim_shot(e->x, e->y + 4, shot_speed, 0);
                    else enemy_shot(e->x, e->y + 4, 0, shot_speed * 0.85f, e->kind == K_BRUTE ? 2 : 0);
                }
            }
        }
        if(G.p.alive) {                                  /* encostou na nave */
            float dx = e->x - G.p.x, dy = e->y - G.p.y, rr = e->r + P_HIT_R;
            if(dx * dx + dy * dy < rr * rr && !(e->tr[T_CLOAK] && e->cloak_phase == 2 && e->state != ATTACKING)) {
                if(G.p.shield > 0 || G.p.inv > 0) { if(G.p.shield > 0) kill_enemy(e); }
                else { kill_enemy(e); hurt_player(P_RAM_HIT); }
            }
        }
    }
    if(G.phase == PH_WAVE || G.phase == PH_BOSS) {
        G.attack_t -= dt;
        if(G.attack_t <= 0) {
            float every = fmaxf(FM_ATTACK_MIN, FM_ATTACK_EVERY - 0.16f * (float)G.sector);
            if(G.wave_t > 40) every *= 0.5f;             /* onda que se arrasta fica agressiva */
            G.attack_t = every / G.skill;
            schedule_attack();
        }
    }
    return alive;
}

/* ================================================================ tiros e colisões */

static void update_shots(float dt)
{
    for(int i = 0; i < MAX_PSHOTS; i++) {
        shot_t *s = &G.shots[i];
        if(!s->on) continue;
        s->x += s->vx * dt; s->y += s->vy * dt;
        if(s->y < -6 || s->x < -6 || s->x > AW + 6) { s->on = false; continue; }
        bool used = false;
        if(G.boss.on && G.boss.entering <= 0)
            for(int j = 0; j < G.boss.nparts && !used; j++) {
                part_t *pt = &G.boss.parts[j];
                if(!pt->alive) continue;
                float dx = s->x - part_x(pt), dy = s->y - part_y(pt);
                if(dx * dx + dy * dy < pt->r * pt->r) used = damage_part(pt, 1);
            }
        for(int j = 0; j < MAX_ENEMIES && !used; j++) {
            enemy_t *e = &G.en[j];
            if(!e->on || e->delay > 0) continue;
            float dx = s->x - e->x, dy = s->y - e->y, rr = e->r + 1;
            if(dx * dx + dy * dy < rr * rr) used = damage_enemy(e, 1, s->vx, s->vy, false);
        }
        if(used) { s->on = false; G.st.hits++; }
    }
    /* laser neural: atravessa os fracos, queima os fortes */
    G.p.laser_top = 0;
    if(G.p.laser_on && G.p.alive) {
        float top = -4, hw = W_LASER_W;
        enemy_t *stopper = NULL;
        part_t *stop_part = NULL;
        for(int j = 0; j < MAX_ENEMIES; j++) {
            enemy_t *e = &G.en[j];
            if(!e->on || e->delay > 0 || e->y > G.p.y || fabsf(e->x - G.p.x) > e->r + hw) continue;
            bool strong = e->maxhp > 1 || (e->tr[T_SHIELD] && e->shield_hp > 0) || e->bubble > 0;
            if(!strong) { damage_enemy(e, 1, 0, -1, true); continue; }
            if(e->y > top) { top = e->y; stopper = e; }
        }
        if(G.boss.on && G.boss.entering <= 0)
            for(int j = 0; j < G.boss.nparts; j++) {
                part_t *bp = &G.boss.parts[j];
                if(!bp->alive || fabsf(part_x(bp) - G.p.x) > bp->r + hw) continue;
                float py = part_y(bp) + bp->r;
                if(py > top) { top = py; stopper = NULL; stop_part = bp; }
            }
        G.p.laser_top = top;
        float burn = W_LASER_DPS * dt;
        if(stop_part) damage_part(stop_part, burn);
        else if(stopper) damage_enemy(stopper, burn, 0, -1, true);
    }
    float nm2 = P_NEAR_R * P_NEAR_R, hr = P_HIT_R + 1.5f;
    for(int i = 0; i < MAX_ESHOTS; i++) {
        shot_t *s = &G.eshots[i];
        if(!s->on) continue;
        s->x += s->vx * dt; s->y += s->vy * dt;
        if(s->y > AH + 6 || s->y < -10 || s->x < -6 || s->x > AW + 6) { s->on = false; continue; }
        if(!G.p.alive) continue;
        float dx = s->x - G.p.x, dy = s->y - G.p.y, d2 = dx * dx + dy * dy;
        if(d2 < hr * hr) { s->on = false; hurt_player(P_BULLET_HIT); continue; }
        if(d2 < nm2) s->near = true;
        else if(s->near && !s->near_done && s->y > G.p.y + 4 && G.p.inv <= 0 && G.p.shield <= 0) {
            s->near_done = true;                         /* quase acerto: passou raspando */
            G.st.near_misses++;
            add_score((int)roundf(P_NEAR_SCORE * G.mult), true, G.p.x, G.p.y - 12, 0x00E5FF);
        }
    }
    if(G.boss.on && G.boss.entering <= 0 && G.boss.dying <= 0 && G.p.alive) {
        float dx = G.boss.x - G.p.x, dy = G.boss.y - G.p.y, br = boss_core()->r + 8;
        if(dx * dx + dy * dy < br * br) hurt_player(P_BOSS_RAM_HIT);
    }
}

static void update_fx(float dt)
{
    for(int i = 0; i < MAX_PARTS; i++) {
        particle_t *q = &G.part[i];
        if(!q->on) continue;
        q->life -= dt;
        if(q->life <= 0) { q->on = false; continue; }
        q->x += q->vx * dt; q->y += q->vy * dt;
        q->vx *= 0.96f; q->vy *= 0.96f;
    }
    for(int i = 0; i < MAX_TEXTS; i++) {
        ftext_t *t = &G.tx[i];
        if(!t->on) continue;
        t->life -= dt; t->y -= 14 * dt;
        if(t->life <= 0) t->on = false;
    }
    for(int i = 0; i < MAX_PICKUPS; i++) {
        pickup_t *q = &G.pk[i];
        if(!q->on) continue;
        q->t += dt;
        q->y += PK_FALL * dt;
        q->x += sinf(q->t * 3) * 6 * dt;
        if(q->y > AH + 8) { q->on = false; continue; }
        if(G.p.alive) {
            float dx = q->x - G.p.x, dy = q->y - G.p.y;
            if(dx * dx + dy * dy < 100) collect(q);
        }
    }
    if(G.combo_t > 0) { G.combo_t -= dt; if(G.combo_t <= 0) { G.combo = 0; G.mult = 1; } }
    if(G.shake > 0) G.shake -= dt;
    if(G.flash_t > 0) G.flash_t -= dt;
    if(G.banner_t > 0) { G.banner_t -= dt; if(G.banner_t <= 0) G.banner = BN_NONE; }
    if(G.ach_t > 0) G.ach_t -= dt;
}

/* ================================================================ passo */

static void step(float dt, input_t *in)
{
    G.time += dt;
    if(G.phase == PH_GAMEOVER || G.phase == PH_WON || G.phase == PH_IDLE) { update_fx(dt); return; }
    if(G.phase_t > 0) {
        G.phase_t -= dt;
        if(G.phase_t <= 0) next_phase();
    }
    update_player(dt, in);
    in->bomb = false;                                    /* uma bomba por toque */
    update_bomb(dt);
    update_shots(dt);
    int alive = update_enemies(dt);
    update_boss(dt);
    update_fx(dt);
    if(G.phase == PH_WAVE) {
        G.wave_t += dt;
        if(alive == 0 && G.spawn_left <= 0) {
            if(!G.wave_damaged && !G.bonus_wave) {
                add_score(SC_PERFECT_WAVE, true, AW / 2, 120, 0xFFD166);
                G.skill = clampf(G.skill + DF_PERFECT, DF_MIN, DF_MAX);
                achieve(ACH_PERFECT);
            }
            G.phase = PH_WAVECLEAR; G.phase_t = FL_WAVE_CLEAR;
            if(!G.bonus_wave) set_banner(BN_WAVECLEAR, 0, 0, FL_WAVE_CLEAR);
        }
    }
}

/* o piloto da demonstração: mira no nanobot mais perto, desvia do tiro que vai acertar, pega
 * as cápsulas e solta bomba quando a tela enche */
static void autopilot(input_t *in)
{
    memset(in, 0, sizeof *in);
    in->fire = true;
    if(!G.p.alive) return;
    float target = G.p.x, best = 1e9f;
    float flight = (G.p.y - 52) / P_SHOT_SPEED;
    if(G.boss.on && G.boss.entering <= 0) {
        for(int i = 0; i < G.boss.nparts; i++) {
            part_t *pt = &G.boss.parts[i];
            if(!pt->alive || (pt->kind == PT_CORE && core_shielded())) continue;
            target = part_x(pt) + (G.boss.tele_t > 0 ? 0 : G.boss.dir * G.boss.def->speed * flight);
            break;
        }
    } else
        for(int i = 0; i < MAX_ENEMIES; i++) {
            enemy_t *e = &G.en[i];
            if(!e->on || e->delay > 0) continue;
            float d = fabsf(e->x - G.p.x) + (AH - e->y) * 0.3f;
            if(d < best) { best = d; target = e->x; }
        }
    for(int i = 0; i < MAX_PICKUPS; i++) {
        pickup_t *u = &G.pk[i];
        if(u->on && u->y > 120 && fabsf(u->x - G.p.x) < 60) target = u->x;
    }
    int threat = 0, push = 0;
    for(int i = 0; i < MAX_ESHOTS; i++) {
        shot_t *s = &G.eshots[i];
        if(!s->on || s->y > G.p.y + 4 || s->vy <= 0) continue;
        float eta = (G.p.y - s->y) / s->vy;
        if(eta > 0.45f) continue;
        float fx = s->x + s->vx * eta;
        if(fabsf(fx - G.p.x) < 8) { threat++; push += fx < G.p.x ? 1 : -1; }
    }
    if(threat >= 5 && G.p.bombs > 0 && rnd() < 0.05f) in->bomb = true;
    if(threat > 0) {
        int dir = push >= 0 ? 1 : -1;
        if((dir > 0 && G.p.x > AW - 20) || (dir < 0 && G.p.x < 20)) dir = -dir;
        if(dir > 0) in->right = true; else in->left = true;
        in->down = true;
    } else if(fabsf(target - G.p.x) > 3) {
        if(target > G.p.x) in->right = true; else in->left = true;
    }
}

static int accuracy(void) { return G.st.shots > 0 ? (int)roundf(100.0f * (float)G.st.hits / (float)G.st.shots) : 0; }

/* ================================================================ desenho (render.js) */

#define AX 80                                        /* a arena na tela: 2×, de x = 80 a 719 */
#define PANEL_W 80

static uint16_t *ar;                                 /* a arena, 320×240 */
static uint16_t *arp;                                /* o que está na tela (só os ladrilhos que mudam vão para lá) */
#define TW (AW / 8)
#define TH (AH / 8)
/* os ladrilhos de 8×8 em que algo foi desenhado, neste quadro e no anterior: só eles são
 * restaurados do fundo, comparados e mandados para a tela */
static uint8_t tmark[2][TH * TW];
static uint32_t n_render, n_tiles;                   /* "nd fps": quadros desenhados e ladrilhos enviados */
static int tcur;
static void mark(int x, int y, int w, int h)
{
    if(x < 0) { w += x; x = 0; }
    if(y < 0) { h += y; y = 0; }
    if(x + w > AW) w = AW - x;
    if(y + h > AH) h = AH - y;
    if(w <= 0 || h <= 0) return;
    uint8_t *m = tmark[tcur];
    for(int ty = y >> 3; ty <= (y + h - 1) >> 3; ty++)
        for(int tx = x >> 3; tx <= (x + w - 1) >> 3; tx++) m[ty * TW + tx] = 1;
}
static uint16_t *bgt;                                /* o fundo do setor, dois ladrilhos de 320×240 */
static int bg_sector = -1;
static gsurf_t AS;                                   /* a arena como superfície (fora da tela: sem área suja) */
static int frame_n;                                  /* quadros de 60 Hz: as animações de 2 quadros */

static const uint32_t fixed_pal[128] = {
    ['w'] = 0xFFFFFF, ['k'] = 0x05060C, ['c'] = 0x00E5FF, ['p'] = 0xA855F7, ['g'] = 0x39FF88, ['r'] = 0xFF405C,
    ['y'] = 0xFFD166, ['s'] = 0xAEAAAE, ['d'] = 0x2A2F45, ['o'] = 0xFF9A3D, ['n'] = 0x1B2A6B, ['m'] = 0xFF6EC7,
    ['l'] = 0xB8FBFF, ['v'] = 0x6A2FB0, ['h'] = 0x8A5A12,
};

static uint32_t shade(uint32_t c, float k)
{
    int r = (int)roundf((float)((c >> 16) & 255) * k), g = (int)roundf((float)((c >> 8) & 255) * k), b = (int)roundf((float)(c & 255) * k);
    return (uint32_t)(r << 16 | g << 8 | b);
}

static inline void apx(int x, int y, uint16_t c)
{
    if((unsigned)x < AW && (unsigned)y < AH) { ar[y * AW + x] = c; tmark[tcur][(y >> 3) * TW + (x >> 3)] = 1; }
}
static inline void apx_a(int x, int y, uint16_t c, int a)
{
    if((unsigned)x < AW && (unsigned)y < AH) { ar[y * AW + x] = g_mix(ar[y * AW + x], c, a); tmark[tcur][(y >> 3) * TW + (x >> 3)] = 1; }
}
static void arect(int x, int y, int w, int h, uint32_t c) { g_fill(&AS, x, y, w, h, HEX565(c)); }
static void arect_a(int x, int y, int w, int h, uint32_t c, int a) { g_fill_a(&AS, x, y, w, h, HEX565(c), a); }

static int rows_w(const char *const *rows) { return (int)strlen(rows[0]); }
static int rows_h(const char *const *rows) { int n = 0; while(rows[n]) n++; return n; }

/* sprite centrado em (x, y); mono: tudo de uma cor (o clarão do acerto); a: opacidade 0..256 */
static void spr(const char *const *rows, float x, float y, uint32_t a, uint32_t b, int32_t mono, int alpha)
{
    int w = rows_w(rows), h = rows_h(rows);
    int x0 = (int)roundf(x - (float)w / 2), y0 = (int)roundf(y - (float)h / 2);
    uint16_t ca = HEX565(a), cb = HEX565(b), ce = HEX565(shade(a, 0.55f)), cm = mono >= 0 ? HEX565((uint32_t)mono) : 0;
    mark(x0, y0, w, h);
    for(int r = 0; r < h; r++) {
        int yy = y0 + r;
        if((unsigned)yy >= AH) continue;
        const char *row = rows[r];
        for(int c = 0; c < w; c++) {
            char ch = row[c];
            if(ch == '.') continue;
            int xx = x0 + c;
            if((unsigned)xx >= AW) continue;
            uint16_t col = mono >= 0 ? cm : ch == 'a' ? ca : ch == 'b' ? cb : ch == 'e' ? ce : HEX565(fixed_pal[(unsigned char)ch & 127]);
            if(alpha >= 256) ar[yy * AW + xx] = col;
            else ar[yy * AW + xx] = g_mix(ar[yy * AW + xx], col, alpha);
        }
    }
}

/* a fonte 3x5 da arena; sem acentos (Á vira A) */
static char plain_upper(const char **p)
{
    const unsigned char *s = (const unsigned char *)*p;
    if(s[0] == 0xC3 && s[1]) {
        static const char map[65] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPsAAAAAAACEEEEIIIIdnOOOOO/OUUUUypy";
        char c = map[s[1] & 63];
        *p += 2;
        return c >= 'a' && c <= 'z' ? (char)(c - 32) : c;
    }
    if(s[0] >= 0x80) {                                   /* outro UTF-8: pula a sequência */
        int n = s[0] >= 0xF0 ? 4 : s[0] >= 0xE0 ? 3 : 2;
        while(n-- && **p) (*p)++;
        return ' ';
    }
    (*p)++;
    return s[0] >= 'a' && s[0] <= 'z' && s[0] != 'x' ? (char)(s[0] - 32) : (char)s[0];
}

static int atext_w(const char *s) { int n = 0; while(*s) { plain_upper(&s); n++; } return n ? n * 4 - 1 : 0; }

static void atext(const char *s, float x, float y, uint32_t color, bool center)
{
    int x0 = (int)roundf(center ? x - (float)atext_w(s) / 2 : x), y0 = (int)roundf(y);
    uint16_t c = HEX565(color);
    for(int i = 0; *s; i++) {
        char ch = plain_upper(&s);
        const char *bits = NULL;
        for(size_t k = 0; k < sizeof font35 / sizeof font35[0]; k++) if(font35[k].ch == ch) { bits = font35[k].bits; break; }
        if(!bits) continue;
        for(int p = 0; p < 15; p++) if(bits[p] == '1') apx(x0 + i * 4 + p % 3, y0 + p / 3, c);
    }
}

/* ---- a fonte 5x7 dos letreiros (art.js), com os acentos */

static const uint8_t *glyph57(const char **p, int *mark)
{
    const unsigned char *s = (const unsigned char *)*p;
    *mark = -1;
    char base = 0;
    if(s[0] >= 0x80) {
        int n = s[0] >= 0xF0 ? 4 : s[0] >= 0xE0 ? 3 : 2;
        for(size_t k = 0; k < sizeof font57_acc / sizeof font57_acc[0]; k++)
            if(!strncmp(*p, font57_acc[k].ch, (size_t)n) || !strncmp(*p, font57_acc[k].lower, (size_t)n)) {
                base = font57_acc[k].base; *mark = font57_acc[k].mark; break;
            }
        if(!base) {
            for(size_t k = 0; k < sizeof font57 / sizeof font57[0]; k++)
                if(!strncmp(*p, font57[k].ch, (size_t)n)) { *p += n; return font57[k].row; }
            *p += n;
            base = '?';
        } else *p += n;
    } else {
        base = (char)s[0];
        if(base >= 'a' && base <= 'z') base = (char)(base - 32);
        (*p)++;
    }
    char key[2] = { base, 0 };
    for(size_t k = 0; k < sizeof font57 / sizeof font57[0]; k++) if(!strcmp(font57[k].ch, key)) return font57[k].row;
    for(size_t k = 0; k < sizeof font57 / sizeof font57[0]; k++) if(!strcmp(font57[k].ch, "?")) return font57[k].row;
    return NULL;
}

static int t57_len(const char *s) { int n = 0, m; while(*s) { glyph57(&s, &m); n++; } return n; }
static int t57_w(const char *s, int scale) { int n = t57_len(s); return n ? (n * 6 - 1) * scale : 0; }

/* rows: uma cor por linha da célula de 10 (o degradê dos títulos), ou NULL para a cor única */
static void t57(gsurf_t *S, const char *s, int x, int y, int scale, int align, uint32_t color, const uint32_t *rows)
{
    int w = t57_w(s, scale);
    int x0 = align == 1 ? x - w / 2 : align == 2 ? x - w : x;
    uint16_t c1 = HEX565(color), rc[10];
    if(rows) for(int i = 0; i < 10; i++) rc[i] = HEX565(rows[i]);
    for(int i = 0; *s; i++) {
        int mark;
        const uint8_t *g = glyph57(&s, &mark);
        if(!g) continue;
        int gx = x0 + i * 6 * scale;
        for(int r = 0; r < 7; r++)
            for(int c = 0; c < 5; c++)
                if(g[r] & (0x10 >> c)) g_fill(S, gx + c * scale, y + (2 + r) * scale, scale, scale, rows ? rc[2 + r] : c1);
        if(mark >= 0) {
            int top = mark == 5 ? 9 : 0;
            for(int r = 0; r < 2; r++)
                for(int c = 0; c < 5; c++)
                    if(font57_marks[mark][r] & (0x10 >> c)) g_fill(S, gx + c * scale, y + (top + r) * scale, scale, scale, rows ? rc[top + r < 10 ? top + r : 9] : c1);
        }
    }
}

/* título com contorno (cada pixel desenhado em volta na cor da borda) e sombra opcional */
static void t57_title(gsurf_t *S, const char *s, int x, int y, int scale, const uint32_t *rows, uint32_t edge, int32_t shadow)
{
    if(shadow >= 0) t57(S, s, x + scale * 2, y + scale * 2, scale, 1, (uint32_t)shadow, NULL);
    t57(S, s, x - scale, y, scale, 1, edge, NULL);
    t57(S, s, x + scale, y, scale, 1, edge, NULL);
    t57(S, s, x, y - scale, scale, 1, edge, NULL);
    t57(S, s, x, y + scale, scale, 1, edge, NULL);
    t57(S, s, x, y, scale, 1, 0, rows);
}

static const uint32_t CHROME[10] = { 0xFFFFFF, 0xFFFFFF, 0xFFFFFF, 0xD8FDFF, 0x8CF6FF, 0x00E5FF, 0x00B4E0, 0x6F7BFF, 0xA855F7, 0x7A2FC4 };
static const uint32_t GOLD[10] = { 0xFFF6D8, 0xFFF6D8, 0xFFF6D8, 0xFFE9A8, 0xFFD166, 0xFFC044, 0xF4A21C, 0xD9821A, 0xB8641A, 0x8A4A12 };
static const uint32_t BLOOD[10] = { 0xFFE0E5, 0xFFE0E5, 0xFFE0E5, 0xFFB0BC, 0xFF7488, 0xFF405C, 0xE02848, 0xB81D3A, 0x86142C, 0x5E0E1E };
static const uint32_t MINT[10] = { 0xE6FFF0, 0xE6FFF0, 0xE6FFF0, 0xB6FFD4, 0x79FFAE, 0x39FF88, 0x22D86C, 0x18AE56, 0x108440, 0x0A5C2C };

/* texto 5x7 com sombra de um pixel (o fastText do original) */
static void t57_shadow(gsurf_t *S, const char *s, int x, int y, int scale, int align, uint32_t color)
{
    t57(S, s, x + scale, y + scale, scale, align, 0x05060C, NULL);
    t57(S, s, x, y, scale, align, color, NULL);
}

/* ---- o fundo: neurônios e sinapses, sorteados por setor (estáveis) */

static void bg_line(int x0, int y0, int x1, int y1, uint16_t c)
{
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1, dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for(;;) {
        if((unsigned)x0 < AW && (unsigned)y0 < AH) bgt[y0 * AW + x0] = g_mix(bgt[y0 * AW + x0], c, 141);   /* 0,55 */
        if(x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if(e2 >= dy) { err += dy; x0 += sx; }
        if(e2 <= dx) { err += dx; y0 += sy; }
    }
}

static void build_background(int sector)
{
    gsurf_t B = { bgt, AW, AH };
    uint32_t seed = (uint32_t)(sector + 1) * 7919u;
#define BGR() (seed = (uint32_t)(((uint64_t)seed * 16807u) % 2147483647u), (float)seed / 2147483647.0f)
    g_dirty_mute(true);                                  /* fora da tela */
    g_fill(&B, 0, 0, AW, AH, HEX565(sectors[sector].bg));
    int nodes[22][2];
    for(int i = 0; i < 22; i++) { nodes[i][0] = (int)(BGR() * AW); nodes[i][1] = (int)(BGR() * AH); }
    uint16_t grid = HEX565(sectors[sector].grid), glow = HEX565(sectors[sector].glow);
    {                                                    /* o original pinta dois ladrilhos iguais para rolar; aqui, um */
        int oy = 0;
        for(int i = 0; i < 22; i++)
            for(int j = i + 1; j < 22; j++) {
                int dx = nodes[i][0] - nodes[j][0], dy = nodes[i][1] - nodes[j][1];
                if(dx * dx + dy * dy < 70 * 70) {          /* as sinapses dobram em ângulo reto, como trilhas */
                    bg_line(nodes[i][0], nodes[i][1] + oy, nodes[j][0], nodes[i][1] + oy, grid);
                    bg_line(nodes[j][0], nodes[i][1] + oy, nodes[j][0], nodes[j][1] + oy, grid);
                }
            }
        for(int i = 0; i < 22; i++) {
            int x = nodes[i][0], y = nodes[i][1] + oy;
            g_fill_a(&B, x - 2, y - 2, 5, 5, grid, 205);
            g_fill_a(&B, x - 1, y - 1, 3, 3, glow, 205);
            g_fill_a(&B, x, y, 1, 1, 0xFFFF, 205);
        }
    }
    if(sector == 8)                                      /* o Núcleo Neural: a cor de todos os setores */
        for(int i = 0; i < 9; i++)
            for(int k = 0; k < 6; k++) { int x = (int)(BGR() * AW), y = (int)(BGR() * AH * 2); if(y < AH) g_fill(&B, x, y, 2, 2, HEX565(sectors[i].glow)); }
#undef BGR
    g_dirty_mute(false);
    bg_sector = sector;
}

/* ---- a arena */

static void draw_enemy(const enemy_t *e, int frame)
{
    if(!e->on || e->delay > 0) return;
    const char *const *rows = e->kind == K_BRUTE ? (frame % 2 ? spr_brute1 : spr_brute0)
                            : e->kind == K_MITE ? (frame % 2 ? spr_mite1 : spr_mite0) : (frame % 2 ? spr_drone1 : spr_drone0);
    uint32_t ca = e->kind == K_BRUTE ? sectors[G.sector].b : sectors[G.sector].a, cb = e->kind == K_BRUTE ? sectors[G.sector].a : sectors[G.sector].b;
    int alpha = 256;
    if(e->tr[T_CLOAK]) {
        if(e->cloak_phase == 1) alpha = frame % 2 ? 90 : 256;   /* o aviso: tremendo */
        else if(e->cloak_phase == 2) alpha = 51;                /* 0,2 */
    }
    if(e->tp_warn > 0) {                                 /* teletransporte: os cantos de onde vai aparecer */
        int tx = (int)roundf(e->tp_target), ty = (int)roundf(e->y);
        arect(tx - 6, ty - 5, 3, 1, 0xFFFFFF); arect(tx - 6, ty - 5, 1, 3, 0xFFFFFF);
        arect(tx + 4, ty - 5, 3, 1, 0xFFFFFF); arect(tx + 6, ty - 5, 1, 3, 0xFFFFFF);
        arect(tx - 6, ty + 5, 3, 1, 0xFFFFFF); arect(tx - 6, ty + 3, 1, 3, 0xFFFFFF);
        arect(tx + 4, ty + 5, 3, 1, 0xFFFFFF); arect(tx + 6, ty + 3, 1, 3, 0xFFFFFF);
        if(frame % 2) alpha /= 2;
    }
    spr(rows, e->x, e->y, ca, cb, e->flash > 0 ? 0xFFFFFF : -1, alpha);
    int x = (int)roundf(e->x), y = (int)roundf(e->y), hw = (rows_w(rows) + 1) / 2;
    uint16_t gold = HEX565(0xFFD166);
    if(e->carrier && frame % 4 < 2) {                    /* quem carrega cápsula brilha nos cantos */
        apx_a(x - hw - 1, y - 4, gold, alpha); apx_a(x + hw, y - 4, gold, alpha);
        apx_a(x - hw - 1, y + 3, gold, alpha); apx_a(x + hw, y + 3, gold, alpha);
    }
    if(e->tr[T_SHIELD] && e->shield_hp > 0) {            /* o escudo: uma barra embaixo, rachando */
        bool full = e->shield_hp >= (float)e->shield_max;
        uint16_t c = full ? 0xFFFF : HEX565(sectors[G.sector].b);
        for(int i = -hw; i <= hw; i++) {
            if(!full && e->shield_hp <= 1 && i % 3 == 0) continue;
            apx_a(x + i, y + 5 + (abs(i) > hw - 2 ? -1 : 0), c, alpha);
        }
    }
    if(e->tr[T_REGEN]) {
        uint16_t c = e->hp < (float)e->maxhp ? HEX565(0x39FF88) : HEX565(0x1E7A45);
        for(int i = 0; i < 3; i++) apx_a(x + hw - 1 + i, y - 6, c, alpha);
        for(int i = 0; i < 3; i++) apx_a(x + hw, y - 7 + i, c, alpha);
    }
    if(e->tr[T_COORD]) {
        apx_a(x, y - 6, gold, alpha); apx_a(x, y - 5, gold, alpha);
        for(int i = -1; i <= 1; i++) apx_a(x + i, y - 7, gold, alpha);
    }
    if(e->bubble > 0) g_ring(&AS, x, y, (int)e->r + 4, 1, gold, 179);
    if(e->state == ATTACKING && e->tr[T_DIVE]) { apx(x, y - 6 - frame % 2, HEX565(0xFF9A3D)); apx(x, y - 5 - frame % 2, HEX565(0xFF9A3D)); }
}

static void draw_coord_links(void)
{
    uint16_t gold = HEX565(0xFFD166);
    for(int i = 0; i < MAX_ENEMIES; i++) {
        const enemy_t *e = &G.en[i];
        if(!e->on || !e->tr[T_COORD] || e->link < 0) continue;
        const enemy_t *o = &G.en[e->link];
        if(!o->on || o->bubble <= 0) continue;
        g_line(&AS, (int)e->x, (int)e->y, (int)o->x, (int)o->y, 1, gold, 90);
    }
}

static void ablob(int x, int y, int r, uint32_t c)
{
    for(int dy = -r; dy <= r; dy++) {
        int w = (int)roundf(sqrtf((float)(r * r - dy * dy)));
        arect(x - w, y + dy, w * 2 + 1, 1, c);
    }
}

static void draw_boss(int frame)
{
    if(!G.boss.on) return;
    const bossdef_t *def = G.boss.def;
    uint32_t sa = sectors[G.sector].a, sb = sectors[G.sector].b, glow = sectors[G.sector].glow;
    int alpha = 256;
    if(G.boss.cloak_t > 2.0f) alpha = frame % 2 ? 102 : 256;
    else if(G.boss.cloak_t > 0) alpha = 64;
    if(G.boss.tele_t > 0) {
        alpha = frame % 2 ? 77 : 205;
        arect((int)roundf(G.boss.tele_x) - 14, 40, 28, 1, 0xFFFFFF);
        arect((int)roundf(G.boss.tele_x) - 14, 64, 28, 1, 0xFFFFFF);
    }
    /* desenhado à parte e misturado, quando camuflado */
    const part_t *core = &G.boss.parts[0];
    int bx = (int)roundf(G.boss.x), by = (int)roundf(G.boss.y), minx = bx, maxx = bx;
    for(int i = 1; i < G.boss.nparts; i++) { int px = bx + (int)G.boss.parts[i].ox; if(px < minx) minx = px; if(px > maxx) maxx = px; }
    arect_a(minx, by - 3, maxx - minx + 1, 6, 0x2A2F45, alpha);
    arect_a(minx, by - 3, maxx - minx + 1, 1, sectors[G.sector].grid, alpha);
    for(int xx = minx; xx < maxx; xx += 6) arect_a(xx + (frame >> 1) % 6, by + 2, 2, 1, glow, alpha);
    if(core->alive) {
        int pulse = frame % 8 < 4 ? 1 : 0, r = (int)core->r;
        if(alpha >= 256) {
            ablob(bx, by, r, core->flash > 0 ? 0xFFFFFF : sa);
            ablob(bx, by, r - 3, core->flash > 0 ? 0xFFFFFF : sb);
            ablob(bx, by, 2 + pulse, 0xFFFFFF);
        } else {
            g_disc(&AS, bx, by, r, HEX565(core->flash > 0 ? 0xFFFFFF : sa), alpha);
            g_disc(&AS, bx, by, r - 3, HEX565(core->flash > 0 ? 0xFFFFFF : sb), alpha);
            g_disc(&AS, bx, by, 2 + pulse, 0xFFFF, alpha);
        }
        arect_a(bx - r + 3, by - 1, r * 2 - 5, 1, 0x05060C, alpha);   /* a fenda do olho: a "mente" */
        if(core_shielded()) g_ring(&AS, bx, by, r + 4, 1, HEX565(frame % 6 < 3 ? 0xFFFFFF : glow), alpha);
        if(def->final)                                   /* a coroa do Overmind: a cor de cada setor */
            for(int c = 0; c < 9; c++) arect_a(bx - 9 + c * 2, by - r - 3 - (c + (frame >> 2)) % 2, 1, 2, sectors[c].glow, alpha);
    }
    for(int i = 1; i < G.boss.nparts; i++) {
        const part_t *pt = &G.boss.parts[i];
        int px = bx + (int)pt->ox, py = by + (int)pt->oy;
        if(!pt->alive) { arect_a(px - 3, py - 2, 6, 4, 0x3A3A3A, alpha); continue; }
        if(pt->kind == PT_GEN) g_line(&AS, px, py, bx, by, 1, HEX565(glow), alpha / 2);
        spr(pt->kind == PT_GEN ? spr_gen : spr_turret, (float)px, (float)py, sa, sb, pt->flash > 0 ? 0xFFFFFF : -1, alpha);
    }
}

static void draw_boss_bar(void)
{
    if(!G.boss.on || G.boss.entering > 0) return;
    const part_t *core = &G.boss.parts[0];
    float total = 0, max = 0;
    for(int i = 0; i < G.boss.nparts; i++) { total += fmaxf(0, G.boss.parts[i].hp); max += G.boss.parts[i].maxhp; }
    int w = 120, x = (AW - w) / 2;
    arect(x - 1, 3, w + 2, 5, 0x05060C);
    arect(x, 4, w, 3, 0x3A1010);
    arect(x, 4, (int)roundf((float)w * total / max), 3, 0xFF405C);
    arect(x, 4, (int)roundf((float)w * fmaxf(0, core->hp) / core->maxhp), 1, 0xFFD166);
    if(G.boss.rebuild_t > 0) { char b[8]; snprintf(b, sizeof b, "%d", (int)ceilf(G.boss.rebuild_t)); atext(b, AW / 2, 10, 0xFFD166, true); }
}

static void draw_ship(int frame)
{
    if(!G.p.alive) return;
    if(G.p.inv > 0 && frame % 4 < 2) return;             /* piscando ao voltar */
    int x = (int)roundf(G.p.x), y = (int)roundf(G.p.y);
    bool hurt = G.p.flash > 0 && frame % 2 == 0;
    const char *const *rows = G.p.spread == 2 ? spr_ship2 : G.p.spread == 1 ? spr_ship1 : spr_ship0;
    int half = rows_h(rows) / 2, fl = 1 + frame % 3;
    uint32_t f1 = frame % 2 ? 0xFFD166 : 0xFF9A3D;
    arect(x - 3, y + half, 1, fl, f1);                   /* as chamas do motor */
    arect(x + 3, y + half, 1, 1 + (frame + 1) % 3, f1);
    if(G.p.rapid > 0) {
        arect(x - 1, y + half, 3, fl + 1, frame % 2 ? 0xFFFFFF : 0xFFD166);
        arect(x, y + half + fl + 1, 1, 2, 0xFF9A3D);
    }
    if(G.p.spread == 2) { arect(x - 9, y + half, 1, 1 + frame % 2, f1); arect(x + 9, y + half, 1, 1 + (frame + 1) % 2, f1); }
    spr(rows, (float)x, (float)y, 0x00E5FF, 0xA855F7, hurt ? 0xFF405C : -1, 256);
    if(G.p.laser > 0) {                                  /* o cristal do laser no nariz */
        arect(x - 1, y - half - 2, 3, 2, 0xFF6EC7);
        arect(x, y - half - 4, 1, 2, frame % 4 < 2 ? 0xFFFFFF : 0xFF6EC7);
        arect(x - 2, y - half, 1, 2, 0xA855F7); arect(x + 2, y - half, 1, 2, 0xA855F7);
    }
    if(G.p.shield > 0 && (G.p.shield > 2 || frame % 4 < 2)) {
        uint16_t g = HEX565(0x39FF88);
        for(int t = 0; t < 12; t++) {
            float ang = (float)t / 12 * 6.283f + (float)frame * 0.05f;
            apx((int)roundf((float)x + cosf(ang) * 11), (int)roundf((float)y + sinf(ang) * 10), g);
        }
        g_ring(&AS, x, y, 10, 1, g, 115);
    }
}

static void draw_laser(int frame)
{
    if(!G.p.laser_on || !G.p.alive) return;
    int top = (int)fmaxf(0, roundf(G.p.laser_top)), x = (int)roundf(G.p.x), y = (int)roundf(G.p.y) - 7;
    if(y <= top) return;
    arect(x - 1, top, 3, y - top, frame % 2 ? 0xFF6EC7 : 0xA855F7);
    arect(x, top, 1, y - top, 0xFFFFFF);
    arect(x - 2, top, 5, 1, 0xFFFFFF);
}

/* os letreiros: um título grande (2×, degradê, contorno) e uma linha menor */
static void banner_text(char *out, size_t n)
{
    switch(G.banner) {
    case BN_SECTOR: snprintf(out, n, tr(S_ND_B_SECTOR), G.banner_arg); break;
    case BN_READY: snprintf(out, n, "%s", tr(S_ND_B_READY)); break;
    case BN_WAVE: snprintf(out, n, tr(S_ND_B_WAVE), G.banner_arg); break;
    case BN_WAVECLEAR: snprintf(out, n, "%s", tr(S_ND_B_WAVECLEAR)); break;
    case BN_WARNING: snprintf(out, n, "%s", tr(S_ND_B_WARNING)); break;
    case BN_SECTORCLEAR: snprintf(out, n, tr(S_ND_B_SECTORCLEAR), G.banner_arg); break;
    case BN_PHASE: snprintf(out, n, tr(S_ND_B_PHASE), G.banner_arg); break;
    case BN_SHIELD: snprintf(out, n, "%s", tr(S_ND_B_SHIELD)); break;
    case BN_BONUS: snprintf(out, n, "%s", tr(S_ND_B_BONUS)); break;
    case BN_BONUSRES: snprintf(out, n, tr(S_ND_B_BONUSRES), G.banner_arg, G.banner_arg2); break;
    case BN_BONUSPERF: snprintf(out, n, tr(S_ND_B_BONUSPERF), G.banner_arg, G.banner_arg2); break;
    case BN_VICTORY: snprintf(out, n, "%s", tr(S_ND_B_VICTORY)); break;
    default: out[0] = 0;
    }
}

static void draw_banner(int frame)
{
    if(G.banner == BN_NONE) return;
    char main[96];
    banner_text(main, sizeof main);
    if(!main[0]) return;
    const uint32_t *rows = G.banner == BN_WARNING ? BLOOD
                         : (G.banner == BN_SECTORCLEAR || G.banner == BN_VICTORY || G.banner == BN_BONUSPERF) ? GOLD
                         : (G.banner == BN_WAVECLEAR || G.banner == BN_BONUSRES) ? MINT : CHROME;
    bool two = G.banner == BN_SECTOR;
    int big = t57_w(main, 2) <= AW - 16 ? 2 : 1, bh = 12 * big;
    int y = AH / 2 - bh / 2 - (two ? 6 : 0);
    if(G.banner == BN_WARNING && (frame >> 3) % 2)       /* faixas de perigo, piscando */
        for(int sx = 0; sx < AW; sx += 8) {
            arect(sx, y - 8, 4, 4, 0xFF405C); arect(sx + 4, y + bh + 4, 4, 4, 0xFF405C);
            arect(sx + 4, y - 8, 4, 4, 0xFFD166); arect(sx, y + bh + 4, 4, 4, 0xFFD166);
        }
    t57_title(&AS, main, AW / 2, y + big, big, rows, 0x05060C, -1);
    if(two) t57_shadow(&AS, sectors[G.sector].name, AW / 2, y + bh + 2, 1, 1, 0xFFFFFF);
}

static const bf_str_t ach_name[ACH__N] = { S_ND_A_FIRST, S_ND_A_HUNTER, S_ND_A_PERFECT, S_ND_A_SHIELD, S_ND_A_COMBO, S_ND_A_HERO };

static void draw_toast(void)
{
    if(G.ach_t <= 0) return;
    char b[96];
    snprintf(b, sizeof b, tr(S_ND_ACH), tr(ach_name[G.ach_show]));
    int w = t57_w(b, 1) + 8, h = 16, x = AW - 8 - w, y = 16;
    arect(x, y, w, h, 0x1A1240);
    g_frame(&AS, x, y, w, h, 1, HEX565(0xFFD166));
    t57(&AS, b, x + 4, y + 3, 1, 0, 0xFFD166, NULL);
}

/* começa o quadro da arena: o fundo volta onde algo foi desenhado no quadro anterior (ou em tudo) */
static void arena_begin(bool full)
{
    if(full) memcpy(ar, bgt, (size_t)AW * AH * 2);
    else {
        const uint8_t *m = tmark[tcur];
        for(int t = 0; t < TH * TW; t++) {
            if(!m[t]) continue;
            int off = (t / TW) * 8 * AW + (t % TW) * 8;
            const uint32_t *src = (const uint32_t *)(const void *)(bgt + off);
            uint32_t *dst = (uint32_t *)(void *)(ar + off);
            for(int r = 0; r < 8; r++, src += AW / 2, dst += AW / 2) { dst[0] = src[0]; dst[1] = src[1]; dst[2] = src[2]; dst[3] = src[3]; }
        }
    }
    tcur ^= 1;
    memset(tmark[tcur], 0, sizeof tmark[0]);
    g_dirty_mute(true);
    g_dirty_hook(mark);
}

static void arena_end(void)
{
    g_dirty_hook(NULL);
    g_dirty_mute(false);
}

/* o fundo parado, como no modo leve do original: rolando, a arena inteira mudaria a cada poucos
 * quadros e teria de ir toda para a tela */
static void draw_arena(int frame)
{
    /* neurotransmissores à deriva */
    uint16_t glow = HEX565(sectors[G.sector].glow);
    for(int i = 0; i < 18; i++) {
        float sp = 12 + (float)(i % 5) * 9;
        int py = (int)fmodf((float)(i * 53) + G.time * sp, AH);
        apx_a((i * 97) % AW, py, glow, 128);
        if(i % 2) apx_a((i * 97) % AW, py + 1, glow, 128);
    }
    for(int i = 0; i < MAX_PICKUPS; i++) {
        const pickup_t *u = &G.pk[i];
        if(!u->on) continue;
        spr(spr_capsule, u->x, u->y, 0, 0, -1, 256);
        arect((int)roundf(u->x) - 2, (int)roundf(u->y) - 2, 3, 4, pu_color[u->type]);
        char g[2] = { pu_glyph[u->type], 0 };
        atext(g, u->x, roundf(u->y) - 2, 0x05060C, true);
    }
    draw_coord_links();
    for(int i = 0; i < MAX_ENEMIES; i++) draw_enemy(&G.en[i], frame >> 3);
    draw_boss(frame);
    for(int i = 0; i < MAX_PSHOTS; i++) {
        const shot_t *s = &G.shots[i];
        if(s->on) arect((int)roundf(s->x), (int)roundf(s->y), 1, 4, s->kind == 2 ? 0xFFFFFF : s->kind == 1 ? 0xB8FBFF : 0x00E5FF);
    }
    draw_laser(frame);
    for(int i = 0; i < MAX_ESHOTS; i++) {                /* tiros inimigos: grãos vermelhos e orbes dourados */
        const shot_t *s = &G.eshots[i];
        if(!s->on) continue;
        int ex = (int)roundf(s->x), ey = (int)roundf(s->y);
        arect(ex - 1, ey - 1, 3, 3, s->kind == 2 ? 0xFFD166 : 0xFF405C);
        apx(ex, ey, 0xFFFF);
    }
    draw_ship(frame);
    if(G.bomb.on) {                                      /* a bomba de pulso neural */
        int a = (int)(256 * (1 - G.bomb.t / W_BOMB_T));
        g_ring(&AS, (int)G.bomb.x, (int)G.bomb.y, (int)G.bomb.r, 2, HEX565(0x00E5FF), a);
    }
    for(int i = 0; i < MAX_PARTS; i++) {
        const particle_t *q = &G.part[i];
        if(q->on) g_fill(&AS, (int)roundf(q->x), (int)roundf(q->y), q->size, q->size, q->c);
    }
    for(int i = 0; i < MAX_TEXTS; i++) {
        const ftext_t *t = &G.tx[i];
        if(t->on) {
            const char *s = t->txt;
            int x0 = (int)roundf(t->x - (float)atext_w(s) / 2), y0 = (int)roundf(t->y);
            for(int i2 = 0; *s; i2++) {
                char ch = plain_upper(&s);
                for(size_t k = 0; k < sizeof font35 / sizeof font35[0]; k++)
                    if(font35[k].ch == ch) {
                        for(int p = 0; p < 15; p++) if(font35[k].bits[p] == '1') apx(x0 + i2 * 4 + p % 3, y0 + p / 3, t->c);
                        break;
                    }
            }
        }
    }
    draw_boss_bar();
    draw_banner(frame);
    draw_toast();
    if(G.flash_t > 0) arect_a(0, 0, AW, AH, 0xFFFFFF, (int)(256 * fminf(0.6f, G.flash_t * 3)));
}

/* a arena ampliada 2× na tela, inteira (entrar, pausa, fim) */
static void blit_arena(gsurf_t *s)
{
    for(int y = 0; y < AH; y++) {
        const uint16_t *src = ar + y * AW;
        uint32_t *d = (uint32_t *)(void *)(s->px + (y * 2) * s->w + AX);
        for(int x = 0; x < AW; x++) { uint32_t c = src[x]; d[x] = c | c << 16; }
        memcpy(s->px + (y * 2 + 1) * s->w + AX, d, AW * 4);
    }
    memcpy(arp, ar, (size_t)AW * AH * 2);
    g_dirty(AX, 0, AW * 2, AH * 2);
}

/* um ladrilho 8×8 da arena, ampliado para 16×16 em dst (stride em pixels) */
static void tile_up(uint16_t *dst, int stride, const uint16_t *src)
{
    for(int r = 0; r < 8; r++) {
        uint32_t *d0 = (uint32_t *)(void *)(dst + (r * 2) * stride), *d1 = (uint32_t *)(void *)(dst + (r * 2 + 1) * stride);
        const uint16_t *sp = src + r * AW;
        for(int c = 0; c < 8; c++) { uint32_t v = sp[c]; v |= v << 16; d0[c] = v; d1[c] = v; }
    }
}

/* Só o que mudou desde o quadro anterior, em ladrilhos de 8×8: um quadro típico troca de 10 a 25 %
 * da arena. No aparelho vai direto para o framebuffer (a cópia de 600 KB por quadro custava 60 %
 * da CPU do shell, medido); no simulador, pelo buffer e pela área suja. */
static void blit_changes(gsurf_t *s)
{
    int fs = 0;
    uint16_t *fb = game_fb(&fs);
    int y1 = AH, y2 = -1;
    const uint8_t *m0 = tmark[0], *m1 = tmark[1];
    for(int ty = 0; ty < AH; ty += 8)
        for(int tx = 0; tx < AW; tx += 8) {
            int t = (ty >> 3) * TW + (tx >> 3);
            if(!(m0[t] | m1[t])) continue;
            const uint16_t *a = ar + ty * AW + tx;
            /* em palavras de 32 bits (o memcmp da musl compara byte a byte: 35 % da CPU, medido) */
            const uint32_t *wa = (const uint32_t *)(const void *)a;
            uint32_t *wb = (uint32_t *)(void *)(arp + ty * AW + tx), diff = 0;
            for(int r = 0; r < 8; r++, wa += AW / 2, wb += AW / 2) {
                uint32_t d = (wa[0] ^ wb[0]) | (wa[1] ^ wb[1]) | (wa[2] ^ wb[2]) | (wa[3] ^ wb[3]);
                if(d) { wb[0] = wa[0]; wb[1] = wa[1]; wb[2] = wa[2]; wb[3] = wa[3]; diff |= d; }
            }
            if(!diff) continue;
            tile_up(s->px + (ty * 2) * s->w + AX + tx * 2, s->w, a);
            n_tiles++;
            if(fb) tile_up(fb + (ty * 2) * fs + AX + tx * 2, fs, a);
            else { if(ty < y1) y1 = ty; if(ty + 8 > y2) y2 = ty + 8; }
        }
    if(!fb && y2 > y1) g_dirty(AX, y1 * 2, AW * 2, (y2 - y1) * 2);
}

/* ================================================================ telas (GameRoot.qml) */

enum { UI_TITLE, UI_HOWTO, UI_PLAY, UI_DEMO, UI_OVER };
static int ui, menu_sel, over_rank, touch_mode;
static float clock_s, idle_s, demo_s, over_s, bomb_flash;
static uint32_t render_acc;
static bool need_full, opened, over_dark;
static int top5[5];
static int shown_score;

#define C_PANEL HEX565(0x0D1020)
#define C_EDGE HEX565(0x2F3A63)
#define C_LABEL HEX565(0x8C93B8)
#define BOMB_BTN ((lv_area_t){ 6, 362, 73, 472 })
static lv_area_t menu_area(int i) { return (lv_area_t){ AX + 2 * 70, 2 * (138 + i * 26), AX + 2 * 250, 2 * (138 + i * 26 + 22) }; }

/* sprite ampliado na tela, canto em (x, y) */
static void spr_scaled(gsurf_t *S, const char *const *rows, int x, int y, int scale, uint32_t a, uint32_t b)
{
    uint16_t ca = HEX565(a), cb = HEX565(b), ce = HEX565(shade(a, 0.55f));
    for(int r = 0; rows[r]; r++)
        for(int c = 0; rows[r][c]; c++) {
            char ch = rows[r][c];
            if(ch == '.') continue;
            g_fill(S, x + c * scale, y + r * scale, scale, scale, ch == 'a' ? ca : ch == 'b' ? cb : ch == 'e' ? ce : HEX565(fixed_pal[(unsigned char)ch & 127]));
        }
}

/* texto quebrado em linhas que cabem em maxw; devolve o y depois da última */
static int wrap_text(gsurf_t *S, const lv_font_t *f, int x, int y, int maxw, int lh, uint16_t c, const char *txt)
{
    char line[256], tryl[256];
    size_t ll = 0;
    const char *p = txt;
    line[0] = 0;
    while(*p) {
        while(*p == ' ') p++;
        const char *w = p;
        while(*p && *p != ' ') p++;
        size_t wl = (size_t)(p - w);
        if(!wl) break;
        if(wl > 200) wl = 200;
        size_t tl = ll;
        memcpy(tryl, line, ll);
        if(ll) tryl[tl++] = ' ';
        if(tl + wl >= sizeof tryl) wl = sizeof tryl - 1 - tl;
        memcpy(tryl + tl, w, wl);
        tl += wl;
        tryl[tl] = 0;
        if(ll && g_text_w(f, tryl) > maxw) {
            g_text(S, f, x, y, 0, c, line);
            y += lh;
            memcpy(line, w, wl);
            ll = wl;
        } else {
            memcpy(line, tryl, tl);
            ll = tl;
        }
        line[ll] = 0;
    }
    if(ll) { g_text(S, f, x, y, 0, c, line); y += lh; }
    return y;
}

/* ---- o título (render.js drawTitle, na arena de 240 linhas) */

#define BG_TITLE 100

/* o que não se mexe no título vai para o fundo: o céu, o cérebro, o logotipo e o subtítulo */
static void build_title_bg(void)
{
    gsurf_t save = AS;
    AS.px = bgt;
    g_dirty_mute(true);
    arect(0, 0, AW, AH, 0x06070F);
    for(int r = 0; spr_brain[r]; r++)                    /* o cérebro grande, apagado */
        for(int k = 0; spr_brain[r][k]; k++) {
            char ch = spr_brain[r][k];
            if(ch != '.') arect(AW / 2 - 52 + k * 4, 66 + r * 4, 4, 4, ch == 'a' ? 0x16204A : 0x1F2E66);
        }
    t57_title(&AS, "NEURODEFENDER", AW / 2, 4, 3, CHROME, 0x05060C, 0x5B2A8A);
    char sub[64];
    const char *src = tr(S_ND_SUB);
    size_t n = 0;
    for(size_t i = 0; src[i] && n + 2 < sizeof sub; i++) { if(i) sub[n++] = ' '; sub[n++] = src[i]; }
    sub[n] = 0;
    t57_shadow(&AS, sub, AW / 2, 42, 1, 1, 0xFFD166);
    g_dirty_mute(false);
    AS = save;
    bg_sector = BG_TITLE;
}

static void draw_title_arena(void)
{
    float time = clock_s;
    int frame = (int)(time * 60);
    for(int i = 0; i < 40; i++) {                        /* fagulhas subindo */
        float sp = 6 + (float)(i % 5) * 5;
        int py = AH - (int)fmodf((float)(i * 47) + time * sp, AH);
        uint32_t c = i % 3 ? 0x1B2A6B : i % 2 ? 0x3D7BFF : 0xA855F7;
        arect((i * 83) % AW, py, 1, 1 + i % 2, c);
    }
    int pulse = (frame >> 2) % 26;                       /* o pulso que corre pelo cérebro */
    arect(AW / 2 - 52 + pulse * 4, 66 + 24 + (pulse * 7) % 20, 3, 3, 0x3D7BFF);
    t57_shadow(&AS, tr(S_ND_TAGLINE), AW / 2, 54, 1, 1, (frame >> 4) % 2 ? 0xFFFFFF : 0xB8FBFF);
    /* o menu */
    static const bf_str_t items[2] = { S_ND_START, S_ND_HOWTO };
    for(int i = 0; i < 2; i++) {
        int y = 138 + i * 26;
        bool sel = i == menu_sel;
        if(sel) {
            arect_a(70, y, 180, 22, 0x1A1240, 220);
            g_frame(&AS, 70, y, 180, 22, 1, HEX565(0xFFD166));
            if((frame >> 4) % 2) { t57(&AS, ">", 76, y + 4, 1, 0, 0xFFD166, NULL); t57(&AS, "<", 238, y + 4, 1, 0, 0xFFD166, NULL); }
        }
        int sc = t57_w(tr(items[i]), 2) <= 150 ? 2 : 1;
        t57_shadow(&AS, tr(items[i]), AW / 2, y + (sc == 2 ? 0 : 5), sc, 1, sel ? 0xFFD166 : 0xC8D8FF);
    }
    static const uint32_t cols[5] = { 0x00E5FF, 0xA855F7, 0xFF6EC7, 0xFFD166, 0x39FF88 };
    for(int k = 0; k < 8; k++) {                         /* o desfile dos nanobots */
        float x = fmodf((float)(k * 46) + time * 18, AW + 40) - 20, y = 200 + sinf(time * 2 + (float)k * 0.8f) * 3;
        bool br = k % 3 == 1;
        spr(br ? ((frame >> 3) % 2 ? spr_brute1 : spr_brute0) : ((frame >> 3) % 2 ? spr_drone1 : spr_drone0), x, y, cols[k % 5], 0xFFFFFF, -1, 256);
    }
    int si = (int)(time / 4) % 3;
    float shx = AW / 2 + sinf(time * 0.8f) * 60;
    spr(si == 2 ? spr_ship2 : si == 1 ? spr_ship1 : spr_ship0, shx, 226, 0x00E5FF, 0xA855F7, -1, 256);
    for(int q = 0; q < 4; q++) arect((int)roundf(shx), (int)roundf(218 - fmodf(time * 140 + (float)q * 30, 40)), 1, 3, 0x00E5FF);
    arect((int)roundf(shx) - 3, 232, 1, 2, frame % 2 ? 0xFFD166 : 0xFF9A3D);
    arect((int)roundf(shx) + 3, 232, 1, 2, frame % 2 ? 0xFFD166 : 0xFF9A3D);
}

/* ---- os painéis laterais */

static struct { int a[8], b[5], c[3], d[8]; } hud_prev;

static void panel_bg(gsurf_t *s, int x, int y, int w, int h)
{
    g_fill(s, x, y, w, h, C_PANEL);
}

static void draw_map(gsurf_t *s, int y, int sector, bool active)
{
    for(int i = 0; i < 9; i++) {
        int x = 9 + (i % 3) * 22, yy = y + (i / 3) * 16;
        uint16_t c = !active ? HEX565(sectors[i].grid) : i < sector ? HEX565(sectors[i].glow) : i == sector ? HEX565(sectors[i].a) : HEX565(sectors[i].grid);
        g_fill(s, x, yy, 18, 12, c);
        if(active && i < sector) g_fill(s, x + 2, yy + 2, 14, 8, g_mix(c, 0xFFFF, 90));
        if(active && i == sector && (frame_n >> 4) % 2) g_frame(s, x - 2, yy - 2, 22, 16, 2, 0xFFFF);
    }
}

static void draw_records(gsurf_t *s, int x, int y)
{
    g_text(s, BF_FONT_S, x + PANEL_W / 2, y, 1, HEX565(0xFFD166), tr(S_ND_TOP));
    for(int i = 0; i < 5; i++) {
        char b[16];
        snprintf(b, sizeof b, "%d", top5[i]);
        g_text(s, BF_FONT_S, x + PANEL_W / 2, y + 26 + i * 24, 1, top5[i] ? (i == 0 ? 0xFFFF : C_LABEL) : HEX565(0x3A4166), top5[i] ? b : "-");
    }
}

static void draw_panels(gsurf_t *s, bool full)
{
    bool game = ui == UI_PLAY || ui == UI_DEMO;
    if(full) {
        panel_bg(s, 0, 0, PANEL_W, GAME_H);
        panel_bg(s, GAME_W - PANEL_W, 0, PANEL_W, GAME_H);
        g_fill(s, PANEL_W - 2, 0, 2, GAME_H, C_EDGE);
        g_fill(s, GAME_W - PANEL_W, 0, 2, GAME_H, C_EDGE);
        memset(&hud_prev, 0xFF, sizeof hud_prev);
    }
    if(!game) {
        if(!full) return;
        spr_scaled(s, spr_brain, 14, 14, 2, 0x5C8DFF, 0xC8D8FF);
        draw_map(s, 62, 0, false);
        spr_scaled(s, spr_mini_ship, PANEL_W / 2 - 14, 400, 4, 0, 0xB8FBFF);
        draw_records(s, GAME_W - PANEL_W, 80);
        return;
    }
    char b[48];
    /* esquerda, em cima: o cérebro, o mapa dos 9 setores, setor e onda */
    bool boss = G.phase == PH_BOSS || G.phase == PH_WARNING || G.phase == PH_BOSSDOWN;
    int wave_key = boss ? 100 : (G.bonus_wave || G.pending_bonus) ? 50 : G.wave;
    int a[8] = { G.sector, wave_key, (frame_n >> 4) % 2, 0, 0, 0, 0, 0 };
    if(memcmp(a, hud_prev.a, sizeof a)) {
        memcpy(hud_prev.a, a, sizeof a);
        panel_bg(s, 0, 0, PANEL_W - 2, 166);
        spr_scaled(s, spr_brain, 14, 10, 2, sectors[G.sector].a, sectors[G.sector].b);
        draw_map(s, 52, G.sector, true);
        snprintf(b, sizeof b, tr(S_ND_B_SECTOR), G.sector + 1);
        g_text(s, BF_FONT_S, PANEL_W / 2, 106, 1, HEX565(sectors[G.sector].glow), b);
        if(boss) snprintf(b, sizeof b, "%s", tr(S_ND_BOSS));
        else if(wave_key == 50) snprintf(b, sizeof b, "BONUS");
        else snprintf(b, sizeof b, tr(S_ND_B_WAVE), G.wave + 1 > WAVES_PER_SECTOR ? WAVES_PER_SECTOR : G.wave + 1);
        g_text(s, BF_FONT_S, PANEL_W / 2, 130, 1, boss ? HEX565(0xFF405C) : 0xFFFF, b);
    }
    /* esquerda, no meio: pontos, recorde e combo; os pontos sobem como num fliperama */
    if(shown_score != G.score) {
        int d = (int)ceilf((float)(G.score - shown_score) * 0.2f);
        shown_score = G.score < shown_score ? G.score : (shown_score + (d > 7 ? d : 7) > G.score ? G.score : shown_score + (d > 7 ? d : 7));
    }
    int hi = top5[0] > G.score || G.demo ? top5[0] : G.score;
    bool beating = !G.demo && G.score > 0 && G.score >= top5[0];
    int bb[5] = { shown_score, hi, beating && (frame_n >> 4) % 2, (int)(G.mult * 10), 0 };
    if(memcmp(bb, hud_prev.b, sizeof bb)) {
        memcpy(hud_prev.b, bb, sizeof bb);
        panel_bg(s, 0, 166, PANEL_W - 2, 190);
        g_text(s, BF_FONT_S, PANEL_W / 2, 172, 1, C_LABEL, tr(S_ND_SCORE));
        snprintf(b, sizeof b, "%d", shown_score);
        g_text(s, g_text_w(BF_FONT_M, b) <= 74 ? BF_FONT_M : BF_FONT_S, PANEL_W / 2, 192, 1, 0xFFFF, b);
        g_text(s, BF_FONT_S, PANEL_W / 2, 230, 1, C_LABEL, tr(S_ND_HI));
        snprintf(b, sizeof b, "%d", hi);
        g_text(s, g_text_w(BF_FONT_M, b) <= 74 ? BF_FONT_M : BF_FONT_S, PANEL_W / 2, 250, 1, bb[2] ? 0xFFFF : HEX565(0xFFD166), b);
        g_text(s, BF_FONT_S, PANEL_W / 2, 290, 1, C_LABEL, tr(S_ND_COMBO));
        snprintf(b, sizeof b, "x%d.%d", bb[3] / 10, bb[3] % 10);
        g_text(s, BF_FONT_M, PANEL_W / 2, 310, 1, G.mult > 1 ? HEX565(0xFFD166) : HEX565(0x5A6080), b);
    }
    /* esquerda, embaixo: o botão da bomba (toque) */
    int c[3] = { G.p.bombs, bomb_flash > 0, 0 };
    if(memcmp(c, hud_prev.c, sizeof c)) {
        memcpy(hud_prev.c, c, sizeof c);
        lv_area_t r = BOMB_BTN;
        panel_bg(s, 0, 356, PANEL_W - 2, GAME_H - 356);
        bool can = G.p.bombs > 0;
        g_round(s, r.x1, r.y1, r.x2 - r.x1 + 1, r.y2 - r.y1 + 1, 12, c[1] ? HEX565(0xA855F7) : can ? HEX565(0x2A1E4A) : HEX565(0x1A1D2C), 256);
        g_frame(s, r.x1, r.y1, r.x2 - r.x1 + 1, r.y2 - r.y1 + 1, 2, can ? HEX565(0xA855F7) : C_EDGE);
        g_text(s, BF_FONT_S, PANEL_W / 2, r.y1 + 8, 1, can ? 0xFFFF : C_LABEL, tr(S_ND_BOMB_BTN));
        spr_scaled(s, spr_mini_bomb, PANEL_W / 2 - 15, r.y1 + 34, 6, 0, can ? 0xE2C8FF : 0x6B7194);
        snprintf(b, sizeof b, "x%d", G.p.bombs);
        g_text(s, BF_FONT_M, PANEL_W / 2, r.y1 + 72, 1, can ? HEX565(0xFFD166) : C_LABEL, b);
    }
    /* direita: vidas, energia, arma e escudo */
    int segs = (int)roundf(20 * fmaxf(0, G.p.energy) / 100);
    int weapon = G.p.laser > 0 ? 4 : G.p.rapid > 0 ? 3 : G.p.spread;
    int d[8] = { G.p.lives, segs, G.p.energy <= 25 && (frame_n >> 3) % 2, weapon, (int)ceilf(fmaxf(0, G.p.shield)), 0, 0, 0 };
    if(memcmp(d, hud_prev.d, sizeof d)) {
        memcpy(hud_prev.d, d, sizeof d);
        int x0 = GAME_W - PANEL_W + 2;
        panel_bg(s, x0, 62, PANEL_W - 2, GAME_H - 62);
        int cx = x0 + (PANEL_W - 2) / 2;
        g_text(s, BF_FONT_S, cx, 66, 1, C_LABEL, tr(S_ND_LIVES));
        int lv = G.p.lives < 0 ? 0 : G.p.lives > 5 ? 5 : G.p.lives;
        for(int i = 0; i < lv; i++) spr_scaled(s, spr_mini_ship, x0 + 6 + (i % 3) * 23, 90 + (i / 3) * 16, 3, 0, 0xB8FBFF);
        g_text(s, BF_FONT_S, cx, 130, 1, C_LABEL, tr(S_ND_ENERGY));
        float en = fmaxf(0, G.p.energy);
        uint16_t col = HEX565(en > 50 ? 0x39FF88 : en > 25 ? 0xFFD166 : 0xFF405C), dark = HEX565(en > 50 ? 0x1E8A4A : en > 25 ? 0x9A7A2A : 0x8A1E30);
        g_fill(s, cx - 18, 152, 36, 206, HEX565(0x05060C));
        g_frame(s, cx - 18, 152, 36, 206, 1, HEX565(0x6B7194));
        for(int i = 0; i < 20; i++) {
            int yy = 152 + 206 - 4 - (i + 1) * 10;
            g_fill(s, cx - 14, yy, 28, 8, i < segs ? (d[2] ? 0xFFFF : col) : HEX565(0x1A1D2C));
            if(i < segs && !d[2]) g_fill(s, cx - 14, yy + 6, 28, 2, dark);
        }
        g_text(s, BF_FONT_S, cx, 368, 1, C_LABEL, tr(S_ND_WEAPON));
        static const bf_str_t wn[5] = { S_ND_W_PULSE, S_ND_W_TWIN, S_ND_W_TRIPLE, S_ND_W_RAPID, S_ND_W_LASER };
        g_text(s, BF_FONT_S, cx, 390, 1, HEX565(weapon == 4 ? 0xFF6EC7 : weapon == 3 ? 0xFFD166 : 0x00E5FF), tr(wn[weapon]));
        if(d[4] > 0) {
            spr_scaled(s, spr_capsule, cx - 26, 424, 2, 0, 0);
            g_fill(s, cx - 26 + 4, 424 + 4, 6, 8, HEX565(0x39FF88));
            snprintf(b, sizeof b, "%ds", d[4]);
            g_text(s, BF_FONT_M, cx + 10, 422, 1, HEX565(0x39FF88), b);
        }
    }
}

/* ---- como jogar */

static void draw_howto(gsurf_t *s)
{
    g_vgrad(s, 0, 0, GAME_W, GAME_H, HEX565(0x0C1024), HEX565(0x06070F));
    t57_title(s, tr(S_ND_HOWTO), GAME_W / 2, 18, 4, CHROME, 0x05060C, 0x5B2A8A);
    int y = 80;
    y = wrap_text(s, BF_FONT_S, 60, y, 680, 20, HEX565(0xC8D8FF), tr(S_ND_STORY)) + 8;
    y = wrap_text(s, BF_FONT_S, 60, y, 680, 20, HEX565(0xFFD166), tr(S_ND_HOWTO_GOAL)) + 12;
    y = wrap_text(s, BF_FONT_S, 60, y, 680, 20, 0xFFFF, tr(S_ND_CTRL_PAD)) + 4;
    y = wrap_text(s, BF_FONT_S, 60, y, 680, 20, 0xFFFF, tr(S_ND_CTRL_TOUCH)) + 16;
    for(int i = 0; i < PU__N; i++) {                     /* as cápsulas */
        int x = 60 + i * 98;
        spr_scaled(s, spr_capsule, x + 28, y, 6, 0, 0);
        g_fill(s, x + 28 + 12, y + 12, 18, 24, HEX565(pu_color[i]));
        char g[2] = { pu_glyph[i], 0 };
        t57(s, g, x + 49, y + 7, 3, 1, 0x05060C, NULL);
        g_text(s, BF_FONT_S, x + 49, y + 58, 1, HEX565(pu_color[i] == 0xFFFFFF ? 0xC8D8FF : pu_color[i]), tr(pu_name[i]));
    }
    g_round(s, 320, 418, 160, 48, 12, HEX565(0x6A3DF0), 256);
    g_text(s, BF_FONT_M, GAME_W / 2, 430, 1, 0xFFFF, tr(S_ND_BACK));
    g_dirty_all();
}

/* ---- fim de jogo e vitória */

static void draw_over(gsurf_t *s)
{
    bool won = G.phase == PH_WON;
    if(!over_dark) {                                     /* a arena parada, sem letreiro, escurecida uma vez só */
        over_dark = true;
        G.banner = BN_NONE;
        G.ach_t = 0;
        G.flash_t = 0;
        if(bg_sector != G.sector) build_background(G.sector);
        arena_begin(true);
        draw_arena(frame_n);
        g_fill_a(&AS, 0, 0, AW, AH, 0x0000, 170);
        arena_end();
    }
    blit_arena(s);
    t57_title(s, tr(won ? S_ND_VICTORY : S_ND_GAMEOVER), GAME_W / 2, 52, 4, won ? GOLD : BLOOD, 0x05060C, won ? 0x8A4A12 : 0x5E0E1E);
    char b[160];
    snprintf(b, sizeof b, "%d", G.score);
    t57_title(s, b, GAME_W / 2, 120, 6, CHROME, 0x05060C, -1);
    if(over_rank == 1) t57_title(s, tr(S_ND_NEWREC), GAME_W / 2, 196, 3, GOLD, 0x05060C, -1);
    else if(over_rank > 1) { snprintf(b, sizeof b, tr(S_BB_RECORD), over_rank); g_text(s, BF_FONT_M, GAME_W / 2, 200, 1, HEX565(0xFFD166), b); }
    snprintf(b, sizeof b, tr(S_ND_REACHED), G.sector + 1, sectors[G.sector].name);
    g_text(s, BF_FONT_M, GAME_W / 2, 262, 1, 0xFFFF, b);
    snprintf(b, sizeof b, tr(S_ND_KILLS), G.st.kills, accuracy());
    g_text(s, BF_FONT_S, GAME_W / 2, 296, 1, HEX565(0xC8D8FF), b);
    int nach = 0;
    for(int i = 0; i < ACH__N; i++) nach += G.achieved[i];
    if(nach) {
        int x = GAME_W / 2 - (nach * 40) / 2, k = 0;
        for(int i = 0; i < ACH__N; i++) if(G.achieved[i]) { g_disc(s, x + k * 40 + 18, 340, 14, HEX565(0xFFD166), 256); g_disc(s, x + k * 40 + 18, 340, 9, HEX565(0x8A4A12), 256); k++; }
    }
    g_text(s, BF_FONT_S, GAME_W / 2, 400, 1, HEX565(0x8C93B8), tr(S_ND_CONT));
}

/* ================================================================ o jogo no motor */

static void go_title(void)
{
    ui = UI_TITLE;
    idle_s = 0;
    menu_sel = 0;
    need_full = true;
    G.phase = PH_IDLE;
}

static void new_game(void)
{
    start_game(false, game_rand(), 0);
    ui = UI_PLAY;
    shown_score = 0;
    touch_mode = 0;
    need_full = true;
}

static void start_demo(void)
{
    start_game(true, game_rand(), game_rand_range(0, 8));   /* a demonstração começa em qualquer setor */
    ui = UI_DEMO;
    demo_s = 0;
    shown_score = 0;
    need_full = true;
}

static bool any_input(const gin_t *in)
{
    for(int i = 0; i < GB__N; i++) if(in->pressed[i]) return true;
    return in->began;
}

static void play_input(const gin_t *in, input_t *inp)
{
    memset(inp, 0, sizeof *inp);
    inp->left = in->held[GB_LEFT];
    inp->right = in->held[GB_RIGHT];
    inp->up = in->held[GB_UP];
    inp->down = in->held[GB_DOWN];
    if(abs(in->ax) > 250 || abs(in->ay) > 250) { inp->ax = (float)in->ax / 1000; inp->ay = (float)in->ay / 1000; }
    inp->fire = in->held[GB_A] || in->held[GB_Y] || in->held[GB_R];
    inp->bomb = in->pressed[GB_B] || in->pressed[GB_X] || in->pressed[GB_L];
    lv_area_t bb = BOMB_BTN;
    if(in->began) {
        if(in->sx >= AX && in->sx < AX + AW * 2) touch_mode = 1;
        else if(in->sx >= bb.x1 - 6 && in->sx <= bb.x2 + 6 && in->sy >= bb.y1 - 6) { touch_mode = 2; inp->bomb = true; }
        else touch_mode = 0;
    }
    if(!in->touching) touch_mode = 0;
    if(touch_mode == 1) {                                /* a nave vai até o dedo, um pouco acima dele, e atira sozinha */
        inp->pointer = true;
        inp->px = (float)(in->tx - AX) / 2;
        inp->py = (float)in->ty / 2 - 14;
        inp->fire = true;
    }
    if(inp->bomb && G.p.bombs > 0 && G.p.alive && !G.bomb.on) bomb_flash = 0.25f;
}

static void run_engine(float dt, input_t *inp)
{
    G.acc += fminf(dt, STEP * MAX_STEPS);
    int n = 0;
    while(G.acc >= STEP && n < MAX_STEPS) {
        if(G.demo) autopilot(inp);
        step(STEP, inp);
        G.acc -= STEP;
        n++;
    }
    if(G.acc > STEP) G.acc = 0;
}

static void nd_start(void)
{
    if(!ar) ar = malloc((size_t)AW * AH * 2);
    if(!bgt) bgt = malloc((size_t)AW * AH * 2);
    if(!arp) arp = malloc((size_t)AW * AH * 2);
    if(!ar || !bgt || !arp) { free(ar); free(bgt); free(arp); ar = bgt = arp = NULL; return; }
    AS = (gsurf_t){ ar, AW, AH };
    game_scores(top5);
    bg_sector = -1;
    if(opened && (ui == UI_PLAY || ui == UI_OVER)) new_game();   /* Recomeçar, na pausa */
    else go_title();
    opened = true;
    render_acc = 1000;
}

static void nd_update(uint32_t dt_ms, const gin_t *in)
{
    if(!ar) return;
    float dt = (float)dt_ms / 1000;
    clock_s += dt;
    frame_n = (int)(clock_s * 60);
    render_acc += dt_ms;
    if(bomb_flash > 0) bomb_flash -= dt;
    switch(ui) {
    case UI_TITLE: {
        idle_s += dt;
        int sel = menu_sel;
        if(in->pressed[GB_UP] || in->pressed[GB_DOWN]) sel = 1 - sel;
        if(any_input(in)) idle_s = 0;
        menu_sel = sel;
        int choose = -1;
        if(in->pressed[GB_A] || in->pressed[GB_START]) choose = menu_sel;
        if(in->tap)
            for(int i = 0; i < 2; i++) {
                lv_area_t a = menu_area(i);
                if(in->tx >= a.x1 && in->tx <= a.x2 && in->ty >= a.y1 && in->ty <= a.y2) choose = i;
            }
        if(choose == 0) new_game();
        else if(choose == 1) { ui = UI_HOWTO; need_full = true; }
        else if(idle_s > 14) start_demo();
        break;
    }
    case UI_HOWTO:
        if(in->pressed[GB_A] || in->pressed[GB_B] || in->pressed[GB_START] || in->tap) go_title();
        break;
    case UI_DEMO: {
        demo_s += dt;
        if(any_input(in) || G.phase == PH_GAMEOVER || G.phase == PH_WON || demo_s > 75) { go_title(); break; }
        input_t inp;
        memset(&inp, 0, sizeof inp);
        run_engine(dt, &inp);
        break;
    }
    case UI_PLAY: {
        input_t inp;
        play_input(in, &inp);
        run_engine(dt, &inp);
        if(G.phase == PH_GAMEOVER || G.phase == PH_WON) {
            over_rank = G.score > 0 ? game_score_add(G.score) : 0;
            game_scores(top5);
            ui = UI_OVER;
            over_s = 0;
            over_dark = false;
            need_full = true;
        }
        break;
    }
    case UI_OVER:
        over_s += dt;
        if(over_s > 1.0f && (in->pressed[GB_A] || in->pressed[GB_START] || in->pressed[GB_B] || in->tap)) go_title();
        break;
    }
}

static void nd_draw(gsurf_t *s, bool full)
{
    if(!ar) {
        if(full) { g_fill(s, 0, 0, GAME_W, GAME_H, 0); g_text(s, BF_FONT_M, GAME_W / 2, 220, 1, 0xFFFF, "NeuroDefender: sem memória"); }
        return;
    }
    if(full) need_full = true;
    if(ui == UI_HOWTO) { if(need_full) { need_full = false; draw_howto(s); } return; }
    if(ui == UI_OVER) {
        if(need_full) { need_full = false; draw_panels(s, true); draw_over(s); }
        return;
    }
    if(!need_full && render_acc < 33) return;            /* a arena a 30 quadros por segundo */
    render_acc = render_acc >= 66 ? 0 : render_acc - 33;
    bool fullp = need_full;
    need_full = false;
    int want = ui == UI_TITLE ? BG_TITLE : G.sector;
    if(bg_sector != want) {                              /* fundo novo: a arena inteira */
        if(want == BG_TITLE) build_title_bg(); else build_background(want);
        fullp = true;
    }
    n_render++;
    arena_begin(fullp);
    if(ui == UI_TITLE) draw_title_arena();
    else {
        draw_arena(frame_n);
        if(ui == UI_DEMO) {
            if((frame_n >> 5) % 2) t57_shadow(&AS, tr(S_ND_DEMO), AW / 2, 22, 2, 1, 0xFFD166);
            t57_shadow(&AS, tr(S_ND_DEMOHINT), AW / 2, AH - 16, 1, 1, 0xFFFFFF);
        }
    }
    arena_end();
    if(fullp) blit_arena(s);                             /* sem o tremor da tela: o modo leve do original */
    else blit_changes(s);
    draw_panels(s, fullp);
}

static void nd_leave(void)
{
    free(ar);
    free(bgt);
    free(arp);
    ar = bgt = arp = NULL;
    opened = false;
    bg_sector = -1;
}

/* testes (capturas, ctl "game ..."): "nd sector N", "nd auto" (o piloto joga), "nd boss", "nd over", "nd demo N" */
static void nd_cmd(const char *c)
{
    int n;
    if(!ar) return;
    if(sscanf(c, "nd sector %d", &n) == 1) { new_game(); start_game(false, 12345, n < 0 ? 0 : n > 8 ? 8 : n); }
    else if(!strcmp(c, "nd auto")) G.demo = true;
    else if(!strcmp(c, "nd boss") && (ui == UI_PLAY || ui == UI_DEMO)) { clear_field(); G.wave = WAVES_PER_SECTOR; start_boss(); }
    else if(!strcmp(c, "nd over") && ui == UI_PLAY) { G.p.lives = 1; G.p.inv = 0; G.p.shield = 0; G.p.alive = true; lose_life(); }
    else if(sscanf(c, "nd demo %d", &n) == 1) { start_demo(); start_game(true, 777, n < 0 ? 0 : n > 8 ? 8 : n); }
    else if(!strcmp(c, "nd fps")) {                      /* no log do shell: quadros e ladrilhos desde o último */
        static uint32_t t0, r0, k0;
        uint32_t now = game_time();
        if(t0 && now > t0)
            fprintf(stderr, "neuro: %.1f quadros/s, %u ladrilhos por quadro (de %d)\n", (double)(n_render - r0) * 1000.0 / (double)(now - t0),
                    n_render > r0 ? (unsigned)((n_tiles - k0) / (n_render - r0)) : 0u, TW * TH);
        t0 = now; r0 = n_render; k0 = n_tiles;
        return;
    }
    need_full = true;
}

const game_def_t game_neuro = { "neurodefender", S_GAME_NEURO, nd_start, nd_update, nd_draw, nd_leave, nd_cmd };
