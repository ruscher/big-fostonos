# Etapa 5: testes e desempenho

## Medidas finais no aparelho

As medidas foram feitas num FOSTON FS-707DC (ARM1176 a 468 MHz, sem FPU), com o shell 0.6.6 e os
três jogos. A CPU do shell vem de `/proc/<pid>/stat`, por 10 a 20 s. Os quadros e os KB/s vêm de
`ctl "game stat"`, e a taxa da arena do NeuroDefender vem de `ctl "game nd fps"`.

| Situação | CPU do shell | Quadros/s | Para a tela |
|---|---|---|---|
| Tela inicial, parada (referência) | 6 % | — | — |
| Big Blocks, título | 5 % | 61 | 0 KB/s |
| Big Blocks, partida | 5 % | 61 | 4 KB/s |
| BigPulse, demonstração (o caso mais pesado) | 19 % | 60 | 2,1 MB/s |
| BigPulse, partida (esperando o toque) | 6 % | 60 | 156 KB/s |
| NeuroDefender, título | 19 % | arena a 30 | 66 KB/s |
| NeuroDefender, setor 1 | 15 % | arena a 30 | 283 KB/s |
| NeuroDefender, setor 7 (o mais cheio) | 26 % | arena a 30 | 439 KB/s |
| NeuroDefender, Overmind | 17 % | arena a 29 | 202 KB/s |

A memória do shell (RSS) é de 4 MB com os jogos fechados. Abertos, os jogos alocam 768 KB do
buffer da tela, mais:

- **BigPulse:** duas camadas de 768 KB;
- **NeuroDefender:** três buffers de 150 KB.

Tudo é liberado ao sair.

### O que mais pesou, e como foi resolvido

O padrão foi sempre o mesmo. A lógica dos jogos é barata, e o caro é **mover memória**, porque o
framebuffer é memória lenta.

| Problema | Onde | Antes | Depois |
|---|---|---|---|
| O LVGL redesenhava a tela de baixo a cada área | motor | BigPulse a 22,6 qps, 65 % | 60 qps, modo direto no framebuffer |
| `clock_gettime` sem vDSO: cada leitura do relógio é uma chamada de sistema | shell | 21 % do shell | tick guardado, lido uma vez por volta |
| A arena inteira ampliada e copiada a cada quadro (1 MB) | NeuroDefender | 60–69 % | 15–26 % (ladrilhos marcados) |
| `memcmp` da musl byte a byte | NeuroDefender | 35 % do tempo | comparação em palavras de 32 bits |
| Contorno aceso a cada acerto (a área da forma refeita duas vezes) | BigPulse | 41 % | clarão local |
| Partículas apagadas por cima do placar (refeito 30×/s) | BigPulse | 28–31 % | 18–22 % (partículas por trás dos textos) |

## Testes automáticos

**Capturas.** `make -C src/ui screenshots` gera 193 imagens, com 0 falhas no teste de teclado e de
controle. Para os jogos:

| Capturas | Conteúdo |
|---|---|
| `60-*` | Big Blocks: título, partida (semente 7), pausa, fim |
| `61-*` | BigPulse: demonstração, partida (semente 3), pausa, fim |
| `62-*` | NeuroDefender: título, como jogar, letreiro do setor, partida com o piloto, pausa, chefe do setor 4, Overmind, fim de jogo, demonstração |

As capturas usam o mesmo caminho incremental do aparelho, sem o framebuffer: as áreas que mudaram
vão pelo canvas.

**Builds.** `make -C src/ui` (simulador) e `make -C src/ui target-hostcheck` compilam sem nenhum
aviso, e o build do aparelho (`firmware/build.sh -- bigfoston-shell`) também.

**No aparelho**, por `ctl`, conferindo a foto do framebuffer (`dd if=/dev/fb0`). As fotos
confirmam que o fundo volta limpo onde algo foi apagado: nenhum rastro de sprite, letreiro ou
partícula.

- **NeuroDefender:** setores 1, 5, 7 e 9, Overmind e demonstração, cada um por 15 a 40 s com o
  piloto automático.
- **BigPulse:** a demonstração por 30 s.

## Roteiro de testes com o dedo e o controle

Um roteiro para quem for testar no aparelho. Os toques injetados pelo `ctl` não substituem o dedo
de verdade.

### Big Blocks

1. Abrir pelo grupo **Jogos**. No título, tocar em qualquer lugar ou apertar A.
2. Arrastar a peça com o dedo, tocar para girar, deslizar para baixo para cair.
3. Os botões GIRAR, CAIR, GUARDAR e PODER (o PODER só fica aceso quando está cheio).
4. Com o controle: o direcional segurado repete o movimento, A gira, B cai, X guarda, Y usa o
   poder.
5. Start pausa; na pausa, Recomeçar e Sair.
6. Perder de propósito: o fim de jogo mostra o lugar entre os 5 recordes, que continuam lá depois
   de reiniciar o aparelho.

### BigPulse

1. A demonstração joga sozinha na tela de título.
2. Tocar a tela ou apertar A começa a partida ("PRONTO... JÁ!").
3. Tocar com o ponteiro dentro do tubo. O toque vale ao encostar o dedo, não ao soltar.
4. Perfeito, ouro, duplo, fantasma e escudo.
5. Errar: o fim de jogo e o recorde.

### NeuroDefender

1. No título, escolher INICIAR JOGO pelo toque ou pelo direcional + A. Parado por 14 s, começa a
   demonstração; qualquer toque ou botão volta ao título.
2. COMO JOGAR e VOLTAR.
3. Na partida, com o dedo na arena, a nave segue o dedo um pouco acima dele e atira sozinha.
4. O botão BOMBA embaixo no painel esquerdo: a bomba limpa os tiros em volta da nave.
5. Com o controle:
   - o direcional e o analógico movem (o analógico é proporcional);
   - segurar A atira;
   - B solta a bomba;
   - Start pausa.
6. As cápsulas (S, R, L, O, B, +, 1) mudam a arma no painel direito.
7. Fim de jogo: os pontos, o setor alcançado, a precisão e os recordes no painel direito.

### O sistema por cima

Com um jogo aberto, uma notificação, um diálogo ou o botão de energia devem pausar o jogo e mostrar
a interface. Ao fechar, o jogo volta com a tela completa e continua pausado.

## Testado no aparelho

Os três jogos foram testados no aparelho com o dedo e com o controle, pelo roteiro acima.

O modo tela cheia do `webremote.c` tinha o mesmo erro de mapeamento do framebuffer que os jogos: a
imagem descia 24 px. Depois da correção, foi testado com o `bfweb-pc.py` e um vídeo 16:9 em tela
cheia: as faixas pretas ficaram iguais, 14 px em cima e 14 px embaixo.
