# Etapa 4: NeuroDefender

`src/ui/games/neuro.c` e `neuro_art.h`, pacote `apps/neurodefender/`. Origem: o jogo do
instalador do Big WindowMaker
(`biglinux-livecd/.../branding/bigwindowmaker/neurodefender/`). São cerca de 4.300 linhas, entre
`engine.js`, `config.js`, `render.js`, `art.js`, `strings.js` e o QML.

## O jogo

**NeuroDefender: Nanobot Crisis.** Nanorrobôs feitos para reparar o cérebro ganharam consciência
coletiva. A nave de energia neural atravessa os 9 setores do cérebro, cada um com 3 ondas e um
mega-nanobot (chefe). A cada setor, os nanobots aprendem um comportamento novo:

| Setor | Nome | Comportamento novo | Chefe |
|---|---|---|---|
| 1 | Neural Gateway | — | Warden |
| 2 | Synaptic Fields | divisão (vira dois clones) | Mitosis |
| 3 | Memory Cortex | escudo frontal | Bastion (geradores de escudo) |
| 4 | Dream Network | camuflagem | Weaver |
| 5 | Electric Labyrinth | teletransporte (foge do tiro) | Shifter |
| 6 | Phantom Neurons | mergulho kamikaze | Hive |
| 7 | Cortex Inferno | ataque coordenado (bolha e pinça) | Legion |
| 8 | Quantum Synapse | regeneração | Healer |
| 9 | The Neural Core | todos (inteligência coletiva) | Overmind, em 3 fases |

Depois dos chefes 2, 4, 6 e 8 vem o desafio neural: 24 nanobots em loop que não atiram, um tiro
cada, com bônus de 5000 se não escapar nenhum.

Outros elementos:

- **Cápsulas.** Sete tipos: espalha, rápido, laser, escudo, bomba, reparo e vida.
- **Combo.** Multiplica até ×4.
- **Quase acerto.** Um tiro que passa raspando vale pontos.
- **Onda perfeita.** Terminar a onda sem dano vale bônus.
- **Dificuldade adaptativa.** Varia de 0,85 a 1,15: alivia quando a nave morre e aperta na onda
  perfeita.
- **Conquistas.** São seis.

## O porte

**O motor é o do original, linha a linha.** Ficam iguais:

- o passo fixo de 1/60 s;
- o gerador mulberry32;
- os pools fixos;
- a máquina de estados dos nanobots (entrando, formação, atacando, voltando);
- os caminhos em Bézier cúbica;
- os padrões de tiro dos chefes;
- todas as constantes do `config.js`.

As funções levam os mesmos nomes (`start_wave`, `fire_pattern`, `damage_enemy`, `update_teleport`,
`autopilot`...). O piloto automático da demonstração também é o do original.

**A arte é a do original.** Os sprites em linhas de texto, a fonte 3×5 da arena, a fonte 5×7 com
os acentos do português, o emblema do cérebro e as miniaturas foram copiados por script para
`neuro_art.h`. O fundo neural é sorteado pela mesma semente por setor (`(setor + 1) × 7919`).

| O que | Original (QML) | FOSTON |
|---|---|---|
| Arena | 320×240 ampliada pelo QML | 320×240 num buffer, ampliada 2× (640×480) no centro da tela |
| Painéis | faixas de 12 px em cima e embaixo | laterais de 80 px: setor, mapa dos 9 setores, pontos, recorde, combo, vidas, energia, arma, escudo |
| Partículas | 400 (70 no modo leve) | 70, o modo leve do original: o ARM1176 não tem FPU |
| Fundo | rola a 6 px/s (parado no modo leve) | parado, como no modo leve |
| Tremor da tela | sim (não no modo leve) | não, como no modo leve; o clarão da bomba fica |
| Quadros | 60 por segundo | lógica a 60 passos por segundo, desenho a 30 quadros por segundo |
| Som | QtMultimedia | sem som (o original também roda mudo sem áudio) |
| Menu | QML por cima do canvas | na própria arena, com a fonte 5×7 |
| Recordes | na memória | 5 melhores no cartão |

### Controles

| Ação | Controle | Toque |
|---|---|---|
| Mover | direcional ou analógico (o analógico é proporcional) | a nave vai até o dedo, um pouco acima dele para o dedo não cobrir a nave |
| Atirar | segurar A (ou Y, ou R) | sozinho, enquanto o dedo está na arena |
| Bomba | B (ou X, ou L) | botão BOMBA, embaixo no painel esquerdo |
| Pausa | Start | ⏸ no canto |

### Telas

- **Título:** o logotipo cromado, o cérebro pulsando, o desfile de nanobots, o menu INICIAR JOGO
  e COMO JOGAR, e os recordes no painel. Parado por 14 s, começa a demonstração, em um setor
  sorteado, jogada pelo piloto automático. Qualquer toque ou botão volta ao título, e ela também
  volta sozinha depois de 75 s ou no fim da partida.
- **Como jogar:** a história, o objetivo, os controles e as 7 cápsulas.
- **Fim de jogo ou vitória:** os pontos, o lugar entre os recordes, o setor alcançado, os
  nanobots destruídos, a precisão e as conquistas.

### Desenho

A arena (320×240) é dividida em 1.200 ladrilhos de 8×8. Todo desenho nela marca os ladrilhos
que toca:

- os sprites e pixels do próprio jogo marcam direto;
- as primitivas do `gfx.c` marcam pelo `g_dirty_hook`.

A cada quadro de 30 por segundo, o jogo:

1. devolve o fundo do setor (pré-desenhado, refeito só quando muda o setor) aos ladrilhos marcados
   no quadro anterior;
2. desenha sprites, tiros, partículas e letreiros, marcando os ladrilhos;
3. compara com o que está na tela os ladrilhos marcados neste quadro ou no anterior, em palavras
   de 32 bits;
4. amplia 2× os que mudaram (um pixel vira dois, com escritas de 32 bits) e os escreve direto no
   framebuffer (`game_fb`) e no buffer do jogo.

O título tem o próprio fundo pré-desenhado: o céu, o cérebro, o logotipo e o subtítulo.

Os painéis só são redesenhados na seção cujo valor mudou.

Os letreiros ("SETOR 3", "ALERTA! MEGA-NANOBOT DETECTADO", "ONDA CONCLUÍDA") usam a fonte 5×7 do
original, com degradê e contorno, e acentos de verdade.

## Testes

`ctl "game nd ..."` e as capturas (`62-*`) levam o jogo a pontos fixos:

| Comando | Efeito |
|---|---|
| `nd sector N` | partida nova no setor N (0 a 8) |
| `nd auto` | o piloto automático joga a partida |
| `nd boss` | pula para o chefe do setor |
| `nd over` | perde a última vida |
| `nd demo N` | a demonstração no setor N |

## Medido no aparelho

Com o piloto automático jogando (`nd auto`):

| Versão | Título | Setor 1 | Setor 7 | Overmind |
|---|---|---|---|---|
| Arena inteira ampliada e copiada a cada quadro, fundo rolando | 69 % | 61 % | 66 % | 60 % |
| Só os ladrilhos que mudaram, comparando com `memcmp` | 48 % | 35 % | 43 % | 36 % |
| Comparação em palavras de 32 bits | 40 % | 27 % | 36 % | 28 % |
| Só os ladrilhos marcados são restaurados e comparados; título com fundo próprio | **19 %** | **15 %** | **26 %** | **17 %** |

Os números são CPU do shell. Na versão final, a arena se mantém em 30,3 quadros por segundo em
todos os setores, e cada quadro manda para a tela de 43 a 114 dos 1.200 ladrilhos.

O perfil mostrou que a lógica do jogo, portada do original com `float` num processador sem FPU,
custa cerca de 2 % (`run_engine`). O peso estava na memória:

- **Cópia da arena inteira.** O jogo copiava 1 MB por quadro, quase todo para o framebuffer, que é
  memória lenta: 61 % do tempo em `memcpy`.
- **Comparação byte a byte.** O `memcmp` da musl compara um byte por vez e custava 35 %.

Ver [05-testes-e-desempenho.md](05-testes-e-desempenho.md).
