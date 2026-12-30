/* SPDX-FileCopyrightText: 2026 ledit contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Session restore (D-SES-1).
 *
 * What: the windows, their tabs in order, the active tab and window, and per
 * tab the file (or none), unsaved changes, cursor, encoding, line ending,
 * type (and whether the user chose it), bookmarks.
 *
 * Where: $XDG_STATE_HOME/ledit/session.ini (0600, directory 0700) and one
 * blob per unsaved text in session/ (AES-256-GCM, obs-session-crypt.c), the
 * key in the system keyring (libsecret). Without a keyring, no unsaved text
 * is stored: closing then asks as before.
 *
 * When: about 1.5 s after the last change; at the end of the session (the
 * last window closed, or Quit) all at once, and then nothing more: the tabs
 * closing at the end are no change of the session. Closing a window while
 * others stay: its tabs leave the session (with the usual questions).
 *
 * One instance owns the session (a lock); others neither restore nor store.
 *
 * Files changed on disk since the unsaved changes were stored: the tab shows
 * the disk version and asks; the stored text stays stored until the user
 * chose (nothing is lost silently).
 */

#include "config.h"
#include "gedit-obs-session.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/file.h>
#include <unistd.h>
#include <glib/gi18n.h>
#include <glib/gstdio.h>
#include <libsecret/secret.h>
#include <tepl/tepl.h>

#include "gedit-app.h"
#include "gedit-window.h"
#include "gedit-tab.h"
#include "gedit-tab-private.h"
#include "gedit-document.h"
#include "gedit-document-private.h"
#include "gedit-obs-settings.h"
#include "obs-session-crypt.h"

#define SAVE_DELAY_MS    1500
#define MAX_CLOSED       20
#define BOOKMARK_CATEGORY "GeditBookmarksPluginBookmark"
#define DOC_KEY          "obs-session-doc"
/* time::modified, time::modified-usec, standard::size */
#define DISK_ATTRIBUTES  "time::modified,time::modified-usec,standard::size"

typedef enum
{
	KEY_UNKNOWN,
	KEY_OK,
	KEY_UNAVAILABLE
} KeyState;

struct _GeditObsSession
{
	GObject parent;

	GeditApp *app;              /* weak */
	GSettings *settings;
	gchar *dir;                 /* $XDG_STATE_HOME/ledit */
	gint lock_fd;
	gboolean owner;             /* holds the lock */
	gboolean frozen;            /* the session ended: nothing more stored */
	gboolean blocked;           /* texts of the last session not readable:
	                             * keep its files, store nothing this time */
	gboolean restored;
	guint save_id;

	guint8 key[OBS_SESSION_KEY_LEN];
	KeyState key_state;

	GQueue closed;              /* URIs, newest first */
};

/* Per document */
typedef struct
{
	gchar *id;          /* of its blob */
	guint64 gen;        /* changes of the text */
	guint64 written;    /* the generation stored, 0: none */
	gboolean has_base;  /* the file on disk when it was loaded or saved */
	gint64 base_mtime;
	gint64 base_size;
	/* restored text waiting for the user's choice (file changed on disk) */
	GBytes *pending;
	gboolean pending_has_base;
	gint64 pending_mtime;
	gint64 pending_size;
} DocInfo;

enum { SIGNAL_CLOSED_CHANGED, N_SIGNALS };
static guint signals[N_SIGNALS];

G_DEFINE_TYPE (GeditObsSession, gedit_obs_session, G_TYPE_OBJECT)

static const SecretSchema key_schema = {
	"org.example.GeditObsidianite.SessionKey", SECRET_SCHEMA_NONE,
	{
		{ "purpose", SECRET_SCHEMA_ATTRIBUTE_STRING },
		{ NULL, 0 },
	},
	0, NULL, NULL, NULL, NULL, NULL, NULL, NULL
};

static gboolean
restore_enabled (GeditObsSession *self)
{
	return g_settings_get_boolean (self->settings, GEDIT_OBS_KEY_RESTORE_SESSION);
}

/* --- files ---------------------------------------------------------------- */

static gchar *
session_path (GeditObsSession *self)
{
	return g_build_filename (self->dir, "session.ini", NULL);
}

static gchar *
blob_dir (GeditObsSession *self)
{
	return g_build_filename (self->dir, "session", NULL);
}

static gchar *
blob_path (GeditObsSession *self,
           const gchar     *id)
{
	gchar *d = blob_dir (self);
	gchar *name = g_strconcat (id, ".bin", NULL);
	gchar *p = g_build_filename (d, name, NULL);

	g_free (d);
	g_free (name);
	return p;
}

static gboolean
valid_id (const gchar *id)
{
	gsize i;

	if (id == NULL || strlen (id) != 32)
	{
		return FALSE;
	}
	for (i = 0; id[i] != '\0'; i++)
	{
		if (!g_ascii_isxdigit (id[i]))
		{
			return FALSE;
		}
	}
	return TRUE;
}

static gboolean
write_private (const gchar *path,
               const gchar *data,
               gsize        len)
{
	GError *error = NULL;

	if (!g_file_set_contents_full (path, data, (gssize) len,
	                               G_FILE_SET_CONTENTS_CONSISTENT | G_FILE_SET_CONTENTS_ONLY_EXISTING,
	                               0600, &error))
	{
		g_warning ("ledit session: %s", error->message);
		g_error_free (error);
		return FALSE;
	}
	return TRUE;
}

static void
delete_session_files (GeditObsSession *self,
                      GHashTable      *keep)
{
	gchar *d = blob_dir (self);
	GDir *dir = g_dir_open (d, 0, NULL);

	if (dir != NULL)
	{
		const gchar *name;

		while ((name = g_dir_read_name (dir)) != NULL)
		{
			gchar *id = g_str_has_suffix (name, ".bin") ? g_strndup (name, strlen (name) - 4) : NULL;

			if (id != NULL && valid_id (id) && (keep == NULL || !g_hash_table_contains (keep, id)))
			{
				gchar *p = g_build_filename (d, name, NULL);

				g_unlink (p);
				g_free (p);
			}
			g_free (id);
		}
		g_dir_close (dir);
	}
	if (keep == NULL)
	{
		gchar *p = session_path (self);

		g_unlink (p);
		g_free (p);
	}
	g_free (d);
}

/* --- the key ---------------------------------------------------------------- */

static gboolean
hex_to_key (const gchar *hex,
            guint8       key[OBS_SESSION_KEY_LEN])
{
	gint i;

	if (hex == NULL || strlen (hex) != OBS_SESSION_KEY_LEN * 2)
	{
		return FALSE;
	}
	for (i = 0; i < OBS_SESSION_KEY_LEN; i++)
	{
		gint hi = g_ascii_xdigit_value (hex[2 * i]);
		gint lo = g_ascii_xdigit_value (hex[2 * i + 1]);

		if (hi < 0 || lo < 0)
		{
			return FALSE;
		}
		key[i] = (guint8) (hi * 16 + lo);
	}
	return TRUE;
}

/* The key from the keyring; @create: a new one when there is none. */
static gboolean
ensure_key (GeditObsSession *self,
            gboolean         create)
{
	GError *error = NULL;
	gchar *hex;

	if (self->key_state == KEY_OK)
	{
		return TRUE;
	}
	if (self->key_state == KEY_UNAVAILABLE)
	{
		return FALSE;
	}
	if (!obs_session_crypt_init ())
	{
		self->key_state = KEY_UNAVAILABLE;
		return FALSE;
	}
	hex = secret_password_lookup_sync (&key_schema, NULL, &error, "purpose", "session-texts", NULL);
	if (error != NULL)
	{
		g_message ("ledit session: no keyring (%s); unsaved texts are not stored", error->message);
		g_error_free (error);
		self->key_state = KEY_UNAVAILABLE;
		return FALSE;
	}
	if (hex != NULL)
	{
		gboolean ok = hex_to_key (hex, self->key);

		secret_password_free (hex);
		self->key_state = ok ? KEY_OK : KEY_UNAVAILABLE;
		return ok;
	}
	if (!create)
	{
		return FALSE;
	}
	{
		GString *s = g_string_new (NULL);
		gint i;

		obs_session_crypt_new_key (self->key);
		for (i = 0; i < OBS_SESSION_KEY_LEN; i++)
		{
			g_string_append_printf (s, "%02x", self->key[i]);
		}
		if (!secret_password_store_sync (&key_schema, SECRET_COLLECTION_DEFAULT,
		                                 _("ledit: key of the unsaved texts of the session"),
		                                 s->str, NULL, &error, "purpose", "session-texts", NULL))
		{
			g_message ("ledit session: the keyring refused the key (%s); unsaved texts are not stored",
			           error != NULL ? error->message : "?");
			g_clear_error (&error);
			memset (self->key, 0, sizeof self->key);
			self->key_state = KEY_UNAVAILABLE;
		}
		else
		{
			self->key_state = KEY_OK;
		}
		memset (s->str, 0, s->len);
		g_string_free (s, TRUE);
	}
	return self->key_state == KEY_OK;
}

/* --- per document ----------------------------------------------------------- */

static void
doc_info_free (gpointer data)
{
	DocInfo *info = data;

	g_free (info->id);
	g_clear_pointer (&info->pending, g_bytes_unref);
	g_free (info);
}

static DocInfo *
doc_info (GeditDocument *doc)
{
	DocInfo *info = g_object_get_data (G_OBJECT (doc), DOC_KEY);

	if (info == NULL)
	{
		guint8 raw[16];
		GString *s = g_string_new (NULL);
		gsize i;

		obs_session_crypt_init ();
		for (i = 0; i < sizeof raw; i++)
		{
			raw[i] = (guint8) g_random_int_range (0, 256);
		}
		for (i = 0; i < sizeof raw; i++)
		{
			g_string_append_printf (s, "%02x", raw[i]);
		}
		info = g_new0 (DocInfo, 1);
		info->id = g_string_free (s, FALSE);
		info->gen = 1;
		g_object_set_data_full (G_OBJECT (doc), DOC_KEY, info, doc_info_free);
	}
	return info;
}

typedef struct
{
	GeditDocument *doc;   /* weak */
} BaseQuery;

static void
base_query_cb (GObject      *source,
               GAsyncResult *result,
               gpointer      data)
{
	BaseQuery *q = data;
	GFileInfo *fi = g_file_query_info_finish (G_FILE (source), result, NULL);

	if (q->doc != NULL && fi != NULL)
	{
		DocInfo *info = doc_info (q->doc);
		GDateTime *dt = g_file_info_get_modification_date_time (fi);

		info->has_base = dt != NULL;
		info->base_mtime = dt != NULL ? g_date_time_to_unix_usec (dt) : 0;
		info->base_size = g_file_info_get_size (fi);
		g_clear_pointer (&dt, g_date_time_unref);
	}
	if (q->doc != NULL)
	{
		g_object_remove_weak_pointer (G_OBJECT (q->doc), (gpointer *) &q->doc);
	}
	g_clear_object (&fi);
	g_free (q);
}

/* The file on disk as the document was loaded or saved: a later change of
 * it is a change on disk. */
static void
query_base (GeditDocument *doc)
{
	GFile *location = gtk_source_file_get_location (gedit_document_get_file (doc));
	BaseQuery *q;

	if (location == NULL)
	{
		return;
	}
	q = g_new0 (BaseQuery, 1);
	q->doc = doc;
	g_object_add_weak_pointer (G_OBJECT (doc), (gpointer *) &q->doc);
	g_file_query_info_async (location,
	                         DISK_ATTRIBUTES,
	                         G_FILE_QUERY_INFO_NONE, G_PRIORITY_DEFAULT, NULL, base_query_cb, q);
}

/* --- storing ------------------------------------------------------------------ */

static gboolean
has_bookmark_at (GeditDocument *doc,
                 GtkTextIter   *iter)
{
	GSList *marks = gtk_source_buffer_get_source_marks_at_iter (GTK_SOURCE_BUFFER (doc), iter, BOOKMARK_CATEGORY);
	gboolean any = marks != NULL;

	g_slist_free (marks);
	return any;
}

static void schedule_save (GeditObsSession *self);

static gchar *
newline_name (GtkSourceNewlineType t)
{
	switch (t)
	{
		case GTK_SOURCE_NEWLINE_TYPE_CR:
			return g_strdup ("cr");
		case GTK_SOURCE_NEWLINE_TYPE_CR_LF:
			return g_strdup ("crlf");
		case GTK_SOURCE_NEWLINE_TYPE_LF:
		default:
			return g_strdup ("lf");
	}
}

static gboolean
store_text (GeditObsSession *self,
            DocInfo         *info,
            const gchar     *text,
            gsize            len,
            guint64          gen)
{
	gchar *path;
	GBytes *blob;
	gboolean ok;

	/* unchanged since it was stored */
	path = blob_path (self, info->id);
	if (info->written == gen && g_file_test (path, G_FILE_TEST_EXISTS))
	{
		g_free (path);
		return TRUE;
	}
	blob = obs_session_encrypt (self->key, info->id, (const guint8 *) text, len);
	ok = blob != NULL && write_private (path, g_bytes_get_data (blob, NULL), g_bytes_get_size (blob));
	if (ok)
	{
		info->written = gen;
	}
	g_clear_pointer (&blob, g_bytes_unref);
	g_free (path);
	return ok;
}

static GList *
main_windows (GeditObsSession *self)
{
	/* most recently focused first */
	return self->app != NULL ? gedit_app_get_main_windows (self->app) : NULL;
}

static gboolean
save_session (GeditObsSession *self)
{
	GKeyFile *kf;
	GHashTable *keep;
	GList *windows;
	GList *l;
	gint wi = 0;
	gboolean all_stored = TRUE;
	gchar *data;
	gsize len;
	gchar *path;
	gchar *bdir;

	if (!self->owner || self->frozen || self->blocked || !restore_enabled (self))
	{
		return FALSE;
	}
	bdir = blob_dir (self);
	g_mkdir_with_parents (bdir, 0700);
	g_free (bdir);

	kf = g_key_file_new ();
	keep = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);
	windows = g_list_reverse (main_windows (self));
	g_key_file_set_integer (kf, "session", "version", 1);
	for (l = windows; l != NULL; l = l->next)
	{
		GeditWindow *window = l->data;
		GList *docs = gedit_window_get_documents (window);
		GeditTab *active = gedit_window_get_active_tab (window);
		GList *d;
		gint ti = 0;
		gint active_index = 0;
		gchar *wgroup = g_strdup_printf ("window %d", wi);

		for (d = docs; d != NULL; d = d->next)
		{
			GeditDocument *doc = d->data;
			GeditTab *tab = gedit_tab_get_from_document (doc);
			GtkTextBuffer *buffer = GTK_TEXT_BUFFER (doc);
			GtkSourceFile *file = gedit_document_get_file (doc);
			GFile *location = gtk_source_file_get_location (file);
			gboolean large = tab != NULL && _gedit_tab_is_large (tab);
			gboolean modified = !large && gtk_text_buffer_get_modified (buffer);
			DocInfo *info = doc_info (doc);
			gchar *group;
			GtkTextIter iter;
			GtkSourceLanguage *lang;

			/* an empty new document is nothing to restore */
			if (location == NULL && gtk_text_buffer_get_char_count (buffer) == 0 && info->pending == NULL)
			{
				continue;
			}
			if (tab == active)
			{
				active_index = ti;
			}
			group = g_strdup_printf ("window %d tab %d", wi, ti);
			if (location != NULL)
			{
				gchar *uri = g_file_get_uri (location);

				g_key_file_set_string (kf, group, "uri", uri);
				g_free (uri);
			}
			if (!large)
			{
				const GflsEncoding *enc = gtk_source_file_get_encoding (file);
				gchar *nl = newline_name (gtk_source_file_get_newline_type (file));
				GtkTextIter b;
				GString *marks = g_string_new (NULL);

				gtk_text_buffer_get_iter_at_mark (buffer, &iter, gtk_text_buffer_get_insert (buffer));
				g_key_file_set_integer (kf, group, "line", gtk_text_iter_get_line (&iter));
				g_key_file_set_integer (kf, group, "column", gtk_text_iter_get_line_offset (&iter));
				if (enc != NULL)
				{
					g_key_file_set_string (kf, group, "encoding", gfls_encoding_get_charset (enc));
				}
				g_key_file_set_string (kf, group, "newline", nl);
				g_free (nl);
				lang = gtk_source_buffer_get_language (GTK_SOURCE_BUFFER (doc));
				g_key_file_set_string (kf, group, "language", lang != NULL ? gtk_source_language_get_id (lang) : "");
				g_key_file_set_boolean (kf, group, "language-user", _gedit_document_get_language_set_by_user (doc));
				g_key_file_set_boolean (kf, group, "language-detected", _gedit_document_get_language_detected (doc));
				gtk_text_buffer_get_start_iter (buffer, &b);
				if (has_bookmark_at (doc, &b))
				{
					g_string_append (marks, "0;");
				}
				while (gtk_source_buffer_forward_iter_to_source_mark (GTK_SOURCE_BUFFER (doc), &b, BOOKMARK_CATEGORY))
				{
					g_string_append_printf (marks, "%d;", gtk_text_iter_get_line (&b));
				}
				if (marks->len > 0)
				{
					g_key_file_set_string (kf, group, "bookmarks", marks->str);
				}
				g_string_free (marks, TRUE);
			}

			/* the text: unsaved changes, a new document's text, or a
			 * restored text still waiting for the user's choice */
			if (info->pending != NULL || modified || (location == NULL && !large))
			{
				gboolean has_base = info->pending != NULL ? info->pending_has_base : info->has_base;
				gint64 mtime = info->pending != NULL ? info->pending_mtime : info->base_mtime;
				gint64 size = info->pending != NULL ? info->pending_size : info->base_size;
				gboolean stored = FALSE;

				if (ensure_key (self, TRUE))
				{
					if (info->pending != NULL)
					{
						stored = store_text (self, info, g_bytes_get_data (info->pending, NULL),
						                     g_bytes_get_size (info->pending), G_MAXUINT64);
					}
					else
					{
						GtkTextIter s;
						GtkTextIter e;
						gchar *text;

						gtk_text_buffer_get_bounds (buffer, &s, &e);
						text = gtk_text_buffer_get_slice (buffer, &s, &e, TRUE);
						stored = store_text (self, info, text, strlen (text), info->gen);
						memset (text, 0, strlen (text));
						g_free (text);
					}
				}
				if (stored)
				{
					g_key_file_set_string (kf, group, "text", info->id);
					/* the set owns its keys (g_free) */
					g_hash_table_replace (keep, g_strdup (info->id), NULL);
					g_key_file_set_boolean (kf, group, "conflict-pending", info->pending != NULL);
					if (has_base && location != NULL)
					{
						g_key_file_set_int64 (kf, group, "base-mtime", mtime);
						g_key_file_set_int64 (kf, group, "base-size", size);
					}
				}
				else
				{
					all_stored = FALSE;
				}
			}
			g_free (group);
			ti++;
		}
		g_key_file_set_integer (kf, wgroup, "tabs", ti);
		g_key_file_set_integer (kf, wgroup, "active-tab", active_index);
		g_free (wgroup);
		g_list_free (docs);
		wi++;
	}
	g_key_file_set_integer (kf, "session", "windows", wi);
	/* the window used last is the first of the list */
	g_key_file_set_integer (kf, "session", "active-window", MAX (wi - 1, 0));
	g_list_free (windows);

	data = g_key_file_to_data (kf, &len, NULL);
	path = session_path (self);
	if (!write_private (path, data, len))
	{
		all_stored = FALSE;
	}
	else
	{
		delete_session_files (self, keep);
	}
	g_free (path);
	g_free (data);
	g_hash_table_unref (keep);
	g_key_file_unref (kf);
	return all_stored;
}

static gboolean
save_timeout_cb (gpointer data)
{
	GeditObsSession *self = data;

	self->save_id = 0;
	(void) save_session (self);
	return G_SOURCE_REMOVE;
}

static void
schedule_save (GeditObsSession *self)
{
	if (!self->owner || self->frozen || self->blocked || !self->restored)
	{
		return;
	}
	if (self->save_id != 0)
	{
		g_source_remove (self->save_id);
	}
	self->save_id = g_timeout_add (SAVE_DELAY_MS, save_timeout_cb, self);
}

gboolean
gedit_obs_session_save_now (void)
{
	GeditObsSession *self = gedit_obs_session_get_default ();

	if (self->save_id != 0)
	{
		g_source_remove (self->save_id);
		self->save_id = 0;
	}
	return save_session (self);
}

/* --- tracking --------------------------------------------------------------------- */

static void
doc_changed_cb (GtkTextBuffer   *buffer,
                GeditObsSession *self)
{
	doc_info (GEDIT_DOCUMENT (buffer))->gen++;
	schedule_save (self);
}

static void
doc_mark_set_cb (GtkTextBuffer   *buffer,
                 GtkTextIter     *iter,
                 GtkTextMark     *mark,
                 GeditObsSession *self)
{
	if (mark == gtk_text_buffer_get_insert (buffer) ||
	    (GTK_SOURCE_IS_MARK (mark) &&
	     g_strcmp0 (gtk_source_mark_get_category (GTK_SOURCE_MARK (mark)), BOOKMARK_CATEGORY) == 0))
	{
		schedule_save (self);
	}
}

static void
doc_loaded_saved_cb (GeditDocument   *doc,
                     GeditObsSession *self)
{
	query_base (doc);
	schedule_save (self);
}

static void
doc_anything_cb (GObject         *object,
                 GParamSpec      *pspec,
                 GeditObsSession *self)
{
	schedule_save (self);
}

static void
track_document (GeditObsSession *self,
                GeditDocument   *doc)
{
	(void) doc_info (doc);
	g_signal_connect (doc, "changed", G_CALLBACK (doc_changed_cb), self);
	g_signal_connect (doc, "mark-set", G_CALLBACK (doc_mark_set_cb), self);
	g_signal_connect_after (doc, "loaded", G_CALLBACK (doc_loaded_saved_cb), self);
	g_signal_connect_after (doc, "saved", G_CALLBACK (doc_loaded_saved_cb), self);
	g_signal_connect_swapped (doc, "modified-changed", G_CALLBACK (schedule_save), self);
	g_signal_connect (doc, "notify::language", G_CALLBACK (doc_anything_cb), self);
	g_signal_connect (gedit_document_get_file (doc), "notify::location", G_CALLBACK (doc_anything_cb), self);
	g_signal_connect (gedit_document_get_file (doc), "notify::encoding", G_CALLBACK (doc_anything_cb), self);
}

static void
tab_added_cb (GeditWindow     *window,
              GeditTab        *tab,
              GeditObsSession *self)
{
	track_document (self, gedit_tab_get_document (tab));
	schedule_save (self);
}

static void
tab_removed_cb (GeditWindow     *window,
                GeditTab        *tab,
                GeditObsSession *self)
{
	GeditDocument *doc = gedit_tab_get_document (tab);

	g_signal_handlers_disconnect_by_data (doc, self);
	g_signal_handlers_disconnect_by_data (gedit_document_get_file (doc), self);
	schedule_save (self);
}

static void
window_added_cb (GtkApplication  *app,
                 GtkWindow       *window,
                 GeditObsSession *self)
{
	if (!GEDIT_IS_WINDOW (window))
	{
		return;
	}
	g_signal_connect (window, "tab-added", G_CALLBACK (tab_added_cb), self);
	g_signal_connect (window, "tab-removed", G_CALLBACK (tab_removed_cb), self);
	g_signal_connect_swapped (window, "active-tab-changed", G_CALLBACK (schedule_save), self);
	g_signal_connect (window, "notify::is-active", G_CALLBACK (doc_anything_cb), self);
}

static void
window_removed_cb (GtkApplication  *app,
                   GtkWindow       *window,
                   GeditObsSession *self)
{
	g_signal_handlers_disconnect_by_data (window, self);
	schedule_save (self);
}

/* --- restoring ---------------------------------------------------------------------- */

typedef struct
{
	GeditObsSession *self;
	GeditTab *tab;          /* weak */
	GBytes *text;           /* NULL: nothing to apply */
	gboolean has_base;
	gint64 base_mtime;
	gint64 base_size;
	gboolean conflict_pending;
	gint line;
	gint column;
	gchar *bookmarks;
	gchar *language;
	gboolean language_user;
	gboolean language_detected;
	gulong state_id;
} Restore;

static void
restore_free (Restore *r)
{
	if (r->tab != NULL)
	{
		if (r->state_id != 0)
		{
			g_signal_handler_disconnect (r->tab, r->state_id);
		}
		g_object_remove_weak_pointer (G_OBJECT (r->tab), (gpointer *) &r->tab);
	}
	g_clear_pointer (&r->text, g_bytes_unref);
	g_free (r->bookmarks);
	g_free (r->language);
	g_free (r);
}

static void
place_cursor (GeditDocument *doc,
              gint           line,
              gint           column)
{
	GtkTextIter iter;

	gtk_text_buffer_get_iter_at_line (GTK_TEXT_BUFFER (doc), &iter, MAX (line, 0));
	if (column > 0 && column <= gtk_text_iter_get_chars_in_line (&iter))
	{
		gtk_text_iter_set_line_offset (&iter, column);
	}
	gtk_text_buffer_place_cursor (GTK_TEXT_BUFFER (doc), &iter);
}

static void
apply_bookmarks (GeditDocument *doc,
                 const gchar   *list)
{
	GtkTextIter start;
	gchar **lines;
	gint i;

	if (list == NULL || *list == '\0')
	{
		return;
	}
	gtk_text_buffer_get_start_iter (GTK_TEXT_BUFFER (doc), &start);
	/* the bookmarks plugin may have restored them from the metadata */
	if (has_bookmark_at (doc, &start) ||
	    gtk_source_buffer_forward_iter_to_source_mark (GTK_SOURCE_BUFFER (doc), &start, BOOKMARK_CATEGORY))
	{
		return;
	}
	lines = g_strsplit (list, ";", -1);
	for (i = 0; lines[i] != NULL; i++)
	{
		gchar *end = NULL;
		gint64 n = g_ascii_strtoll (lines[i], &end, 10);
		GtkTextIter iter;

		if (end == lines[i] || n < 0 || n >= gtk_text_buffer_get_line_count (GTK_TEXT_BUFFER (doc)))
		{
			continue;
		}
		gtk_text_buffer_get_iter_at_line (GTK_TEXT_BUFFER (doc), &iter, (gint) n);
		gtk_source_buffer_create_source_mark (GTK_SOURCE_BUFFER (doc), NULL, BOOKMARK_CATEGORY, &iter);
	}
	g_strfreev (lines);
}

/* The stored text into the document: not undoable (it is where the user
 * left off), modified. */
static void
apply_text (GeditDocument *doc,
            GBytes        *text)
{
	gsize len;
	const gchar *data = g_bytes_get_data (text, &len);

	gtk_source_buffer_begin_not_undoable_action (GTK_SOURCE_BUFFER (doc));
	gtk_text_buffer_set_text (GTK_TEXT_BUFFER (doc), data, (gint) len);
	gtk_source_buffer_end_not_undoable_action (GTK_SOURCE_BUFFER (doc));
	gtk_text_buffer_set_modified (GTK_TEXT_BUFFER (doc), TRUE);
}

static void
apply_language (GeditDocument *doc,
                Restore       *r)
{
	GtkSourceLanguage *lang = NULL;

	if (r->language == NULL)
	{
		return;
	}
	if (r->language[0] != '\0')
	{
		lang = gtk_source_language_manager_get_language (gtk_source_language_manager_get_default (), r->language);
		if (lang == NULL)
		{
			return;
		}
	}
	if (r->language_user)
	{
		gedit_document_set_language (doc, lang);
	}
	else if (r->language_detected && lang != NULL)
	{
		_gedit_document_set_detected_language (doc, lang);
	}
}

/* the conflict: the file changed on disk after the unsaved changes */
static void
conflict_response_cb (GtkInfoBar *bar,
                      gint        response,
                      GeditTab   *tab)
{
	GeditDocument *doc = gedit_tab_get_document (tab);
	DocInfo *info = doc_info (doc);
	GBytes *text = info->pending != NULL ? g_bytes_ref (info->pending) : NULL;

	g_clear_pointer (&info->pending, g_bytes_unref);
	gedit_tab_set_info_bar (tab, NULL);
	if (text == NULL)
	{
		return;
	}
	if (response == GTK_RESPONSE_ACCEPT)
	{
		/* my changes over the disk version (the next save asks about
		 * the change on disk as usual) */
		apply_text (doc, text);
	}
	else
	{
		/* the disk version here, my changes in a new tab next to it */
		GtkWidget *toplevel = gtk_widget_get_toplevel (GTK_WIDGET (tab));

		if (GEDIT_IS_WINDOW (toplevel))
		{
			GeditTab *copy = gedit_window_create_tab (GEDIT_WINDOW (toplevel), TRUE);
			GeditDocument *cdoc = gedit_tab_get_document (copy);

			apply_text (cdoc, text);
			gedit_document_set_language (cdoc, gtk_source_buffer_get_language (GTK_SOURCE_BUFFER (doc)));
		}
	}
	g_bytes_unref (text);
	schedule_save (gedit_obs_session_get_default ());
}

static void
show_conflict (GeditTab *tab)
{
	TeplInfoBar *bar = tepl_info_bar_new ();
	GeditDocument *doc = gedit_tab_get_document (tab);
	gchar *name = tepl_file_get_short_name (tepl_buffer_get_file (TEPL_BUFFER (doc)));
	gchar *text = g_strdup_printf (_("“%s” changed on disk after your unsaved changes were stored."), name);

	gtk_info_bar_set_message_type (GTK_INFO_BAR (bar), GTK_MESSAGE_WARNING);
	tepl_info_bar_add_primary_message (bar, text);
	tepl_info_bar_add_secondary_message (bar, _("The tab shows the file as it is on disk now. "
	                                             "Your changes stay stored until you choose."));
	gtk_info_bar_add_button (GTK_INFO_BAR (bar), _("_Keep My Changes"), GTK_RESPONSE_ACCEPT);
	gtk_info_bar_add_button (GTK_INFO_BAR (bar), _("Disk Version, My Changes in a _New Tab"), GTK_RESPONSE_REJECT);
	tepl_info_bar_set_icon_from_message_type (bar, TRUE);
	g_signal_connect (bar, "response", G_CALLBACK (conflict_response_cb), tab);
	gtk_widget_show (GTK_WIDGET (bar));
	gedit_tab_set_info_bar (tab, GTK_WIDGET (bar));
	g_free (text);
	g_free (name);
}

typedef struct
{
	Restore *r;
} DiskCheck;

static void
disk_check_cb (GObject      *source,
               GAsyncResult *result,
               gpointer      data)
{
	Restore *r = data;
	GFileInfo *fi = g_file_query_info_finish (G_FILE (source), result, NULL);
	gboolean same = FALSE;

	if (fi != NULL && r->has_base)
	{
		GDateTime *dt = g_file_info_get_modification_date_time (fi);

		same = dt != NULL && g_date_time_to_unix_usec (dt) == r->base_mtime &&
		       g_file_info_get_size (fi) == r->base_size;
		g_clear_pointer (&dt, g_date_time_unref);
	}
	g_clear_object (&fi);
	if (r->tab != NULL)
	{
		GeditDocument *doc = gedit_tab_get_document (r->tab);
		DocInfo *info = doc_info (doc);

		if (same && !r->conflict_pending)
		{
			apply_text (doc, r->text);
			place_cursor (doc, r->line, r->column);
			apply_bookmarks (doc, r->bookmarks);
		}
		else
		{
			info->pending = g_bytes_ref (r->text);
			info->pending_has_base = r->has_base;
			info->pending_mtime = r->base_mtime;
			info->pending_size = r->base_size;
			show_conflict (r->tab);
		}
	}
	restore_free (r);
}

static void
restored_tab_state_cb (GeditTab   *tab,
                       GParamSpec *pspec,
                       Restore    *r)
{
	GeditTabState state = gedit_tab_get_state (tab);
	GeditDocument *doc = gedit_tab_get_document (tab);

	if (state == GEDIT_TAB_STATE_LOADING || state == GEDIT_TAB_STATE_REVERTING)
	{
		return;
	}
	g_signal_handler_disconnect (tab, r->state_id);
	r->state_id = 0;
	apply_language (doc, r);
	if (state == GEDIT_TAB_STATE_NORMAL && r->text != NULL)
	{
		/* is the file on disk still the one the changes were made to? */
		g_file_query_info_async (gtk_source_file_get_location (gedit_document_get_file (doc)),
		                         DISK_ATTRIBUTES,
		                         G_FILE_QUERY_INFO_NONE, G_PRIORITY_DEFAULT, NULL, disk_check_cb, r);
		return;
	}
	if (state == GEDIT_TAB_STATE_NORMAL)
	{
		apply_bookmarks (doc, r->bookmarks);
	}
	else if (r->text != NULL)
	{
		/* the file could not be read: the unsaved changes in a new tab
		 * next to it, not lost */
		GtkWidget *toplevel = gtk_widget_get_toplevel (GTK_WIDGET (tab));

		if (GEDIT_IS_WINDOW (toplevel))
		{
			GeditTab *copy = gedit_window_create_tab (GEDIT_WINDOW (toplevel), FALSE);

			apply_language (gedit_tab_get_document (copy), r);
			apply_text (gedit_tab_get_document (copy), r->text);
		}
	}
	restore_free (r);
}

static GBytes *
read_text (GeditObsSession *self,
           const gchar     *id,
           gboolean        *failed)
{
	gchar *path;
	gchar *data = NULL;
	gsize len = 0;
	GBytes *text = NULL;

	if (!valid_id (id))
	{
		return NULL;
	}
	path = blob_path (self, id);
	if (g_file_get_contents (path, &data, &len, NULL))
	{
		text = obs_session_decrypt (self->key, id, (const guint8 *) data, len);
		if (text != NULL && !g_utf8_validate (g_bytes_get_data (text, NULL), (gssize) g_bytes_get_size (text), NULL))
		{
			g_clear_pointer (&text, g_bytes_unref);
		}
	}
	if (text == NULL)
	{
		*failed = TRUE;
	}
	g_free (data);
	g_free (path);
	return text;
}

static void
message_response_cb (GtkInfoBar *bar,
                     gint        response,
                     GeditTab   *tab)
{
	if (_gedit_tab_get_info_bar (tab) == GTK_WIDGET (bar))
	{
		gedit_tab_set_info_bar (tab, NULL);
	}
}

static void
show_window_message (GeditWindow *window,
                     const gchar *primary,
                     const gchar *secondary)
{
	GeditTab *tab = gedit_window_get_active_tab (window);
	TeplInfoBar *bar;

	if (tab == NULL)
	{
		tab = gedit_window_create_tab (window, TRUE);
	}
	if (_gedit_tab_get_info_bar (tab) != NULL)
	{
		return;
	}
	bar = tepl_info_bar_new ();
	gtk_info_bar_set_message_type (GTK_INFO_BAR (bar), GTK_MESSAGE_WARNING);
	tepl_info_bar_add_primary_message (bar, primary);
	if (secondary != NULL)
	{
		tepl_info_bar_add_secondary_message (bar, secondary);
	}
	tepl_info_bar_set_icon_from_message_type (bar, TRUE);
	tepl_info_bar_setup_close_button (bar);
	g_signal_connect (bar, "response", G_CALLBACK (message_response_cb), tab);
	gtk_widget_show (GTK_WIDGET (bar));
	gedit_tab_set_info_bar (tab, GTK_WIDGET (bar));
}

static GeditTab *
restore_tab (GeditObsSession *self,
             GeditWindow     *window,
             GKeyFile        *kf,
             const gchar     *group,
             gboolean        *text_failed)
{
	gchar *uri = g_key_file_get_string (kf, group, "uri", NULL);
	gchar *text_id = g_key_file_get_string (kf, group, "text", NULL);
	gchar *charset = g_key_file_get_string (kf, group, "encoding", NULL);
	Restore *r = g_new0 (Restore, 1);
	GeditTab *tab = NULL;
	GeditDocument *doc;

	r->self = self;
	r->line = g_key_file_get_integer (kf, group, "line", NULL);
	r->column = g_key_file_get_integer (kf, group, "column", NULL);
	r->bookmarks = g_key_file_get_string (kf, group, "bookmarks", NULL);
	r->language = g_key_file_get_string (kf, group, "language", NULL);
	r->language_user = g_key_file_get_boolean (kf, group, "language-user", NULL);
	r->language_detected = g_key_file_get_boolean (kf, group, "language-detected", NULL);
	r->conflict_pending = g_key_file_get_boolean (kf, group, "conflict-pending", NULL);
	r->has_base = g_key_file_has_key (kf, group, "base-mtime", NULL);
	r->base_mtime = g_key_file_get_int64 (kf, group, "base-mtime", NULL);
	r->base_size = g_key_file_get_int64 (kf, group, "base-size", NULL);
	if (text_id != NULL)
	{
		r->text = read_text (self, text_id, text_failed);
	}

	if (uri == NULL)
	{
		/* a new document */
		if (r->text == NULL)
		{
			restore_free (r);
			goto out;
		}
		tab = gedit_window_create_tab (window, FALSE);
		doc = gedit_tab_get_document (tab);
		_gedit_document_apply_new_document_language (doc);
		apply_language (doc, r);
		apply_text (doc, r->text);
		place_cursor (doc, r->line, r->column);
		apply_bookmarks (doc, r->bookmarks);
		restore_free (r);
	}
	else
	{
		GFile *location = g_file_new_for_uri (uri);
		GflsEncoding *enc = charset != NULL ? gfls_encoding_new (charset) : NULL;

		if (r->text != NULL && g_file_is_native (location) && !g_file_query_exists (location, NULL))
		{
			/* deleted or moved: the unsaved changes with the name;
			 * saving creates the file again */
			tab = gedit_window_create_tab (window, FALSE);
			doc = gedit_tab_get_document (tab);
			gtk_source_file_set_location (gedit_document_get_file (doc), location);
			apply_language (doc, r);
			apply_text (doc, r->text);
			place_cursor (doc, r->line, r->column);
			apply_bookmarks (doc, r->bookmarks);
			restore_free (r);
			show_window_message (window, _("A file of your unsaved changes no longer exists."),
			                     _("Its changes were restored; saving creates the file again."));
		}
		else
		{
			tab = gedit_window_create_tab (window, FALSE);
			r->tab = tab;
			g_object_add_weak_pointer (G_OBJECT (tab), (gpointer *) &r->tab);
			r->state_id = g_signal_connect (tab, "notify::state", G_CALLBACK (restored_tab_state_cb), r);
			/* the cursor: by the loader when no text follows */
			gedit_tab_load_file (tab, location, enc,
			                     r->text == NULL ? r->line + 1 : 0,
			                     r->text == NULL ? r->column + 1 : 0, FALSE);
		}
		if (enc != NULL)
		{
			gfls_encoding_free (enc);
		}
		g_object_unref (location);
	}
out:
	g_free (uri);
	g_free (text_id);
	g_free (charset);
	return tab;
}

GeditWindow *
gedit_obs_session_restore (GeditApp *app)
{
	GeditObsSession *self = gedit_obs_session_get_default ();
	GKeyFile *kf;
	gchar *path;
	gint n_windows;
	gint active_window;
	gint wi;
	GeditWindow *result = NULL;
	gboolean needs_key = FALSE;
	gboolean text_failed = FALSE;
	gchar **groups;
	gint i;

	if (self->restored)
	{
		return NULL;
	}
	self->restored = TRUE;
	if (!self->owner || !restore_enabled (self))
	{
		return NULL;
	}
	kf = g_key_file_new ();
	path = session_path (self);
	if (!g_key_file_load_from_file (kf, path, G_KEY_FILE_NONE, NULL) ||
	    g_key_file_get_integer (kf, "session", "version", NULL) != 1)
	{
		g_free (path);
		g_key_file_unref (kf);
		return NULL;
	}
	g_free (path);

	groups = g_key_file_get_groups (kf, NULL);
	for (i = 0; groups[i] != NULL; i++)
	{
		needs_key |= g_key_file_has_key (kf, groups[i], "text", NULL);
	}
	g_strfreev (groups);
	/* the texts need the key: without it they stay stored, untouched,
	 * and this session stores nothing (D-SES-1) */
	if (needs_key && !ensure_key (self, FALSE))
	{
		self->blocked = TRUE;
	}

	n_windows = g_key_file_get_integer (kf, "session", "windows", NULL);
	active_window = g_key_file_get_integer (kf, "session", "active-window", NULL);
	for (wi = 0; wi < n_windows && wi < 64; wi++)
	{
		gchar *wgroup = g_strdup_printf ("window %d", wi);
		gint n_tabs = g_key_file_get_integer (kf, wgroup, "tabs", NULL);
		gint active_tab = g_key_file_get_integer (kf, wgroup, "active-tab", NULL);
		GeditWindow *window;
		GeditTab *active = NULL;
		gint ti;

		if (n_tabs <= 0)
		{
			g_free (wgroup);
			continue;
		}
		window = gedit_app_create_window (app, NULL);
		gtk_widget_show (GTK_WIDGET (window));
		for (ti = 0; ti < n_tabs && ti < 4096; ti++)
		{
			gchar *group = g_strdup_printf ("window %d tab %d", wi, ti);
			GeditTab *tab = restore_tab (self, window, kf, group, &text_failed);

			if (ti == active_tab || active == NULL)
			{
				active = tab != NULL ? tab : active;
			}
			g_free (group);
		}
		if (active != NULL)
		{
			gedit_window_set_active_tab (window, active);
		}
		if (gedit_window_get_active_tab (window) == NULL)
		{
			gtk_widget_destroy (GTK_WIDGET (window));
			g_free (wgroup);
			continue;
		}
		if (wi == active_window || result == NULL)
		{
			result = window;
		}
		g_free (wgroup);
	}
	if (result != NULL && (self->blocked || text_failed))
	{
		show_window_message (result,
		                     self->blocked ? _("The unsaved changes of the last session could not be restored.")
		                                   : _("Some unsaved changes of the last session could not be read."),
		                     self->blocked ? _("The keyring with their key is not available. They stay stored, "
		                                       "and ledit tries again the next time; this session is not stored.")
		                                   : NULL);
	}
	g_key_file_unref (kf);
	if (result != NULL)
	{
		gtk_window_present (GTK_WINDOW (result));
	}
	return result;
}

/* --- the end of the session ------------------------------------------------------------- */

gboolean
gedit_obs_session_hot_exit (GeditWindow *window,
                            gboolean     quitting_all)
{
	GeditObsSession *self = gedit_obs_session_get_default ();
	GList *windows;
	guint n;

	if (!self->owner || self->blocked || !restore_enabled (self))
	{
		return FALSE;
	}
	if (self->frozen)
	{
		return TRUE;
	}
	windows = main_windows (self);
	n = g_list_length (windows);
	g_list_free (windows);
	if (!quitting_all && n > 1)
	{
		return FALSE;
	}
	if (self->save_id != 0)
	{
		g_source_remove (self->save_id);
		self->save_id = 0;
	}
	if (!save_session (self))
	{
		return FALSE;
	}
	self->frozen = TRUE;
	return TRUE;
}

/* --- closed tabs (D-SES-2) ---------------------------------------------------------------- */

static gchar *
closed_path (GeditObsSession *self)
{
	return g_build_filename (self->dir, "closed-tabs", NULL);
}

static void
save_closed (GeditObsSession *self)
{
	GString *s;
	GList *l;
	gchar *path;

	if (!self->owner)
	{
		return;
	}
	path = closed_path (self);
	/* kept across restarts with the session (local files only) */
	if (!restore_enabled (self))
	{
		g_unlink (path);
		g_free (path);
		return;
	}
	s = g_string_new (NULL);
	for (l = self->closed.head; l != NULL; l = l->next)
	{
		GFile *f = g_file_new_for_uri (l->data);

		if (g_file_is_native (f))
		{
			g_string_append_printf (s, "%s\n", (const gchar *) l->data);
		}
		g_object_unref (f);
	}
	g_mkdir_with_parents (self->dir, 0700);
	write_private (path, s->str, s->len);
	g_string_free (s, TRUE);
	g_free (path);
}

static void
load_closed (GeditObsSession *self)
{
	gchar *path = closed_path (self);
	gchar *data = NULL;

	if (restore_enabled (self) && g_file_get_contents (path, &data, NULL, NULL))
	{
		gchar **lines = g_strsplit (data, "\n", -1);
		gint i;

		for (i = 0; lines[i] != NULL && self->closed.length < MAX_CLOSED; i++)
		{
			if (lines[i][0] != '\0' && g_uri_is_valid (lines[i], G_URI_FLAGS_NONE, NULL))
			{
				g_queue_push_tail (&self->closed, g_strdup (lines[i]));
			}
		}
		g_strfreev (lines);
	}
	g_free (data);
	g_free (path);
}

void
gedit_obs_session_push_closed (GFile *location)
{
	GeditObsSession *self = gedit_obs_session_get_default ();
	gchar *uri;
	GList *l;

	if (location == NULL || self->frozen)
	{
		return;
	}
	uri = g_file_get_uri (location);
	/* once, newest first */
	for (l = self->closed.head; l != NULL; l = l->next)
	{
		if (g_strcmp0 (l->data, uri) == 0)
		{
			g_free (l->data);
			g_queue_delete_link (&self->closed, l);
			break;
		}
	}
	g_queue_push_head (&self->closed, uri);
	while (self->closed.length > MAX_CLOSED)
	{
		g_free (g_queue_pop_tail (&self->closed));
	}
	save_closed (self);
	g_signal_emit (self, signals[SIGNAL_CLOSED_CHANGED], 0);
}

GFile *
gedit_obs_session_pop_closed (void)
{
	GeditObsSession *self = gedit_obs_session_get_default ();
	gchar *uri = g_queue_pop_head (&self->closed);
	GFile *f;

	if (uri == NULL)
	{
		return NULL;
	}
	f = g_file_new_for_uri (uri);
	g_free (uri);
	save_closed (self);
	g_signal_emit (self, signals[SIGNAL_CLOSED_CHANGED], 0);
	return f;
}

gboolean
gedit_obs_session_has_closed (void)
{
	return gedit_obs_session_get_default ()->closed.length > 0;
}

/* --- forget everything (D-SES-3) ----------------------------------------------------------- */

void
gedit_obs_session_forget_all (void)
{
	GeditObsSession *self = gedit_obs_session_get_default ();
	TeplMetadataManager *mm = tepl_metadata_manager_get_singleton ();
	GtkRecentManager *rm = gtk_recent_manager_get_default ();
	GList *items;
	GList *l;
	GList *windows;
	gchar *p;

	/* positions in documents (gedit's metadata) */
	tepl_metadata_manager_trim (mm, 0);
	{
		GFile *file = tepl_abstract_factory_create_metadata_manager_file (tepl_abstract_factory_get_singleton ());

		if (file != NULL)
		{
			tepl_metadata_manager_save_to_disk (mm, file, FALSE, NULL);
			g_object_unref (file);
		}
	}

	/* the recently used files that ledit added */
	items = gtk_recent_manager_get_items (rm);
	for (l = items; l != NULL; l = l->next)
	{
		GtkRecentInfo *info = l->data;

		if (gtk_recent_info_has_application (info, g_get_application_name ()))
		{
			gtk_recent_manager_remove_item (rm, gtk_recent_info_get_uri (info), NULL);
		}
	}
	g_list_free_full (items, (GDestroyNotify) gtk_recent_info_unref);

	/* the closed tabs */
	g_queue_clear_full (&self->closed, g_free);
	p = closed_path (self);
	g_unlink (p);
	g_free (p);
	g_signal_emit (self, signals[SIGNAL_CLOSED_CHANGED], 0);

	/* the stored unsaved texts, and their key: copies of the files (a
	 * backup) can no longer be read */
	if (self->owner)
	{
		delete_session_files (self, NULL);
	}
	secret_password_clear_sync (&key_schema, NULL, NULL, "purpose", "session-texts", NULL);
	memset (self->key, 0, sizeof self->key);
	self->key_state = KEY_UNKNOWN;
	self->blocked = FALSE;
	/* the texts of the open documents are stored again at their next
	 * change, under the new key */
	windows = main_windows (self);
	for (l = windows; l != NULL; l = l->next)
	{
		GList *docs = gedit_window_get_documents (l->data);
		GList *d;

		for (d = docs; d != NULL; d = d->next)
		{
			doc_info (d->data)->written = 0;
		}
		g_list_free (docs);
	}
	g_list_free (windows);
}

/* --- set-up ------------------------------------------------------------------------------- */

static void
restore_setting_cb (GSettings       *settings,
                    const gchar     *key,
                    GeditObsSession *self)
{
	if (!g_settings_get_boolean (settings, key))
	{
		/* off: nothing of the session stays stored */
		if (self->save_id != 0)
		{
			g_source_remove (self->save_id);
			self->save_id = 0;
		}
		if (self->owner && !self->blocked)
		{
			delete_session_files (self, NULL);
		}
		save_closed (self);
	}
	else
	{
		schedule_save (self);
	}
}

static void
gedit_obs_session_finalize (GObject *object)
{
	GeditObsSession *self = GEDIT_OBS_SESSION (object);

	memset (self->key, 0, sizeof self->key);
	g_queue_clear_full (&self->closed, g_free);
	g_clear_object (&self->settings);
	g_free (self->dir);
	if (self->lock_fd >= 0)
	{
		close (self->lock_fd);
	}
	G_OBJECT_CLASS (gedit_obs_session_parent_class)->finalize (object);
}

static void
gedit_obs_session_class_init (GeditObsSessionClass *klass)
{
	G_OBJECT_CLASS (klass)->finalize = gedit_obs_session_finalize;
	signals[SIGNAL_CLOSED_CHANGED] = g_signal_new ("closed-changed", G_TYPE_FROM_CLASS (klass),
	                                               G_SIGNAL_RUN_LAST, 0, NULL, NULL, NULL,
	                                               G_TYPE_NONE, 0);
}

static void
gedit_obs_session_init (GeditObsSession *self)
{
	gchar *lock;

	self->settings = g_settings_new (GEDIT_OBS_SCHEMA);
	self->dir = g_build_filename (g_get_user_state_dir (), "ledit", NULL);
	self->lock_fd = -1;
	g_queue_init (&self->closed);
	if (g_mkdir_with_parents (self->dir, 0700) == 0)
	{
		g_chmod (self->dir, 0700);
		lock = g_build_filename (self->dir, "session.lock", NULL);
		self->lock_fd = open (lock, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
		/* one instance owns the session; with --standalone the others
		 * neither restore nor store it */
		self->owner = self->lock_fd >= 0 && flock (self->lock_fd, LOCK_EX | LOCK_NB) == 0;
		g_free (lock);
	}
	if (self->owner)
	{
		load_closed (self);
	}
	g_signal_connect (self->settings, "changed::" GEDIT_OBS_KEY_RESTORE_SESSION,
	                  G_CALLBACK (restore_setting_cb), self);
}

GeditObsSession *
gedit_obs_session_get_default (void)
{
	static GeditObsSession *instance = NULL;

	if (instance == NULL)
	{
		instance = g_object_new (GEDIT_TYPE_OBS_SESSION, NULL);
	}
	return instance;
}

void
gedit_obs_session_start (GeditApp *app)
{
	GeditObsSession *self = gedit_obs_session_get_default ();

	if (self->app != NULL)
	{
		return;
	}
	self->app = app;
	g_object_add_weak_pointer (G_OBJECT (app), (gpointer *) &self->app);
	g_signal_connect (app, "window-added", G_CALLBACK (window_added_cb), self);
	g_signal_connect (app, "window-removed", G_CALLBACK (window_removed_cb), self);
}
