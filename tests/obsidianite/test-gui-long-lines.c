/* SPDX-FileCopyrightText: 2026 ledit contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * T-LAZY-9 (1.7.1): files with very long lines (minified JSON, JavaScript,
 * CSS) in a real GeditApp:
 * - a line of at least large-doc-threshold-line-length bytes: the fast
 *   read-only viewer, which says why; small files with short lines: the
 *   editor; the setting 0: the editor;
 * - JSON, JavaScript and CSS offer "Open Formatted Copy", plain text not;
 * - the formatted copy: a new editable tab of the same type, the same
 *   content with line breaks (JSON stays JSON), short lines, the file
 *   unchanged; typing in it stays fast.
 */

#include <gtk/gtk.h>
#include <gtksourceview/gtksource.h>
#include <tepl/tepl.h>
#include <glib/gstdio.h>
#include <string.h>
#include "gedit-app.h"
#include "gedit-window.h"
#include "gedit-tab.h"
#include "gedit-tab-private.h"
#include "gedit-document.h"
#include "gedit-dirs.h"
#include "gedit-factory.h"
#include "gedit-obs-settings.h"
#include "gedit-obs-large-view.h"
#include "obs-detect.h"

static gint fails = 0;
static gchar *dir;
static GeditApp *app;

#define CHECK(cond, ...) G_STMT_START { if (!(cond)) { g_printerr ("FAIL: " __VA_ARGS__); g_printerr ("\n"); fails++; } } G_STMT_END

static void
spin_ms (gint ms)
{
	gint64 end = g_get_monotonic_time () + ms * 1000;

	while (g_get_monotonic_time () < end)
	{
		while (gtk_events_pending ())
		{
			gtk_main_iteration_do (FALSE);
		}
		g_usleep (2000);
	}
}

static gchar *
write_file (const gchar *name,
            const gchar *text)
{
	gchar *p = g_build_filename (dir, name, NULL);

	g_assert_true (g_file_set_contents (p, text, -1, NULL));
	return p;
}

static GeditTab *
load (GeditWindow *window,
      const gchar *path)
{
	GFile *f = g_file_new_for_path (path);
	GeditTab *tab = gedit_window_create_tab (window, TRUE);
	gint64 t0 = g_get_monotonic_time ();

	gedit_tab_load_file (tab, f, NULL, 0, 0, FALSE);
	while (gedit_tab_get_state (tab) != GEDIT_TAB_STATE_NORMAL && g_get_monotonic_time () - t0 < 5000000)
	{
		spin_ms (10);
	}
	spin_ms (200);
	g_object_unref (f);
	return tab;
}

static gchar *
doc_text (GeditDocument *doc)
{
	GtkTextIter s;
	GtkTextIter e;

	gtk_text_buffer_get_bounds (GTK_TEXT_BUFFER (doc), &s, &e);
	return gtk_text_buffer_get_text (GTK_TEXT_BUFFER (doc), &s, &e, TRUE);
}

/* the text without blanks outside strings: equal before and after */
static gchar *
squeeze (const gchar *text)
{
	GString *s = g_string_new (NULL);
	gchar quote = 0;
	const gchar *p;

	for (p = text; *p != '\0'; p++)
	{
		if (quote != 0)
		{
			g_string_append_c (s, *p);
			if (*p == '\\' && p[1] != '\0')
			{
				g_string_append_c (s, *++p);
			}
			else if (*p == quote)
			{
				quote = 0;
			}
		}
		else if (*p == '"' || *p == '\'' || *p == '`')
		{
			quote = *p;
			g_string_append_c (s, *p);
		}
		else if (*p != ' ' && *p != '\n')
		{
			g_string_append_c (s, *p);
		}
	}
	return g_string_free (s, FALSE);
}

static gsize
longest_line (const gchar *text)
{
	gsize longest = 0;
	const gchar *p = text;

	for (;;)
	{
		const gchar *nl = strchr (p, '\n');
		gsize n = nl != NULL ? (gsize) (nl - p) : strlen (p);

		longest = MAX (longest, n);
		if (nl == NULL)
		{
			return longest;
		}
		p = nl + 1;
	}
}

static const gchar *
lang_of (GeditDocument *doc)
{
	GtkSourceLanguage *l = gtk_source_buffer_get_language (GTK_SOURCE_BUFFER (doc));

	return l != NULL ? gtk_source_language_get_id (l) : "none";
}

/* "Open Formatted Copy" in the viewer of @tab: the new tab */
static GeditTab *
formatted_copy (GeditWindow *window,
                GeditTab    *tab)
{
	GtkWidget *view = _gedit_tab_get_large_view (tab);
	GList *before = gedit_window_get_documents (window);
	guint n = g_list_length (before);
	gint64 t0 = g_get_monotonic_time ();
	GeditTab *copy;

	g_list_free (before);
	g_signal_emit_by_name (view, "open-formatted-copy");
	for (;;)
	{
		GList *docs = gedit_window_get_documents (window);
		guint now = g_list_length (docs);

		g_list_free (docs);
		if (now > n || g_get_monotonic_time () - t0 > 10000000)
		{
			break;
		}
		spin_ms (10);
	}
	g_print ("formatted copy: new tab after %.0f ms\n", (g_get_monotonic_time () - t0) / 1000.0);
	spin_ms (200);
	copy = gedit_window_get_active_tab (window);
	return copy != tab ? copy : NULL;
}

/* typing a character in a long document: the next paint, in ms */
static gdouble
keystroke_ms (GeditTab *tab)
{
	GeditView *view = gedit_tab_get_view (tab);
	GtkTextBuffer *b = gtk_text_view_get_buffer (GTK_TEXT_VIEW (view));
	GdkFrameClock *clock = gtk_widget_get_frame_clock (GTK_WIDGET (view));
	gdouble worst = 0;
	gint i;

	for (i = 0; i < 5; i++)
	{
		GtkTextIter it;
		gint64 frame;
		gint64 t0;

		gtk_text_buffer_get_iter_at_line (b, &it, 1000 + i * 37);
		gtk_text_buffer_place_cursor (b, &it);
		spin_ms (60);
		frame = clock != NULL ? gdk_frame_clock_get_frame_counter (clock) : 0;
		t0 = g_get_monotonic_time ();
		gtk_text_buffer_insert_at_cursor (b, "x", 1);
		while ((clock == NULL || gdk_frame_clock_get_frame_counter (clock) == frame) &&
		       g_get_monotonic_time () - t0 < 3000000)
		{
			gtk_main_iteration_do (FALSE);
		}
		worst = MAX (worst, (g_get_monotonic_time () - t0) / 1000.0);
	}
	return worst;
}

static gboolean
run_test (gpointer data)
{
	GList *windows = gedit_app_get_main_windows (app);
	GeditWindow *window = windows->data;
	GSettings *obs = g_settings_new (GEDIT_OBS_SCHEMA);
	GString *json = g_string_new ("[");
	GString *js = g_string_new ("(function(){'use strict';");
	gchar *json_path;
	gchar *js_path;
	gchar *css_path;
	gchar *txt_path;
	gchar *small_path;
	gchar *orig;
	GeditTab *tab;
	GeditTab *copy;
	gint i;

	CHECK (g_settings_get_uint64 (obs, GEDIT_OBS_KEY_LARGE_THRESHOLD_LINE_LENGTH) == 20000,
	       "default line length %" G_GUINT64_FORMAT,
	       g_settings_get_uint64 (obs, GEDIT_OBS_KEY_LARGE_THRESHOLD_LINE_LENGTH));

	/* about 600 KB of minified JSON on one line, as reported */
	for (i = 0; i < 6000; i++)
	{
		g_string_append_printf (json, "%s{\"id\":%d,\"name\":\"item %d, {x}\",\"tags\":[\"a\",\"b\"],"
		                        "\"pos\":{\"x\":%d.5,\"y\":-%d},\"ok\":%s,\"n\":null}",
		                        i ? "," : "", i, i, i, i, i % 2 ? "true" : "false");
	}
	g_string_append (json, "]");
	json_path = write_file ("data.min.json", json->str);
	for (i = 0; i < 4000; i++)
	{
		g_string_append_printf (js, "function f%d(a,b){var c=a/2,d=/[;{}]/g;if(a>b){return `${a};{%d}`}"
		                        "for(var i=0;i<b;i++){c+=i}return c};", i, i);
	}
	g_string_append (js, "})();\n");
	js_path = write_file ("app.min.js", js->str);
	css_path = write_file ("style.min.css", "");
	{
		GString *css = g_string_new (NULL);

		for (i = 0; i < 2000; i++)
		{
			g_string_append_printf (css, ".c%d,.d%d>a{color:#%06x;background:url(data:image/png;base64,AB;C)}"
			                        "@media (min-width:%dpx){.e%d{margin:0 auto}}", i, i, i * 77, i, i);
		}
		g_file_set_contents (css_path, css->str, -1, NULL);
		g_string_free (css, TRUE);
	}
	{
		gchar *line = g_strnfill (30000, 'w');
		gchar *t = g_strconcat ("short\n", line, "\nend\n", NULL);

		txt_path = write_file ("notes.txt", t);
		g_free (t);
		g_free (line);
	}
	small_path = write_file ("small.json", "{\"a\":[1,2,3],\"b\":{\"c\":\"d\"}}\n");

	/* 1. minified JSON: the viewer, with the reason and the button */
	tab = load (window, json_path);
	CHECK (_gedit_tab_is_large (tab), "minified JSON not in the viewer");
	if (_gedit_tab_is_large (tab))
	{
		GeditObsLargeView *v = GEDIT_OBS_LARGE_VIEW (_gedit_tab_get_large_view (tab));
		GeditDocument *cdoc;
		gchar *text;
		gchar *a;
		gchar *b;

		CHECK (gedit_obs_large_view_get_can_format (v), "JSON: no formatted copy");
		CHECK (strstr (gedit_obs_large_view_get_info_text (v), "long lines") != NULL,
		       "the reason is missing: %s", gedit_obs_large_view_get_info_text (v));
		copy = formatted_copy (window, tab);
		CHECK (copy != NULL, "JSON: no new tab");
		if (copy != NULL)
		{
			gdouble ms;

			cdoc = gedit_tab_get_document (copy);
			text = doc_text (cdoc);
			CHECK (!_gedit_tab_is_large (copy), "the copy is read-only");
			CHECK (g_str_equal (lang_of (cdoc), "json"), "copy type %s", lang_of (cdoc));
			CHECK (gtk_source_file_get_location (gedit_document_get_file (cdoc)) == NULL, "the copy has a file");
			CHECK (obs_detect_is_json (text, strlen (text)), "the copy is not JSON");
			a = squeeze (json->str);
			b = squeeze (text);
			CHECK (g_str_equal (a, b), "JSON content changed");
			CHECK (longest_line (text) < 200, "JSON copy longest line %" G_GSIZE_FORMAT, longest_line (text));
			CHECK (gtk_text_buffer_get_line_count (GTK_TEXT_BUFFER (cdoc)) > 50000, "JSON copy lines %d",
			       gtk_text_buffer_get_line_count (GTK_TEXT_BUFFER (cdoc)));
			CHECK (!gtk_source_buffer_can_undo (GTK_SOURCE_BUFFER (cdoc)), "the formatting can be undone");
			ms = keystroke_ms (copy);
			g_print ("formatted JSON copy: keystroke to paint, worst of 5: %.1f ms\n", ms);
			CHECK (ms < 250, "typing in the copy is slow: %.1f ms", ms);
			g_free (a);
			g_free (b);
			g_free (text);
		}
		/* the file is unchanged */
		g_file_get_contents (json_path, &orig, NULL, NULL);
		CHECK (g_str_equal (orig, json->str), "the file changed");
		g_free (orig);
	}

	/* 2. minified JavaScript and CSS */
	tab = load (window, js_path);
	CHECK (_gedit_tab_is_large (tab), "minified JS not in the viewer");
	if (_gedit_tab_is_large (tab))
	{
		CHECK (gedit_obs_large_view_get_can_format (GEDIT_OBS_LARGE_VIEW (_gedit_tab_get_large_view (tab))),
		       "JS: no formatted copy");
		copy = formatted_copy (window, tab);
		CHECK (copy != NULL, "JS: no new tab");
		if (copy != NULL)
		{
			gchar *text = doc_text (gedit_tab_get_document (copy));
			gchar *a = squeeze (js->str);
			gchar *b = squeeze (text);

			CHECK (g_str_equal (lang_of (gedit_tab_get_document (copy)), "js"), "JS copy type %s",
			       lang_of (gedit_tab_get_document (copy)));
			CHECK (g_str_equal (a, b), "JS content changed");
			CHECK (longest_line (text) < 200, "JS copy longest line %" G_GSIZE_FORMAT, longest_line (text));
			g_free (a);
			g_free (b);
			g_free (text);
		}
	}
	tab = load (window, css_path);
	CHECK (_gedit_tab_is_large (tab), "minified CSS not in the viewer");
	if (_gedit_tab_is_large (tab))
	{
		CHECK (gedit_obs_large_view_get_can_format (GEDIT_OBS_LARGE_VIEW (_gedit_tab_get_large_view (tab))),
		       "CSS: no formatted copy");
		copy = formatted_copy (window, tab);
		CHECK (copy != NULL && g_str_equal (lang_of (gedit_tab_get_document (copy)), "css"), "CSS copy");
		if (copy != NULL)
		{
			gchar *text = doc_text (gedit_tab_get_document (copy));

			CHECK (strstr (text, "url(data:image/png;base64,AB;C)") != NULL, "CSS url() broken");
			CHECK (longest_line (text) < 200, "CSS copy longest line %" G_GSIZE_FORMAT, longest_line (text));
			g_free (text);
		}
	}

	/* 3. plain text with a long line: the viewer without the button */
	tab = load (window, txt_path);
	CHECK (_gedit_tab_is_large (tab), "long text line not in the viewer");
	if (_gedit_tab_is_large (tab))
	{
		CHECK (!gedit_obs_large_view_get_can_format (GEDIT_OBS_LARGE_VIEW (_gedit_tab_get_large_view (tab))),
		       "plain text offers a formatted copy");
	}

	/* 4. small JSON: the editor */
	tab = load (window, small_path);
	CHECK (!_gedit_tab_is_large (tab), "small JSON in the viewer");

	/* 5. the criterion off: the editor */
	g_settings_set_uint64 (obs, GEDIT_OBS_KEY_LARGE_THRESHOLD_LINE_LENGTH, 0);
	tab = load (window, txt_path);
	CHECK (!_gedit_tab_is_large (tab), "line length 0: still in the viewer");
	/* a lower threshold */
	g_settings_set_uint64 (obs, GEDIT_OBS_KEY_LARGE_THRESHOLD_LINE_LENGTH, 20);
	tab = load (window, small_path);
	CHECK (_gedit_tab_is_large (tab), "line length 20: small JSON not in the viewer");
	g_settings_reset (obs, GEDIT_OBS_KEY_LARGE_THRESHOLD_LINE_LENGTH);
	g_list_free (windows);

	g_string_free (json, TRUE);
	g_string_free (js, TRUE);
	g_free (json_path);
	g_free (js_path);
	g_free (css_path);
	g_free (txt_path);
	g_free (small_path);
	g_object_unref (obs);

	/* the copies are unsaved: Quit without asking */
	{
		GList *docs = gedit_window_get_documents (window);
		GList *l;

		for (l = docs; l != NULL; l = l->next)
		{
			gtk_text_buffer_set_modified (GTK_TEXT_BUFFER (l->data), FALSE);
		}
		g_list_free (docs);
	}
	g_action_group_activate_action (G_ACTION_GROUP (app), "quit", NULL);
	return G_SOURCE_REMOVE;
}

static void
activated_cb (GApplication *application,
              gpointer      data)
{
	static gboolean once = FALSE;

	if (!once)
	{
		once = TRUE;
		g_timeout_add (300, run_test, NULL);
	}
}

static gboolean
watchdog_cb (gpointer data)
{
	g_printerr ("FAIL: timeout\n");
	exit (2);
}

int
main (int argc, char **argv)
{
	GeditFactory *factory;
	gchar *run_argv[] = { argv[0], NULL };
	gint status;

	dir = g_dir_make_tmp ("ledit-long-lines-XXXXXX", NULL);
	g_assert_nonnull (dir);
	g_set_prgname ("ledit");
	gedit_dirs_init ();
	tepl_init ();
	{
		GSettings *plugins = g_settings_new ("org.example.GeditObsidianite.plugins");
		GSettings *obs = g_settings_new (GEDIT_OBS_SCHEMA);
		const gchar *none[] = { NULL };

		g_settings_set_strv (plugins, "active-plugins", none);
		/* no session store (no keyring here) */
		g_settings_set_boolean (obs, GEDIT_OBS_KEY_RESTORE_SESSION, FALSE);
		g_object_unref (plugins);
		g_object_unref (obs);
	}
	factory = gedit_factory_new ();
	tepl_abstract_factory_set_singleton (TEPL_ABSTRACT_FACTORY (factory));
	app = g_object_new (GEDIT_TYPE_APP,
	                    "application-id", "org.example.GeditObsidianite",
	                    "flags", G_APPLICATION_NON_UNIQUE,
	                    NULL);
	g_signal_connect_after (app, "activate", G_CALLBACK (activated_cb), NULL);
	g_timeout_add_seconds (120, watchdog_cb, NULL);
	status = g_application_run (G_APPLICATION (app), 1, run_argv);
	{
		const gchar *names[] = { "data.min.json", "app.min.js", "style.min.css", "notes.txt", "small.json" };
		guint k;

		for (k = 0; k < G_N_ELEMENTS (names); k++)
		{
			gchar *p = g_build_filename (dir, names[k], NULL);

			g_unlink (p);
			g_free (p);
		}
		g_rmdir (dir);
	}
	if (fails == 0 && status == 0)
	{
		g_print ("T-LAZY-9 ok\n");
	}
	return fails == 0 ? status : 1;
}
