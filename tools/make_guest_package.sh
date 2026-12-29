#!/usr/bin/env bash
# Prepara el .zip para un invitado a partir de dist/: los mismos .dll, con los
# ajustes de quien se une (lan_role=5) y las instrucciones.
# Uso: tools/make_guest_package.sh [carpeta_de_salida]
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
out="${1:-$root/dist}"
version="$(sed -nE 's/^project\(SunsetOnline VERSION ([0-9.]+).*/\1/p' "$root/CMakeLists.txt")"
name="SunsetOnline_${version}_invitado"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

# Pone un ajuste del .ini y falla si no existe, para no repartir uno equivocado.
set_option() {
  grep -q "^$1=" "$work/$name/SunsetOnline.ini" || { echo "Falta el ajuste $1" >&2; exit 1; }
  sed -i "s/^$1=[^\r]*/$1=$2/" "$work/$name/SunsetOnline.ini"
}

mkdir "$work/$name"
cp "$root"/dist/{XInput9_1_0.dll,SunsetOnline.dll,SunsetOnline.ini} "$root/THIRD-PARTY-NOTICES.md" "$work/$name/"
set_option lan_role 5
set_option chaos_squad 1
set_option carpeta_propia 0  # La carpeta aparte es solo para pruebas.

# BOM y saltos de línea de Windows, para que el Bloc de notas muestre bien los acentos.
{ printf '\xEF\xBB\xBF'; sed "s/@VERSION@/$version/g; s/\$/\r/" "$root/tools/guest_package/LEEME.txt"; } > "$work/$name/LEEME.txt"
(cd "$work/$name" && sha256sum XInput9_1_0.dll SunsetOnline.dll SunsetOnline.ini > SHA256SUMS.txt)

rm -f "$out/$name.zip"
(cd "$work" && zip -qr "$name.zip" "$name")
cp "$work/$name.zip" "$out/$name.zip"
echo "$out/$name.zip"
