/* SPDX-FileCopyrightText: 2026 ledit contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "config.h"
#include "gedit-obs-large-view.h"
#include <string.h>
#include <math.h>
#include <glib/gi18n.h>
#include "obs-large-core.h"
#include <gtksourceview/gtksource.h>

#define LAYOUT_CACHE_MAX   512
#define WARN_SIZE          ((guint64) 4 << 30)

typedef struct
{
	guint64 row;
	guint64 start;          /* raw byte range of the row */
	guint64 end;
	gboolean complete;      /* end found (not truncated by scan cap) */
	gchar *text;            /* UTF-8 */
	PangoLayout *layout;
	PangoAttrList *attrs;   /* syntax highlighting, for hl_serial */
	guint hl_serial;        /* 0: not highlighted */
	gboolean attrs_set;     /* attrs given to the layout */
} RowEntry;

struct _GeditObsLargeView
{
	GtkBox parent_instance;

	ObsSource *src;
	ObsLineIndex *idx;
	GThread *worker;
	GCancellable *cancellable;
	gint progress_pending;     /* atomic */
	gint worker_done;          /* atomic */

	GtkWidget *info_bar;
	GtkWidget *info_label;
	GtkWidget *area;
	GtkAdjustment *vadj;
	GtkWidget *find_entry;
	GtkWidget *case_check;
	GtkWidget *status_label;
	GtkWidget *line_entry;

	PangoFontDescription *font;
	gint line_h;
	gint char_w;

	GHashTable *cache;         /* guint64* row → RowEntry* */
	GQueue *lru;               /* guint64* rows, most recent at head */

	gboolean byte_mode;
	guint64 n_rows;

	/* search */
	GCancellable *search_cancellable;
	gboolean have_match;
	guint64 match_off;
	guint64 match_len;

	gint64 created_us;
	gint64 first_paint_us;
	gint64 last_draw_us;

	/* windowed syntax highlighting (1.5.0, D-LAZY-6) */
	GtkSourceLanguage *hl_lang;
	GtkSourceStyleScheme *hl_scheme;
	GtkSourceBuffer *hl_buf;
	guint hl_serial;
	guint hl_buf_serial;       /* hl_serial of the buffer's content */
	guint64 hl_start;          /* rows in the buffer: [hl_start, hl_end) */
	guint64 hl_end;
	guint hl_idle;
	gboolean hl_have_fg;
	gboolean hl_have_bg;
	GdkRGBA hl_fg;
	GdkRGBA hl_bg;
	PangoLayout *num_layout;

	gboolean disposed;
};

enum
{
	SIGNAL_OPEN_EDITABLE_COPY,
	N_SIGNALS
};

static guint signals[N_SIGNALS];

G_DEFINE_TYPE (GeditObsLargeView, gedit_obs_large_view, GTK_TYPE_BOX)

static void
row_entry_free (gpointer p)
{
	RowEntry *e = p;

	g_free (e->text);
	g_clear_object (&e->layout);
	g_clear_pointer (&e->attrs, pango_attr_list_unref);
	g_free (e);
}

static void
cache_clear (GeditObsLargeView *self)
{
	g_hash_table_remove_all (self->cache);
	g_queue_clear_full (self->lru, g_free);
}

/* ---- geometry -------------------------------------------------------------- */

static guint
unit_of (GeditObsLargeView *self)
{
	return obs_encoding_unit (obs_source_get_encoding (self->src));
}

static void
update_rows (GeditObsLargeView *self)
{
	guint64 old_rows = self->n_rows;
	gboolean old_mode = self->byte_mode;
	guint64 payload = obs_source_get_size (self->src) - obs_source_get_bom_len (self->src);

	if (!self->byte_mode && obs_line_index_get_max_line_len (self->idx) > OBS_BYTE_MODE_LINE_LIMIT)
	{
		self->byte_mode = TRUE;
	}

	if (self->byte_mode)
	{
		self->n_rows = MAX ((guint64) 1, (payload + OBS_BYTE_ROW_WIDTH - 1) / OBS_BYTE_ROW_WIDTH);
	}
	else
	{
		self->n_rows = obs_line_index_estimate_n_lines (self->idx);
	}

	if (old_mode != self->byte_mode)
	{
		cache_clear (self);
		gtk_adjustment_set_value (self->vadj, 0);
	}

	if (old_rows != self->n_rows || old_mode != self->byte_mode)
	{
		gtk_adjustment_set_upper (self->vadj, (gdouble) self->n_rows);
	}
}

static void
update_info (GeditObsLargeView *self)
{
	gchar *size = g_format_size (obs_source_get_size (self->src));
	gchar *lines;
	gchar *msg;

	if (self->byte_mode)
	{
		lines = g_strdup (_("very long lines: shown in fixed-width byte rows"));
	}
	else if (obs_line_index_is_complete (self->idx))
	{
		gchar *n = g_strdup_printf ("%" G_GUINT64_FORMAT, obs_line_index_get_n_lines (self->idx));

		/* Translators: %s is a number of lines. */
		lines = g_strdup_printf (_("%s lines"), n);
		g_free (n);
	}
	else
	{
		guint64 done = obs_line_index_get_indexed_bytes (self->idx);
		guint64 total = MAX (obs_source_get_size (self->src), (guint64) 1);
		lines = g_strdup_printf (_("indexing lines… %u%%"), (guint) (done * 100 / total));
	}

	msg = g_strdup_printf (_("Large file (%s, %s, %s). Shown read-only to stay fast."),
	                       size, lines, obs_encoding_to_charset (obs_source_get_encoding (self->src)));
	gtk_label_set_text (GTK_LABEL (self->info_label), msg);

	g_free (msg);
	g_free (lines);
	g_free (size);
}

/* ---- index worker ------------------------------------------------------------ */

static gboolean
progress_idle_cb (gpointer user_data)
{
	GeditObsLargeView *self = user_data;

	g_atomic_int_set (&self->progress_pending, 0);
	if (self->disposed)
	{
		return G_SOURCE_REMOVE;
	}
	update_rows (self);
	update_info (self);
	gtk_widget_queue_draw (self->area);
	return G_SOURCE_REMOVE;
}

static void
index_progress_cb (guint64  done,
                   guint64  total,
                   gpointer user_data)
{
	GeditObsLargeView *self = user_data;

	/* Coalesce: at most one pending main-loop update. */
	if (g_atomic_int_compare_and_exchange (&self->progress_pending, 0, 1))
	{
		g_idle_add_full (G_PRIORITY_DEFAULT_IDLE, progress_idle_cb,
		                 g_object_ref (self), g_object_unref);
	}
}

static gpointer
index_worker (gpointer user_data)
{
	GeditObsLargeView *self = user_data;

	obs_line_index_build (self->idx, self->cancellable, index_progress_cb, self);
	g_atomic_int_set (&self->worker_done, 1);
	index_progress_cb (0, 0, self);
	return NULL;
}

void
gedit_obs_large_view_wait_index (GeditObsLargeView *self)
{
	g_return_if_fail (GEDIT_IS_OBS_LARGE_VIEW (self));

	if (self->worker != NULL)
	{
		g_thread_join (self->worker);
		self->worker = NULL;
	}
	update_rows (self);
	update_info (self);
}

/* ---- rows ---------------------------------------------------------------------- */

static guint64
align_forward (GeditObsLargeView *self,
               guint64            pos)
{
	guint64 size = obs_source_get_size (self->src);
	guint64 bom = obs_source_get_bom_len (self->src);

	if (pos >= size)
	{
		return size;
	}

	if (unit_of (self) == 2)
	{
		return ((pos - bom) % 2 == 0) ? pos : MIN (pos + 1, size);
	}

	if (obs_source_get_encoding (self->src) == OBS_ENC_UTF8)
	{
		guint i;
		guint8 b;

		/* Skip at most 3 continuation bytes. */
		for (i = 0; i < 3 && pos < size; i++)
		{
			if (obs_source_read (self->src, pos, &b, 1) != 1 || (b & 0xC0) != 0x80)
			{
				break;
			}
			pos++;
		}
	}

	return pos;
}

static RowEntry *
compute_row (GeditObsLargeView *self,
             guint64            row,
             const RowEntry    *prev)
{
	RowEntry *e = g_new0 (RowEntry, 1);
	guint64 size = obs_source_get_size (self->src);
	gboolean truncated = FALSE;
	const guint8 *ptr;
	gsize len;

	e->row = row;

	if (self->byte_mode)
	{
		guint64 bom = obs_source_get_bom_len (self->src);

		e->start = align_forward (self, bom + row * OBS_BYTE_ROW_WIDTH);
		e->end = align_forward (self, MIN (size, bom + (row + 1) * OBS_BYTE_ROW_WIDTH));
		e->complete = TRUE;
	}
	else
	{
		if (prev != NULL && prev->row + 1 == row && prev->complete)
		{
			e->start = prev->end + unit_of (self);
		}
		else if (!obs_line_index_line_to_offset (self->idx, row, &e->start))
		{
			g_free (e);
			return NULL;   /* not indexed yet */
		}

		e->complete = obs_line_end (self->src, e->start, OBS_RENDER_LINE_CAP + 4, &e->end);
		if (e->start > size)
		{
			e->start = size;
		}
	}

	len = (gsize) (e->end - e->start);
	ptr = obs_source_peek (self->src, e->start, len);
	e->text = ptr != NULL ? obs_row_to_utf8 (obs_source_get_encoding (self->src), ptr, len, &truncated)
	                      : g_strdup ("");

	if (!self->byte_mode && (!e->complete || truncated))
	{
		gchar *t = g_strconcat (e->text, _(" … [line truncated]"), NULL);
		g_free (e->text);
		e->text = t;
	}

	return e;
}

static RowEntry *
get_row (GeditObsLargeView *self,
         guint64            row,
         const RowEntry    *prev)
{
	RowEntry *e = g_hash_table_lookup (self->cache, &row);

	if (e != NULL)
	{
		return e;
	}

	e = compute_row (self, row, prev);
	if (e == NULL)
	{
		return NULL;
	}

	{
		guint64 *key = g_new (guint64, 1);

		*key = row;
		g_hash_table_insert (self->cache, key, e);
		g_queue_push_head (self->lru, g_memdup2 (&row, sizeof row));
	}

	while (g_queue_get_length (self->lru) > LAYOUT_CACHE_MAX)
	{
		guint64 *old = g_queue_pop_tail (self->lru);
		g_hash_table_remove (self->cache, old);
		g_free (old);
	}

	return e;
}

gchar *
gedit_obs_large_view_get_row_text (GeditObsLargeView *self,
                                   guint64            row)
{
	RowEntry *e = get_row (self, row, NULL);
	return e != NULL ? g_strdup (e->text) : NULL;
}

/* ---- syntax highlighting -------------------------------------------------------- */

/* 1.5.0 (D-LAZY-6): the rows on screen are highlighted with the
 * GtkSourceView engine gedit uses, on a window of HL_CONTEXT rows before
 * them (so that comments, strings and code blocks opened above are known)
 * and one page after. The engine has no state to resume from (D-LAZY-1):
 * a construct opened more than HL_CONTEXT rows above may be shown
 * differently than in the editor. Font sizes are left out (fixed rows). */
#define HL_CONTEXT 160
#define HL_BUF_MAX_ROWS 20000   /* forward scrolling appends up to this */
static gint visible_rows (GeditObsLargeView *self);
#define HL_MAX_ROW_BYTES 4096   /* longer rows (minified files) stay plain */

static void
tag_to_attrs (GtkTextTag    *tag,
              PangoAttrList *list,
              guint          a,
              guint          b)
{
	gboolean set;
	PangoAttribute *at;

	g_object_get (tag, "foreground-set", &set, NULL);
	if (set)
	{
		GdkRGBA *c = NULL;

		g_object_get (tag, "foreground-rgba", &c, NULL);
		if (c != NULL)
		{
			at = pango_attr_foreground_new ((guint16) (c->red * 65535), (guint16) (c->green * 65535),
			                                (guint16) (c->blue * 65535));
			at->start_index = a;
			at->end_index = b;
			pango_attr_list_change (list, at);
			gdk_rgba_free (c);
		}
	}
	g_object_get (tag, "background-set", &set, NULL);
	if (set)
	{
		GdkRGBA *c = NULL;

		g_object_get (tag, "background-rgba", &c, NULL);
		if (c != NULL)
		{
			at = pango_attr_background_new ((guint16) (c->red * 65535), (guint16) (c->green * 65535),
			                                (guint16) (c->blue * 65535));
			at->start_index = a;
			at->end_index = b;
			pango_attr_list_change (list, at);
			gdk_rgba_free (c);
		}
	}
	g_object_get (tag, "weight-set", &set, NULL);
	if (set)
	{
		gint w;

		g_object_get (tag, "weight", &w, NULL);
		at = pango_attr_weight_new ((PangoWeight) w);
		at->start_index = a;
		at->end_index = b;
		pango_attr_list_change (list, at);
	}
	g_object_get (tag, "style-set", &set, NULL);
	if (set)
	{
		PangoStyle st;

		g_object_get (tag, "style", &st, NULL);
		at = pango_attr_style_new (st);
		at->start_index = a;
		at->end_index = b;
		pango_attr_list_change (list, at);
	}
	g_object_get (tag, "underline-set", &set, NULL);
	if (set)
	{
		PangoUnderline u;

		g_object_get (tag, "underline", &u, NULL);
		at = pango_attr_underline_new (u);
		at->start_index = a;
		at->end_index = b;
		pango_attr_list_change (list, at);
	}
	g_object_get (tag, "strikethrough-set", &set, NULL);
	if (set)
	{
		gboolean on;

		g_object_get (tag, "strikethrough", &on, NULL);
		at = pango_attr_strikethrough_new (on);
		at->start_index = a;
		at->end_index = b;
		pango_attr_list_change (list, at);
	}
}

/* the attributes of @line of the highlighting buffer (its tags in order of
 * priority, the later ones win as in GtkTextView) */
static PangoAttrList *
line_attrs (GeditObsLargeView *self,
            gint               line)
{
	GtkTextBuffer *buf = GTK_TEXT_BUFFER (self->hl_buf);
	PangoAttrList *list = pango_attr_list_new ();
	GtkTextIter it;
	GtkTextIter end;

	gtk_text_buffer_get_iter_at_line (buf, &it, line);
	end = it;
	if (!gtk_text_iter_ends_line (&end))
	{
		gtk_text_iter_forward_to_line_end (&end);
	}
	while (gtk_text_iter_compare (&it, &end) < 0)
	{
		GtkTextIter next = it;
		GSList *tags;
		GSList *l;

		if (!gtk_text_iter_forward_to_tag_toggle (&next, NULL) || gtk_text_iter_compare (&next, &end) > 0)
		{
			next = end;
		}
		tags = gtk_text_iter_get_tags (&it);
		for (l = tags; l != NULL; l = l->next)
		{
			tag_to_attrs (l->data, list, (guint) gtk_text_iter_get_line_index (&it),
			              gtk_text_iter_get_line (&next) == line ? (guint) gtk_text_iter_get_line_index (&next)
			                                                     : G_MAXUINT);
		}
		g_slist_free (tags);
		if (gtk_text_iter_equal (&next, &it))
		{
			break;
		}
		it = next;
	}
	return list;
}

static gboolean
hl_active (GeditObsLargeView *self)
{
	return self->hl_lang != NULL && !self->byte_mode && !self->disposed;
}

/* highlights the rows from @first on (one page and a little more) */
/* appends rows [from, to) to @text, one line each (rows that are too long,
 * empty); returns the row it stopped at (rows not known yet) */
static guint64
append_rows (GeditObsLargeView *self,
             GString           *text,
             guint64            from,
             guint64            to,
             guint64            cache_from,
             gboolean           first_line)
{
	RowEntry *prev = NULL;
	RowEntry *own = NULL;
	guint64 r;

	for (r = from; r < to; r++)
	{
		RowEntry *e = g_hash_table_lookup (self->cache, &r);

		if (e == NULL && r >= cache_from)
		{
			e = get_row (self, r, prev);
		}
		else if (e == NULL)
		{
			/* context rows are not kept in the row cache; the previous one
			 * (prev) is freed only once the next is computed from it */
			RowEntry *next = compute_row (self, r, prev);

			g_clear_pointer (&own, row_entry_free);
			e = own = next;
		}
		if (e == NULL)
		{
			break;
		}
		if (!first_line || r > from)
		{
			g_string_append_c (text, '\n');
		}
		/* very long rows do not take the engine's time: shown plain */
		if (strlen (e->text) <= HL_MAX_ROW_BYTES)
		{
			gsize at = text->len;
			gsize k;

			g_string_append (text, e->text);
			/* one row is one line of the buffer: GtkTextBuffer also breaks
			 * lines at CR, U+2028 and U+2029 (same byte lengths kept) */
			for (k = at; k < text->len; k++)
			{
				guchar ch = (guchar) text->str[k];

				if (ch == '\r')
				{
					text->str[k] = ' ';
				}
				else if (ch == 0xE2 && k + 2 < text->len && (guchar) text->str[k + 1] == 0x80 &&
				         ((guchar) text->str[k + 2] == 0xA8 || (guchar) text->str[k + 2] == 0xA9))
				{
					text->str[k] = text->str[k + 1] = text->str[k + 2] = ' ';
				}
			}
		}
		prev = e;
	}
	g_clear_pointer (&own, row_entry_free);
	return r;
}

/* highlights the rows from @first on (two pages): rows following the
 * buffer's are appended to it (scrolling down costs only the new rows),
 * else the buffer is filled again from HL_CONTEXT rows above */
static void
highlight_window (GeditObsLargeView *self,
                  guint64            first)
{
	guint64 end = MIN (self->n_rows, first + (guint64) visible_rows (self) * 2 + 4);
	GtkTextBuffer *buf;
	GtkTextIter a;
	GtkTextIter b;
	guint64 r;
	gboolean valid;

	if (!hl_active (self) || first >= end)
	{
		return;
	}
	if (self->hl_buf == NULL)
	{
		self->hl_buf = gtk_source_buffer_new (NULL);
		gtk_source_buffer_set_highlight_matching_brackets (self->hl_buf, FALSE);
		self->hl_buf_serial = 0;
	}
	buf = GTK_TEXT_BUFFER (self->hl_buf);
	valid = self->hl_buf_serial == self->hl_serial;

	if (valid && first >= self->hl_start && end <= self->hl_end)
	{
		/* all in the buffer already */
	}
	else if (valid && first >= self->hl_start && first <= self->hl_end &&
	         end - self->hl_start <= HL_BUF_MAX_ROWS)
	{
		GString *text = g_string_new (NULL);
		gint at_line = gtk_text_buffer_get_line_count (buf);

		end = append_rows (self, text, self->hl_end, end, first, FALSE);
		gtk_text_buffer_get_end_iter (buf, &a);
		gtk_text_buffer_insert (buf, &a, text->str, (gint) text->len);
		g_string_free (text, TRUE);
		gtk_text_buffer_get_iter_at_line (buf, &a, at_line - 1);
		gtk_text_buffer_get_end_iter (buf, &b);
		gtk_source_buffer_ensure_highlight (self->hl_buf, &a, &b);
		self->hl_end = end;
	}
	else
	{
		GString *text = g_string_new (NULL);
		guint64 start = first > HL_CONTEXT ? first - HL_CONTEXT : 0;

		gtk_source_buffer_set_language (self->hl_buf, self->hl_lang);
		gtk_source_buffer_set_style_scheme (self->hl_buf, self->hl_scheme);
		end = append_rows (self, text, start, end, first, TRUE);
		gtk_text_buffer_set_text (buf, text->str, (gint) text->len);
		g_string_free (text, TRUE);
		gtk_text_buffer_get_bounds (buf, &a, &b);
		gtk_source_buffer_ensure_highlight (self->hl_buf, &a, &b);
		self->hl_start = start;
		self->hl_end = end;
		self->hl_buf_serial = self->hl_serial;
	}

	for (r = first; r < end; r++)
	{
		RowEntry *e = g_hash_table_lookup (self->cache, &r);

		if (e == NULL || e->hl_serial == self->hl_serial)
		{
			continue;
		}
		g_clear_pointer (&e->attrs, pango_attr_list_unref);
		if (strlen (e->text) <= HL_MAX_ROW_BYTES)
		{
			e->attrs = line_attrs (self, (gint) (r - self->hl_start));
		}
		e->hl_serial = self->hl_serial;
		e->attrs_set = FALSE;
	}
	gtk_widget_queue_draw (self->area);
}

static gboolean
hl_idle_cb (gpointer user_data)
{
	GeditObsLargeView *self = user_data;

	self->hl_idle = 0;
	highlight_window (self, (guint64) gtk_adjustment_get_value (self->vadj));
	return G_SOURCE_REMOVE;
}

void
gedit_obs_large_view_set_highlight (GeditObsLargeView    *self,
                                    GtkSourceLanguage    *lang,
                                    GtkSourceStyleScheme *scheme)
{
	GtkSourceStyle *style;

	g_return_if_fail (GEDIT_IS_OBS_LARGE_VIEW (self));
	if (lang != NULL && scheme != NULL)
	{
		g_object_ref (lang);
		g_object_ref (scheme);
	}
	g_clear_object (&self->hl_lang);
	g_clear_object (&self->hl_scheme);
	if (lang != NULL && scheme != NULL)
	{
		self->hl_lang = lang;
		self->hl_scheme = scheme;
	}
	self->hl_serial++;
	if (self->hl_serial == 0)
	{
		self->hl_serial = 1;
	}
	self->hl_have_fg = FALSE;
	self->hl_have_bg = FALSE;
	/* libgedit-gtksourceview's GtkSourceStyle is a plain struct (not a
	 * GObject since 299.2) */
	style = scheme != NULL ? gtk_source_style_scheme_get_style (scheme, "text") : NULL;
	if (style != NULL)
	{
		self->hl_have_fg = style->use_foreground_color;
		self->hl_fg = style->foreground_color;
		self->hl_have_bg = style->use_background_color;
		self->hl_bg = style->background_color;
	}
	gtk_widget_queue_draw (self->area);
}

void
gedit_obs_large_view_highlight_now (GeditObsLargeView *self)
{
	g_return_if_fail (GEDIT_IS_OBS_LARGE_VIEW (self));
	if (self->hl_idle != 0)
	{
		g_source_remove (self->hl_idle);
		self->hl_idle = 0;
	}
	highlight_window (self, (guint64) gtk_adjustment_get_value (self->vadj));
}

gboolean
gedit_obs_large_view_get_row_fg (GeditObsLargeView *self,
                                 guint64            row,
                                 guint              index,
                                 GdkRGBA           *rgba)
{
	RowEntry *e;
	PangoAttrIterator *it;
	gboolean found = FALSE;

	g_return_val_if_fail (GEDIT_IS_OBS_LARGE_VIEW (self), FALSE);
	e = g_hash_table_lookup (self->cache, &row);
	if (e == NULL || e->attrs == NULL || e->hl_serial != self->hl_serial)
	{
		return FALSE;
	}
	it = pango_attr_list_get_iterator (e->attrs);
	do
	{
		gint a;
		gint b;

		pango_attr_iterator_range (it, &a, &b);
		if ((guint) a <= index && index < (guint) b)
		{
			PangoAttrColor *c = (PangoAttrColor *) pango_attr_iterator_get (it, PANGO_ATTR_FOREGROUND);

			if (c != NULL)
			{
				rgba->red = c->color.red / 65535.0;
				rgba->green = c->color.green / 65535.0;
				rgba->blue = c->color.blue / 65535.0;
				rgba->alpha = 1;
				found = TRUE;
			}
			break;
		}
	}
	while (pango_attr_iterator_next (it));
	pango_attr_iterator_destroy (it);
	return found;
}

guint
gedit_obs_large_view_get_row_n_attrs (GeditObsLargeView *self,
                                      guint64            row)
{
	RowEntry *e;
	GSList *l;
	guint n;

	g_return_val_if_fail (GEDIT_IS_OBS_LARGE_VIEW (self), 0);
	e = g_hash_table_lookup (self->cache, &row);
	if (e == NULL || e->attrs == NULL || e->hl_serial != self->hl_serial)
	{
		return 0;
	}
	l = pango_attr_list_get_attributes (e->attrs);
	n = g_slist_length (l);
	g_slist_free_full (l, (GDestroyNotify) pango_attribute_destroy);
	return n;
}

/* ---- drawing ------------------------------------------------------------------- */

static void
ensure_metrics (GeditObsLargeView *self)
{
	PangoContext *ctx;
	PangoFontMetrics *m;

	if (self->line_h > 0)
	{
		return;
	}

	ctx = gtk_widget_get_pango_context (self->area);
	if (self->font != NULL)
	{
		pango_context_set_font_description (ctx, self->font);
	}
	m = pango_context_get_metrics (ctx, NULL, NULL);
	self->line_h = MAX (1, PANGO_PIXELS (pango_font_metrics_get_ascent (m) + pango_font_metrics_get_descent (m)) + 2);
	self->char_w = MAX (1, PANGO_PIXELS (pango_font_metrics_get_approximate_digit_width (m)));
	pango_font_metrics_unref (m);
}

static gint
visible_rows (GeditObsLargeView *self)
{
	ensure_metrics (self);
	return MAX (1, gtk_widget_get_allocated_height (self->area) / self->line_h);
}

static void
update_page_size (GeditObsLargeView *self)
{
	gint vis = visible_rows (self);

	gtk_adjustment_configure (self->vadj,
	                          gtk_adjustment_get_value (self->vadj),
	                          0, (gdouble) self->n_rows,
	                          1, MAX (1, vis - 1), vis);
}

static void
match_x_range (GeditObsLargeView *self,
               RowEntry          *e,
               gint              *x0,
               gint              *x1)
{
	guint64 ms = MAX (self->match_off, e->start);
	guint64 me = MIN (self->match_off + self->match_len, e->end);
	gboolean t;
	gchar *pre;
	gchar *mid;
	PangoRectangle r0;
	PangoRectangle r1;
	gint i0;
	gint i1;

	pre = obs_row_to_utf8 (obs_source_get_encoding (self->src),
	                       obs_source_peek (self->src, e->start, 1), (gsize) (ms - e->start), &t);
	mid = obs_row_to_utf8 (obs_source_get_encoding (self->src),
	                       obs_source_peek (self->src, ms, 1), (gsize) (me - ms), &t);
	i0 = (gint) MIN (strlen (pre), strlen (e->text));
	i1 = (gint) MIN (strlen (pre) + strlen (mid), strlen (e->text));

	pango_layout_index_to_pos (e->layout, i0, &r0);
	pango_layout_index_to_pos (e->layout, i1, &r1);
	*x0 = PANGO_PIXELS (r0.x);
	*x1 = PANGO_PIXELS (r1.x);
	if (*x1 <= *x0)
	{
		*x1 = *x0 + self->char_w;
	}

	g_free (pre);
	g_free (mid);
}

static gboolean
area_draw_cb (GtkWidget         *widget,
              cairo_t           *cr,
              GeditObsLargeView *self)
{
	gint64 t0 = g_get_monotonic_time ();
	GtkStyleContext *sc = gtk_widget_get_style_context (widget);
	gint w = gtk_widget_get_allocated_width (widget);
	gint h = gtk_widget_get_allocated_height (widget);
	gdouble value = gtk_adjustment_get_value (self->vadj);
	guint64 first = (guint64) value;
	gint vis = visible_rows (self) + 2;
	/* the value is fractional while scrolling by pixels (touchpads, smooth
	 * wheels, the scrollbar): the first row is drawn partly (1.3.0) */
	gint yoff = (gint) ((value - (gdouble) first) * self->line_h);
	GdkRGBA fg;
	gint gutter;
	gint digits;
	gboolean all_ready = TRUE;
	gboolean need_hl = FALSE;
	RowEntry *prev = NULL;
	gint i;

	gtk_render_background (sc, cr, 0, 0, w, h);
	gtk_style_context_get_color (sc, gtk_style_context_get_state (sc), &fg);
	if (hl_active (self))
	{
		/* the colors of the editor's style scheme */
		if (self->hl_have_bg)
		{
			gdk_cairo_set_source_rgba (cr, &self->hl_bg);
			cairo_paint (cr);
		}
		if (self->hl_have_fg)
		{
			fg = self->hl_fg;
		}
	}

	{
		guint64 last = MAX (first + (guint64) vis, (guint64) 1);
		guint64 v = self->byte_mode ? obs_source_get_size (self->src) : last;

		digits = 1;
		while (v >= 10)
		{
			v /= 10;
			digits++;
		}
	}
	gutter = (digits + 2) * self->char_w;

	cairo_set_source_rgba (cr, fg.red, fg.green, fg.blue, 0.06);
	cairo_rectangle (cr, 0, 0, gutter, h);
	cairo_fill (cr);

	for (i = 0; i < vis; i++)
	{
		guint64 row = first + (guint64) i;
		RowEntry *e;
		gint y = i * self->line_h - yoff;
		gchar num[32];
		PangoLayout *nl;

		if (row >= self->n_rows)
		{
			break;
		}

		e = get_row (self, row, prev);
		prev = e;

		if (e == NULL)
		{
			all_ready = FALSE;
			continue;
		}

		if (e->layout == NULL)
		{
			e->layout = gtk_widget_create_pango_layout (widget, e->text);
			if (self->font != NULL)
			{
				pango_layout_set_font_description (e->layout, self->font);
			}
			e->attrs_set = FALSE;
		}
		if (hl_active (self))
		{
			if (e->hl_serial != self->hl_serial)
			{
				need_hl = TRUE;
			}
			if (!e->attrs_set && e->hl_serial != 0)
			{
				pango_layout_set_attributes (e->layout, e->attrs);
				e->attrs_set = TRUE;
			}
		}

		if (self->have_match &&
		    self->match_off < e->end && self->match_off + self->match_len > e->start)
		{
			gint x0;
			gint x1;

			match_x_range (self, e, &x0, &x1);
			cairo_set_source_rgba (cr, 0.90, 0.79, 0.48, 0.85);
			cairo_rectangle (cr, gutter + self->char_w + x0, y, x1 - x0, self->line_h);
			cairo_fill (cr);
		}

		if (self->byte_mode)
		{
			g_snprintf (num, sizeof num, "%" G_GUINT64_FORMAT, e->start);
		}
		else
		{
			g_snprintf (num, sizeof num, "%" G_GUINT64_FORMAT, row + 1);
		}

		/* one layout for the numbers (1.5.0: was one per row and frame) */
		if (self->num_layout == NULL)
		{
			self->num_layout = gtk_widget_create_pango_layout (widget, NULL);
		}
		nl = self->num_layout;
		pango_layout_set_font_description (nl, self->font);
		pango_layout_set_text (nl, num, -1);
		cairo_set_source_rgba (cr, fg.red, fg.green, fg.blue, 0.65);
		cairo_move_to (cr, self->char_w, y + 1);
		pango_cairo_show_layout (cr, nl);

		gdk_cairo_set_source_rgba (cr, &fg);
		cairo_move_to (cr, gutter + self->char_w, y + 1);
		pango_cairo_show_layout (cr, e->layout);
	}

	if (need_hl && self->hl_idle == 0)
	{
		self->hl_idle = g_idle_add_full (G_PRIORITY_DEFAULT_IDLE, hl_idle_cb, self, NULL);
	}
	self->last_draw_us = g_get_monotonic_time () - t0;
	if (all_ready && self->first_paint_us < 0)
	{
		self->first_paint_us = g_get_monotonic_time () - self->created_us;
	}

	return GDK_EVENT_STOP;
}

static void
area_size_allocate_cb (GtkWidget         *widget,
                       GdkRectangle      *alloc,
                       GeditObsLargeView *self)
{
	update_page_size (self);
}

static void
vadj_value_changed_cb (GtkAdjustment     *adj,
                       GeditObsLargeView *self)
{
	gtk_widget_queue_draw (self->area);
}

void
gedit_obs_large_view_scroll_rows (GeditObsLargeView *self,
                                  gdouble            rows)
{
	gdouble upper = gtk_adjustment_get_upper (self->vadj) - gtk_adjustment_get_page_size (self->vadj);
	gdouble v = CLAMP (gtk_adjustment_get_value (self->vadj) + rows, 0, MAX (0, upper));

	/* not rounded to rows: a touchpad's small steps add up (they were
	 * lost one by one before 1.3.0) */
	gtk_adjustment_set_value (self->vadj, v);
}

static gboolean
area_scroll_cb (GtkWidget         *widget,
                GdkEventScroll    *event,
                GeditObsLargeView *self)
{
	gdouble dy = 0;

	switch (event->direction)
	{
		case GDK_SCROLL_UP: dy = -3; break;
		case GDK_SCROLL_DOWN: dy = 3; break;
		case GDK_SCROLL_SMOOTH: dy = event->delta_y * 3; break;
		default: break;
	}

	gedit_obs_large_view_scroll_rows (self, dy);
	return GDK_EVENT_STOP;
}

static gboolean
area_key_press_cb (GtkWidget         *widget,
                   GdkEventKey       *event,
                   GeditObsLargeView *self)
{
	gboolean ctrl = (event->state & GDK_CONTROL_MASK) != 0;
	gboolean shift = (event->state & GDK_SHIFT_MASK) != 0;
	gdouble page = gtk_adjustment_get_page_size (self->vadj);

	switch (event->keyval)
	{
		case GDK_KEY_Up: case GDK_KEY_KP_Up:
			gedit_obs_large_view_scroll_rows (self, -1); return GDK_EVENT_STOP;
		case GDK_KEY_Down: case GDK_KEY_KP_Down:
			gedit_obs_large_view_scroll_rows (self, 1); return GDK_EVENT_STOP;
		case GDK_KEY_Page_Up: case GDK_KEY_KP_Page_Up:
			gedit_obs_large_view_scroll_rows (self, -MAX (1, page - 1)); return GDK_EVENT_STOP;
		case GDK_KEY_Page_Down: case GDK_KEY_KP_Page_Down:
			gedit_obs_large_view_scroll_rows (self, MAX (1, page - 1)); return GDK_EVENT_STOP;
		case GDK_KEY_Home: case GDK_KEY_KP_Home:
			if (ctrl) { gtk_adjustment_set_value (self->vadj, 0); return GDK_EVENT_STOP; }
			break;
		case GDK_KEY_End: case GDK_KEY_KP_End:
			if (ctrl) { gedit_obs_large_view_scroll_rows (self, (gdouble) self->n_rows); return GDK_EVENT_STOP; }
			break;
		case GDK_KEY_f: case GDK_KEY_F:
			if (ctrl) { gedit_obs_large_view_focus_find (self); return GDK_EVENT_STOP; }
			break;
		case GDK_KEY_g: case GDK_KEY_G:
			if (ctrl) { gedit_obs_large_view_find_next (self, shift); return GDK_EVENT_STOP; }
			break;
		case GDK_KEY_i: case GDK_KEY_I: case GDK_KEY_l: case GDK_KEY_L:
			if (ctrl) { gedit_obs_large_view_focus_goto_line (self); return GDK_EVENT_STOP; }
			break;
		default:
			break;
	}

	return GDK_EVENT_PROPAGATE;
}

static gboolean
area_button_press_cb (GtkWidget         *widget,
                      GdkEventButton    *event,
                      GeditObsLargeView *self)
{
	gtk_widget_grab_focus (widget);
	return GDK_EVENT_PROPAGATE;
}

/* ---- search ---------------------------------------------------------------------- */

typedef struct
{
	gchar *needle;
	guint64 from;
	gboolean backward;
	gboolean fold;
	gboolean found;
	gboolean wrapped;
	guint64 off;
	guint64 len;
} SearchJob;

static void
search_job_free (SearchJob *j)
{
	g_free (j->needle);
	g_free (j);
}

static void
search_thread (GTask        *task,
               gpointer      source_object,
               gpointer      task_data,
               GCancellable *cancellable)
{
	GeditObsLargeView *self = source_object;
	SearchJob *j = task_data;

	j->found = obs_search (self->src, j->needle, j->from, j->backward, j->fold,
	                       cancellable, &j->off, &j->len);
	if (!j->found && !g_cancellable_is_cancelled (cancellable))
	{
		/* wrap around like the standard search */
		guint64 from = j->backward ? obs_source_get_size (self->src) : 0;

		j->found = obs_search (self->src, j->needle, from, j->backward, j->fold,
		                       cancellable, &j->off, &j->len);
		j->wrapped = j->found;
	}
	g_task_return_boolean (task, TRUE);
}

static void
scroll_to_offset (GeditObsLargeView *self,
                  guint64            off)
{
	guint64 row;
	gdouble page = gtk_adjustment_get_page_size (self->vadj);

	if (self->byte_mode)
	{
		row = (off - MIN (off, (guint64) obs_source_get_bom_len (self->src))) / OBS_BYTE_ROW_WIDTH;
	}
	else if (!obs_line_index_offset_to_line (self->idx, off, &row))
	{
		gtk_label_set_text (GTK_LABEL (self->status_label), _("Found (still indexing lines)"));
		return;
	}

	gtk_adjustment_set_value (self->vadj, MAX (0, floor ((gdouble) row - page / 3)));
}

static void
search_done_cb (GObject      *source_object,
                GAsyncResult *result,
                gpointer      user_data)
{
	GeditObsLargeView *self = GEDIT_OBS_LARGE_VIEW (source_object);
	SearchJob *j = g_task_get_task_data (G_TASK (result));

	if (self->disposed)
	{
		return;
	}

	if (g_task_get_cancellable (G_TASK (result)) != NULL &&
	    g_cancellable_is_cancelled (g_task_get_cancellable (G_TASK (result))))
	{
		return;
	}

	if (j->found)
	{
		gchar *off = g_strdup_printf ("%" G_GUINT64_FORMAT, j->off);
		/* Translators: %s is a byte offset in the file. */
		gchar *msg = g_strdup_printf (j->wrapped ? _("Found at byte %s (wrapped)") : _("Found at byte %s"), off);

		g_free (off);
		self->have_match = TRUE;
		self->match_off = j->off;
		self->match_len = j->len;
		gtk_label_set_text (GTK_LABEL (self->status_label), msg);
		g_free (msg);
		scroll_to_offset (self, j->off);
	}
	else
	{
		self->have_match = FALSE;
		gtk_label_set_text (GTK_LABEL (self->status_label), _("Not found"));
	}

	gtk_widget_queue_draw (self->area);
}

static guint64
first_visible_offset (GeditObsLargeView *self)
{
	guint64 first = (guint64) gtk_adjustment_get_value (self->vadj);
	guint64 off = 0;

	if (self->byte_mode)
	{
		return obs_source_get_bom_len (self->src) + first * OBS_BYTE_ROW_WIDTH;
	}
	if (obs_line_index_line_to_offset (self->idx, first, &off))
	{
		return off;
	}
	return 0;
}

void
gedit_obs_large_view_find_next (GeditObsLargeView *self,
                                gboolean           backward)
{
	const gchar *text = gtk_entry_get_text (GTK_ENTRY (self->find_entry));
	SearchJob *j;
	GTask *task;

	g_return_if_fail (GEDIT_IS_OBS_LARGE_VIEW (self));

	if (text == NULL || text[0] == '\0')
	{
		gedit_obs_large_view_focus_find (self);
		return;
	}

	if (self->search_cancellable != NULL)
	{
		g_cancellable_cancel (self->search_cancellable);
		g_object_unref (self->search_cancellable);
	}
	self->search_cancellable = g_cancellable_new ();

	j = g_new0 (SearchJob, 1);
	j->needle = g_strdup (text);
	j->backward = backward;
	j->fold = !gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (self->case_check));
	if (self->have_match)
	{
		j->from = backward ? self->match_off : self->match_off + MAX (self->match_len, (guint64) 1);
	}
	else
	{
		j->from = first_visible_offset (self);
	}

	gtk_label_set_text (GTK_LABEL (self->status_label), _("Searching…"));

	task = g_task_new (self, self->search_cancellable, search_done_cb, NULL);
	g_task_set_task_data (task, j, (GDestroyNotify) search_job_free);
	g_task_run_in_thread (task, search_thread);
	g_object_unref (task);
}

static void
find_activate_cb (GtkEntry          *entry,
                  GeditObsLargeView *self)
{
	gedit_obs_large_view_find_next (self, FALSE);
}

static void
find_changed_cb (GtkSearchEntry    *entry,
                 GeditObsLargeView *self)
{
	self->have_match = FALSE;
	gtk_widget_queue_draw (self->area);
}

static void
prev_clicked_cb (GtkButton         *b,
                 GeditObsLargeView *self)
{
	gedit_obs_large_view_find_next (self, TRUE);
}

static void
next_clicked_cb (GtkButton         *b,
                 GeditObsLargeView *self)
{
	gedit_obs_large_view_find_next (self, FALSE);
}

void
gedit_obs_large_view_focus_find (GeditObsLargeView *self)
{
	gtk_widget_grab_focus (self->find_entry);
}

/* ---- go to line ------------------------------------------------------------------- */

gboolean
gedit_obs_large_view_goto_line (GeditObsLargeView *self,
                                guint64            line)
{
	guint64 off;

	g_return_val_if_fail (GEDIT_IS_OBS_LARGE_VIEW (self), FALSE);

	if (!self->byte_mode)
	{
		if (line >= self->n_rows)
		{
			return FALSE;
		}
		gtk_adjustment_set_value (self->vadj, (gdouble) line);
		return TRUE;
	}

	if (!obs_line_index_line_to_offset (self->idx, line, &off))
	{
		return FALSE;
	}
	scroll_to_offset (self, off);
	return TRUE;
}

static void
line_activate_cb (GtkEntry          *entry,
                  GeditObsLargeView *self)
{
	const gchar *t = gtk_entry_get_text (entry);
	guint64 line = 0;

	if (g_ascii_string_to_unsigned (t, 10, 1, G_MAXUINT64, &line, NULL) &&
	    gedit_obs_large_view_goto_line (self, line - 1))
	{
		gtk_label_set_text (GTK_LABEL (self->status_label), "");
		gtk_widget_grab_focus (self->area);
	}
	else
	{
		gtk_label_set_text (GTK_LABEL (self->status_label), _("No such line (yet)"));
	}
}

void
gedit_obs_large_view_focus_goto_line (GeditObsLargeView *self)
{
	gtk_widget_grab_focus (self->line_entry);
}

static gboolean
entry_key_press_cb (GtkWidget         *widget,
                    GdkEventKey       *event,
                    GeditObsLargeView *self)
{
	if (event->keyval == GDK_KEY_Escape)
	{
		gtk_widget_grab_focus (self->area);
		return GDK_EVENT_STOP;
	}
	if ((event->state & GDK_CONTROL_MASK) != 0)
	{
		switch (event->keyval)
		{
			case GDK_KEY_f: case GDK_KEY_F:
			case GDK_KEY_g: case GDK_KEY_G:
			case GDK_KEY_i: case GDK_KEY_I:
			case GDK_KEY_l: case GDK_KEY_L:
				return area_key_press_cb (widget, event, self);
			default:
				break;
		}
	}
	return GDK_EVENT_PROPAGATE;
}

static void
info_bar_response_cb (GtkInfoBar        *bar,
                      gint               response,
                      GeditObsLargeView *self)
{
	if (response == GTK_RESPONSE_ACCEPT)
	{
		g_signal_emit (self, signals[SIGNAL_OPEN_EDITABLE_COPY], 0);
	}
}

/* ---- construction ------------------------------------------------------------------ */

static void
set_accessible_name (GtkWidget   *w,
                     const gchar *name)
{
	AtkObject *acc = gtk_widget_get_accessible (w);

	if (acc != NULL)
	{
		atk_object_set_name (acc, name);
	}
}

static void
gedit_obs_large_view_dispose (GObject *object)
{
	GeditObsLargeView *self = GEDIT_OBS_LARGE_VIEW (object);

	self->disposed = TRUE;

	if (self->hl_idle != 0)
	{
		g_source_remove (self->hl_idle);
		self->hl_idle = 0;
	}
	g_clear_object (&self->hl_buf);
	g_clear_object (&self->hl_lang);
	g_clear_object (&self->hl_scheme);
	g_clear_object (&self->num_layout);

	if (self->search_cancellable != NULL)
	{
		g_cancellable_cancel (self->search_cancellable);
		g_clear_object (&self->search_cancellable);
	}
	if (self->cancellable != NULL)
	{
		g_cancellable_cancel (self->cancellable);
	}
	if (self->worker != NULL)
	{
		g_thread_join (self->worker);
		self->worker = NULL;
	}

	G_OBJECT_CLASS (gedit_obs_large_view_parent_class)->dispose (object);
}

static void
gedit_obs_large_view_finalize (GObject *object)
{
	GeditObsLargeView *self = GEDIT_OBS_LARGE_VIEW (object);

	cache_clear (self);
	g_hash_table_unref (self->cache);
	g_queue_free (self->lru);
	g_clear_object (&self->cancellable);
	g_clear_pointer (&self->idx, obs_line_index_free);
	g_clear_pointer (&self->src, obs_source_unref);
	g_clear_pointer (&self->font, pango_font_description_free);
	g_clear_object (&self->vadj);

	G_OBJECT_CLASS (gedit_obs_large_view_parent_class)->finalize (object);
}

static void
gedit_obs_large_view_class_init (GeditObsLargeViewClass *klass)
{
	GObjectClass *object_class = G_OBJECT_CLASS (klass);

	object_class->dispose = gedit_obs_large_view_dispose;
	object_class->finalize = gedit_obs_large_view_finalize;

	signals[SIGNAL_OPEN_EDITABLE_COPY] =
		g_signal_new ("open-editable-copy", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST,
		              0, NULL, NULL, NULL, G_TYPE_NONE, 0);
}

static void
gedit_obs_large_view_init (GeditObsLargeView *self)
{
	GtkWidget *hbox;
	GtkWidget *scrollbar;
	GtkWidget *bar;
	GtkWidget *prev;
	GtkWidget *next;
	GtkWidget *line_label;
	GtkWidget *content;
	GtkStyleContext *sc;

	self->created_us = g_get_monotonic_time ();
	self->first_paint_us = -1;
	self->last_draw_us = -1;
	self->cache = g_hash_table_new_full (g_int64_hash, g_int64_equal, g_free, row_entry_free);
	self->lru = g_queue_new ();
	self->cancellable = g_cancellable_new ();

	gtk_orientable_set_orientation (GTK_ORIENTABLE (self), GTK_ORIENTATION_VERTICAL);

	/* info bar */
	self->info_bar = gtk_info_bar_new ();
	gtk_info_bar_set_message_type (GTK_INFO_BAR (self->info_bar), GTK_MESSAGE_INFO);
	self->info_label = gtk_label_new (NULL);
	gtk_label_set_line_wrap (GTK_LABEL (self->info_label), TRUE);
	gtk_label_set_xalign (GTK_LABEL (self->info_label), 0);
	content = gtk_info_bar_get_content_area (GTK_INFO_BAR (self->info_bar));
	gtk_container_add (GTK_CONTAINER (content), self->info_label);
	gtk_info_bar_add_button (GTK_INFO_BAR (self->info_bar), _("Open _Editable Copy"), GTK_RESPONSE_ACCEPT);
	g_signal_connect (self->info_bar, "response", G_CALLBACK (info_bar_response_cb), self);
	gtk_box_pack_start (GTK_BOX (self), self->info_bar, FALSE, FALSE, 0);

	/* viewport + scrollbar */
	hbox = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 0);
	self->vadj = g_object_ref_sink (gtk_adjustment_new (0, 0, 1, 1, 10, 10));
	self->area = gtk_drawing_area_new ();
	gtk_widget_set_can_focus (self->area, TRUE);
	gtk_widget_set_hexpand (self->area, TRUE);
	gtk_widget_set_vexpand (self->area, TRUE);
	gtk_widget_add_events (self->area, GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK |
	                                   GDK_KEY_PRESS_MASK | GDK_BUTTON_PRESS_MASK);
	sc = gtk_widget_get_style_context (self->area);
	gtk_style_context_add_class (sc, GTK_STYLE_CLASS_VIEW);
	gtk_style_context_add_class (sc, "obsidianite-large-view");
	set_accessible_name (self->area, _("Large file content"));
	g_signal_connect (self->area, "draw", G_CALLBACK (area_draw_cb), self);
	g_signal_connect (self->area, "size-allocate", G_CALLBACK (area_size_allocate_cb), self);
	g_signal_connect (self->area, "scroll-event", G_CALLBACK (area_scroll_cb), self);
	g_signal_connect (self->area, "key-press-event", G_CALLBACK (area_key_press_cb), self);
	g_signal_connect (self->area, "button-press-event", G_CALLBACK (area_button_press_cb), self);
	g_signal_connect (self->vadj, "value-changed", G_CALLBACK (vadj_value_changed_cb), self);

	scrollbar = gtk_scrollbar_new (GTK_ORIENTATION_VERTICAL, self->vadj);
	set_accessible_name (scrollbar, _("Scroll position"));
	gtk_box_pack_start (GTK_BOX (hbox), self->area, TRUE, TRUE, 0);
	gtk_box_pack_start (GTK_BOX (hbox), scrollbar, FALSE, FALSE, 0);
	gtk_box_pack_start (GTK_BOX (self), hbox, TRUE, TRUE, 0);

	/* find / go-to-line bar */
	bar = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
	g_object_set (bar, "margin", 4, NULL);
	self->find_entry = gtk_search_entry_new ();
	gtk_entry_set_placeholder_text (GTK_ENTRY (self->find_entry), _("Find"));
	set_accessible_name (self->find_entry, _("Find text"));
	prev = gtk_button_new_from_icon_name ("go-up-symbolic", GTK_ICON_SIZE_BUTTON);
	next = gtk_button_new_from_icon_name ("go-down-symbolic", GTK_ICON_SIZE_BUTTON);
	gtk_widget_set_tooltip_text (prev, _("Find previous"));
	gtk_widget_set_tooltip_text (next, _("Find next"));
	set_accessible_name (prev, _("Find previous"));
	set_accessible_name (next, _("Find next"));
	self->case_check = gtk_check_button_new_with_mnemonic (_("_Match case"));
	self->status_label = gtk_label_new (NULL);
	gtk_label_set_ellipsize (GTK_LABEL (self->status_label), PANGO_ELLIPSIZE_END);
	line_label = gtk_label_new_with_mnemonic (_("_Line:"));
	self->line_entry = gtk_entry_new ();
	gtk_entry_set_width_chars (GTK_ENTRY (self->line_entry), 12);
	gtk_entry_set_input_purpose (GTK_ENTRY (self->line_entry), GTK_INPUT_PURPOSE_DIGITS);
	gtk_label_set_mnemonic_widget (GTK_LABEL (line_label), self->line_entry);
	set_accessible_name (self->line_entry, _("Go to line"));

	g_signal_connect (self->find_entry, "activate", G_CALLBACK (find_activate_cb), self);
	g_signal_connect (self->find_entry, "search-changed", G_CALLBACK (find_changed_cb), self);
	g_signal_connect (self->find_entry, "key-press-event", G_CALLBACK (entry_key_press_cb), self);
	g_signal_connect (self->line_entry, "activate", G_CALLBACK (line_activate_cb), self);
	g_signal_connect (self->line_entry, "key-press-event", G_CALLBACK (entry_key_press_cb), self);
	g_signal_connect (prev, "clicked", G_CALLBACK (prev_clicked_cb), self);
	g_signal_connect (next, "clicked", G_CALLBACK (next_clicked_cb), self);

	gtk_box_pack_start (GTK_BOX (bar), self->find_entry, FALSE, FALSE, 0);
	gtk_box_pack_start (GTK_BOX (bar), prev, FALSE, FALSE, 0);
	gtk_box_pack_start (GTK_BOX (bar), next, FALSE, FALSE, 0);
	gtk_box_pack_start (GTK_BOX (bar), self->case_check, FALSE, FALSE, 0);
	gtk_box_pack_start (GTK_BOX (bar), self->status_label, TRUE, TRUE, 0);
	gtk_box_pack_end (GTK_BOX (bar), self->line_entry, FALSE, FALSE, 0);
	gtk_box_pack_end (GTK_BOX (bar), line_label, FALSE, FALSE, 0);
	gtk_box_pack_end (GTK_BOX (self), bar, FALSE, FALSE, 0);

	gtk_widget_show_all (GTK_WIDGET (self));
}

GtkWidget *
gedit_obs_large_view_new (const gchar  *path,
                          GError      **error)
{
	GeditObsLargeView *self;
	ObsSource *src;

	g_return_val_if_fail (path != NULL, NULL);

	src = obs_source_open (path, error);
	if (src == NULL)
	{
		return NULL;
	}

	self = g_object_new (GEDIT_TYPE_OBS_LARGE_VIEW, NULL);
	self->src = src;
	self->idx = obs_line_index_new (src);

	if (obs_source_get_size (src) >= WARN_SIZE)
	{
		gtk_info_bar_set_message_type (GTK_INFO_BAR (self->info_bar), GTK_MESSAGE_WARNING);
	}

	update_rows (self);
	update_info (self);

	self->worker = g_thread_new ("obs-line-index", index_worker, self);

	return GTK_WIDGET (self);
}

const gchar *
gedit_obs_large_view_get_path (GeditObsLargeView *self)
{
	return obs_source_get_path (self->src);
}

void
gedit_obs_large_view_set_font (GeditObsLargeView          *self,
                               const PangoFontDescription *font)
{
	g_return_if_fail (GEDIT_IS_OBS_LARGE_VIEW (self));

	g_clear_pointer (&self->font, pango_font_description_free);
	self->font = font != NULL ? pango_font_description_copy (font) : NULL;
	self->line_h = 0;
	cache_clear (self);
	update_page_size (self);
	gtk_widget_queue_draw (self->area);
}

gboolean gedit_obs_large_view_is_byte_mode (GeditObsLargeView *self) { return self->byte_mode; }
gboolean gedit_obs_large_view_is_index_complete (GeditObsLargeView *self) { return obs_line_index_is_complete (self->idx); }
guint64 gedit_obs_large_view_get_n_rows (GeditObsLargeView *self) { return self->n_rows; }
guint64 gedit_obs_large_view_get_first_row (GeditObsLargeView *self) { return (guint64) gtk_adjustment_get_value (self->vadj); }
gint64 gedit_obs_large_view_get_last_draw_us (GeditObsLargeView *self) { return self->last_draw_us; }
gint64 gedit_obs_large_view_get_first_paint_us (GeditObsLargeView *self) { return self->first_paint_us; }
