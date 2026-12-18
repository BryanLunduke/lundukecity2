#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Assemble a self-contained Haiku folder and zip for Lunduke City 2 (x86_64
# or riscv64), from a cross or native build and the sysroot it used.
#
#   packaging/haiku/package.sh BUILD_DIR SYSROOT OUT_DIR ARCH [BASE_LIBS]
#
# OUT_DIR/lunduke-city-2/
#   lunduke-city-2          the game, with its Haiku resources (icon, signature)
#   lib/                    every library it needs that is not part of the
#                           Haiku base system (Haiku's loader searches the
#                           app's own lib/ folder first)
#   etc/fonts/fonts.conf    fontconfig setup for the bundled fontconfig
#   share/lunduke-city-2/   game data, fonts, and the licence viewer's copies
#   share/licenses/         licences of everything shipped
# and OUT_DIR/lunduke-city-2-haiku-ARCH.zip
#
# BASE_LIBS is a file with one library name per line that the target system
# already has (libroot.so, libbe.so, ... from haiku.hpkg). Without it only
# the libraries below are left out. READELF, STRIP and XRES name the tools
# (the target's cross binutils and a Haiku build's xres).
set -eu
build=$(cd "$1" && pwd); sysroot=$(cd "$2" && pwd); out=$3; arch=$4; base=${5:-}
here=$(cd "$(dirname "$0")" && pwd); src=$(cd "$here/../.." && pwd)
readelf=${READELF:-$arch-unknown-haiku-readelf}
strip=${STRIP:-$arch-unknown-haiku-strip}
xres=${XRES:-xres}
name=lunduke-city-2
root=$out/$name
lib=$sysroot/boot/system/lib

rm -rf "$root"; mkdir -p "$root/lib" "$root/etc/fonts" "$root/share/$name" \
  "$root/share/licenses/$name"
cp "$build/src/$name" "$root/"
"$strip" --strip-unneeded "$root/$name"
# Strip drops nothing Haiku needs, but add the resources after it.
if [ -f "$build/src/$name.rsrc" ]; then
  "$xres" -o "$root/$name" "$build/src/$name.rsrc"
fi

# Library closure. The base system (and the GL that SDL opens) stays out.
is_base() {
  case $1 in libroot.so|libbe.so|libnetwork.so|libbnetapi.so|libgame.so|libmedia.so|\
    libdevice.so|libtranslation.so|libtextencoding.so|libtracker.so|libGL.so.1|\
    libEGL.so.1|libGLESv2.so.2|libvulkan.so.1) return 0 ;; esac
  [ -n "$base" ] && grep -qx "$1" "$base"
}
queue="$root/$name"
while [ -n "$queue" ]; do
  next=""
  for f in $queue; do
    for so in $("$readelf" -d "$f" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p'); do
      is_base "$so" && continue
      [ -e "$root/lib/$so" ] && continue
      if [ -e "$lib/$so" ]; then
        cp -L "$lib/$so" "$root/lib/$so"
        next="$next $root/lib/$so"
      else
        echo "package.sh: $so not found in $lib" >&2; exit 1
      fi
    done
  done
  queue=$next
done
for so in "$root"/lib/*; do "$strip" --strip-unneeded "$so"; done

cp -r "$src/third_party/micropolis-assets" "$root/share/$name/micropolis-assets"
for d in tool-icons special-tiles disaster-art; do
  mkdir -p "$root/share/$name/$d"; cp "$src/data/$d"/*.png "$root/share/$name/$d/"
done
mkdir -p "$root/share/$name/scenarios" "$root/share/$name/welcome" "$root/share/$name/fonts" \
  "$root/share/$name/licenses" "$root/share/$name/icons/hicolor/64x64/apps"
cp "$src"/data/scenarios/*.cty "$root/share/$name/scenarios/"
cp "$src/data/welcome/welcome-bg.png" "$root/share/$name/welcome/"
cp "$src/data/fonts/DejaVuSerif.ttf" "$src/data/fonts/DejaVuSerif-Bold.ttf" \
   "$src/data/fonts/LICENSE-DejaVu" "$root/share/$name/fonts/"
cp "$src/data/icons/hicolor/64x64/apps/lunduke-city.png" "$root/share/$name/icons/hicolor/64x64/apps/"
cp "$src/NOTICE" "$src/COPYING" "$root/share/$name/licenses/"
cp "$here/fonts.conf" "$root/etc/fonts/fonts.conf"

cp "$src/COPYING" "$src/NOTICE" "$src/README.md" "$src/data/fonts/LICENSE-DejaVu" "$root/share/licenses/$name/"
# Licences of the bundled libraries, when the sysroot builder left them there.
[ -d "$sysroot/licenses" ] && cp -r "$sysroot/licenses/." "$root/share/licenses/"

cat > "$root/README-haiku.txt" <<'TXT'
Lunduke City 2 for Haiku

Double-click lunduke-city-2 (or run ./lunduke-city-2 in Terminal). Keep the
folder together: the program finds its libraries in lib/, its game data in
share/lunduke-city-2/ and its fonts through etc/fonts/fonts.conf.

Settings, recent files, and crash-recovery saves go to
~/config/settings/lunduke-city-2. Cities are saved where you choose
(the default folder is ~/Documents/Lunduke City 2).
TXT

(
  cd "$out" && rm -f "$name-haiku-$arch.zip"
  if command -v zip >/dev/null 2>&1; then
    zip -qry9X "$name-haiku-$arch.zip" "$name"
  else
    python3 -m zipfile -c "$name-haiku-$arch.zip" "$name"
  fi
)
echo "packaged $root"
ls -l "$out/$name-haiku-$arch.zip"
