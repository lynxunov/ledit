/* SPDX-FileCopyrightText: 2026 ledit contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * T-START-1 (1.7.3): the program starts whatever the settings are. Each case
 * is a process of its own (the settings are read once, by singletons):
 * - a real GeditApp with a window and a tab, with each boolean, enumeration
 *   and choice of the editor, ui and obsidianite schemas set to each value;
 * - the fonts alone, with every combination of the three font sources and
 *   the font settings of versions before 1.7.0.
 * 1.7.0-1.7.2 ended with a segmentation fault when a font came from the
 * system, also by "use-default-font" of an older version.
 */

#include <gtk/gtk.h>
#include <tepl/tepl.h>
#include <handy.h>
#include <string.h>
#include <sys/wait.h>
#include "gedit-app.h"
#include "gedit-window.h"
#include "gedit-tab.h"
#include "gedit-dirs.h"
#include "gedit-factory.h"
#include "gedit-obs-settings.h"
#include "gedit-obs-fonts.h"

#define EDITOR "org.example.GeditObsidianite.preferences.editor"
#define UI     "org.example.GeditObsidianite.preferences.ui"

static const gchar *self_path;
static gint fails = 0;
static gint cases = 0;

/* --- child ----------------------------------------------------------------- */

static gboolean
quit_cb (gpointer app)
{
	g_application_quit (app);
	return G_SOURCE_REMOVE;
}

static void
activate_cb (GApplication *app, gpointer data)
{
	GeditWindow *window = gedit_app_create_window (GEDIT_APP (app), NULL);
	GeditTab *tab = gedit_window_create_tab (window, TRUE);

	gtk_text_buffer_set_text (GTK_TEXT_BUFFER (gedit_tab_get_document (tab)), "# Title\n\n`code` text\n", -1);
	gtk_text_buffer_set_modified (GTK_TEXT_BUFFER (gedit_tab_get_document (tab)), FALSE);
	gtk_widget_show (GTK_WIDGET (window));
	g_timeout_add (400, quit_cb, app);
}

/* args: MODE (SCHEMA KEY VALUE)… */
static int
child (int argc, char **argv)
{
	const gchar *none[] = { NULL };
	GSettings *plugins;
	GPtrArray *keep = g_ptr_array_new ();
	gint i;

	g_set_prgname ("ledit");
	gedit_dirs_init ();
	for (i = 2; i + 2 < argc; i += 3)
	{
		GSettings *s = g_settings_new (argv[i]);
		GVariant *cur = g_settings_get_value (s, argv[i + 1]);
		GVariant *v = g_variant_parse (g_variant_get_type (cur), argv[i + 2], NULL, NULL, NULL);

		if (v == NULL || !g_settings_set_value (s, argv[i + 1], v))
		{
			return 3;
		}
		g_variant_unref (cur);
		g_ptr_array_add (keep, s);
	}
	if (g_str_equal (argv[1], "--fonts"))
	{
		gint o;

		gtk_init (NULL, NULL);
		for (o = 0; o < GEDIT_OBS_N_FONTS; o++)
		{
			gchar *f = gedit_obs_fonts_get_font ((GeditObsFontOption) o);

			if (f == NULL || *f == '\0')
			{
				return 4;
			}
			g_free (f);
		}
		return 0;
	}
	tepl_init ();
	plugins = g_settings_new ("org.example.GeditObsidianite.plugins");
	g_settings_set_strv (plugins, "active-plugins", none);
	tepl_abstract_factory_set_singleton (TEPL_ABSTRACT_FACTORY (gedit_factory_new ()));
	{
		gchar *run_argv[] = { argv[0], NULL };
		GeditApp *app = g_object_new (GEDIT_TYPE_APP,
		                              "application-id", "org.example.GeditObsidianite",
		                              "flags", G_APPLICATION_NON_UNIQUE, NULL);

		g_signal_connect_after (app, "activate", G_CALLBACK (activate_cb), NULL);
		return g_application_run (G_APPLICATION (app), 1, run_argv);
	}
}

/* --- parent ---------------------------------------------------------------- */

static void
run_case (const gchar *mode, GPtrArray *triples)
{
	GPtrArray *a = g_ptr_array_new ();
	gint status = 0;
	gchar *err = NULL;
	guint i;

	g_ptr_array_add (a, (gpointer) self_path);
	g_ptr_array_add (a, (gpointer) mode);
	for (i = 0; i < triples->len; i++)
	{
		g_ptr_array_add (a, triples->pdata[i]);
	}
	g_ptr_array_add (a, NULL);
	cases++;
	if (!g_spawn_sync (NULL, (gchar **) a->pdata, NULL, G_SPAWN_STDOUT_TO_DEV_NULL, NULL, NULL, NULL, &err, &status, NULL) ||
	    status != 0)
	{
		gchar *s;

		g_ptr_array_remove_index (a, a->len - 1);
		g_ptr_array_remove_index (a, 0);
		g_ptr_array_add (a, NULL);
		s = g_strjoinv (" ", (gchar **) a->pdata);
		g_printerr ("FAIL (%s %d): %s\n%s\n", WIFSIGNALED (status) ? "signal" : "status",
		            WIFSIGNALED (status) ? WTERMSIG (status) : status, s, err != NULL ? err : "");
		g_free (s);
		fails++;
	}
	g_free (err);
	g_ptr_array_free (a, TRUE);
}

static void
one (const gchar *schema, const gchar *key, const gchar *value)
{
	GPtrArray *t = g_ptr_array_new ();

	g_ptr_array_add (t, (gpointer) schema);
	g_ptr_array_add (t, (gpointer) key);
	g_ptr_array_add (t, (gpointer) value);
	run_case ("--app", t);
	g_ptr_array_free (t, TRUE);
}

static void
each_setting (const gchar *schema)
{
	GSettingsSchema *sc = g_settings_schema_source_lookup (g_settings_schema_source_get_default (), schema, TRUE);
	gchar **keys;
	gint i;

	g_assert_nonnull (sc);
	keys = g_settings_schema_list_keys (sc);
	for (i = 0; keys[i] != NULL; i++)
	{
		GSettingsSchemaKey *k = g_settings_schema_get_key (sc, keys[i]);
		GVariant *range = g_settings_schema_key_get_range (k);
		const gchar *kind;
		GVariant *data;

		g_variant_get (range, "(&sv)", &kind, &data);
		if (g_str_equal (kind, "enum"))
		{
			gsize n;

			for (n = 0; n < g_variant_n_children (data); n++)
			{
				GVariant *c = g_variant_get_child_value (data, n);
				gchar *text = g_variant_print (c, FALSE);

				one (schema, keys[i], text);
				g_free (text);
				g_variant_unref (c);
			}
		}
		else if (g_variant_type_equal (g_settings_schema_key_get_value_type (k), G_VARIANT_TYPE_BOOLEAN))
		{
			one (schema, keys[i], "true");
			one (schema, keys[i], "false");
		}
		g_variant_unref (data);
		g_variant_unref (range);
		g_settings_schema_key_unref (k);
	}
	g_strfreev (keys);
	g_settings_schema_unref (sc);
}

static void
add (GPtrArray *t, const gchar *schema, const gchar *key, const gchar *value)
{
	if (value != NULL)
	{
		g_ptr_array_add (t, (gpointer) schema);
		g_ptr_array_add (t, (gpointer) key);
		g_ptr_array_add (t, (gpointer) value);
	}
}

static void
font_combinations (void)
{
	static const gchar *const e[] = { NULL, "'custom'", "'system'", "'markdown'", "'interface'" };
	static const gchar *const m[] = { NULL, "'custom'", "'system'", "'editor'", "'interface'" };
	static const gchar *const u[] = { NULL, "'custom'", "'system'", "'editor'", "'markdown'" };
	static const gchar *const b[] = { NULL, "true", "false" };
	guint i, j, k, l, n;

	for (i = 0; i < 5; i++)
	for (j = 0; j < 5; j++)
	for (k = 0; k < 5; k++)
	for (l = 0; l < 3; l++)
	for (n = 0; n < 3; n++)
	{
		GPtrArray *t;

		/* the old settings only count while the new one is unset */
		if ((i != 0 && l != 0) || (j != 0 && n != 0))
		{
			continue;
		}
		t = g_ptr_array_new ();
		add (t, GEDIT_OBS_SCHEMA, "editor-font-source", e[i]);
		add (t, GEDIT_OBS_SCHEMA, "markdown-font-source", m[j]);
		add (t, GEDIT_OBS_SCHEMA, "interface-font-source", u[k]);
		add (t, EDITOR, "use-default-font", b[l]);
		add (t, GEDIT_OBS_SCHEMA, GEDIT_OBS_KEY_MARKDOWN_FONT_CUSTOM, b[n]);
		run_case ("--fonts", t);
		g_ptr_array_free (t, TRUE);
	}
}

int
main (int argc, char **argv)
{
	if (argc > 1)
	{
		return child (argc, argv);
	}
	self_path = argv[0];
	each_setting (EDITOR);
	each_setting (UI);
	each_setting (GEDIT_OBS_SCHEMA);
	g_print ("settings one at a time: %d starts\n", cases);
	font_combinations ();
	g_print ("T-START-1: %d starts, %d failed\n", cases, fails);
	return fails == 0 ? 0 : 1;
}
