# Lunduke City 2 on Haiku

Lunduke City 2 is Bryan Lunduke's city builder (see [README.md](README.md)).
This branch adds a small Haiku port: it builds for Haiku x86_64 and for
Beacon, a Haiku-based system for RISC-V boards (riscv64). The game itself is
unchanged. The platform code sits behind `#ifdef __HAIKU__` or Meson
`host_machine.system() == 'haiku'` checks, so Linux and Windows builds are
not affected.

Licensing is unchanged: GPL-3.0-or-later together with the Electronic Arts
additional terms in [NOTICE](NOTICE). The port does not use the SimCity name
and is not affiliated with or endorsed by Electronic Arts.

## What the port changes

- **Paths.** Haiku has no XDG folders and no `/proc`. Settings, recent files
  and crash-recovery saves go to `~/config/settings/lunduke-city-2`
  (`find_directory(B_USER_SETTINGS_DIRECTORY)`). The executable's folder
  comes from the team's `B_APP_IMAGE`, so a relocatable folder finds its
  `share/lunduke-city-2` data.
- **Fonts.** Pango uses fontconfig. When the folder has its own
  `etc/fonts/fonts.conf` (the self-contained zips do), the game points
  fontconfig at it. That config uses the Haiku font folders: DejaVu Sans if it
  is installed, otherwise Noto Sans, which every Haiku has. The year-review
  titles still use the DejaVu Serif files shipped in `data/fonts`.
- **File dialogs.** Load and Save use SDL3's Haiku file panel; the in-window
  list still works as before.
- **Meson.** Haiku does not get the freedesktop files (.desktop, AppStream,
  MIME XML, hicolor icons). Instead the binary gets Haiku resources from
  `data/haiku/` (signature `application/x-vnd.lunduke-city-2`, version, the
  `.cty` file type, and the game's 32×32 and 16×16 icons converted to Haiku's
  palette by `tools/haiku_icon_rdef.py`), and a Deskbar *Applications* entry
  is installed.

## Build on Haiku x86_64

```sh
pkgman install gcc haiku_devel meson ninja pkgconfig \
  libsdl3_devel cairo_devel pango_devel libpng16_devel
meson setup build --prefix=/boot/system --datadir=data --buildtype=release
meson compile -C build
./build/src/lunduke-city-2
```

`meson install -C build` installs into the prefix, adds the resources with
`rc`/`xres`, and runs `mimeset` on the binary.

## Cross-build from Linux (x86_64 and Beacon riscv64)

`cross/haiku-x86_64.txt` and `cross/haiku-riscv64.txt` are Meson cross files
for a Haiku cross toolchain (a Haiku build's `cross-tools-<arch>`) and a
sysroot made by extracting `haiku_devel` and the HaikuPorts runtime and
`_devel` packages (libsdl3, cairo, pango and their dependencies) under
`<sysroot>/boot/system`. HaikuPorts `.pc` files point at
`/packages/<name>/.self/...`, so the sysroot also needs
`<sysroot>/packages/<name>/.self` symlinks to `../../boot/system`. Set the
paths in the cross file's `[constants]` (or a second `--cross-file`), then:

```sh
meson setup build-rv --cross-file cross/haiku-riscv64.txt \
  --prefix=/boot/system --datadir=data --buildtype=release
meson compile -C build-rv
```

For riscv64, HaikuPorts has no `libsdl3` yet, so SDL 3.4 is built from source
(its Haiku backend is upstream) into the same sysroot. The HaikuPorts riscv64
`fontconfig` currently needs a `libxml2.so.2` that the repository no longer
has, so the riscv64 zip carries a fontconfig 2.18.2 built with the expat
backend instead.

`packaging/haiku/package.sh BUILD_DIR SYSROOT OUT_DIR ARCH [BASE_LIBS]`
makes a self-contained folder and zip:

```
lunduke-city-2/
  lunduke-city-2          the game (double-click it)
  lib/                    libraries that are not part of the base system;
                          Haiku's loader looks in the app's own lib/ first
  etc/fonts/fonts.conf    fontconfig setup for the bundled fontconfig
  share/lunduke-city-2/   game data, fonts, licence viewer copies
  share/licenses/         licences of everything in lib/
```

A zip made on Linux has no Haiku file attributes, so Tracker shows a generic
icon until `mimeset -f lunduke-city-2` is run once (the icon is in the
binary's resources; Deskbar shows it either way). Zipping the folder on Haiku
after `mimeset` keeps the attributes; the published zips were made that way.

## Tested

Haiku x86_64 (hrev60625, QEMU, 1280×800), from the self-contained zip:

- the headless self-checks (`LUNDUKE_CITY2_SMOKE=1` and
  `LUNDUKE_CITY2_UI_TEST=1` with the dummy SDL drivers) pass;
- by hand: new city, roads, zones, power, the simulation running, Save
  through the Haiku file panel, Load of that file, the scenarios, menus,
  About and licences, Quit; settings land in
  `~/config/settings/lunduke-city-2`; menus and dialogs have all their glyphs.

Beacon riscv64 (Orange Pi RV, 1920×1080), from the self-contained zip:

- the same headless self-checks pass;
- the game runs at the board's resolution with glyphs, loads a saved city,
  starts a new city, places roads, zones and a power plant, and runs the
  simulation; the SDL audio device opens on the board's sound card.

## Not tested yet

- A native build on Haiku (the zips above were cross-built from Linux; the
  native commands are the standard HaikuPorts ones).
- Hearing the sound effects (the VM has no sound card; on the board the audio
  stream opens, but nobody listened).
- Gamepads, touch, and fullscreen on Haiku.
- `meson install` on Haiku and the Deskbar entry it creates.
- The `meson test` suite on Haiku.
