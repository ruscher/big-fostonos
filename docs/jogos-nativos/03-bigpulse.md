# Etapa 3: BigPulse

`src/ui/games/bigpulse.c`, pacote `apps/big-pulse/`. Origem: `BigPulse.qml` do instalador do
BigLinux (695 linhas), versão do Pulse de https://pulse.talesam.org.

## Regras (as do original)

Um ponteiro corre pelo contorno de uma forma. Tocar quando ele passa dentro do tubo de luz:

- inverte o sentido;
- acelera o ponteiro;
- sorteia um tubo novo.

Tocar fora do tubo encerra a partida. As constantes são as do original:

| Elemento | Regra |
|---|---|
| Formas | círculo, hexágono, pentágono, quadrado e triângulo; troca a cada 8 acertos |
| Fases | 40 acertos cada; o ponteiro fica 15 % mais rápido |
| Tubo | começa com 32° e encolhe até 13° |
| Perfeito | acerto no miolo (28 % do tubo) vale mais e vira um clarão dourado |
| Tolerância | 40 ms de folga no toque e 120 ms de compensação de atraso |

Depois de 8 acertos aparecem os especiais:

| Cor | Efeito |
|---|---|
| Verde | dois tubos seguidos |
| Roxo | some em 0,6 s |
| Azul-claro | escudo que perdoa um erro |

## Controles

- **Controle:** A, B, X, Y, L ou R.
- **Toque:** em qualquer lugar da tela, ao **encostar** o dedo, não ao soltar. Num jogo de reflexo,
  esperar o dedo subir custa o acerto.

## O que mudou em relação ao original

| Mudança | Por quê |
|---|---|
| Sem o tremor da tela; no lugar, um clarão no ponto do acerto | tremer é redesenhar os 800×480 a cada quadro |
| As partículas passam por trás do placar, das mensagens e do convite | apagadas por cima de um texto, obrigavam a refazê-lo a cada quadro |
| Degradê do fundo com pontilhado Bayer | no RGB565 o degradê liso fazia faixas |
| A demonstração não conta como recorde | a tela de título joga sozinha |
| Recordes no cartão | o instalador não grava nada |

## Desenho em camadas

O desenho usa três camadas:

| Camada | Conteúdo | Quando é refeita |
|---|---|---|
| Base | fundo, estrelas e ecos da forma | — |
| Cena | base + contorno + tubos | só quando muda |
| Tela | cena + ponteiro, partículas e textos | a cada quadro |

A cada quadro, o que se moveu é apagado copiando da cena e desenhado de novo. São poucos milhares
de pixels.

Quando a cena muda:

- **Acerto (só os tubos):** só os retângulos do tubo antigo e do novo são refeitos e mandados
  para a tela.
- **Muda o contorno (o "JÁ!", o escudo, o fim):** o quadrado da forma (`RING_X`, `RING_Y`,
  `RING_W`) é copiado.
- **Forma nova:** a cena inteira é refeita.

As mensagens ("PERFEITO ×3", "OURO!") ficam cada uma no seu lugar, acima do contorno. Cada uma só
é redesenhada quando muda de degrau no esmaecimento (8 degraus), quando troca de texto ou quando
algo apagado passou por cima dela.

## Medido no aparelho

Na partida:

| Versão | CPU do shell |
|---|---|
| Pelo canvas do LVGL (22,6 quadros/s) | 65 % |
| Framebuffer direto, cena inteira copiada e recordes lidos do cartão por quadro | 43 % |
| Framebuffer direto, só o anel copiado e recorde guardado em memória | 28 % |

A demonstração da tela de título é o caso mais pesado: o piloto automático acerta várias vezes por
segundo. As medidas abaixo usam o contador `ctl "game stat"`:

| Versão | CPU do shell | Para a tela |
|---|---|---|
| Contorno aceso a cada acerto (a área da forma refeita duas vezes por acerto) | 41 % | — |
| Só os retângulos dos tubos | 32–37 % | 5,4 MB/s |
| Mensagens em 8 degraus; placar do canto que não encosta nas mensagens | 28–31 % | 4,6 MB/s |
| Partículas por trás dos textos (o placar do centro era refeito 30×/s) | **18–22 %** | **1,7–3,0 MB/s** |

A versão final roda a 60 quadros por segundo.

## Defeitos encontrados e corrigidos

- O degradê do fundo fazia faixas: agora é pontilhado.
- As partículas apagavam os textos ("PRONTO", recorde, fase). Os textos sob uma partícula são
  redesenhados.
- O convite "toque para jogar" ficava por cima do recorde, e foi movido para y = 414.
- A demonstração gravava recorde, e não grava mais.
- O toque valia ao soltar o dedo e agora vale ao encostar (`began`).
- O texto dos especiais dizia que o dourado dá pontos, o que estava errado, e foi corrigido.
- O toque no ⏸ chegava ao jogo como um toque de jogo. Agora o motor engole esse toque.
- O retângulo do placar do canto (até x = 276) se sobrepunha às mensagens (a partir de x = 240).
  Cada mensagem refazia o placar, então a área do placar foi estreitada para o conteúdo
  (220 px).
