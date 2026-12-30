/* SPDX-FileCopyrightText: 2026 ledit contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * T-SES-1 (1.7.0): session restore across runs of a real GeditApp, run by
 * test-gui-session.sh in a D-Bus session with a keyring. Phases (argv[1]):
 *
 * 1  two windows; a new document with text and a chosen type; a file with
 *    unsaved changes, cursor and a bookmark; an unchanged file with its
 *    cursor; a file with unsaved changes that will change on disk; Quit:
 *    no questions (hot exit); the stored texts are encrypted.
 * 2  (c.txt changed on disk by the script) everything back: windows, order,
 *    active tab, texts, modified state, cursor, bookmark, types; c.txt
 *    asks, "disk version + my changes in a new tab" loses nothing; closing
 *    b.txt puts it on the closed list; Quit.
 * 3  Reopen Closed Tab across the restart; the lock (one owner); Forget
 *    everything: files, list and key gone; restore-session off deletes.
 * 4  (no keyring) unsaved texts are not stored, Quit asks (no hot exit).
 */

#include <gtk/gtk.h>
#include <gtksourceview/gtksource.h>
#include <tepl/tepl.h>
#include <glib/gstdio.h>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#include <libsecret/secret.h>
#include "gedit-app.h"
#include "gedit-window.h"
#include "gedit-tab.h"
#include "gedit-tab-private.h"
#include "gedit-document.h"
#include "gedit-document-private.h"
#include "gedit-dirs.h"
#include "gedit-factory.h"
#include "gedit-settings.h"
#include "gedit-obs-settings.h"
#include "gedit-obs-session.h"

static gint fails = 0;
static gint phase;
static gchar *dir;          /* the test's files */
static GeditApp *app;

#define CHECK(cond, ...) G_STMT_START { if (!(cond)) { g_printerr ("FAIL(%d): ", phase); g_printerr (__VA_ARGS__); g_printerr ("\n"); fails++; } } G_STMT_END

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
file_path (const gchar *name)
{
	return g_build_filename (dir, name, NULL);
}

static gchar *
doc_text (GeditDocument *doc)
{
	GtkTextIter s;
	GtkTextIter e;

	gtk_text_buffer_get_bounds (GTK_TEXT_BUFFER (doc), &s, &e);
	return gtk_text_buffer_get_text (GTK_TEXT_BUFFER (doc), &s, &e, TRUE);
}

static GeditTab *
load (GeditWindow *window,
      const gchar *name)
{
	gchar *p = file_path (name);
	GFile *f = g_file_new_for_path (p);
	GeditTab *tab = gedit_window_create_tab (window, TRUE);
	gint64 t0 = g_get_monotonic_time ();

	gedit_tab_load_file (tab, f, NULL, 0, 0, FALSE);
	while (gedit_tab_get_state (tab) != GEDIT_TAB_STATE_NORMAL && g_get_monotonic_time () - t0 < 5000000)
	{
		spin_ms (10);
	}
	spin_ms (100);
	g_object_unref (f);
	g_free (p);
	return tab;
}

static GeditDocument *
find_doc (const gchar *name_or_text,
          GeditWindow **in_window)
{
	GList *windows = gedit_app_get_main_windows (app);
	GList *l;
	GeditDocument *found = NULL;

	for (l = windows; l != NULL && found == NULL; l = l->next)
	{
		GList *docs = gedit_window_get_documents (l->data);
		GList *d;

		for (d = docs; d != NULL && found == NULL; d = d->next)
		{
			GFile *loc = gtk_source_file_get_location (gedit_document_get_file (d->data));
			gchar *base = loc != NULL ? g_file_get_basename (loc) : NULL;
			gchar *text = doc_text (d->data);

			if (g_strcmp0 (base, name_or_text) == 0 || (loc == NULL && g_str_has_prefix (text, name_or_text)))
			{
				found = d->data;
				if (in_window != NULL)
				{
					*in_window = l->data;
				}
			}
			g_free (base);
			g_free (text);
		}
		g_list_free (docs);
	}
	g_list_free (windows);
	return found;
}

static void
cursor_of (GeditDocument *doc,
           gint *line,
           gint *col)
{
	GtkTextIter iter;

	gtk_text_buffer_get_iter_at_mark (GTK_TEXT_BUFFER (doc), &iter, gtk_text_buffer_get_insert (GTK_TEXT_BUFFER (doc)));
	*line = gtk_text_iter_get_line (&iter);
	*col = gtk_text_iter_get_line_offset (&iter);
}

static gint
count_blobs (void)
{
	gchar *d = g_build_filename (g_get_user_state_dir (), "ledit", "session", NULL);
	GDir *gd = g_dir_open (d, 0, NULL);
	gint n = 0;
	const gchar *name;

	while (gd != NULL && (name = g_dir_read_name (gd)) != NULL)
	{
		if (g_str_has_suffix (name, ".bin"))
		{
			gchar *p = g_build_filename (d, name, NULL);
			gchar *data = NULL;
			gsize len = 0;

			g_file_get_contents (p, &data, &len, NULL);
			CHECK (g_strstr_len (data, (gssize) len, "Hello session") == NULL &&
			       g_strstr_len (data, (gssize) len, "EDIT") == NULL, "plain text in %s", name);
			g_free (data);
			g_free (p);
			n++;
		}
	}
	if (gd != NULL)
	{
		g_dir_close (gd);
	}
	g_free (d);
	return n;
}

static gboolean
quit_and_check (gpointer data)
{
	/* Quit: with everything stored, no questions; the app ends */
	g_action_group_activate_action (G_ACTION_GROUP (app), "quit", NULL);
	return G_SOURCE_REMOVE;
}

static void
phase1 (void)
{
	GList *windows = gedit_app_get_main_windows (app);
	GeditWindow *w1 = windows->data;
	GeditWindow *w2;
	GeditTab *t0 = gedit_window_get_active_tab (w1);
	GeditDocument *doc;
	GeditTab *ta;
	GeditTab *tb;
	GeditTab *tc;
	GtkTextIter iter;

	g_list_free (windows);
	CHECK (t0 != NULL, "no first tab");
	doc = gedit_tab_get_document (t0);
	gtk_text_buffer_set_text (GTK_TEXT_BUFFER (doc), "Hello session\nline 2\n", -1);
	gedit_document_set_language (doc, gtk_source_language_manager_get_language (gtk_source_language_manager_get_default (), "markdown"));

	ta = load (w1, "a.txt");
	doc = gedit_tab_get_document (ta);
	gtk_text_buffer_get_start_iter (GTK_TEXT_BUFFER (doc), &iter);
	gtk_text_buffer_insert (GTK_TEXT_BUFFER (doc), &iter, "EDIT ", -1);
	gtk_text_buffer_get_iter_at_line_offset (GTK_TEXT_BUFFER (doc), &iter, 0, 3);
	gtk_text_buffer_place_cursor (GTK_TEXT_BUFFER (doc), &iter);
	gtk_source_buffer_create_source_mark (GTK_SOURCE_BUFFER (doc), NULL, "GeditBookmarksPluginBookmark", &iter);

	tb = load (w1, "b.txt");
	doc = gedit_tab_get_document (tb);
	gtk_text_buffer_get_iter_at_line_offset (GTK_TEXT_BUFFER (doc), &iter, 1, 2);
	gtk_text_buffer_place_cursor (GTK_TEXT_BUFFER (doc), &iter);

	tc = load (w1, "c.txt");
	doc = gedit_tab_get_document (tc);
	gtk_text_buffer_get_start_iter (GTK_TEXT_BUFFER (doc), &iter);
	gtk_text_buffer_insert (GTK_TEXT_BUFFER (doc), &iter, "EDIT2 ", -1);
	gedit_window_set_active_tab (w1, tb);

	w2 = gedit_app_create_window (app, NULL);
	gtk_widget_show (GTK_WIDGET (w2));
	doc = gedit_tab_get_document (gedit_window_create_tab (w2, TRUE));
	gtk_text_buffer_set_text (GTK_TEXT_BUFFER (doc), "second window text\n", -1);
	gtk_window_present (GTK_WINDOW (w1));

	/* the autosave, about 1.5 s after the last change */
	spin_ms (2500);
	{
		gchar *p = g_build_filename (g_get_user_state_dir (), "ledit", "session.ini", NULL);
		GStatBuf st;

		CHECK (g_stat (p, &st) == 0 && (st.st_mode & 0077) == 0, "session.ini missing or not private");
		g_free (p);
	}
	CHECK (count_blobs () == 4, "blobs: %d", count_blobs ());
	g_timeout_add (100, quit_and_check, NULL);
}

static void
phase2 (void)
{
	GList *windows = gedit_app_get_main_windows (app);
	GeditWindow *wa = NULL;
	GeditWindow *wx = NULL;
	GeditDocument *doc;
	gchar *text;
	gint line;
	gint col;

	CHECK (g_list_length (windows) == 2, "windows: %u", g_list_length (windows));
	g_list_free (windows);
	spin_ms (1500);

	doc = find_doc ("Hello session", &wa);
	CHECK (doc != NULL, "new document not restored");
	if (doc != NULL)
	{
		GtkSourceLanguage *l = gtk_source_buffer_get_language (GTK_SOURCE_BUFFER (doc));

		CHECK (gtk_text_buffer_get_modified (GTK_TEXT_BUFFER (doc)), "new document not modified");
		CHECK (l != NULL && g_str_equal (gtk_source_language_get_id (l), "markdown") &&
		       _gedit_document_get_language_set_by_user (doc), "type of the new document");
	}
	doc = find_doc ("a.txt", &wx);
	CHECK (doc != NULL && wx == wa, "a.txt not in the first window");
	if (doc != NULL)
	{
		GtkTextIter s;

		text = doc_text (doc);
		CHECK (g_str_equal (text, "EDIT disk A\nsecond"), "a.txt text '%s'", text);
		g_free (text);
		CHECK (gtk_text_buffer_get_modified (GTK_TEXT_BUFFER (doc)), "a.txt not modified");
		cursor_of (doc, &line, &col);
		CHECK (line == 0 && col == 3, "a.txt cursor %d:%d", line, col);
		gtk_text_buffer_get_start_iter (GTK_TEXT_BUFFER (doc), &s);
		CHECK (gtk_source_buffer_forward_iter_to_source_mark (GTK_SOURCE_BUFFER (doc), &s, "GeditBookmarksPluginBookmark") ||
		       gtk_source_buffer_get_source_marks_at_iter (GTK_SOURCE_BUFFER (doc), &s, "GeditBookmarksPluginBookmark") != NULL,
		       "a.txt bookmark");
		/* undo does not remove the restored text */
		CHECK (!gtk_source_buffer_can_undo (GTK_SOURCE_BUFFER (doc)), "restored text is undoable");
	}
	doc = find_doc ("b.txt", NULL);
	CHECK (doc != NULL, "b.txt not restored");
	if (doc != NULL)
	{
		CHECK (!gtk_text_buffer_get_modified (GTK_TEXT_BUFFER (doc)), "b.txt modified");
		cursor_of (doc, &line, &col);
		CHECK (line == 1 && col == 2, "b.txt cursor %d:%d", line, col);
		CHECK (gedit_window_get_active_tab (wa) == gedit_tab_get_from_document (doc), "active tab not b.txt");
	}
	doc = find_doc ("second window", &wx);
	CHECK (doc != NULL && wx != wa, "second window's document");
	/* (which window was active is not checked: without a window manager
	 * under Xvfb no window gets the focus) */

	/* c.txt changed on disk: the disk version, and a question */
	doc = find_doc ("c.txt", NULL);
	CHECK (doc != NULL, "c.txt not restored");
	if (doc != NULL)
	{
		GeditTab *tab = gedit_tab_get_from_document (doc);
		GtkWidget *bar = _gedit_tab_get_info_bar (tab);

		text = doc_text (doc);
		CHECK (g_str_equal (text, "changed on disk"), "c.txt text '%s'", text);
		g_free (text);
		CHECK (bar != NULL, "no question for c.txt");
		/* the stored text stays stored while the question waits */
		CHECK (gedit_obs_session_save_now (), "saving with a pending question");
		if (bar != NULL)
		{
			gtk_info_bar_response (GTK_INFO_BAR (bar), GTK_RESPONSE_REJECT);
			spin_ms (100);
			CHECK (find_doc ("EDIT2 disk C", NULL) != NULL, "my changes of c.txt not in a new tab");
		}
	}

	/* closing b.txt: on the closed list */
	doc = find_doc ("b.txt", NULL);
	if (doc != NULL)
	{
		gedit_window_close_tab (wa, gedit_tab_get_from_document (doc));
		spin_ms (100);
	}
	CHECK (gedit_obs_session_has_closed (), "closed list empty");
	g_timeout_add (100, quit_and_check, NULL);
}

static void
phase3 (void)
{
	GFile *f;
	gchar *base;
	gchar *lock = g_build_filename (g_get_user_state_dir (), "ledit", "session.lock", NULL);
	gint fd = open (lock, O_RDWR | O_CLOEXEC);
	gchar *hex;
	GError *error = NULL;
	static const SecretSchema schema = {
		"org.example.GeditObsidianite.SessionKey", SECRET_SCHEMA_NONE,
		{ { "purpose", SECRET_SCHEMA_ATTRIBUTE_STRING }, { NULL, 0 } },
		0, NULL, NULL, NULL, NULL, NULL, NULL, NULL
	};

	spin_ms (1000);
	/* the lock: a second owner is refused */
	CHECK (fd >= 0 && flock (fd, LOCK_EX | LOCK_NB) != 0, "the session lock is not held");
	if (fd >= 0)
	{
		close (fd);
	}
	g_free (lock);

	CHECK (gedit_obs_session_has_closed (), "closed list lost across the restart");
	f = gedit_obs_session_pop_closed ();
	base = f != NULL ? g_file_get_basename (f) : NULL;
	CHECK (g_strcmp0 (base, "b.txt") == 0, "reopened: %s", base);
	g_free (base);
	g_clear_object (&f);
	f = g_file_new_for_path ("/tmp/x.txt");
	gedit_obs_session_push_closed (f);
	g_clear_object (&f);

	hex = secret_password_lookup_sync (&schema, NULL, &error, "purpose", "session-texts", NULL);
	CHECK (hex != NULL, "no key in the keyring");
	secret_password_free (hex);

	gedit_obs_session_forget_all ();
	CHECK (!gedit_obs_session_has_closed (), "closed list after forgetting");
	CHECK (count_blobs () == 0, "blobs after forgetting");
	hex = secret_password_lookup_sync (&schema, NULL, &error, "purpose", "session-texts", NULL);
	CHECK (hex == NULL, "key after forgetting");
	{
		gchar *p = g_build_filename (g_get_user_state_dir (), "ledit", "session.ini", NULL);
		GSettings *obs = g_settings_new (GEDIT_OBS_SCHEMA);

		CHECK (!g_file_test (p, G_FILE_TEST_EXISTS), "session.ini after forgetting");
		/* stored again (new key), then the setting off deletes it */
		CHECK (gedit_obs_session_save_now (), "saving after forgetting");
		CHECK (g_file_test (p, G_FILE_TEST_EXISTS), "session.ini not written again");
		g_settings_set_boolean (obs, GEDIT_OBS_KEY_RESTORE_SESSION, FALSE);
		spin_ms (50);
		CHECK (!g_file_test (p, G_FILE_TEST_EXISTS) && count_blobs () == 0, "restore-session off keeps files");
		g_settings_reset (obs, GEDIT_OBS_KEY_RESTORE_SESSION);
		g_object_unref (obs);
		g_free (p);
	}
	g_application_quit (G_APPLICATION (app));
}

static gboolean
phase4_close (gpointer data)
{
	GList *tops = gtk_window_list_toplevels ();
	GList *l;
	gboolean answered = FALSE;

	/* the question is shown: "Close without Saving" */
	for (l = tops; l != NULL; l = l->next)
	{
		if (GTK_IS_DIALOG (l->data) && gtk_widget_get_visible (l->data))
		{
			gtk_dialog_response (GTK_DIALOG (l->data), GTK_RESPONSE_NO);
			answered = TRUE;
			break;
		}
	}
	g_list_free (tops);
	CHECK (answered, "no question shown");
	return G_SOURCE_REMOVE;
}

static void
phase4 (void)
{
	GList *windows = gedit_app_get_main_windows (app);
	GeditDocument *doc = gedit_tab_get_document (gedit_window_get_active_tab (windows->data));

	g_list_free (windows);
	gtk_text_buffer_set_text (GTK_TEXT_BUFFER (doc), "no keyring here\n", -1);
	CHECK (!gedit_obs_session_save_now (), "stored without a keyring");
	CHECK (count_blobs () == 0, "a blob without a keyring");
	/* Quit asks: the app is still there afterwards */
	g_action_group_activate_action (G_ACTION_GROUP (app), "quit", NULL);
	spin_ms (300);
	windows = gedit_app_get_main_windows (app);
	CHECK (windows != NULL, "quit without a question although nothing was stored");
	g_list_free (windows);
	g_timeout_add (10, phase4_close, NULL);
}

static gboolean
run_phase (gpointer data)
{
	switch (phase)
	{
		case 1: phase1 (); break;
		case 2: phase2 (); break;
		case 3: phase3 (); break;
		case 4: phase4 (); break;
		default: break;
	}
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
		g_timeout_add (500, run_phase, NULL);
	}
}

static gboolean
watchdog_cb (gpointer data)
{
	g_printerr ("FAIL(%d): timeout (a question blocked the end?)\n", phase);
	exit (2);
}

int
main (int argc, char **argv)
{
	GeditFactory *factory;
	gchar *run_argv[] = { argv[0], NULL };
	gint status;

	phase = argc > 1 ? atoi (argv[1]) : 0;
	dir = g_strdup (g_getenv ("OBS_SESSION_TEST_DIR"));
	g_assert_nonnull (dir);
	g_set_prgname ("ledit");
	gedit_dirs_init ();
	tepl_init ();
	/* no plugins (their schemas are not compiled for the tests); the
	 * bookmarks are source marks of the plugin's category all the same */
	{
		GSettings *plugins = g_settings_new ("org.example.GeditObsidianite.plugins");
		const gchar *none[] = { NULL };

		g_settings_set_strv (plugins, "active-plugins", none);
		g_object_unref (plugins);
	}
	factory = gedit_factory_new ();
	tepl_abstract_factory_set_singleton (TEPL_ABSTRACT_FACTORY (factory));
	app = g_object_new (GEDIT_TYPE_APP,
	                    "application-id", "org.example.GeditObsidianite",
	                    "flags", G_APPLICATION_NON_UNIQUE,
	                    NULL);
	g_signal_connect_after (app, "activate", G_CALLBACK (activated_cb), NULL);
	g_timeout_add_seconds (40, watchdog_cb, NULL);
	status = g_application_run (G_APPLICATION (app), 1, run_argv);
	if (fails == 0 && status == 0)
	{
		g_print ("T-SES-1 phase %d ok\n", phase);
	}
	return fails == 0 ? status : 1;
}
