#!/bin/sh
# Build lunduke-city-2_2.0.0-1_amd64.deb into packaging/debs/ (repo-local).
# Does NOT seed lcos-live-07 (Phil seeds by hand into packages.chroot).
# meson install ships Icon=lunduke-city-2 into hicolor (SVG plus 16/32/48/64/128/256).
# About loads share/lunduke-city-2/icons/hicolor/64x64/apps/lunduke-city.png.
set -eu

ROOT="$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)"
# Upstream identity (meson, --version, AppStream) stays 2.0.0.
# The Debian package is the non-native revision 2.0.0-1.
UPSTREAM_VERSION="2.0.0"
DEB_VERSION="${UPSTREAM_VERSION}-1"
PKGNAME="lunduke-city-2_${DEB_VERSION}_amd64"
BUILD="$ROOT/build-deb"
DEST="$ROOT/packaging/src/lunduke-city-2"
DEB_DIR="$ROOT/packaging/debs"

meson_version=$(sed -n "s/^[[:space:]]*version: '\\([^']*\\)'.*/\\1/p" "$ROOT/meson.build" | head -n 1)
package_version=$(sed -n "s/^lunduke_package_version = '\\([^']*\\)'/\\1/p" "$ROOT/meson.build")
changelog_version=$(sed -n '1s/^lunduke-city-2 (\([^)]*\)).*/\1/p' "$ROOT/debian/changelog")
metainfo_version=$(sed -n 's/.*<release version="\([^"]*\)".*/\1/p' "$ROOT/data/com.lunduke.LundukeCity2.metainfo.xml" | head -n 1)
if [ "$meson_version" != "$UPSTREAM_VERSION" ] \
    || [ "$package_version" != "$UPSTREAM_VERSION" ] \
    || [ "$changelog_version" != "$DEB_VERSION" ] \
    || [ "$metainfo_version" != "$UPSTREAM_VERSION" ]; then
    echo "version mismatch: meson project ${meson_version:-missing}, --version ${package_version:-missing} (want ${UPSTREAM_VERSION}); changelog ${changelog_version:-missing} (want ${DEB_VERSION}); metainfo ${metainfo_version:-missing} (want ${UPSTREAM_VERSION})" >&2
    exit 1
fi

# GUI tests fail when DISPLAY is unset. Give the build its own server
# instead of depending on whoever launched the script. xvfb and xauth are
# build tools only; the binary package does not depend on them.
if [ -z "${DISPLAY:-}" ]; then
    exec xvfb-run -a "$0" "$@"
fi

cd "$ROOT"

rm -rf "$BUILD"
meson setup "$BUILD" --prefix=/usr --buildtype=release -Dstrip=true
meson compile -C "$BUILD"
meson test -C "$BUILD"

rm -rf "$DEST"
meson install -C "$BUILD" --destdir "$DEST"

# NOTICE is the DEP-5 copyright (GPL-3.0-or-later and the Electronic Arts
# additional terms). The installed copyright file keeps that text and
# points at /usr/share/common-licenses/GPL-3 instead of embedding the GPL.
# Lintian errors with copyright-not-using-common-license-for-gpl (formerly
# copyright-should-refer-to-common-license-file-for-gpl) when the copyright
# file names the GPL and does not mention common-licenses, and flags a
# shipped COPYING as extra-license-file. COPYING is byte-identical to
# GPL-3, so the doc directory does not keep a second copy. The in-game
# License viewer still opens share/lunduke-city-2/licenses/COPYING; that
# path is a symlink to the Debian file.
mkdir -p "$DEST/usr/share/doc/lunduke-city-2" \
    "$DEST/usr/share/lunduke-city-2/licenses"
cp -a "$ROOT/NOTICE" "$DEST/usr/share/doc/lunduke-city-2/NOTICE"
awk '
  /The complete text is in the file COPYING\./ {
    print " On Debian systems, the complete text of the GNU General Public"
    print " License version 3 can be found in /usr/share/common-licenses/GPL-3."
    next
  }
  { print }
' "$ROOT/NOTICE" > "$DEST/usr/share/doc/lunduke-city-2/copyright"
if ! grep -q '/usr/share/common-licenses/GPL-3' "$DEST/usr/share/doc/lunduke-city-2/copyright"; then
    echo "copyright file does not reference /usr/share/common-licenses/GPL-3" >&2
    exit 1
fi
rm -f "$DEST/usr/share/doc/lunduke-city-2/COPYING"
# Relative, same top-level directory (/usr). An absolute link is
# absolute-symlink-in-top-level-folder.
ln -sfn ../../common-licenses/GPL-3 \
    "$DEST/usr/share/lunduke-city-2/licenses/COPYING"
gzip -9n -c "$ROOT/debian/changelog" \
    > "$DEST/usr/share/doc/lunduke-city-2/changelog.Debian.gz"
chmod 0644 "$DEST/usr/share/doc/lunduke-city-2/NOTICE" \
    "$DEST/usr/share/doc/lunduke-city-2/copyright" \
    "$DEST/usr/share/doc/lunduke-city-2/changelog.Debian.gz"

about_icon="$DEST/usr/share/lunduke-city-2/icons/hicolor/64x64/apps/lunduke-city.png"
if [ ! -f "$about_icon" ]; then
    echo "About icon missing from the package: $about_icon" >&2
    exit 1
fi

mkdir -p "$DEST/debian"
cp "$ROOT/debian/control" "$DEST/debian/control"

SHLIBS="$(
  cd "$DEST"
  dpkg-shlibdeps --ignore-missing-info -O \
    -e usr/bin/lunduke-city-2
)"
SHLIBS_DEPS="${SHLIBS#shlibs:Depends=}"

SIZE="$(du -sk "$DEST/usr" | awk '{print $1}')"

mkdir -p "$DEST/DEBIAN"
cat > "$DEST/DEBIAN/control" << CTRL
Package: lunduke-city-2
Version: ${DEB_VERSION}
Section: games
Priority: optional
Architecture: amd64
Installed-Size: ${SIZE}
Maintainer: LCOS <lcos@lunduke.com>
Homepage: https://lunduke.com
Depends: ${SHLIBS_DEPS}, desktop-file-utils, gtk-update-icon-cache, shared-mime-info
Description: Lunduke City 2, an SDL3 city-builder for LCOS
 Windowed city-building game for the Lunduke Computer Operating System.
 SDL3 menus and dialogs, gamepad and touch, beside the original Lunduke City.
 GPL-3.0-or-later with Electronic Arts additional terms; see NOTICE.
CTRL

cat > "$DEST/DEBIAN/postinst" << 'POST'
#!/bin/sh
set -e
if [ "$1" = "configure" ]; then
  if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database -q /usr/share/applications >/dev/null 2>&1 || true
  fi
  if command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -q /usr/share/icons/hicolor >/dev/null 2>&1 || true
  fi
  # application/x-lunduke-city-2 is installed under /usr/share/mime/packages.
  # shared-mime-info's dpkg trigger runs update-mime-database. Do not call
  # it here. DEBIAN/triggers activates that interest explicitly, which is
  # what dh_installmime records for a MIME package.
fi
exit 0
POST
chmod 0755 "$DEST/DEBIAN/postinst"

cp "$ROOT/debian/lunduke-city-2.triggers" "$DEST/DEBIAN/triggers"

(
  cd "$DEST"
  find usr -type f -print0 | sort -z | xargs -0 md5sum > DEBIAN/md5sums
)

rm -rf "$DEST/debian"

mkdir -p "$DEB_DIR"
fakeroot dpkg-deb --root-owner-group --build "$DEST" "$DEB_DIR/${PKGNAME}.deb"

echo "built $DEB_DIR/${PKGNAME}.deb"
