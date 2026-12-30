# SPDX-License-Identifier: GPL-2.0-or-later
# Unit and property tests (no display needed).
test_large_core = executable('test-large-core', 'test-large-core.c',
  dependencies: obs_core_dep)
test('obs-large-core', test_large_core,
  env: test_env, suite: ['obsidianite', 'lazy'], timeout: 1800, is_parallel: false)
# 1.6.0: the parallel indexer and search with more threads than cores
mt_env = environment()
mt_env.set('G_DEBUG', 'fatal-criticals')
mt_env.set('OBS_LARGE_THREADS', '5')
test('obs-large-core-mt', test_large_core,
  args: ['-p', '/large/index', '-p', '/large/search'],
  env: mt_env, suite: ['obsidianite', 'lazy'], timeout: 600, is_parallel: false)

test_md_live = executable('test-md-live', 'test-md-live.c',
  dependencies: obs_core_dep)
test('obs-md-live', test_md_live,
  env: test_env, suite: ['obsidianite', 'markdown'], timeout: 120)

test_save_name = executable('test-save-name', 'test-save-name.c',
  dependencies: obs_core_dep)
test('obs-save-name', test_save_name, env: test_env, suite: ['obsidianite'], timeout: 60)

detect_env = environment()
detect_env.set('OBS_DETECT_CORPUS', meson.current_source_dir() / 'detect-corpus')
test_detect = executable('test-detect', 'test-detect.c', dependencies: obs_core_dep)
test('obs-detect', test_detect, env: detect_env, suite: ['obsidianite'], timeout: 120)
test_reflow = executable('test-reflow', 'test-reflow.c', dependencies: obs_core_dep)
test('obs-reflow', test_reflow, env: detect_env, suite: ['obsidianite'], timeout: 120)

math_env = environment()
math_env.set('GEDIT_OBSIDIANITE_FONTS_DIR', meson.project_source_root() / 'data' / 'fonts')
test_math = executable('test-math', 'test-math.c',
  dependencies: [obs_math_dep, dependency('fontconfig'), libm_dep])
test('obs-math', test_math,
  env: math_env, suite: ['obsidianite', 'markdown'], timeout: 120)

# GUI tests: need a display (run with xvfb-run: meson test --suite gui).
gui_tests = [
  ['test-gui-md-live', 'gui-md-live'],
  ['test-gui-theme', 'gui-theme'],
  ['test-gui-large-view', 'gui-large-view'],
  ['test-gui-view', 'gui-view'],
  ['test-gui-fonts', 'gui-fonts'],
  ['test-gui-detect', 'gui-detect'],
]

test_schemas = custom_target('obsidianite-test-schemas',
  input: [gschema_file, gedit_enums_xml],
  output: 'gschemas.compiled',
  command: [find_program('sh'), files('compile-schemas.sh'), '@OUTDIR@', '@INPUT@'],
)

gui_env = environment()
gui_env.set('GSETTINGS_BACKEND', 'memory')
gui_env.set('GSETTINGS_SCHEMA_DIR', meson.current_build_dir())
gui_env.set('GEDIT_OBSIDIANITE_STYLES_DIR', theme_build_dir)
gui_env.set('NO_AT_BRIDGE', '1')
# clipboard text with non-ASCII characters (1.6.0 copy tests)
gui_env.set('LC_ALL', 'C.UTF-8')
gui_env.set('GEDIT_OBSIDIANITE_LANGS_DIR', meson.project_source_root() / 'data' / 'language-specs')
gui_env.set('GEDIT_OBSIDIANITE_FONTS_DIR', meson.project_source_root() / 'data' / 'fonts')
gui_env.set('OBS_TEST_ICON_SRC', meson.project_source_root() / 'data' / 'icons')

foreach t : gui_tests
  exe = executable(t[0], t[0] + '.c', test_schemas,
    dependencies: [libgedit_dep, obs_core_dep, dependency('fontconfig')],
    build_rpath: meson.project_build_root() / 'gedit')
  test(t[1], exe, env: gui_env, suite: ['gui'], timeout: 600, is_parallel: false)
endforeach

# T-SES-1 (1.7.0): the session across runs, with a keyring
test_session = executable('test-gui-session', 'test-gui-session.c', test_schemas,
  dependencies: [libgedit_dep, obs_core_dep, secret_dep],
  build_rpath: meson.project_build_root() / 'gedit')
test('gui-session', find_program('test-gui-session.sh'), args: [test_session],
  env: gui_env, suite: ['gui'], timeout: 300, is_parallel: false)

# T-LAZY-9 (1.7.1): long lines and the formatted copy, in a real GeditApp
test_long_lines = executable('test-gui-long-lines', 'test-gui-long-lines.c', test_schemas,
  dependencies: [libgedit_dep, obs_core_dep],
  build_rpath: meson.project_build_root() / 'gedit')
long_lines_env = gui_env
long_lines_env.set('XDG_DATA_HOME', meson.current_build_dir() / 'long-lines-home' / 'data')
long_lines_env.set('XDG_CONFIG_HOME', meson.current_build_dir() / 'long-lines-home' / 'config')
long_lines_env.set('XDG_STATE_HOME', meson.current_build_dir() / 'long-lines-home' / 'state')
long_lines_env.set('XDG_CACHE_HOME', meson.current_build_dir() / 'long-lines-home' / 'cache')
test('gui-long-lines', test_long_lines, env: long_lines_env, suite: ['gui'], timeout: 300, is_parallel: false)

# T-START-1 (1.7.3): start-up with every setting changed, one at a time, and
# every combination of the font sources with the settings of older versions
test_start = executable('test-gui-start', 'test-gui-start.c', test_schemas,
  dependencies: [libgedit_dep, obs_core_dep],
  build_rpath: meson.project_build_root() / 'gedit')
test('gui-start', test_start, env: long_lines_env, suite: ['gui'], timeout: 900, is_parallel: false)

# Gate D1 spike (not a test): chunked vs whole-document highlighting.
executable('spike-d1-highlight', 'spike-d1-highlight.c', dependencies: libgedit_dep)

# Driver of the large-document core for the scripted T-LAZY tests.
obs_large_cli = executable('obs-large-cli', 'obs-large-cli.c', dependencies: obs_core_dep)

# Editor benchmark (not a test): tests/perf/editor-bench.c, D-PERF-7
executable('editor-bench', '../perf/editor-bench.c',
  dependencies: [libgedit_dep, obs_core_dep, dependency('fontconfig')],
  build_rpath: meson.project_build_root() / 'gedit')

# Span dump of a Markdown file (development tool, not a test)
executable('md-dump', 'md-dump.c', dependencies: obs_core_dep)
