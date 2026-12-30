/* SPDX-FileCopyrightText: 2026 ledit contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * 1.7.0 (D-FONT-2): the fonts of the editor, the Markdown preview and the
 * interface. Each is a font of its own ("custom"), the system's font, or
 * follows another of the three; a chain that leads back to itself falls back
 * to the option's default font.
 */

#ifndef GEDIT_OBS_FONTS_H
#define GEDIT_OBS_FONTS_H

#include <gio/gio.h>
#include <pango/pango.h>

G_BEGIN_DECLS

typedef enum
{
	GEDIT_OBS_FONT_EDITOR,
	GEDIT_OBS_FONT_MARKDOWN,
	GEDIT_OBS_FONT_INTERFACE,
	GEDIT_OBS_N_FONTS
} GeditObsFontOption;

/* Values of the *-font-source keys. */
#define GEDIT_OBS_FONT_SOURCE_CUSTOM    "custom"
#define GEDIT_OBS_FONT_SOURCE_SYSTEM    "system"
#define GEDIT_OBS_FONT_SOURCE_EDITOR    "editor"
#define GEDIT_OBS_FONT_SOURCE_MARKDOWN  "markdown"
#define GEDIT_OBS_FONT_SOURCE_INTERFACE "interface"

#define GEDIT_TYPE_OBS_FONTS (gedit_obs_fonts_get_type ())
G_DECLARE_FINAL_TYPE (GeditObsFonts, gedit_obs_fonts, GEDIT, OBS_FONTS, GObject)

/* The singleton; ::changed is emitted when a resolved font changes. */
GeditObsFonts *gedit_obs_fonts_get_default            (void);

/* Adds the bundled text fonts to this process (JetBrains Mono, Lexend, Fira
 * Code, Roboto, Roboto Slab, Rubik); the KaTeX fonts come with the first
 * formula (gedit_obs_fonts_load_math). */
void           gedit_obs_fonts_load_text_fonts        (void);
void           gedit_obs_fonts_load_math              (void);

/* The resolved font of @option as a Pango font description string; for the
 * system's font, the desktop's (monospace for the editor). Free with g_free. */
gchar         *gedit_obs_fonts_get_font               (GeditObsFontOption option);
/* TRUE if @option resolves to the system's font through its chain. */
gboolean       gedit_obs_fonts_is_system              (GeditObsFontOption option);
/* TRUE if the chain of @option reaches @target (cycles excluded). */
gboolean       gedit_obs_fonts_follows                (GeditObsFontOption option,
                                                       GeditObsFontOption target);
/* TRUE if @option may follow @target (no cycle would arise). */
gboolean       gedit_obs_fonts_can_follow             (GeditObsFontOption option,
                                                       GeditObsFontOption target);

/* The family for code in Markdown: the editor font's family if it is
 * monospaced, else "Monospace". */
const gchar   *gedit_obs_fonts_get_code_family        (void);

/* A memory-backed copy of the editor schema's use-default-font and
 * editor-font keys holding the resolved editor font, for Tepl. */
GSettings     *gedit_obs_fonts_get_editor_font_settings (void);

/* The effective source of @option ("custom", "system" or the name of the
 * option it follows), keys of earlier versions included. */
const gchar   *gedit_obs_fonts_get_source             (GeditObsFontOption option);
/* The font @option would have with @source (for the preferences' rows). */
gchar         *gedit_obs_fonts_font_for_source        (GeditObsFontOption option,
                                                       const gchar       *source);
/* The option of a source name, or -1 for "custom" and "system". */
gint           gedit_obs_fonts_option_from_name       (const gchar       *name);

/* The keys of an option (for the preferences). */
const gchar   *gedit_obs_fonts_source_key             (GeditObsFontOption option);

G_END_DECLS

#endif /* GEDIT_OBS_FONTS_H */
