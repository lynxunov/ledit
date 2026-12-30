/* SPDX-FileCopyrightText: 2026 ledit contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * T-FONT-2 (1.7.0): the font options (editor, Markdown, interface).
 * - the bundled fonts are available without installation;
 * - defaults: JetBrains Mono, Lexend, Rubik; Tepl gets the editor font;
 * - following another option, chains, cycles (the default applies),
 *   can_follow refuses cycles, legacy keys of 1.6.0;
 * - the interface font becomes gtk-font-name and "system" gives it back;
 * - code in Markdown: the editor font if monospaced, else "Monospace".
 */

#include <gtk/gtk.h>
#include <string.h>
#include <pango/pangocairo.h>
#include "gedit-obs-fonts.h"
#include "gedit-obs-settings.h"

static gint fails = 0;

#define CHECK(cond, ...) G_STMT_START { if (!(cond)) { g_printerr ("FAIL: " __VA_ARGS__); g_printerr ("\n"); fails++; } } G_STMT_END

static gboolean
has_family (const gchar *name)
{
	PangoFontFamily **fam = NULL;
	gint n = 0;
	gint i;
	gboolean found = FALSE;

	pango_font_map_list_families (pango_cairo_font_map_get_default (), &fam, &n);
	for (i = 0; i < n; i++)
	{
		found |= g_ascii_strcasecmp (pango_font_family_get_name (fam[i]), name) == 0;
	}
	g_free (fam);
	return found;
}

static void
check_font (GeditObsFontOption o,
            const gchar *want,
            const gchar *what)
{
	gchar *f = gedit_obs_fonts_get_font (o);

	CHECK (g_strcmp0 (f, want) == 0, "%s: got '%s', want '%s'", what, f, want);
	g_free (f);
}

int
main (int argc, char **argv)
{
	GSettings *obs;
	GSettings *editor;
	GSettings *tepl;
	gchar *s;
	gchar *ui;
	static const gchar *const bundled[] = {
		"JetBrains Mono", "Lexend", "Fira Code", "Roboto", "Roboto Slab", "Rubik",
	};
	gsize i;

	gtk_init (&argc, &argv);
	obs = g_settings_new (GEDIT_OBS_SCHEMA);
	editor = g_settings_new ("org.example.GeditObsidianite.preferences.editor");

	(void) gedit_obs_fonts_get_default ();
	for (i = 0; i < G_N_ELEMENTS (bundled); i++)
	{
		CHECK (has_family (bundled[i]), "bundled font %s not available", bundled[i]);
	}

	/* defaults */
	check_font (GEDIT_OBS_FONT_EDITOR, "JetBrains Mono 11", "default editor");
	check_font (GEDIT_OBS_FONT_MARKDOWN, "Lexend 13.5", "default markdown");
	check_font (GEDIT_OBS_FONT_INTERFACE, "Rubik 10.5", "default interface");
	tepl = gedit_obs_fonts_get_editor_font_settings ();
	s = g_settings_get_string (tepl, "editor-font");
	CHECK (g_strcmp0 (s, "JetBrains Mono 11") == 0 && !g_settings_get_boolean (tepl, "use-default-font"),
	       "Tepl gets '%s'", s);
	g_free (s);
	g_object_get (gtk_settings_get_default (), "gtk-font-name", &ui, NULL);
	CHECK (g_strcmp0 (ui, "Rubik 10.5") == 0, "gtk-font-name is '%s'", ui);
	g_free (ui);
	CHECK (g_strcmp0 (gedit_obs_fonts_get_code_family (), "JetBrains Mono") == 0,
	       "code family '%s'", gedit_obs_fonts_get_code_family ());

	/* legacy keys (1.6.0): use-default-font true, markdown-font-custom false */
	g_settings_set_boolean (editor, "use-default-font", TRUE);
	g_settings_set_boolean (obs, GEDIT_OBS_KEY_MARKDOWN_FONT_CUSTOM, FALSE);
	CHECK (g_strcmp0 (gedit_obs_fonts_get_source (GEDIT_OBS_FONT_EDITOR), "system") == 0, "legacy system");
	CHECK (g_strcmp0 (gedit_obs_fonts_get_source (GEDIT_OBS_FONT_MARKDOWN), "editor") == 0, "legacy editor");
	CHECK (gedit_obs_fonts_is_system (GEDIT_OBS_FONT_MARKDOWN), "markdown follows the system monospace");
	CHECK (g_settings_get_boolean (tepl, "use-default-font"), "Tepl: use the default font");
	g_settings_reset (editor, "use-default-font");
	g_settings_reset (obs, GEDIT_OBS_KEY_MARKDOWN_FONT_CUSTOM);

	/* following, and a chain */
	g_settings_set_string (obs, GEDIT_OBS_KEY_INTERFACE_FONT, "Roboto 10");
	g_settings_set_string (obs, GEDIT_OBS_KEY_MARKDOWN_FONT_SOURCE, "interface");
	g_settings_set_string (obs, GEDIT_OBS_KEY_EDITOR_FONT_SOURCE, "markdown");
	check_font (GEDIT_OBS_FONT_MARKDOWN, "Roboto 10", "markdown = interface");
	check_font (GEDIT_OBS_FONT_EDITOR, "Roboto 10", "editor = markdown = interface");
	CHECK (gedit_obs_fonts_follows (GEDIT_OBS_FONT_EDITOR, GEDIT_OBS_FONT_INTERFACE), "chain");
	CHECK (!gedit_obs_fonts_can_follow (GEDIT_OBS_FONT_INTERFACE, GEDIT_OBS_FONT_EDITOR), "cycle refused");
	CHECK (!gedit_obs_fonts_can_follow (GEDIT_OBS_FONT_INTERFACE, GEDIT_OBS_FONT_MARKDOWN), "cycle refused 2");
	CHECK (!gedit_obs_fonts_can_follow (GEDIT_OBS_FONT_EDITOR, GEDIT_OBS_FONT_EDITOR), "self refused");
	s = g_settings_get_string (tepl, "editor-font");
	CHECK (g_strcmp0 (s, "Roboto 10") == 0, "Tepl follows: '%s'", s);
	g_free (s);
	CHECK (g_strcmp0 (gedit_obs_fonts_get_code_family (), "Monospace") == 0,
	       "Roboto is not monospaced: code family '%s'", gedit_obs_fonts_get_code_family ());

	/* a cycle written straight into the settings: each option's default */
	g_settings_set_string (obs, GEDIT_OBS_KEY_INTERFACE_FONT_SOURCE, "editor");
	check_font (GEDIT_OBS_FONT_EDITOR, "JetBrains Mono 11", "cycle → editor default");
	check_font (GEDIT_OBS_FONT_MARKDOWN, "Lexend 13.5", "cycle → markdown default");
	check_font (GEDIT_OBS_FONT_INTERFACE, "Rubik 10.5", "cycle → interface default");

	/* the interface font from the system: ledit's override is taken back */
	g_settings_reset (obs, GEDIT_OBS_KEY_EDITOR_FONT_SOURCE);
	g_settings_reset (obs, GEDIT_OBS_KEY_MARKDOWN_FONT_SOURCE);
	g_settings_set_string (obs, GEDIT_OBS_KEY_INTERFACE_FONT_SOURCE, "system");
	g_object_get (gtk_settings_get_default (), "gtk-font-name", &ui, NULL);
	CHECK (g_strcmp0 (ui, "Rubik 10.5") != 0, "system interface font still Rubik");
	s = gedit_obs_fonts_get_font (GEDIT_OBS_FONT_INTERFACE);
	CHECK (g_strcmp0 (s, ui) == 0, "system interface font '%s' vs gtk '%s'", s, ui);
	g_free (s);
	g_free (ui);
	g_settings_set_string (obs, GEDIT_OBS_KEY_INTERFACE_FONT_SOURCE, "custom");
	g_object_get (gtk_settings_get_default (), "gtk-font-name", &ui, NULL);
	CHECK (g_strcmp0 (ui, "Roboto 10") == 0, "custom interface again: '%s'", ui);
	g_free (ui);

	/* Fira Code is monospaced: code in Markdown uses it */
	g_settings_set_string (editor, "editor-font", "Fira Code 12");
	CHECK (g_strcmp0 (gedit_obs_fonts_get_code_family (), "Fira Code") == 0,
	       "code family '%s'", gedit_obs_fonts_get_code_family ());

	g_object_unref (obs);
	g_object_unref (editor);
	if (fails == 0)
	{
		g_print ("T-FONT-2 ok\n");
	}
	return fails == 0 ? 0 : 1;
}
