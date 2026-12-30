/* SPDX-FileCopyrightText: 2026 ledit contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * T-DET-2 (1.7.0): the type detection in a tab.
 * - after a pause in typing (not before 0.7 s), right after a paste;
 * - the message with Undo; Undo is the user's choice: no more detection;
 * - a type the user chose, or a modeline, is never changed;
 * - not during an input method's composition;
 * - all text deleted: the type of a new document again;
 * - saved under a name that says nothing: the detected type stays;
 * - the setting detect-language off: nothing.
 */

#include <gtk/gtk.h>
#include <gtksourceview/gtksource.h>
#include <tepl/tepl.h>
#include <handy.h>
#include <glib/gstdio.h>
#include "gedit-tab.h"
#include "gedit-tab-private.h"
#include "gedit-document.h"
#include "gedit-document-private.h"
#include "gedit-dirs.h"
#include "gedit-obs-settings.h"
#include "gedit-obs-detect.h"

static gint fails = 0;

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

static const gchar *
lang_of (GeditTab *tab)
{
	GtkSourceLanguage *l = gtk_source_buffer_get_language (GTK_SOURCE_BUFFER (gedit_tab_get_document (tab)));

	return l != NULL ? gtk_source_language_get_id (l) : "none";
}

static GeditTab *
new_tab (GtkWidget *window)
{
	GeditTab *tab = _gedit_tab_new ();
	GtkWidget *child = gtk_bin_get_child (GTK_BIN (window));

	if (child != NULL)
	{
		gtk_container_remove (GTK_CONTAINER (window), child);
	}
	gtk_container_add (GTK_CONTAINER (window), GTK_WIDGET (tab));
	gtk_widget_show_all (window);
	spin_ms (50);
	return tab;
}

static void
type_text (GeditTab *tab,
           const gchar *text)
{
	GtkTextBuffer *b = GTK_TEXT_BUFFER (gedit_tab_get_document (tab));
	const gchar *p;

	/* line by line, as typing would change it */
	for (p = text; *p != '\0';)
	{
		const gchar *nl = strchr (p, '\n');
		gsize n = nl != NULL ? (gsize) (nl - p) + 1 : strlen (p);

		gtk_text_buffer_insert_at_cursor (b, p, (gint) n);
		p += n;
		spin_ms (20);
	}
}

static const gchar *py =
	"import os\n"
	"\n"
	"def main():\n"
	"    for name in os.listdir('.'):\n"
	"        print(name)\n"
	"\n"
	"if __name__ == '__main__':\n"
	"    main()\n";

static void
saved_cb (GObject *source, GAsyncResult *res, gpointer data)
{
	gboolean *done = data;

	(void) _gedit_tab_save_finish (GEDIT_TAB (source), res);
	*done = TRUE;
}

int
main (int argc, char **argv)
{
	GtkWidget *window;
	GeditTab *tab;
	GeditDocument *doc;
	GSettings *obs;
	gint64 t0;
	gchar *dir;
	GflsEncoding *utf8;

	gtk_init (&argc, &argv);
	hdy_init ();
	tepl_init ();
	gedit_dirs_init ();
	gedit_obs_detect_init_languages ();
	obs = g_settings_new (GEDIT_OBS_SCHEMA);
	window = gtk_window_new (GTK_WINDOW_TOPLEVEL);
	gtk_window_set_default_size (GTK_WINDOW (window), 700, 500);

	/* TypeScript is known to the documents */
	CHECK (gtk_source_language_manager_get_language (gtk_source_language_manager_get_default (), "typescript") != NULL,
	       "typescript.lang not found");

	/* 1. a pause in typing */
	tab = new_tab (window);
	type_text (tab, py);
	spin_ms (300);
	CHECK (g_str_equal (lang_of (tab), "none"), "detected before the pause: %s", lang_of (tab));
	spin_ms (900);
	CHECK (g_str_equal (lang_of (tab), "python3"), "after the pause: %s", lang_of (tab));
	CHECK (_gedit_tab_get_info_bar (tab) != NULL, "no message");
	CHECK (_gedit_document_get_language_detected (gedit_tab_get_document (tab)), "not marked detected");

	/* 2. Undo: back, and the user's choice from now on */
	gtk_info_bar_response (GTK_INFO_BAR (_gedit_tab_get_info_bar (tab)), GTK_RESPONSE_REJECT);
	spin_ms (50);
	CHECK (g_str_equal (lang_of (tab), "none"), "after Undo: %s", lang_of (tab));
	CHECK (_gedit_tab_get_info_bar (tab) == NULL, "message stays after Undo");
	type_text (tab, "\nclass A:\n    def f(self):\n        return self.x\n");
	spin_ms (1200);
	CHECK (g_str_equal (lang_of (tab), "none"), "detected after Undo: %s", lang_of (tab));

	/* 3. a paste: at once */
	tab = new_tab (window);
	gtk_clipboard_set_text (gtk_clipboard_get (GDK_SELECTION_CLIPBOARD),
	                        "{\n  \"name\": \"x\",\n  \"list\": [1, 2, 3]\n}\n", -1);
	spin_ms (50);
	t0 = g_get_monotonic_time ();
	g_signal_emit_by_name (gedit_tab_get_view (tab), "paste-clipboard");
	while (!g_str_equal (lang_of (tab), "json") && g_get_monotonic_time () - t0 < 2000000)
	{
		spin_ms (10);
	}
	CHECK (g_str_equal (lang_of (tab), "json"), "paste: %s", lang_of (tab));
	CHECK (g_get_monotonic_time () - t0 < 600000, "paste judged late: %d ms",
	       (gint) ((g_get_monotonic_time () - t0) / 1000));

	/* 4. all text deleted: the type of a new document again (none) */
	gtk_text_buffer_set_text (GTK_TEXT_BUFFER (gedit_tab_get_document (tab)), "", -1);
	spin_ms (1000);
	CHECK (g_str_equal (lang_of (tab), "none"), "emptied: %s", lang_of (tab));
	/* ... with new-document-language: that type */
	g_settings_set_string (obs, GEDIT_OBS_KEY_NEW_DOC_LANGUAGE, "markdown");
	type_text (tab, py);
	spin_ms (1000);
	CHECK (g_str_equal (lang_of (tab), "python3"), "again: %s", lang_of (tab));
	gtk_text_buffer_set_text (GTK_TEXT_BUFFER (gedit_tab_get_document (tab)), "", -1);
	spin_ms (1000);
	CHECK (g_str_equal (lang_of (tab), "markdown"), "emptied with a default: %s", lang_of (tab));
	g_settings_reset (obs, GEDIT_OBS_KEY_NEW_DOC_LANGUAGE);

	/* 5. a type the user chose stays */
	tab = new_tab (window);
	doc = gedit_tab_get_document (tab);
	gedit_document_set_language (doc, gtk_source_language_manager_get_language (gtk_source_language_manager_get_default (), "markdown"));
	type_text (tab, py);
	spin_ms (1000);
	CHECK (g_str_equal (lang_of (tab), "markdown"), "user's choice changed: %s", lang_of (tab));

	/* 6. a modeline */
	tab = new_tab (window);
	type_text (tab, py);
	type_text (tab, "# vim: set ft=ruby :\n");
	spin_ms (1000);
	CHECK (g_str_equal (lang_of (tab), "none"), "modeline: %s", lang_of (tab));

	/* 7. composing with an input method: not before it ends */
	tab = new_tab (window);
	g_signal_emit_by_name (gedit_tab_get_view (tab), "preedit-changed", "ü");
	type_text (tab, py);
	spin_ms (1200);
	CHECK (g_str_equal (lang_of (tab), "none"), "during composition: %s", lang_of (tab));
	g_signal_emit_by_name (gedit_tab_get_view (tab), "preedit-changed", "");
	spin_ms (300);
	CHECK (g_str_equal (lang_of (tab), "python3"), "after composition: %s", lang_of (tab));

	/* 8. saved under a name that says nothing: the type stays; a name
	 * that says something wins */
	utf8 = gfls_encoding_new_utf8 ();
	dir = g_dir_make_tmp ("ledit-detect-XXXXXX", NULL);
	{
		gchar *path = g_build_filename (dir, "notes", NULL);
		GFile *f = g_file_new_for_path (path);
		gboolean done = FALSE;

		_gedit_tab_save_as_async (tab, f, utf8, GTK_SOURCE_NEWLINE_TYPE_LF, GTK_SOURCE_COMPRESSION_TYPE_NONE,
		                          NULL, saved_cb, &done);
		t0 = g_get_monotonic_time ();
		while (!done && g_get_monotonic_time () - t0 < 5000000)
		{
			spin_ms (10);
		}
		spin_ms (300);
		CHECK (done, "not saved");
		CHECK (g_str_equal (lang_of (tab), "python3"), "after saving as 'notes': %s", lang_of (tab));
		g_unlink (path);
		g_free (path);
		g_object_unref (f);
	}
	{
		gchar *path = g_build_filename (dir, "script.rb", NULL);
		GFile *f = g_file_new_for_path (path);
		gboolean done = FALSE;

		_gedit_tab_save_as_async (tab, f, utf8, GTK_SOURCE_NEWLINE_TYPE_LF, GTK_SOURCE_COMPRESSION_TYPE_NONE,
		                          NULL, saved_cb, &done);
		t0 = g_get_monotonic_time ();
		while (!done && g_get_monotonic_time () - t0 < 5000000)
		{
			spin_ms (10);
		}
		spin_ms (300);
		CHECK (g_str_equal (lang_of (tab), "ruby"), "after saving as 'script.rb': %s", lang_of (tab));
		/* a file: no more detection */
		type_text (tab, "\n# plus\ndef g():\n    return 1\n");
		spin_ms (1000);
		CHECK (g_str_equal (lang_of (tab), "ruby"), "a saved file changed: %s", lang_of (tab));
		g_unlink (path);
		g_free (path);
		g_object_unref (f);
	}
	g_rmdir (dir);
	g_free (dir);
	gfls_encoding_free (utf8);

	/* 10. a file whose name says nothing: its content may (README with
	 * Markdown); a .txt file stays plain text */
	{
		gchar *d2 = g_dir_make_tmp ("ledit-detect2-XXXXXX", NULL);
		gchar *readme = g_build_filename (d2, "README", NULL);
		gchar *txt = g_build_filename (d2, "notes.txt", NULL);
		const gchar *md = "# Project\n\nSome words and a [link](https://example.org).\n\n- one\n- two\n";
		GFile *f;

		g_file_set_contents (readme, md, -1, NULL);
		g_file_set_contents (txt, md, -1, NULL);
		tab = new_tab (window);
		f = g_file_new_for_path (readme);
		gedit_tab_load_file (tab, f, NULL, 0, 0, FALSE);
		g_object_unref (f);
		t0 = g_get_monotonic_time ();
		while (gedit_tab_get_state (tab) != GEDIT_TAB_STATE_NORMAL && g_get_monotonic_time () - t0 < 5000000)
		{
			spin_ms (10);
		}
		spin_ms (300);
		CHECK (g_str_equal (lang_of (tab), "markdown"), "README: %s", lang_of (tab));
		tab = new_tab (window);
		f = g_file_new_for_path (txt);
		gedit_tab_load_file (tab, f, NULL, 0, 0, FALSE);
		g_object_unref (f);
		t0 = g_get_monotonic_time ();
		while (gedit_tab_get_state (tab) != GEDIT_TAB_STATE_NORMAL && g_get_monotonic_time () - t0 < 5000000)
		{
			spin_ms (10);
		}
		spin_ms (300);
		CHECK (g_str_equal (lang_of (tab), "none"), "notes.txt: %s", lang_of (tab));
		g_unlink (readme);
		g_unlink (txt);
		g_rmdir (d2);
		g_free (readme);
		g_free (txt);
		g_free (d2);
	}

	/* 9. the setting off */
	g_settings_set_boolean (obs, GEDIT_OBS_KEY_DETECT_LANGUAGE, FALSE);
	tab = new_tab (window);
	type_text (tab, py);
	spin_ms (1000);
	CHECK (g_str_equal (lang_of (tab), "none"), "setting off: %s", lang_of (tab));
	g_settings_reset (obs, GEDIT_OBS_KEY_DETECT_LANGUAGE);

	gtk_widget_destroy (window);
	g_object_unref (obs);
	if (fails == 0)
	{
		g_print ("T-DET-2 ok\n");
	}
	return fails == 0 ? 0 : 1;
}
