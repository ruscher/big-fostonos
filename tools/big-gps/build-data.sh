#!/bin/sh
# build-data.sh IN.osm.pbf SAIDA NOME [BBOX] — dados do Big GPS para o cartão, a partir de um
# extrato do OpenStreetMap (Geofabrik). BBOX = MINLON,MINLAT,MAXLON,MAXLAT (recorte; para o
# Brasil: -74.1,-34.0,-28.5,5.4). Gera em SAIDA/big-gps:
#   mapas/NOME.bgm (+ NOME-2.bgm… se passar de 3,9 GB)   rotas/NOME-carro.bgr, -moto, -bicicleta,
#   -ape, -carro-sem-pedagio, NOME.bgl (faixas), NOME.bgk (limites)   busca/NOME.bgs (formato 3)   alertas/NOME.bga   voz/faber.bgv (Piper Faber,
#   frases fixas; com VOZ_NOMES=1 também os nomes das vias do recorte)   SHA256SUMS
# O oceano vem de firmware/build/osm/agua/water-polygons-split-4326.zip se existir
# (osmdata.openstreetmap.de, ODbL). Semáforos e cabines de pedágio vêm dos nós do extrato.
# Para regiões grandes o mapa é feito em blocos (uma leitura do extrato).
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
unset CDPATH                    # com ela, cd também escreve o caminho na saída
IN=${1:?uso: build-data.sh IN.osm.pbf SAIDA NOME [BBOX]}
OUT=${2:?saída}
NAME=${3:?nome}
BBOX=${4:-}
HERE=$(cd "$(dirname "$0")" && pwd)
B="$HERE/builder"
VENV="$HERE/../../firmware/build/venv-osm/bin/python"
WATERZIP="$HERE/../../firmware/build/osm/agua/water-polygons-split-4326.zip"
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
D="$OUT/big-gps"
mkdir -p "$D/mapas" "$D/rotas" "$D/busca" "$D/alertas" "$D/voz"
WORK=$(mktemp -d "$OUT/tmp.XXXXXX")
trap 'rm -rf "$WORK"' EXIT
trap 'exit 1' HUP INT TERM
make -C "$B" >/dev/null
WATER=""
if [ -n "$BBOX" ] && [ -f "$WATERZIP" ]; then
    "$VENV" -I "$HERE/water-extract.py" "$WATERZIP" "$WORK/agua.bin" --bbox="$BBOX"
    WATER="$WORK/agua.bin"
fi
echo "== mapa"
mkdir "$WORK/spill"
"$B/bgmap-build" "$IN" "$WORK/x.bgm" ${BBOX:+"--bbox=$BBOX"} ${WATER:+"--water=$WATER"} --spill="$WORK/spill,16"
rm -f "$D/mapas/$NAME"*.bgm
"$B/bgmap-merge" "$D/mapas/$NAME.bgm" "$WORK/spill"/part-*.bgm
rm -rf "$WORK/spill"
echo "== faixas (turn:lanes)"
"$B/bglanes-build" "$IN" "$D/rotas/$NAME.bgl" ${BBOX:+"--bbox=$BBOX"}
echo "== limites de velocidade (maxspeed)"
"$B/bgspeed-build" "$IN" "$D/rotas/$NAME.bgk" ${BBOX:+"--bbox=$BBOX"}
echo "== alertas (semáforos, radares, lombadas, passagens de nível)"
"$B/bgalert-build" "$IN" "$D/alertas/$NAME.bga" ${BBOX:+"--bbox=$BBOX"}
echo "== busca"
"$B/bgsearch-build" "$IN" "$D/busca/$NAME.bgs" ${BBOX:+"--bbox=$BBOX"}
for p in car:carro moto:moto bike:bicicleta foot:ape; do
    echo "== rotas ${p#*:}"
    "$B/bgroute-build" "$IN" "$D/rotas/$NAME-${p#*:}.bgr" --profile "${p%%:*}"
done
echo "== rotas carro sem pedágio"
"$B/bgroute-build" "$IN" "$D/rotas/$NAME-carro-sem-pedagio.bgr" --profile car --avoid-toll
echo "== voz (Piper pt_BR-faber-medium)"
rm -rf "$D/voz/espeak-ng-data"
NOMES=""
if [ "${VOZ_NOMES:-0}" = 1 ] && [ -n "$BBOX" ]; then
    "$B/bgvoice-names" "$IN" "$WORK/nomes.txt" --bbox="$BBOX"
    NOMES="$WORK/nomes.txt"
fi
"$HERE/make-faber-voice.py" "$D/voz/faber.bgv" ${NOMES:+--nomes "$NOMES"}
(cd "$D" && find . -type f ! -name SHA256SUMS -print0 | sort -z | xargs -0 sha256sum > "$WORK/SHA256SUMS")
mv "$WORK/SHA256SUMS" "$D/SHA256SUMS"
du -sh "$D"/*
