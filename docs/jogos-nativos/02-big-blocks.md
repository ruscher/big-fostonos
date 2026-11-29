# Etapa 2: Big Blocks

`src/ui/games/bigblocks.c`, pacote `apps/big-blocks/`. Origem: `BigBlocks.qml` do instalador do
BigLinux (1.703 linhas).

## Regras (as do original)

- **Tabuleiro e peças.** O tabuleiro tem 10×20 e as 7 peças levam o nome e a cor de uma
  distribuição. A cruz BigLinux é a mais rara.
- **Fila e reserva.** A fila mostra as 5 próximas peças, e uma peça pode ficar guardada.
- **Rotação.** A rotação tenta 6 encaixes antes de desistir.
- **Pontos.** Uma, duas, três ou quatro linhas valem 100, 300, 500 ou 800 × nível. Cada combo
  seguido soma 50 %, e a limpeza perfeita dá +1000 × nível.
- **Nível.** Sobe a cada 10 linhas. A queda vai de 1000 ms a 100 ms.
- **Poder BigLinux.** Cada linha enche 15 % do poder. Cheio, ele apaga as 3 linhas de baixo
  e dá +500 × nível.

## O que mudou em relação ao original

| Mudança | Por quê |
|---|---|
| 0,4 s antes de a peça travar no chão; mover ou girar renova, até 8 vezes | no toque e no controle Bluetooth não dá para encaixar no último instante, como no teclado |
| Reserva padrão: guarda a peça **atual** | o original guardava a próxima da fila, o que confundia |
| Letra da distribuição em cada bloco | as cores parecidas no RGB565 ficam distinguíveis |
| Recordes no cartão (5 melhores) | o instalador não grava nada |

## Controles

| Ação | Controle | Toque |
|---|---|---|
| Mover | direcional (segurar repete: 170 ms, depois a cada 50 ms) | arrastar a peça no tabuleiro |
| Girar | A | tocar no tabuleiro, ou o botão GIRAR |
| Cair | B ou ↑ | deslizar para baixo, ou o botão CAIR |
| Descer mais rápido | ↓ | — |
| Guardar | X, L ou R | botão GUARDAR |
| Poder | Y | botão PODER (brilha quando está cheio) |
| Pausa | Start | ⏸ no canto |

## Desenho

O desenho é por diferença. A cada quadro, só mudam as células que trocaram:

- a peça;
- o fantasma;
- as linhas que somem;
- as partículas.

Os painéis (pontos, nível, linhas, combo, reserva, fila, poder) só são redesenhados quando o valor
muda. Título, fim de jogo e recordes só aparecem no redesenho completo: desenhados por quadro,
as partículas apagavam pedaços deles.

## Medido no aparelho

| | |
|---|---|
| CPU do shell jogando | 6,4 % |
| Tempo de desenho por quadro | 2,4 ms |

## Defeitos encontrados e corrigidos

- `g_round` desenhava os cantos errados: a conta do recuo de cada linha foi refeita
  (`r − √(r² − (dy−1)²)`).
- O laço que limpava as linhas tinha condições repetidas, então foi simplificado.
- As telas de título e de fim eram corrompidas pelas partículas. Agora só são desenhadas no
  redesenho completo.
- Nos testes, os toques às cegas reiniciavam a partida. Os roteiros das capturas foram
  ajustados.
