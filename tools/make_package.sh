#!/usr/bin/env bash
# Prepara el .zip de una versión a partir de dist/: el mod, sus ajustes normales y
# las instrucciones. Es el mismo para todos los jugadores.
# Uso: tools/make_package.sh [carpeta_de_salida]
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
out="${1:-$root/dist}"
version="$(sed -nE 's/^project\(SunsetOnline VERSION ([0-9.]+).*/\1/p' "$root/CMakeLists.txt")"
name="SunsetOnline_${version}"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

# Pone un ajuste del .ini y falla si no existe, para no repartir uno equivocado.
set_option() {
  grep -q "^$1=" "$work/$name/SunsetOnline.ini" || { echo "Falta el ajuste $1" >&2; exit 1; }
  sed -i "s/^$1=[^\r]*/$1=$2/" "$work/$name/SunsetOnline.ini"
}

mkdir "$work/$name"
cp "$root"/dist/{XInput9_1_0.dll,SunsetOnline.dll,SunsetOnline.ini} "$root/THIRD-PARTY-NOTICES.md" "$work/$name/"
set_option lan_role 2  # Anfitrión o invitado se decide solo, según quién invita.
set_option chaos_squad 1
set_option carpeta_propia 0  # La carpeta aparte es solo para pruebas.

# BOM y saltos de línea de Windows, para que el Bloc de notas muestre bien los acentos.
for text in LEEME.txt README_EN.txt; do
  { printf '\xEF\xBB\xBF'; sed "s/@VERSION@/$version/g; s/\$/\r/" "$root/tools/package/$text"; } > "$work/$name/$text"
done
(cd "$work/$name" && sha256sum XInput9_1_0.dll SunsetOnline.dll SunsetOnline.ini > SHA256SUMS.txt)

rm -f "$out/$name.zip"
(cd "$work" && zip -qr "$name.zip" "$name")
cp "$work/$name.zip" "$out/$name.zip"
echo "$out/$name.zip"
