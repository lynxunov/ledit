/* SPDX-License-Identifier: GPL-2.0-or-later
 * 1.3.0: GeditView behaviour across windows.
 *
 * T-VIEW-1: the proposals window of the completion is transient for the
 * window the view is in when it is shown, also after the view moved to
 * another window (gtk_source_completion_info sets it only once: the
 * proposals of a view moved from window 1 to window 2 were shown over
 * window 1).
 *
 * T-ICON-1: the launcher icon's links follow the desktop's color scheme;
 * regular files and links of others are never touched.
 */
#include <gtk/gtk.h>
#include <gtksourceview/gtksource.h>
#include <tepl/tepl.h>
#include <handy.h>
#include "gedit-view.h"
#include "gedit-document.h"
#include "gedit-dirs.h"
#include "gedit-obs-launcher-icon.h"
#include <glib/gstdio.h>
#include <unistd.h>

static int failures;

#define CHECK(cond, ...) G_STMT_START { if (!(cond)) { g_printerr ("FAIL: " __VA_ARGS__); g_printerr ("\n"); failures++; } } G_STMT_END

static void
spin (void)
{
	gint64 end = g_get_monotonic_time () + 150 * 1000;

	while (g_get_monotonic_time () < end)
	{
		while (gtk_events_pending ())
		{
			gtk_main_iteration_do (FALSE);
		}
		g_usleep (2000);
	}
}

static GtkWindow *
proposals_window (GtkWidget *view)
{
	GList *windows = gtk_window_list_toplevels ();
	GList *l;
	GtkWindow *found = NULL;

	for (l = windows; l != NULL; l = l->next)
	{
		if (GTK_SOURCE_IS_COMPLETION_INFO (l->data) && gtk_window_get_attached_to (l->data) == view)
		{
			found = l->data;
		}
	}
	g_list_free (windows);
	return found;
}

int
main (int argc, char **argv)
{
	GtkWidget *w1;
	GtkWidget *w2;
	GtkWidget *view;
	GeditDocument *doc;
	GtkSourceCompletion *completion;
	GtkWindow *pw;

	gtk_init (&argc, &argv);
	hdy_init ();
	tepl_init ();
	gedit_dirs_init ();

	w1 = gtk_window_new (GTK_WINDOW_TOPLEVEL);
	w2 = gtk_window_new (GTK_WINDOW_TOPLEVEL);
	doc = gedit_document_new ();
	gtk_text_buffer_set_text (GTK_TEXT_BUFFER (doc), "hello world\nhel", -1);
	view = gedit_view_new (doc);
	g_object_ref_sink (view);
	gtk_container_add (GTK_CONTAINER (w1), view);
	gtk_widget_show_all (w1);
	gtk_widget_show_all (w2);
	spin ();

	completion = gtk_source_view_get_completion (GTK_SOURCE_VIEW (view));
	g_signal_emit_by_name (completion, "show");
	spin ();
	pw = proposals_window (view);
	CHECK (pw != NULL, "no proposals window");
	CHECK (pw == NULL || gtk_window_get_transient_for (pw) == GTK_WINDOW (w1), "proposals not over window 1");
	g_signal_emit_by_name (completion, "hide");
	spin ();

	/* the view moves to window 2 (a tab dragged out) */
	gtk_container_remove (GTK_CONTAINER (w1), view);
	gtk_container_add (GTK_CONTAINER (w2), view);
	gtk_widget_show_all (w2);
	spin ();
	g_signal_emit_by_name (completion, "show");
	spin ();
	CHECK (pw != NULL && gtk_window_get_transient_for (pw) == GTK_WINDOW (w2),
	       "proposals of the moved view shown over window 1");
	g_signal_emit_by_name (completion, "hide");

	g_print ("T-VIEW-1 %s\n", failures == 0 ? "PASS" : "FAIL");

	/* T-ICON-1 */
	{
		static const gchar *const dirs[] = { "16x16", "22x22", "24x24", "32x32", "48x48", "256x256", "scalable" };
		gchar *root = g_dir_make_tmp ("obs-icon-XXXXXX", NULL);
		gchar *share = g_build_filename (root, "share", NULL);
		gint before = failures;
		guint i;
		gchar *p;
		gchar *t;

		for (i = 0; i < G_N_ELEMENTS (dirs); i++)
		{
			const gchar *ext = g_str_equal (dirs[i], "scalable") ? "svg" : "png";
			gchar *d = g_build_filename (share, "icons", "hicolor", dirs[i], "apps", NULL);
			gchar *f;

			g_mkdir_with_parents (d, 0755);
			f = g_strdup_printf ("%s/org.example.GeditObsidianite-dark.%s", d, ext);
			g_file_set_contents (f, "d", 1, NULL);
			g_free (f);
			f = g_strdup_printf ("%s/org.example.GeditObsidianite-light.%s", d, ext);
			g_file_set_contents (f, "l", 1, NULL);
			g_free (f);
			f = g_strdup_printf ("%s/org.example.GeditObsidianite.%s", d, ext);
			if (i == 1)
			{
				/* a distribution's own file: left alone */
				g_file_set_contents (f, "x", 1, NULL);
			}
			else if (i == 2)
			{
				/* a link of someone else: left alone */
				t = g_strdup_printf ("/etc/hostname");
				CHECK (symlink (t, f) == 0, "symlink");
				g_free (t);
			}
			else
			{
				t = g_strdup_printf ("org.example.GeditObsidianite-dark.%s", ext);
				CHECK (symlink (t, f) == 0, "symlink");
				g_free (t);
			}
			g_free (f);
			g_free (d);
		}
		CHECK (_gedit_obs_launcher_icon_sync (share, TRUE) == 5, "dark desktop: 5 links to the light logo");
		CHECK (_gedit_obs_launcher_icon_sync (share, TRUE) == 0, "second sync changes nothing");
		p = g_build_filename (share, "icons/hicolor/48x48/apps/org.example.GeditObsidianite.png", NULL);
		t = g_file_read_link (p, NULL);
		CHECK (g_strcmp0 (t, "org.example.GeditObsidianite-light.png") == 0, "48 px link: %s", t);
		g_free (t);
		g_free (p);
		p = g_build_filename (share, "icons/hicolor/scalable/apps/org.example.GeditObsidianite.svg", NULL);
		t = g_file_read_link (p, NULL);
		CHECK (g_strcmp0 (t, "org.example.GeditObsidianite-light.svg") == 0, "svg link: %s", t);
		g_free (t);
		g_free (p);
		p = g_build_filename (share, "icons/hicolor/22x22/apps/org.example.GeditObsidianite.png", NULL);
		CHECK (!g_file_test (p, G_FILE_TEST_IS_SYMLINK), "a regular file was replaced");
		g_free (p);
		p = g_build_filename (share, "icons/hicolor/24x24/apps/org.example.GeditObsidianite.png", NULL);
		t = g_file_read_link (p, NULL);
		CHECK (g_strcmp0 (t, "/etc/hostname") == 0, "a foreign link was changed: %s", t);
		g_free (t);
		g_free (p);
		CHECK (_gedit_obs_launcher_icon_sync (share, FALSE) == 5, "light desktop: back to the dark logo");
		/* read-only installation: reported, nothing changed */
		p = g_build_filename (share, "icons/hicolor/48x48/apps", NULL);
		g_chmod (p, 0555);
		if (geteuid () != 0)
		{
			gint r = _gedit_obs_launcher_icon_sync (share, TRUE);

			CHECK (r == 4, "read-only 48 px folder: the other 4 change (got %d)", r);
		}
		g_chmod (p, 0755);
		g_free (p);
		{
			gchar *rm[] = { (gchar *) "rm", (gchar *) "-r", root, NULL };

			g_spawn_sync (NULL, rm, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL, NULL, NULL);
		}
		g_print ("T-ICON-1 %s\n", failures == before ? "PASS" : "FAIL");
		g_free (share);
		g_free (root);
	}
	gtk_widget_destroy (w1);
	gtk_widget_destroy (w2);
	g_object_unref (view);
	g_object_unref (doc);
	return failures == 0 ? 0 : 1;
}
