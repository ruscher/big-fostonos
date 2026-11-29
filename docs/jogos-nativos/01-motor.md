# Etapa 1: o motor dos jogos

`src/ui/games/game.c`, `game.h`, `gfx.c` e `gfx.h`: o que os três jogos têm em comum. Cada jogo
é um `game_def_t`, com `start`, `update`, `draw` e, opcionais, `leave` e `cmd`. O motor cuida do resto:

- a tela;
- o quadro;
- a entrada;
- a pausa;
- os recordes.

## A tela

`SCR_GAME` é uma tela comum da navegação (`nav.c`), aberta pelo `apps.c` quando o `.desktop`
do pacote diz `X-BigFoston-Screen=big-blocks` (ou `big-pulse`, `neurodefender`). O argumento da
tela diz qual jogo abrir (`GAME_BIGBLOCKS`, `GAME_BIGPULSE`, `GAME_NEURO`).

O jogo cobre os 800×480 em um `lv_canvas` no `lv_layer_top`, por cima da barra de status. O
buffer do canvas (RGB565, 768 KB) é o buffer do jogo: `gfx.c` desenha nele e marca o que mudou.

## O quadro

Um `lv_timer` de 16 ms faz, a cada quadro:

1. lê a entrada;
2. chama `update(dt, entrada)` com o tempo real desde o quadro anterior (no máximo 100 ms, para
   uma travada não virar um salto);
3. chama `draw(superfície, cheio)`;
4. copia as áreas sujas para a tela.

`cheio` pede o redesenho de tudo, ao entrar e ao sair da pausa.

### Áreas sujas

`g_dirty(x, y, w, h)` junta a área com uma vizinha quando a união não cresce mais de 25 %; com
128 áreas na lista, junta com a que cresce menos. Com 24, uma explosão de partículas espalhadas
lotava a lista e virava retângulos grandes. `g_dirty_mute(true)` desliga a marcação para
desenhar em camadas fora da tela (a cena do BigPulse, a arena do NeuroDefender).

### Modo direto (no aparelho)

O primeiro caminho foi o natural do LVGL: invalidar as áreas do canvas e deixar o LVGL
redesenhar. Medido no BigPulse:

| Caminho | Quadros/s | CPU do shell | Tempo por redesenho |
|---|---|---|---|
| Canvas do LVGL | 22,6 | 65 % | 26 ms |
| Framebuffer direto | 60 | 28 % | — |

O LVGL redesenhava também a tela de baixo a cada área. Agora, no aparelho, o motor mapeia
`/dev/fb0` e copia as linhas sujas direto para o framebuffer, e o LVGL para de desenhar
(`lv_display_enable_invalidation(false)`) enquanto o jogo está na tela. O toque continua chegando
pelo LVGL, que segue lendo a entrada.

O framebuffer do FS-707DC começa 0x30 bytes dentro da página, e o `mmap` mapeia a partir do
começo dela. Sem somar esse deslocamento (`smem_start & (página − 1)`), a imagem saía 24 pixels
à esquerda. É o mesmo ajuste que o `lv_linux_fbdev.c` faz.

### Algo por cima

Se aparece algo no `lv_layer_top` (um diálogo, um aviso, uma chamada), o motor pausa o jogo e
devolve o desenho ao LVGL. Quando some, o jogo volta com um redesenho completo.

No simulador e nas capturas não há framebuffer, e o quadro vai pelo canvas.

### Escrever direto e saber o que foi desenhado

Dois recursos para jogos que desenham numa camada própria (a arena do NeuroDefender):

- **`game_fb()`** devolve o framebuffer enquanto o jogo é dono da tela, e `NULL` no simulador ou
  com algo por cima. O jogo escreve direto nele só o que mudou, e escreve também no buffer do jogo,
  que continua sendo a imagem da tela (a pausa desenha por cima dele).
- **`g_dirty_hook()`** recebe cada retângulo desenhado enquanto a área suja está desligada
  (`g_dirty_mute`). É assim que a arena sabe quais ladrilhos foram tocados.

## A entrada

Os dois jeitos de jogar chegam juntos num `gin_t`.

**Controle.** O controle Bluetooth entra em modo captura (`gamepad_capture`): a interface não
anda com ele enquanto o jogo está aberto. Para cada botão:

- `held`: está apertado agora;
- `pressed`: acabou de apertar.

As trocas vêm da fila do `gamepad_buttons_take` (`core/tapqueue.h`). Um toque rápido, que aperta
e solta entre dois quadros, nunca se perde. O analógico esquerdo vale também como direcional,
e chega em `ax`/`ay` (−1000..1000) para quem quer velocidade proporcional.

**Toque.** Os campos do `gin_t`:

| Campo | Significado |
|---|---|
| `touching`, `tx`, `ty` | dedo na tela e onde está |
| `began`, `ended` | tocou ou soltou neste quadro |
| `sx`, `sy` | onde o toque começou |
| `held_ms` | há quanto tempo o dedo está na tela |
| `tap` | toque curto e parado, ao soltar |
| `swipe` | direção de um deslize rápido, ao soltar |

## A pausa

A pausa abre com:

- o Start;
- o botão central do controle;
- o ⏸ no canto superior direito.

O ⏸ é engolido pelo motor: o toque que começa nele não chega ao jogo. A pausa tem Continuar,
Recomeçar e Sair, escolhidos pelo direcional + A ou pelo toque. B e Start continuam o jogo.

## Recordes

`game_scores` e `game_score_add` guardam os 5 melhores de cada jogo em
`<dados>/jogos/<id>.txt`, no cartão. Os originais do instalador não gravavam nada (o instalador
roda do pendrive).

## Desenho (`gfx.c`)

Tudo em inteiros, porque o ARM1176 não tem FPU. Tudo recorta na borda e marca a área suja.

- **Mistura de cores.** `g_mix` mistura RGB565 com os três canais afastados em 32 bits
  (`0x07E0F81F`). É uma conta só por pixel, sem subtração: a fórmula com subtração estourava no
  verde.
- **Formas.** Retângulos com e sem transparência, degradê vertical com pontilhado Bayer 4×4 (sem
  faixas no RGB565), contorno, retângulo arredondado, linha com espessura, disco, anel, brilho e
  o bloco das peças.
- **Texto.** `g_text` usa as fontes do sistema, com acentos, pelo `lv_draw_label` sobre a camada
  do canvas. `g_blocks_text` usa a fonte de blocos 5×7 dos títulos.

## Testes

- **Capturas.** `core/screenshot.c` abre cada jogo com semente fixa e fotografa título, partida,
  pausa e fim (`make -C src/ui screenshots`).
- **Comandos de teste.** `game_demo` injeta `seed N`, `tap X Y`, `btn NOME` e `pause`. O que ele
  não reconhece vai para o `cmd` do jogo: é por aí que as capturas levam o NeuroDefender a um
  setor, ao chefe ou ao fim.
- **No aparelho.** `ctl "app game N"` abre um jogo e `ctl "game ..."` repassa os comandos.
  `ctl "game stat"` escreve no log do shell (`/var/log/bigfoston-shell.log`) os quadros por
  segundo, os KB/s mandados para a tela e os KB/s copiados entre camadas desde a chamada anterior.
  `ctl "prof start"`/`"prof stop"` amostra a CPU do shell (SIGPROF) para o `addr2line`.

## O relógio

O perfil do aparelho mostrou 21 % da CPU do shell em `clock_gettime`: nesse kernel não há vDSO,
e cada leitura do relógio é uma chamada de sistema. O LVGL lê o relógio a cada timer e a cada
objeto.

Agora o tick do LVGL é um valor guardado (`perf_tick_ms`), atualizado uma vez por volta do laço
principal (`perf_tick_refresh`). Quem precisa medir tempo dentro de uma chamada usa
`perf_now_us`.
