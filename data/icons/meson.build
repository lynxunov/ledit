# Application icons supplied by the project owner (gedit-obsidianite_dark),
# see data/icons/src/. 16-48 px: tools/icons/icon-sizes.py (1.3.1, D-ICON-4).
# Installed sizes as upstream gedit (16-48, 256) plus the scalable SVG: GTK 3
# decodes every installed size for the window icon at startup, and the 64,
# 128 and 512 px PNGs (kept in src/) cost about 2 % of startup (D-PERF-4).
#
# 1.3.0 (D-ICON-3): each logo has its own icon name, -dark (this one, for
# light desktops and windows) and -light; the launcher's name
# org.example.GeditObsidianite is a symbolic link per size, installed
# pointing at the dark logo and moved by install.sh and the application to
# the logo that suits the desktop's color scheme.
foreach size : ['16', '22', '24', '32', '48', '256']
  install_data(
    'org.example.GeditObsidianite-@0@x@0@.png'.format(size),
    rename: ['org.example.GeditObsidianite-dark.png'],
    install_dir: get_option('datadir') / 'icons/hicolor/@0@x@0@/apps'.format(size)
  )
  install_symlink('org.example.GeditObsidianite.png',
    pointing_to: 'org.example.GeditObsidianite-dark.png',
    install_dir: get_option('datadir') / 'icons/hicolor/@0@x@0@/apps'.format(size))
endforeach

install_data(
  'src/org.example.GeditObsidianite.svg',
  rename: ['org.example.GeditObsidianite-dark.svg'],
  install_dir: get_option('datadir') / 'icons/hicolor/scalable/apps'
)
install_symlink('org.example.GeditObsidianite.svg',
  pointing_to: 'org.example.GeditObsidianite-dark.svg',
  install_dir: get_option('datadir') / 'icons/hicolor/scalable/apps')

# The light logo (1.2.1, gedit-obsidianite_light from the owner) for dark
# windows: the SVG as supplied, the PNG sizes downscaled from the 1254 px
# raster in that SVG (the highest resolution supplied; D-ICON-2). Installed
# as its own icon name, chosen at run time (gedit_obs_theme_get_app_icon_name).
foreach size : ['16', '22', '24', '32', '48', '256']
  install_data(
    'org.example.GeditObsidianite-light-@0@x@0@.png'.format(size),
    rename: ['org.example.GeditObsidianite-light.png'],
    install_dir: get_option('datadir') / 'icons/hicolor/@0@x@0@/apps'.format(size)
  )
endforeach

install_data(
  'src/org.example.GeditObsidianite-light.svg',
  install_dir: get_option('datadir') / 'icons/hicolor/scalable/apps'
)

install_data(
  'org.example.GeditObsidianite-symbolic.svg',
  install_dir: get_option('datadir') / 'icons/hicolor/symbolic/apps'
)
