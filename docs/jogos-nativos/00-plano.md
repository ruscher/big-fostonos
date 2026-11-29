# Jogos nativos: Big Blocks, BigPulse e NeuroDefender no FOSTON

Os três jogos que passam na barra de progresso dos instaladores Calamares do BigLinux e do Big
WindowMaker, trazidos para o FOSTON FS-707DC como apps separados do grupo **Jogos**, jogáveis
pelo controle Bluetooth e pela tela de toque.

| Jogo | Origem | O que é |
|---|---|---|
| **Big Blocks** | `big-windowmaker/iso-profiles/shared/live-overlay/usr/share/calamares/branding/biglinux/BigBlocks.qml` (1.703 linhas) | blocos que caem, com as peças das distribuições, peça guardada, fila de 5, combo e o Poder BigLinux |
| **BigPulse** | `.../branding/biglinux/BigPulse.qml` (695 linhas) | um ponteiro corre pelo contorno de uma forma; tocar quando ele passa pelo tubo colorido |
| **NeuroDefender** | `big-windowmaker/biglinux-livecd/.../branding/bigwindowmaker/neurodefender/` (~4.300 linhas de QML e JS, sons) | tiro vertical: 9 setores, ondas, chefes, nanobots que evoluem, cápsulas |

## Por que nativos (C + LVGL), não QML

O FOSTON não tem Qt: é um ARM1176 a 468 MHz, sem FPU, com 128 MB e o shell em C com LVGL 9.2.
Os jogos são reescritos em C dentro do shell, com as mesmas regras e constantes dos originais
(a pontuação, a velocidade, as peças, as fases), e o visual refeito para a tela de 800×480.

## Arquitetura

```
apps/big-blocks/ (pacote .bfapp, Categories=Game, X-BigFoston-Screen=big-blocks) ─┐
apps/big-pulse/                                                                    ├─► apps.c: SCR_GAME + qual jogo
apps/neurodefender/                                                                ┘
src/ui/games/game.c   o motor: tela cheia, quadro, entrada, pausa, recordes
src/ui/games/gfx.c    desenho no buffer RGB565 (retângulos, linhas, círculos, texto, pixel art)
src/ui/games/bigblocks.c, bigpulse.c, neuro*.c   um arquivo (ou grupo) por jogo
```

- **Tela cheia:** a tela `SCR_GAME` cobre os 800×480, por cima da barra de status.
- **Quadro:** cada jogo desenha num buffer RGB565 de 800×480, que é o de um `lv_canvas`, e marca
  as áreas que mudaram. No aparelho, o motor copia só essas áreas direto para o framebuffer, e o
  LVGL para de desenhar enquanto o jogo está na tela. No simulador do PC (capturas automáticas) o
  quadro vai pelo canvas. Ver [01-motor.md](01-motor.md).
- **Entrada única para os três jogos:** o controle em modo captura (`gamepad_capture`, com a fila
  de trocas de `core/tapqueue.h`, para nenhum toque se perder) e a tela de toque (toque, segurar,
  arrastar). Cada jogo recebe ações (`esquerda`, `girar`, `atirar`...), não teclas.
- **Pausa e saída:** Start ou o botão central do controle, ou o botão de pausa no canto da tela:
  Continuar, Recomeçar, Sair.
- **Recordes:** gravados no cartão (`<dados>/jogos/<jogo>.txt`), ao contrário dos originais.

## Etapas

| Etapa | Documento | Entrega |
|---|---|---|
| 0 | este | plano e arquitetura |
| 1 | [01-motor.md](01-motor.md) | o motor, a tela, a entrada e o desenho, com testes |
| 2 | [02-big-blocks.md](02-big-blocks.md) | Big Blocks completo, testado no aparelho |
| 3 | [03-bigpulse.md](03-bigpulse.md) | BigPulse completo, testado no aparelho |
| 4 | [04-neurodefender.md](04-neurodefender.md) | NeuroDefender, testado no aparelho |
| 5 | [05-testes-e-desempenho.md](05-testes-e-desempenho.md) | medidas no aparelho, roteiro de testes |
