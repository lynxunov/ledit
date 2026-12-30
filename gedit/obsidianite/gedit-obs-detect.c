/* SPDX-FileCopyrightText: 2026 ledit contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * 1.7.0: automatic type detection while writing (D-DET-1), for one tab.
 *
 * Only documents without a file, never once the user chose a type (the
 * language menu, a modeline through the modelines plugin, or Undo of a
 * detection). Runs right after a paste, otherwise after 0.7 s without
 * typing, never during an input method's composition. The judgement
 * (obs-detect.c) runs in a worker thread on a copy of the text; a result
 * that arrives after a newer change is dropped. A detection shows a message
 * with Undo; Undo is the user's choice. All text deleted: the type of a new
 * document again.
 */

#include "config.h"
#include "gedit-obs-detect.h"

#include <glib/gi18n.h>
#include <tepl/tepl.h>
#include "gedit-obs-settings.h"
#include "obs-detect.h"
#include "gedit-tab.h"
#include "gedit-tab-private.h"
#include "gedit-document.h"
#include "gedit-document-private.h"

#define PAUSE_MS       700
#define MESSAGE_SECS   10

struct _GeditObsDetect
{
	GObject parent;

	GeditTab *tab;          /* weak */
	GeditDocument *doc;     /* weak */
	GtkTextView *view;      /* weak */
	GSettings *settings;

	guint timeout_id;
	guint message_timeout_id;
	guint64 generation;     /* changes of the text */
	guint64 judged;         /* the generation last judged */
	GtkWidget *message;     /* the info bar shown, or NULL */
	GtkSourceLanguage *before;  /* the type before the last detection */

	gint64 paste_time;      /* when a paste began, or 0 */
	guint composing : 1;
	guint undone : 1;
};

G_DEFINE_TYPE (GeditObsDetect, gedit_obs_detect, G_TYPE_OBJECT)

static gboolean
eligible (GeditObsDetect *self)
{
	return self->doc != NULL && self->tab != NULL && !self->undone &&
	       g_settings_get_boolean (self->settings, GEDIT_OBS_KEY_DETECT_LANGUAGE) &&
	       _gedit_document_is_untitled (self->doc) &&
	       !_gedit_document_get_language_set_by_user (self->doc) &&
	       gedit_tab_get_state (self->tab) == GEDIT_TAB_STATE_NORMAL &&
	       !_gedit_tab_is_large (self->tab);
}

static void
hide_message (GeditObsDetect *self)
{
	if (self->message_timeout_id != 0)
	{
		g_source_remove (self->message_timeout_id);
		self->message_timeout_id = 0;
	}
	if (self->message != NULL && self->tab != NULL && _gedit_tab_get_info_bar (self->tab) == self->message)
	{
		gedit_tab_set_info_bar (self->tab, NULL);
	}
	if (self->message != NULL)
	{
		g_object_remove_weak_pointer (G_OBJECT (self->message), (gpointer *) &self->message);
		self->message = NULL;
	}
}

static gboolean
message_timeout_cb (gpointer data)
{
	GeditObsDetect *self = data;

	self->message_timeout_id = 0;
	hide_message (self);
	return G_SOURCE_REMOVE;
}

static void
message_response_cb (GtkInfoBar     *bar,
                     gint            response,
                     GeditObsDetect *self)
{
	if (response == GTK_RESPONSE_REJECT && self->doc != NULL)
	{
		/* Undo: the type before, as the user's choice; no more
		 * detection for this document */
		self->undone = TRUE;
		gedit_document_set_language (self->doc, self->before);
	}
	hide_message (self);
}

static void
show_message (GeditObsDetect    *self,
              GtkSourceLanguage *lang)
{
	TeplInfoBar *bar;
	gchar *text;
	GtkWidget *existing = _gedit_tab_get_info_bar (self->tab);

	hide_message (self);
	/* a message of loading or saving is more important */
	if (existing != NULL)
	{
		return;
	}
	bar = tepl_info_bar_new ();
	gtk_info_bar_set_message_type (GTK_INFO_BAR (bar), GTK_MESSAGE_INFO);
	/* Translators: %s is a type of document, such as "Python 3" or "Markdown" */
	text = g_strdup_printf (_("Detected type: %s"), gtk_source_language_get_name (lang));
	tepl_info_bar_add_primary_message (bar, text);
	g_free (text);
	gtk_info_bar_add_button (GTK_INFO_BAR (bar), _("_Undo"), GTK_RESPONSE_REJECT);
	tepl_info_bar_set_icon_from_message_type (bar, TRUE);
	tepl_info_bar_setup_close_button (bar);
	g_signal_connect (bar, "response", G_CALLBACK (message_response_cb), self);
	gtk_widget_show (GTK_WIDGET (bar));
	self->message = GTK_WIDGET (bar);
	g_object_add_weak_pointer (G_OBJECT (bar), (gpointer *) &self->message);
	gedit_tab_set_info_bar (self->tab, GTK_WIDGET (bar));
	self->message_timeout_id = g_timeout_add_seconds (MESSAGE_SECS, message_timeout_cb, self);
}

typedef struct
{
	gchar *text;
	gsize len;
	guint64 generation;
	const gchar *id;   /* static */
	gboolean modeline;
} Job;

static void
job_free (gpointer data)
{
	Job *job = data;

	g_free (job->text);
	g_free (job);
}

static void
job_thread (GTask        *task,
            gpointer      source,
            gpointer      task_data,
            GCancellable *cancellable)
{
	Job *job = task_data;

	job->modeline = obs_detect_has_modeline (job->text, job->len);
	if (!job->modeline)
	{
		job->id = obs_detect_language (job->text, job->len);
	}
	g_task_return_boolean (task, TRUE);
}

static void
job_done_cb (GObject      *source,
             GAsyncResult *result,
             gpointer      data)
{
	GeditObsDetect *self = GEDIT_OBS_DETECT (source);
	Job *job = g_task_get_task_data (G_TASK (result));
	GtkSourceLanguage *lang;
	GtkSourceLanguage *current;

	/* a newer change, or no longer eligible: dropped */
	if (job->generation != self->generation || !eligible (self) || job->modeline || job->id == NULL)
	{
		return;
	}
	lang = gtk_source_language_manager_get_language (gtk_source_language_manager_get_default (), job->id);
	current = gtk_source_buffer_get_language (GTK_SOURCE_BUFFER (self->doc));
	if (lang == NULL || lang == current)
	{
		return;
	}
	self->before = current;
	_gedit_document_set_detected_language (self->doc, lang);
	show_message (self, lang);
}

static void
judge (GeditObsDetect *self)
{
	GtkTextBuffer *buffer = GTK_TEXT_BUFFER (self->doc);
	GtkTextIter start;
	GtkTextIter end;
	Job *job;
	GTask *task;
	gint chars;

	if (!eligible (self) || self->judged == self->generation)
	{
		return;
	}
	self->judged = self->generation;
	chars = gtk_text_buffer_get_char_count (buffer);
	if (chars == 0)
	{
		hide_message (self);
		_gedit_document_reset_detected_language (self->doc);
		return;
	}
	gtk_text_buffer_get_bounds (buffer, &start, &end);
	/* JSON is judged whole up to its limit; beyond it, the sample only */
	if (chars > OBS_DETECT_JSON_MAX)
	{
		gtk_text_buffer_get_iter_at_offset (buffer, &end, OBS_DETECT_SAMPLE);
	}
	job = g_new0 (Job, 1);
	job->text = gtk_text_buffer_get_text (buffer, &start, &end, TRUE);
	job->len = strlen (job->text);
	job->generation = self->generation;
	task = g_task_new (self, NULL, job_done_cb, NULL);
	g_task_set_task_data (task, job, job_free);
	g_task_set_priority (task, G_PRIORITY_LOW);
	g_task_run_in_thread (task, job_thread);
	g_object_unref (task);
}

static gboolean
timeout_cb (gpointer data)
{
	GeditObsDetect *self = data;

	/* never in the middle of a composition: wait for it */
	if (self->composing)
	{
		return G_SOURCE_CONTINUE;
	}
	self->timeout_id = 0;
	judge (self);
	return G_SOURCE_REMOVE;
}

static void
schedule (GeditObsDetect *self,
          guint           ms)
{
	if (self->timeout_id != 0)
	{
		g_source_remove (self->timeout_id);
	}
	self->timeout_id = g_timeout_add (ms, timeout_cb, self);
}

static void
changed_cb (GtkTextBuffer  *buffer,
            GeditObsDetect *self)
{
	self->generation++;
	if (!eligible (self))
	{
		return;
	}
	/* the text of a paste: at once (a paste with nothing to insert
	 * leaves the mark; it expires after a second) */
	if (self->paste_time != 0 && g_get_monotonic_time () - self->paste_time < G_USEC_PER_SEC)
	{
		self->paste_time = 0;
		schedule (self, 0);
	}
	else
	{
		schedule (self, PAUSE_MS);
	}
}

static void
paste_cb (GtkTextView    *view,
          GeditObsDetect *self)
{
	/* before the default handler: the text comes in it (from this
	 * process's own clipboard) or later (read asynchronously) */
	self->paste_time = g_get_monotonic_time ();
}

static void
preedit_cb (GtkTextView    *view,
            const gchar    *preedit,
            GeditObsDetect *self)
{
	self->composing = preedit != NULL && preedit[0] != '\0';
}

static void
setting_cb (GSettings      *settings,
            const gchar    *key,
            GeditObsDetect *self)
{
	if (g_settings_get_boolean (settings, key))
	{
		self->judged = 0;
		schedule (self, 0);
	}
}

static void
gedit_obs_detect_dispose (GObject *object)
{
	GeditObsDetect *self = GEDIT_OBS_DETECT (object);

	if (self->timeout_id != 0)
	{
		g_source_remove (self->timeout_id);
		self->timeout_id = 0;
	}
	if (self->message_timeout_id != 0)
	{
		g_source_remove (self->message_timeout_id);
		self->message_timeout_id = 0;
	}
	if (self->message != NULL)
	{
		g_object_remove_weak_pointer (G_OBJECT (self->message), (gpointer *) &self->message);
		self->message = NULL;
	}
	if (self->doc != NULL)
	{
		g_signal_handlers_disconnect_by_data (self->doc, self);
		g_object_remove_weak_pointer (G_OBJECT (self->doc), (gpointer *) &self->doc);
		self->doc = NULL;
	}
	if (self->view != NULL)
	{
		g_signal_handlers_disconnect_by_data (self->view, self);
		g_object_remove_weak_pointer (G_OBJECT (self->view), (gpointer *) &self->view);
		self->view = NULL;
	}
	if (self->tab != NULL)
	{
		g_object_remove_weak_pointer (G_OBJECT (self->tab), (gpointer *) &self->tab);
		self->tab = NULL;
	}
	if (self->settings != NULL)
	{
		g_signal_handlers_disconnect_by_data (self->settings, self);
		g_clear_object (&self->settings);
	}
	G_OBJECT_CLASS (gedit_obs_detect_parent_class)->dispose (object);
}

static void
gedit_obs_detect_class_init (GeditObsDetectClass *klass)
{
	G_OBJECT_CLASS (klass)->dispose = gedit_obs_detect_dispose;
}

static void
gedit_obs_detect_init (GeditObsDetect *self)
{
}

GeditObsDetect *
gedit_obs_detect_new (GeditTab *tab)
{
	GeditObsDetect *self = g_object_new (GEDIT_TYPE_OBS_DETECT, NULL);

	self->tab = tab;
	g_object_add_weak_pointer (G_OBJECT (tab), (gpointer *) &self->tab);
	self->view = GTK_TEXT_VIEW (gedit_tab_get_view (tab));
	g_object_add_weak_pointer (G_OBJECT (self->view), (gpointer *) &self->view);
	self->doc = gedit_tab_get_document (tab);
	g_object_add_weak_pointer (G_OBJECT (self->doc), (gpointer *) &self->doc);
	self->settings = g_settings_new (GEDIT_OBS_SCHEMA);

	g_signal_connect (self->doc, "changed", G_CALLBACK (changed_cb), self);
	g_signal_connect (self->view, "paste-clipboard", G_CALLBACK (paste_cb), self);
	g_signal_connect (self->view, "preedit-changed", G_CALLBACK (preedit_cb), self);
	g_signal_connect (self->settings, "changed::" GEDIT_OBS_KEY_DETECT_LANGUAGE, G_CALLBACK (setting_cb), self);
	return self;
}

gboolean
gedit_obs_detect_is_pending (GeditObsDetect *self)
{
	g_return_val_if_fail (GEDIT_IS_OBS_DETECT (self), FALSE);
	return self->timeout_id != 0 || self->judged != self->generation;
}

void
gedit_obs_detect_init_languages (void)
{
	static gboolean done = FALSE;
	GtkSourceLanguageManager *lm = gtk_source_language_manager_get_default ();
	const gchar * const *dirs;
	const gchar *own = g_getenv ("GEDIT_OBSIDIANITE_LANGS_DIR");
	GPtrArray *path;
	guint i;

	if (done)
	{
		return;
	}
	done = TRUE;
	dirs = gtk_source_language_manager_get_search_path (lm);
	path = g_ptr_array_new ();
	for (i = 0; dirs != NULL && dirs[i] != NULL; i++)
	{
		g_ptr_array_add (path, (gpointer) dirs[i]);
	}
	/* after the system's: their languages win */
	g_ptr_array_add (path, (gpointer) (own != NULL && g_path_is_absolute (own) ? own : GEDIT_OBS_LANGS_DIR));
	g_ptr_array_add (path, NULL);
	gtk_source_language_manager_set_search_path (lm, (gchar **) path->pdata);
	g_ptr_array_free (path, TRUE);
}
