# Relay do PC: o jogo decodificado no computador

Com o FOSTON ligado ao PC pelo cabo USB, **o PC é o cliente do Sunshine**: decodifica o vídeo a 60
qps, reduz ao tamanho da tela do FOSTON e manda pela rede USB. O FOSTON só desenha e toca. Sem o
relay, o motor `bfrp` do FOSTON decodifica sozinho (modo direto, ~5 a 19 qps conforme a qualidade,
[06](06-video-decoding.md)).

```
Sunshine (PC) ──H.264 1280×720 60 qps──► bfrp-relay (PC)
                                           decodifica (FFmpeg), corta as faixas pretas,
                                           reduz (SWS_AREA), quantiza, delta, LZ4 HC
FOSTON (bfrp) ◄──quadros + som + eventos───┘
  aplica o delta, desenha, toca; manda à tela os eventos e ao relay o toque, as teclas e o controle
```

## Instalar

```
tools/bigfoston/build-remoteplay.sh       # o motor do FOSTON e firmware/build/remoteplay/bfrp-relay
tools/bigfoston/brp-relay-install.sh      # instala e liga o serviço do usuário (systemd)
journalctl --user -u bigfoston-brp-relay -f
```

- As chaves de pareamento são as do FOSTON (`/data/bigfoston/remoteplay`), copiadas uma vez para
  `~/.config/bigfoston-brp-relay`: o Sunshine reconhece o cliente pelo certificado.
- O relay conecta no FOSTON (192.168.7.2:48120) a cada 0,5 s; nenhuma porta é aberta no PC.
- O protocolo das mensagens está em `src/remoteplay/proto.h`: `K` linha de comando (FOSTON → PC),
  `E` evento (PC → FOSTON), `V` quadro, `A` som, `Q` quadro desenhado, `R` pedir quadro inteiro.

## Formato dos quadros

`relay.c` (`tx_thread`): brilho em 6 bits e cor em 5 (a tela é RGB565), com histerese contra o
quadro anterior; só os pares de linhas que mudaram vão, em XOR; quadro inteiro a cada 60, quando
o tamanho muda ou quando o FOSTON pede; LZ4 HC. Até 2 quadros a caminho sem confirmação.

## Correções de 28/11/2026

Medidas jogando Streets of Rage 4 (PC com Sunshine 2026.914, KWin 6.8).

**Botão perdido (B).** O aperto e a soltura saem do FOSTON com o intervalo certo, mas podiam chegar
ao Sunshine juntos: B apertado 81–232 ms no FOSTON chegava com 6 e 10 ms, e B apertado de novo
10 ms depois de soltar chegava como um aperto só. O jogo lê o controle a cada 16,7 ms e perdia o
botão.
- **Relay** (`padhold.h`, usado por `send_pad` em `bfrp.c`): cada botão tem uma fila de trocas;
  toda mudança que chega entra na fila e sai na ordem, com o botão pelo menos 34 ms em cada estado
  (duas leituras a 60 qps). Um aperto longo isolado passa sem atraso; apertar e soltar duas vezes
  de uma vez sai como dois apertos espaçados. Os casos estão em `src/ui/tests/test_padhold.c`
  (`make -C src/ui test`).
- **Shell** (`gamepad_buttons_take`, `core/tapqueue.h`, `scr_brp.c`): a tela lia o estado a cada
  8 ms e perdia um apertar-e-soltar inteiro entre duas leituras. Agora cada leitura entrega a
  próxima troca de cada botão, na ordem, e o resto fica para a leitura seguinte; fora da sessão o
  que acumulou é descartado (o toque do menu não vira aperto no PC).
- Medido no controle virtual do PC: menor aperto de 0 ms para 34 ms; 27 apertos do B no FOSTON
  chegavam 24, depois **34 de 34** com os mesmos tempos.

**"A sessão terminou" com a sessão funcionando.** O Sunshine, encerrando a sessão que ficou aberta,
mandou um fim (`TERMINATED 11`) no meio da abertura da nova, que seguiu normal. Um fim antes do
`STARTED` da conexão atual agora só vai para o registro; se a nova falhar de verdade,
`LiStartConnection` devolve o erro (`ERR conexão`).

**O FOSTON não voltava quando o relay reiniciava.** O motor ficava num socket morto: não saía e
não voltava a esperar a porta; só fechando e abrindo o app. Agora:
- keepalive de TCP no socket do relay (queda percebida em ~5 s, mesmo sem o PC fechar a conexão);
- caindo o relay, a tela recebe `TERMINATED relay` e o motor volta a esperar; ao reconectar, manda
  de novo o último `HOST` (o relay novo não sabe o servidor);
- **Atualizar** abre um motor novo se o anterior saiu.

**O último quadro ficava na tela ao encerrar.** A tela redesenhava a interface antes de o motor
tratar o `SHOW 0`, e um quadro desenhado nesse intervalo ficava por cima. A tela redesenha de novo
quando chega o `STOPPED` ou o `TERMINATED`, que o motor só manda depois do `SHOW 0`.

**Queda do relay sem pista.** O relay caiu uma vez (SIGSEGV) no fim de uma sessão sem vídeo, e o PC
não guarda core (`core_pattern`). O relay agora é compilado com `-g` e, numa queda, grava a pilha no
registro do serviço; os endereços viram arquivo e linha com
`addr2line -f -e firmware/build/remoteplay/bfrp-relay <endereço>`. A queda não se repetiu.

**Imagem com som e sem vídeo** era do PC, não do FOSTON: com o KWin 6.8, o Big Remote Play do PC
(Janela do jogo) codificava numa GPU e a tela privada desenhava na outra. Corrigido no
[big-remote-play](https://github.com/ruscher/big-remote-play) (tela privada e Sunshine na GPU
principal).

## Correção de 29/11/2026: um tranco a cada 10 s

Medido com um vídeo de teste (`testsrc2` do ffmpeg, 1920×1080 a 60 qps) no monitor transmitido. A
imagem desenhada ficava em 43 qps (300 KB/s), com o bfrp a 91–100 % da CPU. Mais ou menos a cada
10 s, um quadro levava de 100 a 230 ms.

### O que foi descartado

| Suspeito | Como foi descartado |
|---|---|
| Rede USB | Um ping a cada 10 ms durante o tranco ficou abaixo de 2,8 ms, sem perda. Nenhum tamanho de pacote, de 400 a 1472 bytes, ficava preso. |
| PC | Com marcas de tempo no relay, o quadro decodificava no ritmo e saía para o socket em menos de 1 ms. A confirmação do FOSTON é que voltava tarde. |
| Tamanho do quadro | Os quadros atrasados tinham de 0 a 10 KB. |
| Som | A escrita no `/dev/dsp` não bloqueia e, se o buffer está cheio, descarta. |
| Memória | Nenhuma falha de página e nenhuma recuperação de memória. |
| ACK atrasado do TCP | O FOSTON confirmava tarde (3.464 `DelayedACKLost`), e as 221 retransmissões do PC eram todas duplicadas (`dsack_dups`). Isso era consequência: com `TCP_QUICKACK`, os trancos continuaram. |
| `uevent` do `bigfoston-sd` | O driver de carga avisa o kernel a cada 10 s (`power_supply_changed`). Com o `uevent` pausado, os trancos continuaram. |

### A causa

Marcas de tempo no bfrp mostraram que o quadro chegava na hora, mas o `on_video` levava de 70 a
160 ms. Nesse tempo, até mandar a confirmação de 5 bytes chegava a levar 30–60 ms, ou seja, o bfrp
estava perdendo a CPU. Amostrando a CPU a cada 100 ms, aparecia a cada 10 s exatos uma janela de
~200 ms com 6 a 7 ticks no kernel.

Era o relatório `alive` do `S10bigfoston`. A cada 10 s ele roda cerca de 6 processos (`cat`,
`grep | tr | cut`, `cut`) e escreve uma linha no registro do kernel. No ARM11, isso dá ~150 ms de
CPU. O bfrp roda com nice 5 e esses processos com nice 0, então, com a CPU saturada, cada relatório
vira um tranco no vídeo. O script já pulava a vez quando existe `/run/bigfoston-quiet`, mas esse
arquivo só era criado nos modos TV e GPS.

### A correção

`core/perfui.c` cria `/run/bigfoston-quiet` sempre que o modo performance vale, por qualquer motivo
(Big Remote Play, vídeo do Internet, TV, GPS, manual). Ao sair, o arquivo some em ~5 s e o relatório
volta.

| Intervalo entre quadros desenhados, 50 s de movimento | Mediana | p95 | Pior |
|---|---|---|---|
| Antes | 22–23 ms | 25–30 ms | 100–230 ms a cada ~10 s |
| Depois | 22–23 ms | 25–30 ms | 32–68 ms |

Com o vídeo de teste mais pesado (ruído na tela inteira, 450 KB/s), o FOSTON é o limite. Ele gasta
12 ms descompactando e 20 ms desenhando cada quadro, então a imagem fica em ~28 qps. O relay
acompanha esse ritmo sem acumular atraso, então um buffer contra o tremido só acrescentaria latência.

## Desempenho

O controle Bluetooth passou para o HID do kernel (`UserspaceHID=false`): o `bluetoothd` caiu de 20 %
para 0,1 % da CPU durante o jogo e a imagem desenhada subiu de ~15 para ~39 qps
([jogos e pacotes, etapa 7](../jogos-e-pacotes/07-latencia-e-modo-performance.md)). O modo
performance já liga sozinho com a imagem (`perf_stream`); o plano de energia não muda nada durante
a sessão, e o FOSTON não tem ajuste de frequência da CPU.
