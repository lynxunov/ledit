#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 gedit-obsidianite contributors
# SPDX-License-Identifier: GPL-2.0-or-later
"""Build-time generator for the Obsidianite theme.

Reads theme/obsidianite.tokens and writes:
  --scheme  GtkSourceView style scheme XML (id "obsidianite")
  --css     GTK 3 CSS (compiled into the application GResource)
  --header  C header with the Markdown tag palettes
  --contrast  report of WCAG contrast ratios; exits 1 if a pair fails

Standard library only. Output is deterministic (no timestamps).
"""

import argparse
import re
import sys

LINE_RE = re.compile(r'^\s*([a-z_][a-z0-9_]*)\s*=\s*(#[0-9a-fA-F]{6}(?:[0-9a-fA-F]{2})?)\s*(?:#.*)?$')
SECTION_RE = re.compile(r'^\s*\[([a-z0-9-]+)\]\s*$')


def parse_tokens(path):
    sections = {}
    current = None
    with open(path, encoding='utf-8') as f:
        for n, raw in enumerate(f, 1):
            line = raw if LINE_RE.match(raw) else raw.split('#', 1)[0]
            if not line.strip():
                continue
            m = SECTION_RE.match(line)
            if m:
                current = sections.setdefault(m.group(1), {})
                continue
            m = LINE_RE.match(line)
            if not m or current is None:
                sys.exit(f'{path}:{n}: invalid line: {raw.rstrip()}')
            current[m.group(1)] = m.group(2).lower()
    for required in ('obsidianite', 'system-light', 'system-dark'):
        if required not in sections:
            sys.exit(f'{path}: missing section [{required}]')
    for sec in ('system-light', 'system-dark'):
        missing = [k for k in MD_KEYS if k not in sections[sec]]
        if missing:
            sys.exit(f'{path}: [{sec}] lacks {", ".join(missing)}')
    missing = [k for k in MD_KEYS if k not in sections['obsidianite']]
    if missing:
        sys.exit(f'{path}: [obsidianite] lacks {", ".join(missing)}')
    # high contrast: the Obsidianite tokens with its overrides
    hc = dict(sections['obsidianite'])
    for k, v in sections.get('high-contrast', {}).items():
        if k not in hc:
            sys.exit(f'{path}: [high-contrast] sets unknown {k}')
        hc[k] = v
    sections['high-contrast-full'] = hc
    return sections


MD_KEYS = [
    'md_text', 'md_h1', 'md_heading', 'md_heading_mark', 'md_heading_rule',
    'md_strong_a', 'md_strong_b', 'md_em', 'md_link', 'md_link_band',
    'md_wikilink_band', 'md_markup', 'md_code_fg', 'md_code_bg',
    'md_code_block_fg', 'md_code_block_bg', 'md_mark_fg', 'md_mark_bg',
    'md_tag_fg', 'md_tag_bg', 'md_quote', 'md_quote_border', 'md_quote_bg',
    'md_quote_rule', 'md_table_border', 'md_hr', 'md_hr_symbol', 'md_bullet',
    'md_number', 'md_guide', 'md_checkbox', 'md_checkbox_fill',
    'md_checkbox_tick', 'md_task_done', 'md_comment', 'md_caption',
    'md_rawhtml', 'md_blocked', 'md_prop_key', 'md_title', 'md_math',
    'md_math_cmd', 'md_bracket_1', 'md_bracket_2', 'md_bracket_3',
    'md_popup_bg', 'md_popup_border',
]


def css_color(hex_color):
    """#rrggbb as is; #rrggbbaa as rgba() (GTK does not read #rrggbbaa)."""
    if len(hex_color) == 7:
        return hex_color
    r, g, b, a = (int(hex_color[i:i + 2], 16) for i in (1, 3, 5, 7))
    return f'rgba({r},{g},{b},{a / 255:.3f})'


def opaque(hex_color):
    return hex_color[:7]


# ---- WCAG 2.x contrast ------------------------------------------------------

def _lin(c):
    c = c / 255.0
    return c / 12.92 if c <= 0.03928 else ((c + 0.055) / 1.055) ** 2.4


def luminance(hex_color):
    hex_color = opaque(hex_color)
    r, g, b = (int(hex_color[i:i + 2], 16) for i in (1, 3, 5))
    return 0.2126 * _lin(r) + 0.7152 * _lin(g) + 0.0722 * _lin(b)


def contrast(a, b):
    la, lb = luminance(a), luminance(b)
    hi, lo = max(la, lb), min(la, lb)
    return (hi + 0.05) / (lo + 0.05)


# (foreground token, background token, minimum ratio, description)
TEXT = 4.5
UI = 3.0
CONTRAST_PAIRS = [
    ('fg', 'bg', TEXT, 'window text'),
    ('ui_fg', 'bg_alt', TEXT, 'header bar / tab strip text'),
    ('ui_fg', 'bg_secondary', TEXT, 'button / menu text'),
    ('ui_fg_dim', 'bg_secondary', TEXT, 'status bar text'),
    ('fg', 'bg_secondary', TEXT, 'popover / side panel text'),
    ('ui_fg_dim', 'bg_alt', TEXT, 'inactive tab text'),
    ('fg', 'base', TEXT, 'editor text'),
    ('fg', 'current_line', TEXT, 'editor text on current line'),
    ('sel_fg', 'sel_bg', TEXT, 'selected text'),
    ('line_num_fg', 'line_num_bg', TEXT, 'line numbers'),
    # comments use the theme's own color (Dracula #6272a4): large-text level
    ('comment', 'md_code_block_bg', UI, 'comments in code blocks'),
    ('string', 'base', TEXT, 'strings'),
    ('keyword', 'base', TEXT, 'keywords'),
    ('type', 'base', TEXT, 'types'),
    ('constant', 'base', TEXT, 'constants'),
    ('function', 'base', TEXT, 'functions'),
    ('preproc', 'base', TEXT, 'preprocessor'),
    ('operator', 'base', TEXT, 'operators'),
    ('error_fg', 'error_bg', TEXT, 'errors'),
    ('note_fg', 'note_bg', TEXT, 'notes'),
    ('ui_fg', 'bar_warn_bg', TEXT, 'warning bar text'),
    ('ui_fg', 'bar_info_bg', TEXT, 'info / question bar text'),
    ('ui_fg', 'bar_error_bg', TEXT, 'error bar text'),
    ('ui_fg_dim', 'bg_secondary', TEXT, 'disabled button text'),
    ('search_fg', 'search_bg', TEXT, 'search matches'),
    ('bracket_fg', 'bracket_bg', TEXT, 'matching brackets'),
    ('md_text', 'base', TEXT, 'markdown text'),
    ('md_h1', 'base', TEXT, 'markdown heading 1'),
    ('md_heading', 'base', TEXT, 'markdown headings'),
    ('md_strong_a', 'base', TEXT, 'markdown strong (start)'),
    ('md_strong_b', 'base', TEXT, 'markdown strong (end)'),
    ('md_em', 'base', TEXT, 'markdown emphasis'),
    ('md_link', 'base', TEXT, 'markdown links'),
    ('md_code_fg', 'md_code_bg', TEXT, 'markdown inline code'),
    ('md_code_block_fg', 'md_code_block_bg', TEXT, 'markdown code blocks'),
    ('md_tag_fg', 'base', TEXT, 'markdown tags'),
    ('md_quote', 'base', TEXT, 'markdown quotes'),
    ('md_rawhtml', 'base', TEXT, 'markdown raw html'),
    ('md_blocked', 'base', TEXT, 'markdown blocked links'),
    ('md_caption', 'base', TEXT, 'markdown image captions'),
    ('md_task_done', 'base', UI, 'markdown completed tasks (struck through)'),
    ('md_comment', 'base', UI, 'markdown comments'),
    ('md_prop_key', 'base', TEXT, 'markdown property names'),
    ('accent_fg', 'accent', TEXT, 'suggested-action buttons'),
    ('fg', 'accent_dim', TEXT, 'info bar text'),
    ('fg', 'error_bg', TEXT, 'error bar text'),
    ('fg_dim', 'base', TEXT, 'large-view status text'),
    ('accent', 'bg_alt', UI, 'active tab indicator'),
    ('border_strong', 'base', UI, 'entry / button borders'),
    ('cursor', 'base', UI, 'text cursor'),
    ('md_bullet', 'base', UI, 'markdown bullets'),
    ('md_checkbox', 'base', UI, 'markdown checkboxes'),
]


def contrast_report(t):
    rows = []
    ok = True
    for fg, bg, minimum, desc in CONTRAST_PAIRS:
        r = contrast(t[fg], t[bg])
        passed = r >= minimum
        ok = ok and passed
        rows.append((desc, fg, t[fg], bg, t[bg], r, minimum, passed))
    return ok, rows


# ---- outputs ----------------------------------------------------------------

def style(name, fg=None, bg=None, **attrs):
    parts = [f'name="{name}"']
    if fg:
        parts.append(f'foreground="{fg}"')
    if bg:
        parts.append(f'background="{bg}"')
    for k, v in attrs.items():
        parts.append(f'{k.replace("_", "-")}="{v}"')
    return '  <style ' + ' '.join(parts) + '/>'


def gen_scheme(t):
    o = opaque
    s = [
        '<?xml version="1.0" encoding="UTF-8"?>',
        '<!-- Generated by theme/gen.py from theme/obsidianite.tokens. Do not edit. -->',
        '<style-scheme id="obsidianite" name="Obsidianite" kind="dark">',
        '  <description>Dark scheme of the Obsidianite theme for Obsidian.</description>',
        style('text', t['fg'], t['base']),
        style('selection', t['sel_fg'], t['sel_bg']),
        style('selection-unfocused', t['sel_fg'], t['accent_dim']),
        style('cursor', t['cursor']),
        style('secondary-cursor', t['fg_dim']),
        style('current-line', None, t['current_line']),
        style('line-numbers', t['line_num_fg'], t['line_num_bg']),
        style('current-line-number', t['accent'], t['current_line']),
        style('right-margin', t['right_margin'], t['bg_alt']),
        style('draw-spaces', t['space_fg']),
        style('background-pattern', None, t['bg_alt']),
        style('bracket-match', t['bracket_fg'], t['bracket_bg'], bold='true'),
        style('bracket-mismatch', t['error_fg'], t['error_bg'], underline='single'),
        style('search-match', t['search_fg'], t['search_bg']),
        style('def:comment', t['comment']),
        style('def:shebang', t['comment'], bold='true'),
        style('def:doc-comment-element', t['comment'], bold='true'),
        style('def:string', t['string']),
        style('def:special-char', t['operator']),
        style('def:keyword', t['keyword']),
        style('def:builtin', t['keyword']),
        style('def:type', t['type']),
        style('def:constant', t['constant']),
        style('def:boolean', t['constant']),
        style('def:number', t['number']),
        style('def:decimal', t['number']),
        style('def:base-n-integer', t['number']),
        style('def:floating-point', t['number']),
        style('def:complex', t['number']),
        style('def:character', t['string']),
        style('def:identifier', t['identifier']),
        style('def:function', t['function']),
        # Obsidian (CM6) shows calls of builtins as functions: print(), len()
        style('python:builtin-function', t['function']),
        # TypeScript (own language spec): names being defined and
        # parameters in blue, properties and types in yellow (as CM6)
        style('typescript:definition', t.get('variable', t['identifier'])),
        style('typescript:parameter', t.get('variable', t['identifier'])),
        style('typescript:property', t['function']),
        style('def:operator', t['operator']),
        style('def:statement', t['keyword']),
        style('def:preprocessor', t['preproc']),
        style('def:special-constant', t['constant']),
        style('def:emphasis', o(t['md_em']), None, italic='true'),
        style('def:strong-emphasis', o(t['md_strong_a']), None, bold='true'),
        style('def:heading', t['md_heading'], bold='true'),
        style('def:link-text', o(t['md_link'])),
        style('def:link-destination', t['line_num_fg'], underline='single'),
        style('def:inline-code', t['md_code_fg']),
        style('def:preformatted-section', t['md_code_block_fg']),
        style('def:list-marker', t['md_number'], bold='true'),
        style('def:error', t['error_fg'], t['error_bg'], bold='true'),
        style('def:warning', t['note_fg'], t['note_bg']),
        style('def:note', t['note_fg'], t['note_bg'], bold='true'),
        style('def:net-address', t['line_num_fg'], underline='single'),
        style('def:underlined', None, None, underline='single'),
        style('diff:added-line', t['function']),
        style('diff:removed-line', t['error_fg']),
        style('diff:changed-line', t['constant']),
        style('diff:location', t['operator']),
        '</style-scheme>',
        '',
    ]
    return '\n'.join(s)


def gen_css(t):
    v = {k: css_color(t[k]) for k in t}
    return f'''/* Generated by theme/gen.py from theme/obsidianite.tokens. Do not edit.
 * Applied on top of the dark Adwaita variant while the Obsidianite theme is on.
 */
window.background, dialog.background, .background {{ background-color: {v['bg']}; color: {v['ui_fg']}; }}
headerbar, .titlebar {{ background-image: none; background-color: {v['bg_alt']}; border-color: {v['border']}; color: {v['ui_fg']}; box-shadow: none; }}
headerbar .title {{ color: {v['ui_fg']}; }}
headerbar .subtitle {{ color: {v['ui_fg_dim']}; }}
notebook > header {{ background-color: {v['bg_alt']}; border-color: {v['border']}; }}
notebook > header tab {{ color: {v['ui_fg_dim']}; }}
notebook > header tab {{ background-color: transparent; }}
notebook > header tab:hover {{ background-color: {v['bg']}; color: {v['ui_fg']}; }}
notebook > header tab:checked {{ background-color: {v['bg']}; color: {v['ui_fg']}; box-shadow: inset 0 -2px {v['accent']}; }}
notebook > header.top > tabs > tab:checked {{ box-shadow: inset 0 -2px {v['accent']}; }}
notebook > stack:not(:only-child) {{ background-color: {v['base']}; }}
textview text, .view, iconview, treeview.view {{ background-color: {v['base']}; color: {v['fg']}; }}
textview text selection, .view:selected, treeview.view:selected, iconview:selected {{ background-color: {v['sel_bg']}; color: {v['sel_fg']}; }}
textview border {{ background-color: {v['line_num_bg']}; color: {v['line_num_fg']}; }}
paned > separator {{ background-color: {v['border']}; }}
statusbar, .gedit-bottom-panel-paned, .gedit-side-panel-paned {{ background-color: {v['bg_secondary']}; color: {v['ui_fg_dim']}; }}
statusbar label {{ color: {v['ui_fg_dim']}; }}
entry, spinbutton:not(.vertical) {{ background-color: {v['bg_secondary']}; color: {v['ui_fg']}; border-color: {v['border_strong']}; caret-color: {v['accent']}; }}
entry:focus {{ border-color: {v['accent']}; box-shadow: inset 0 0 0 1px {v['accent']}; }}
button {{ background-image: none; background-color: {v['bg_secondary']}; color: {v['ui_fg']}; border-color: {v['border_strong']}; }}
button:hover {{ background-color: {v['current_line']}; }}
button:checked, button:active {{ background-color: {v['accent_dim']}; color: {v['ui_fg']}; }}
button.suggested-action {{ background-color: {v['accent']}; color: {v['accent_fg']}; border-color: {v['accent']}; }}
button.flat, button.titlebutton, notebook > header tab button, .gedit-side-panel-paned button.flat, statusbar button {{ background-color: transparent; border-color: transparent; box-shadow: none; }}
button.flat:hover, button.titlebutton:hover, notebook > header tab button:hover, statusbar button:hover {{ background-color: {v['current_line']}; border-color: {v['border']}; }}
button.flat:checked, button.flat:active, button.titlebutton:active, notebook > header tab button:active, statusbar button:checked {{ background-color: {v['accent_dim']}; border-color: {v['accent_dim']}; }}
popover, popover.background, menu, .menu, .context-menu {{ background-color: {v['bg_secondary']}; color: {v['ui_fg']}; border-color: {v['border']}; }}
menuitem:hover, modelbutton.flat:hover, popover modelbutton:hover {{ background-color: {v['accent_dim']}; color: {v['ui_fg']}; }}
check, radio {{ background-image: none; background-color: {v['bg_secondary']}; border: 1px solid {v['border_strong']}; color: {v['fg']}; box-shadow: none; }}
check:checked, check:indeterminate, radio:checked, radio:indeterminate {{ background-color: {v['accent']}; border-color: {v['accent']}; color: {v['accent_fg']}; }}
check:disabled, radio:disabled {{ background-color: {v['bg']}; border-color: {v['border']}; }}
tooltip, tooltip.background {{ background-color: {v['bg_secondary']}; color: {v['ui_fg']}; border-color: {v['border']}; }}
list, listbox, list row {{ background-color: {v['bg']}; color: {v['ui_fg']}; }}
list row:selected {{ background-color: {v['sel_bg']}; color: {v['sel_fg']}; }}
infobar.info > revealer > box, infobar.info, infobar.question > revealer > box, infobar.question, infobar.other > revealer > box, infobar.other {{ background-color: {v['bar_info_bg']}; color: {v['ui_fg']}; }}
infobar.warning > revealer > box, infobar.warning {{ background-color: {v['bar_warn_bg']}; color: {v['ui_fg']}; box-shadow: inset 3px 0 {v['bar_warn_edge']}; }}
infobar.error > revealer > box, infobar.error {{ background-color: {v['bar_error_bg']}; color: {v['ui_fg']}; box-shadow: inset 3px 0 {v['error_fg']}; }}
infobar label, infobar.info label, infobar.question label, infobar.warning label, infobar.error label, infobar.other label {{ color: {v['ui_fg']}; }}
infobar image {{ color: {v['ui_fg']}; }}
infobar.warning image {{ color: {v['bar_warn_edge']}; }}
infobar.error image {{ color: {v['error_fg']}; }}
infobar button, infobar.info button, infobar.question button, infobar.warning button, infobar.error button, infobar.other button {{ background-image: none; background-color: {v['bg_secondary']}; color: {v['ui_fg']}; border-color: {v['border_strong']}; box-shadow: none; text-shadow: none; }}
infobar button label, infobar.info button label, infobar.question button label, infobar.warning button label, infobar.error button label, infobar.other button label {{ color: {v['ui_fg']}; text-shadow: none; }}
infobar button:hover, infobar.warning button:hover, infobar.error button:hover {{ background-color: {v['current_line']}; border-color: {v['accent']}; }}
infobar button:disabled label, infobar.warning button:disabled label {{ color: {v['ui_fg_dim']}; }}
scrollbar slider {{ background-color: {v['border_strong']}; }}
scrollbar {{ background-color: transparent; border-color: transparent; }}
.obsidianite-large-view {{ background-color: {v['base']}; color: {v['fg']}; }}
.obsidianite-large-view.gutter {{ background-color: {v['line_num_bg']}; color: {v['line_num_fg']}; }}
'''


def gen_header(sections):
    out = [
        '/* Generated by theme/gen.py from theme/obsidianite.tokens. Do not edit. */',
        '#ifndef GEDIT_OBS_MD_PALETTE_H',
        '#define GEDIT_OBS_MD_PALETTE_H',
        '',
        '/* Colors of the Markdown live preview, as strings for gdk_rgba_parse(). */',
        'typedef struct',
        '{',
    ]
    out += [f'\tconst char *{k};' for k in MD_KEYS]
    out += ['} GeditObsMdPalette;', '']
    for name, sec in (('obsidianite', 'obsidianite'),
                      ('obsidianite_hc', 'high-contrast-full'),
                      ('system_light', 'system-light'),
                      ('system_dark', 'system-dark')):
        vals = ',\n\t'.join(f'"{css_color(sections[sec][k])}"' for k in MD_KEYS)
        out.append(f'static const GeditObsMdPalette gedit_obs_md_palette_{name} = {{\n\t{vals}\n}};')
    t = sections['obsidianite']
    out += ['',
            f'#define GEDIT_OBS_COLOR_BASE "{t["base"]}"',
            f'#define GEDIT_OBS_COLOR_FG "{t["fg"]}"',
            f'#define GEDIT_OBS_COLOR_FG_HC "{sections["high-contrast-full"]["fg"]}"',
            f'#define GEDIT_OBS_COLOR_UI_FG "{t["ui_fg"]}"',
            f'#define GEDIT_OBS_COLOR_UI_FG_HC "{sections["high-contrast-full"]["ui_fg"]}"',
            f'#define GEDIT_OBS_COLOR_BG_SECONDARY "{t["bg_secondary"]}"',
            f'#define GEDIT_OBS_COLOR_ACCENT "{t["accent"]}"',
            f'#define GEDIT_OBS_COLOR_SEARCH_BG "{t["search_bg"]}"',
            f'#define GEDIT_OBS_COLOR_SEARCH_FG "{t["search_fg"]}"',
            '',
            '#endif',
            '']
    return '\n'.join(out)


def write(path, text):
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write(text)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--tokens', required=True)
    ap.add_argument('--scheme')
    ap.add_argument('--css')
    ap.add_argument('--css-hc')
    ap.add_argument('--header')
    ap.add_argument('--contrast', action='store_true')
    args = ap.parse_args()

    sections = parse_tokens(args.tokens)
    t = sections['obsidianite']

    if args.scheme:
        write(args.scheme, gen_scheme(t))
    if args.css:
        write(args.css, gen_css(t))
    if args.css_hc:
        write(args.css_hc, gen_css(sections['high-contrast-full']))
    if args.header:
        write(args.header, gen_header(sections))
    if args.contrast:
        ok = True
        for label, tt in (('', t), ('[high-contrast] ', sections['high-contrast-full'])):
            ok1, rows = contrast_report(tt)
            ok = ok and ok1
            for desc, fg, fgv, bg, bgv, r, minimum, passed in rows:
                print(f'{"PASS" if passed else "FAIL"} {r:5.2f}:1 (min {minimum}) {label}{desc}: {fg} {fgv} on {bg} {bgv}')
        # Markdown palettes of the native colors against the default Adwaita bases.
        for sec, base in (('system-light', '#ffffff'), ('system-dark', '#1e1e1e')):
            for k in ('md_text', 'md_heading', 'md_link', 'md_quote', 'md_rawhtml', 'md_blocked',
                      'md_caption', 'md_prop_key'):
                r = contrast(sections[sec][k], base)
                passed = r >= TEXT
                ok = ok and passed
                print(f'{"PASS" if passed else "FAIL"} {r:5.2f}:1 (min {TEXT}) [{sec}] {k} {sections[sec][k]} on {base}')
            r = contrast(sections[sec]['md_code_fg'], sections[sec]['md_code_bg'])
            ok = ok and r >= TEXT
            print(f'{"PASS" if r >= TEXT else "FAIL"} {r:5.2f}:1 (min {TEXT}) [{sec}] md_code_fg on md_code_bg')
        print('CONTRAST ' + ('PASS' if ok else 'FAIL'))
        return 0 if ok else 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
