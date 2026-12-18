project(
  'lunduke-city-2',
  'cpp',
  version: '2.0.0',
  default_options: ['cpp_std=c++17', 'warning_level=2'],
  meson_version: '>= 0.60',
)

# Package version shown in About and the desktop package. Side by side with
# the original Lunduke City package.
lunduke_package_version = '2.0.0'

sdl3_dep = dependency('sdl3', version: '>= 3.2.0')
# Plain cairo. The Steam Linux Runtime 3.0 (sniper) ships cairo and pango
# but not cairomm or sigc++.
cairo_dep = dependency('cairo')
pangocairo_dep = dependency('pangocairo')
thread_dep = dependency('threads')
lunduke_asset_dir = meson.project_source_root() / 'third_party' / 'micropolis-assets'

subdir('third_party/micropolis')
subdir('src')
subdir('tests')
subdir('tools')

# Freedesktop integration (menu entry, AppStream, MIME type, hicolor
# icons). Haiku has none of these; src/meson.build gives the binary its
# Haiku resources and a Deskbar entry instead.
if host_machine.system() != 'haiku'
  install_data(
    'data/lunduke-city-2.desktop',
    install_dir: get_option('datadir') / 'applications',
  )
  install_data(
    'data/com.lunduke.LundukeCity2.metainfo.xml',
    install_dir: get_option('datadir') / 'metainfo',
  )
  appstreamcli = find_program('appstreamcli', required: false)
  if appstreamcli.found()
    test(
      'metainfo',
      appstreamcli,
      args: ['validate', '--no-net', files('data/com.lunduke.LundukeCity2.metainfo.xml')],
    )
  endif
  install_data(
    'data/lunduke-city-2.xml',
    install_dir: get_option('datadir') / 'mime' / 'packages',
  )
  install_data(
    'data/lunduke-city.svg',
    rename: 'lunduke-city-2.svg',
    install_dir: get_option('datadir') / 'icons' / 'hicolor' / 'scalable' / 'apps',
  )
  foreach size : ['16', '32', '48', '64', '128', '256']
    install_data(
      'data/icons/hicolor/' + size + 'x' + size + '/apps/lunduke-city.png',
      rename: 'lunduke-city-2.png',
      install_dir: get_option('datadir') / 'icons' / 'hicolor' / (size + 'x' + size) / 'apps',
    )
  endforeach
endif
# About and the window icon load this exact path from the data directory
# (ui_data_file: share/lunduke-city-2/icons/hicolor/64x64/apps/lunduke-city.png).
# The hicolor installs above are renamed lunduke-city-2.png for Icon=.
install_data(
  'data/icons/hicolor/64x64/apps/lunduke-city.png',
  install_dir: get_option('datadir') / 'lunduke-city-2' / 'icons' / 'hicolor' / '64x64' / 'apps',
)
install_subdir(
  'third_party/micropolis-assets',
  install_dir: get_option('datadir') / 'lunduke-city-2',
)
install_data(
  [
    'data/tool-icons/bulldozer.png',
    'data/tool-icons/road.png',
    'data/tool-icons/rail.png',
    'data/tool-icons/wire.png',
    'data/tool-icons/park.png',
    'data/tool-icons/residential.png',
    'data/tool-icons/commercial.png',
    'data/tool-icons/industrial.png',
    'data/tool-icons/police.png',
    'data/tool-icons/fire.png',
    'data/tool-icons/stadium.png',
    'data/tool-icons/seaport.png',
    'data/tool-icons/coal.png',
    'data/tool-icons/nuclear.png',
    'data/tool-icons/airport.png',
    'data/tool-icons/special.png',
    'data/tool-icons/zoo.png',
    'data/tool-icons/bigpark.png',
    'data/tool-icons/library.png',
    'data/tool-icons/mayor.png',
    'data/tool-icons/casino.png',
    'data/tool-icons/amusement.png',
    'data/tool-icons/prison.png',
    'data/tool-icons/marina.png',
    'data/tool-icons/fountain.png',
    'data/tool-icons/datacenter.png',
    'data/tool-icons/micronuclear.png',
    'data/tool-icons/inspect.png',
  ],
  install_dir: get_option('datadir') / 'lunduke-city-2' / 'tool-icons',
)
install_data(
  [
    'data/special-tiles/zoo.png',
    'data/special-tiles/zoo-svga.png',
    'data/special-tiles/zoo-spooky.png',
    'data/special-tiles/big-park.png',
    'data/special-tiles/big-park-svga.png',
    'data/special-tiles/big-park-spooky.png',
    'data/special-tiles/library.png',
    'data/special-tiles/library-svga.png',
    'data/special-tiles/library-spooky.png',
    'data/special-tiles/mayor.png',
    'data/special-tiles/mayor-svga.png',
    'data/special-tiles/mayor-spooky.png',
    'data/special-tiles/casino.png',
    'data/special-tiles/casino-svga.png',
    'data/special-tiles/casino-spooky.png',
    'data/special-tiles/amusement.png',
    'data/special-tiles/amusement-svga.png',
    'data/special-tiles/amusement-spooky.png',
    'data/special-tiles/prison.png',
    'data/special-tiles/prison-svga.png',
    'data/special-tiles/prison-spooky.png',
    'data/special-tiles/marina.png',
    'data/special-tiles/marina-svga.png',
    'data/special-tiles/marina-spooky.png',
    'data/special-tiles/fountain.png',
    'data/special-tiles/fountain-svga.png',
    'data/special-tiles/fountain-spooky.png',
    'data/special-tiles/datacenter.png',
    'data/special-tiles/datacenter-svga.png',
    'data/special-tiles/datacenter-vacant.png',
    'data/special-tiles/datacenter-vacant-svga.png',
    'data/special-tiles/datacenter-glass.png',
    'data/special-tiles/micro-nuclear.png',
    'data/special-tiles/micro-nuclear-svga.png',
    'data/special-tiles/micro-nuclear-light.png',
    'data/special-tiles/churches.png',
    'data/special-tiles/churches-svga.png',
    'data/special-tiles/churches-spooky.png',
  ],
  install_dir: get_option('datadir') / 'lunduke-city-2' / 'special-tiles',
)
install_data(
  [
    'data/disaster-art/lion.png',
    'data/disaster-art/lion-svga.png',
    'data/disaster-art/barricade.png',
    'data/disaster-art/barricade-svga.png',
  ],
  install_dir: get_option('datadir') / 'lunduke-city-2' / 'disaster-art',
)
# City 2's own scenario maps (tools/seattle_map.cpp builds seattle.cty,
# tools/sf1962_map.cpp sanfrancisco1962.cty, tools/portland_map.cpp
# portland.cty, tools/sandiego_map.cpp sandiego.cty,
# tools/learn_map.cpp brookside.cty).
install_data(
  'data/scenarios/seattle.cty',
  'data/scenarios/sanfrancisco1962.cty',
  'data/scenarios/portland.cty',
  'data/scenarios/sandiego.cty',
  'data/scenarios/brookside.cty',
  install_dir: get_option('datadir') / 'lunduke-city-2' / 'scenarios',
)
install_data(
  'data/welcome/welcome-bg.png',
  install_dir: get_option('datadir') / 'lunduke-city-2' / 'welcome',
)
install_data(
  [
    'data/fonts/DejaVuSerif.ttf',
    'data/fonts/DejaVuSerif-Bold.ttf',
    'data/fonts/LICENSE-DejaVu',
  ],
  install_dir: get_option('datadir') / 'lunduke-city-2' / 'fonts',
)
install_data(
  'NOTICE',
  'COPYING',
  'data/fonts/LICENSE-DejaVu',
  install_dir: get_option('datadir') / 'doc' / 'lunduke-city-2',
)
# The in-game License viewer reads its own copy, so it still works where
# the system drops /usr/share/doc (minimal and container installs).
install_data(
  'NOTICE',
  'COPYING',
  install_dir: get_option('datadir') / 'lunduke-city-2' / 'licenses',
)

# Every test looks up tiles.png. The default setup points at the source
# tree so a build directory not named "build" still finds the assets.
# LeakSanitizer runs also load tests/lsan.supp (fontconfig / pango / Mesa).
lunduke_test_env = ['LUNDUKE_CITY_ASSETS=' + lunduke_asset_dir]
lunduke_sanitize = get_option('b_sanitize')
if lunduke_sanitize.contains('address') or lunduke_sanitize.contains('leak')
  lunduke_test_env += ['LSAN_OPTIONS=suppressions=' + meson.project_source_root() / 'tests' / 'lsan.supp']
endif
add_test_setup('default', env: lunduke_test_env, is_default: true)
