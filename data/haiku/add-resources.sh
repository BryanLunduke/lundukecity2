#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Meson install script (Haiku): add the compiled resources to the installed
# binary, then let mimeset pick up its signature when running on Haiku.
#   add-resources.sh <xres> <bindir/exe relative to prefix> <rsrc>
set -e
exe="${MESON_INSTALL_DESTDIR_PREFIX}/$2"
"$1" -o "$exe" "$3"
if command -v mimeset >/dev/null 2>&1; then
	mimeset -f "$exe" || true
fi
