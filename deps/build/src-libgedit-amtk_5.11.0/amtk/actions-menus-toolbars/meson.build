ACTIONS_MENUS_TOOLBARS_PUBLIC_HEADERS = files(
  'amtk-actions-menus-toolbars.h',
  'amtk-action-info-central-store.h',
  'amtk-action-info.h',
  'amtk-action-info-store.h',
  'amtk-action-map.h',
  'amtk-application-window.h',
  'amtk-factory.h',
  'amtk-gmenu.h',
  'amtk-menu-item.h',
  'amtk-menu-shell.h',
  'amtk-shortcuts.h',
  'amtk-utils.h',
)

ACTIONS_MENUS_TOOLBARS_PUBLIC_C_FILES = files(
  'amtk-action-info.c',
  'amtk-action-info-central-store.c',
  'amtk-action-info-store.c',
  'amtk-action-map.c',
  'amtk-application-window.c',
  'amtk-factory.c',
  'amtk-gmenu.c',
  'amtk-menu-item.c',
  'amtk-menu-shell.c',
  'amtk-shortcuts.c',
  'amtk-utils.c',
)

actions_menus_toolbars_headers_install_dir = join_paths(
  get_option('includedir'),
  'libgedit-amtk-' + AMTK_API_VERSION,
  'amtk',
  'actions-menus-toolbars'
)

install_headers(
  ACTIONS_MENUS_TOOLBARS_PUBLIC_HEADERS,
  install_dir: actions_menus_toolbars_headers_install_dir,
)

ACTIONS_MENUS_TOOLBARS_ENUM_TYPES = GNOME.mkenums_simple(
  'amtk-actions-menus-toolbars-enum-types',
  decorator: 'G_MODULE_EXPORT',
  header_prefix: '#include <gmodule.h>',
  sources: ACTIONS_MENUS_TOOLBARS_PUBLIC_HEADERS,
  install_header: true,
  install_dir: actions_menus_toolbars_headers_install_dir,
)

ACTIONS_MENUS_TOOLBARS_STATIC_LIB = static_library(
  'actions-menus-toolbars-static',
  [ACTIONS_MENUS_TOOLBARS_PUBLIC_HEADERS,
   ACTIONS_MENUS_TOOLBARS_PUBLIC_C_FILES,
   ACTIONS_MENUS_TOOLBARS_ENUM_TYPES],
  pic: true, # this static lib is potentially linked in a shared library.
  include_directories: ROOT_INCLUDE_DIR,
  dependencies: AMTK_DEPS,
  c_args: '-DAMTK_COMPILATION',
)
