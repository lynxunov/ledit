subdir('actions-menus-toolbars')

amtk_public_headers = [
  'amtk.h',
  'amtk-init.h',
  'amtk-tree-view-scrolled-window-sizing.h',
]

amtk_public_c_files = [
  'amtk-init.c',
  'amtk-tree-view-scrolled-window-sizing.c',
]

install_headers(
  amtk_public_headers,
  install_dir: join_paths(
    get_option('includedir'),
    'libgedit-amtk-' + AMTK_API_VERSION,
    'amtk'
  )
)

amtk_static_lib = static_library(
  'libgedit-amtk-static',
  amtk_public_c_files,
  pic: true, # amtk_static_lib is potentially linked in a shared library.
  include_directories: ROOT_INCLUDE_DIR,
  dependencies: AMTK_DEPS,
  c_args: '-DAMTK_COMPILATION'
)

# For unit tests, to be able to test private functions.
AMTK_STATIC_DEP = declare_dependency(
  include_directories: ROOT_INCLUDE_DIR,
  link_with: [
    amtk_static_lib,
    ACTIONS_MENUS_TOOLBARS_STATIC_LIB,
  ],
  sources: ACTIONS_MENUS_TOOLBARS_ENUM_TYPES[1],
  dependencies: AMTK_DEPS
)

symbol_map = 'symbol.map'
amtk_lib_link_args = c_compiler.get_supported_link_arguments([
  '-Wl,--version-script,@0@/@1@'.format(meson.current_source_dir(), symbol_map),
])

amtk_lib = library(
  'gedit-amtk-@0@'.format(AMTK_API_VERSION),
  dependencies: AMTK_DEPS,
  link_args: amtk_lib_link_args,
  link_depends: symbol_map,
  # link_whole is not supported with MSVC, so we use extract_all_objects().
  objects: [
    amtk_static_lib.extract_all_objects(recursive: false),
    ACTIONS_MENUS_TOOLBARS_STATIC_LIB.extract_all_objects(recursive: false),
  ],
  soversion: 0,
  install: true
)

AMTK_LIB_DEP = declare_dependency(
  include_directories: ROOT_INCLUDE_DIR,
  link_with: amtk_lib,
  sources: ACTIONS_MENUS_TOOLBARS_ENUM_TYPES[1],
  dependencies: AMTK_DEPS
)

PKG_CONFIG.generate(amtk_lib,
  filebase: '@0@-@1@'.format(meson.project_name(), AMTK_API_VERSION),
  name: meson.project_name(),
  description: 'Gedit Technology - The Good Morning Toolkit',
  subdirs: '@0@-@1@'.format(meson.project_name(), AMTK_API_VERSION),
  libraries: AMTK_DEPS,
)

if get_option('gobject_introspection')
  GNOME.generate_gir(
    amtk_lib,
    export_packages: '@0@-@1@'.format(meson.project_name(), AMTK_API_VERSION),
    header: 'amtk/amtk.h',
    identifier_prefix: 'Amtk',
    include_directories: ROOT_INCLUDE_DIR,
    includes: ['Gtk-3.0'],
    install: true,
    namespace: 'Amtk',
    nsversion: AMTK_API_VERSION,
    sources: [
      amtk_public_headers,
      amtk_public_c_files,
      ACTIONS_MENUS_TOOLBARS_PUBLIC_HEADERS,
      ACTIONS_MENUS_TOOLBARS_PUBLIC_C_FILES,
      ACTIONS_MENUS_TOOLBARS_ENUM_TYPES,
    ],
    # Support for deps being built as subprojects:
    dependencies: AMTK_DEPS,
  )
endif
