# SPDX-License-Identifier: GPL-2.0-or-later
# Build-time generation of the Obsidianite theme from theme/obsidianite.tokens.
python3 = find_program('python3')

theme_tokens = files('obsidianite.tokens')
theme_gen = files('gen.py')

obs_style_scheme = custom_target(
  'obsidianite-style-scheme',
  input: theme_tokens,
  output: 'obsidianite.xml',
  command: [python3, '-I', theme_gen, '--tokens', '@INPUT@', '--scheme', '@OUTPUT@'],
  install: true,
  install_dir: get_option('datadir') / 'gedit-obsidianite' / 'styles',
)

obs_theme_css = custom_target(
  'obsidianite-css',
  input: theme_tokens,
  output: 'obsidianite.css',
  command: [python3, '-I', theme_gen, '--tokens', '@INPUT@', '--css', '@OUTPUT@'],
)

obs_theme_css_hc = custom_target(
  'obsidianite-css-hc',
  input: theme_tokens,
  output: 'obsidianite-hc.css',
  command: [python3, '-I', theme_gen, '--tokens', '@INPUT@', '--css-hc', '@OUTPUT@'],
)

obs_md_palette_h = custom_target(
  'obsidianite-md-palette',
  input: theme_tokens,
  output: 'gedit-obs-md-palette.h',
  command: [python3, '-I', theme_gen, '--tokens', '@INPUT@', '--header', '@OUTPUT@'],
)

theme_build_dir = meson.current_build_dir()
