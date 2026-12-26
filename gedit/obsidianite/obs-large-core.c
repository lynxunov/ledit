/* SPDX-FileCopyrightText: 2026 gedit-obsidianite contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#define _GNU_SOURCE
#include "obs-large-core.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <glib/gstdio.h>

G_DEFINE_QUARK (obs-error-quark, obs_error)

#define DETECT_WINDOW  ((gsize) 65536)
#define SEARCH_CHUNK   ((gsize) 4 << 20)
#define SCAN_CHUNK     ((gsize) 1 << 20)

/* ======================================================================== */
/* Source                                                                    */
/* ======================================================================== */

struct _ObsSource
{
	gint ref_count;
	int fd;              /* -1 for in-memory sources */
	guint8 *map;         /* mmap'ed (fd >= 0) or owned copy */
	guint64 size;
	ObsEncoding enc;
	guint bom_len;
	gchar *path;
};

ObsEncoding
obs_detect_encoding (const guint8 *data,
                     gsize         len,
                     guint        *bom_len)
{
	const gchar *end = NULL;
	gsize check_len;

	*bom_len = 0;

	if (len >= 3 && data[0] == 0xEF && data[1] == 0xBB && data[2] == 0xBF)
	{
		*bom_len = 3;
		return OBS_ENC_UTF8;
	}
	if (len >= 2 && data[0] == 0xFF && data[1] == 0xFE)
	{
		*bom_len = 2;
		return OBS_ENC_UTF16LE;
	}
	if (len >= 2 && data[0] == 0xFE && data[1] == 0xFF)
	{
		*bom_len = 2;
		return OBS_ENC_UTF16BE;
	}

	check_len = MIN (len, DETECT_WINDOW);
	if (g_utf8_validate_len ((const gchar *) data, check_len, &end))
	{
		return OBS_ENC_UTF8;
	}

	/* A multi-byte sequence cut by the detection window is not an error. */
	if (check_len < len || check_len == DETECT_WINDOW)
	{
		gsize consumed = (gsize) ((const guint8 *) end - data);

		if (check_len - consumed < 4 && data[consumed] >= 0xC0)
		{
			return OBS_ENC_UTF8;
		}
	}

	/* g_utf8_validate_len() also stops at NUL bytes: tolerate them. */
	if (end != NULL && *end == '\0')
	{
		const guint8 *p = (const guint8 *) end;
		const guint8 *stop = data + check_len;

		while (p < stop)
		{
			const gchar *e2 = NULL;

			if (*p == '\0')
			{
				p++;
				continue;
			}
			if (g_utf8_validate_len ((const gchar *) p, stop - p, &e2))
			{
				return OBS_ENC_UTF8;
			}
			if (*e2 != '\0')
			{
				if ((gsize) (stop - (const guint8 *) e2) < 4 && *(const guint8 *) e2 >= 0xC0)
				{
					return OBS_ENC_UTF8;
				}
				return OBS_ENC_LATIN1;
			}
			p = (const guint8 *) e2;
		}
		return OBS_ENC_UTF8;
	}

	return OBS_ENC_LATIN1;
}

const gchar *
obs_encoding_to_charset (ObsEncoding enc)
{
	switch (enc)
	{
		case OBS_ENC_UTF8: return "UTF-8";
		case OBS_ENC_UTF16LE: return "UTF-16LE";
		case OBS_ENC_UTF16BE: return "UTF-16BE";
		case OBS_ENC_LATIN1: return "ISO-8859-1";
		default: break;
	}
	return "UTF-8";
}

guint
obs_encoding_unit (ObsEncoding enc)
{
	return (enc == OBS_ENC_UTF16LE || enc == OBS_ENC_UTF16BE) ? 2 : 1;
}

static void
source_detect (ObsSource *src)
{
	guint8 head[DETECT_WINDOW];
	gsize n;

	n = obs_source_read (src, 0, head, sizeof head);
	src->enc = obs_detect_encoding (head, n, &src->bom_len);
}

ObsSource *
obs_source_open (const gchar  *path,
                 GError      **error)
{
	ObsSource *src;
	struct stat st;
	int fd;

	g_return_val_if_fail (path != NULL, NULL);

	fd = open (path, O_RDONLY | O_CLOEXEC | O_NOCTTY);
	if (fd < 0)
	{
		int errsv = errno;
		g_set_error (error, OBS_ERROR, OBS_ERROR_IO, "%s", g_strerror (errsv));
		return NULL;
	}

	if (fstat (fd, &st) != 0 || !S_ISREG (st.st_mode))
	{
		close (fd);
		g_set_error_literal (error, OBS_ERROR, OBS_ERROR_NOT_REGULAR,
		                     "Not a regular file");
		return NULL;
	}

	src = g_new0 (ObsSource, 1);
	src->ref_count = 1;
	src->fd = fd;
	src->size = (guint64) st.st_size;
	src->path = g_strdup (path);

	if (src->size > 0)
	{
		void *m = mmap (NULL, (size_t) src->size, PROT_READ, MAP_PRIVATE, fd, 0);

		if (m == MAP_FAILED)
		{
			int errsv = errno;
			g_set_error (error, OBS_ERROR, OBS_ERROR_IO, "mmap: %s", g_strerror (errsv));
			close (fd);
			g_free (src->path);
			g_free (src);
			return NULL;
		}
		src->map = m;
	}

	source_detect (src);
	return src;
}

ObsSource *
obs_source_new_from_data (const guint8 *data,
                          gsize         len)
{
	ObsSource *src = g_new0 (ObsSource, 1);

	src->ref_count = 1;
	src->fd = -1;
	src->size = len;
	src->map = len > 0 ? g_memdup2 (data, len) : NULL;
	source_detect (src);
	return src;
}

ObsSource *
obs_source_ref (ObsSource *src)
{
	g_atomic_int_inc (&src->ref_count);
	return src;
}

void
obs_source_unref (ObsSource *src)
{
	if (src == NULL || !g_atomic_int_dec_and_test (&src->ref_count))
	{
		return;
	}

	if (src->fd >= 0)
	{
		if (src->map != NULL)
		{
			munmap (src->map, (size_t) src->size);
		}
		close (src->fd);
	}
	else
	{
		g_free (src->map);
	}

	g_free (src->path);
	g_free (src);
}

guint64 obs_source_get_size (ObsSource *src) { return src->size; }
ObsEncoding obs_source_get_encoding (ObsSource *src) { return src->enc; }
guint obs_source_get_bom_len (ObsSource *src) { return src->bom_len; }
const gchar *obs_source_get_path (ObsSource *src) { return src->path; }

const guint8 *
obs_source_peek (ObsSource *src,
                 guint64    offset,
                 gsize      len)
{
	if (src->map == NULL || offset >= src->size || len == 0)
	{
		return NULL;
	}
	return src->map + offset;
}

gsize
obs_source_read (ObsSource *src,
                 guint64    offset,
                 guint8    *buf,
                 gsize      len)
{
	gsize done = 0;

	if (offset >= src->size)
	{
		return 0;
	}
	if (len > src->size - offset)
	{
		len = (gsize) (src->size - offset);
	}

	if (src->fd < 0)
	{
		memcpy (buf, src->map + offset, len);
		return len;
	}

	/* pread() rather than the mapping: indexing and searching must not grow
	 * the resident set with file-backed pages.
	 */
	while (done < len)
	{
		ssize_t r = pread (src->fd, buf + done, len - done, (off_t) (offset + done));

		if (r < 0)
		{
			if (errno == EINTR)
			{
				continue;
			}
			break;
		}
		if (r == 0)
		{
			break;
		}
		done += (gsize) r;
	}

	return done;
}

/* ---- row conversion ------------------------------------------------------ */

static void
append_sanitized_utf8 (GString     *out,
                       const gchar *s,
                       gssize       len)
{
	const gchar *p = s;
	const gchar *end = s + len;

	while (p < end)
	{
		guchar c = (guchar) *p;

		if (c == '\0')
		{
			g_string_append (out, "\xE2\x90\x80"); /* U+2400 SYMBOL FOR NULL */
			p++;
		}
		else if (c == '\n')
		{
			g_string_append (out, "\xE2\x86\xB5"); /* U+21B5, byte-addressing rows */
			p++;
		}
		else if (c == '\r')
		{
			g_string_append (out, "\xE2\x90\x8D"); /* U+240D */
			p++;
		}
		else
		{
			g_string_append_c (out, (gchar) c);
			p++;
		}
	}
}

gchar *
obs_row_to_utf8 (ObsEncoding   enc,
                 const guint8 *data,
                 gsize         len,
                 gboolean     *truncated)
{
	guint unit = obs_encoding_unit (enc);
	gchar *conv = NULL;
	gsize conv_len = 0;
	GString *out;

	*truncated = FALSE;

	if (len > OBS_RENDER_LINE_CAP)
	{
		len = OBS_RENDER_LINE_CAP;
		*truncated = TRUE;
	}
	if (unit == 2)
	{
		len &= ~(gsize) 1;
	}

	/* Strip one trailing CR (CRLF line ending). */
	if (enc == OBS_ENC_UTF16LE && len >= 2 && data[len - 2] == '\r' && data[len - 1] == 0)
	{
		len -= 2;
	}
	else if (enc == OBS_ENC_UTF16BE && len >= 2 && data[len - 2] == 0 && data[len - 1] == '\r')
	{
		len -= 2;
	}
	else if (unit == 1 && len >= 1 && data[len - 1] == '\r')
	{
		len -= 1;
	}

	switch (enc)
	{
		case OBS_ENC_UTF8:
			conv = g_utf8_make_valid ((const gchar *) data, (gssize) len);
			conv_len = strlen (conv);
			/* g_utf8_make_valid() stops at NUL: redo it piecewise. */
			if (memchr (data, '\0', len) != NULL)
			{
				GString *tmp = g_string_sized_new (len + 8);
				gsize i = 0;

				g_free (conv);
				while (i < len)
				{
					const guint8 *nul = memchr (data + i, '\0', len - i);
					gsize seg = nul != NULL ? (gsize) (nul - (data + i)) : len - i;

					if (seg > 0)
					{
						gchar *v = g_utf8_make_valid ((const gchar *) data + i, (gssize) seg);
						g_string_append (tmp, v);
						g_free (v);
					}
					if (nul != NULL)
					{
						g_string_append_c (tmp, '\0');
						seg++;
					}
					i += seg;
				}
				conv_len = tmp->len;
				conv = g_string_free (tmp, FALSE);
			}
			break;

		case OBS_ENC_LATIN1:
		case OBS_ENC_UTF16LE:
		case OBS_ENC_UTF16BE:
		default:
			conv = g_convert_with_fallback ((const gchar *) data, (gssize) len,
			                                "UTF-8", obs_encoding_to_charset (enc),
			                                "\xEF\xBF\xBD", NULL, &conv_len, NULL);
			if (conv == NULL)
			{
				conv = g_strdup ("\xEF\xBF\xBD");
				conv_len = strlen (conv);
			}
			break;
	}

	out = g_string_sized_new (conv_len + 16);
	append_sanitized_utf8 (out, conv, (gssize) conv_len);
	g_free (conv);

	return g_string_free (out, FALSE);
}

/* ======================================================================== */
/* Line index                                                                */
/* ======================================================================== */

struct _ObsLineIndex
{
	ObsSource *src;
	guint unit;
	gint n_cp_alloc;
	ObsCheckpoint *cp;
	gint n_cp;              /* published checkpoints, atomic */
	gint complete;          /* atomic */

	GMutex lock;
	guint64 indexed_bytes;
	guint64 newlines_so_far;
	guint64 max_line_len;
};

/* Is there a newline unit starting at absolute offset p, given @buf holding
 * bytes [buf_off, buf_off + buf_len)?
 */
static inline gboolean
is_newline_unit (ObsEncoding    enc,
                 const guint8  *buf,
                 guint64        buf_off,
                 gsize          buf_len,
                 guint64        hit) /* absolute position of a 0x0A byte */
{
	gsize i = (gsize) (hit - buf_off);

	switch (enc)
	{
		case OBS_ENC_UTF16LE:
			return (hit % 2) == 0 && i + 1 < buf_len && buf[i + 1] == 0;
		case OBS_ENC_UTF16BE:
			return (hit % 2) == 1 && i >= 1 && buf[i - 1] == 0;
		default:
			return TRUE;
	}
}

/* Absolute start of the newline unit given the absolute position of its 0x0A. */
static inline guint64
newline_unit_start (ObsEncoding enc,
                    guint64     hit)
{
	return enc == OBS_ENC_UTF16BE ? hit - 1 : hit;
}

ObsLineIndex *
obs_line_index_new (ObsSource *src)
{
	ObsLineIndex *idx = g_new0 (ObsLineIndex, 1);

	idx->src = obs_source_ref (src);
	idx->unit = obs_encoding_unit (src->enc);
	idx->n_cp_alloc = (gint) (src->size / OBS_CHECKPOINT_INTERVAL) + 2;
	idx->cp = g_new0 (ObsCheckpoint, idx->n_cp_alloc);
	idx->cp[0].byte_off = 0;
	idx->cp[0].line_no = 0;
	g_atomic_int_set (&idx->n_cp, 1);
	g_mutex_init (&idx->lock);

	if (src->size == 0)
	{
		g_atomic_int_set (&idx->complete, 1);
	}

	return idx;
}

void
obs_line_index_free (ObsLineIndex *idx)
{
	if (idx == NULL)
	{
		return;
	}
	g_mutex_clear (&idx->lock);
	g_free (idx->cp);
	obs_source_unref (idx->src);
	g_free (idx);
}

void
obs_line_index_build (ObsLineIndex    *idx,
                      GCancellable    *cancellable,
                      ObsProgressFunc  progress,
                      gpointer         user_data)
{
	ObsSource *src = idx->src;
	ObsEncoding enc = src->enc;
	guint8 *buf;
	guint64 count = 0;
	guint64 line_start = src->bom_len;
	guint64 max_len = 0;
	guint64 off;
	gint k = 0;

	if (g_atomic_int_get (&idx->complete))
	{
		return;
	}

	buf = g_malloc (OBS_CHECKPOINT_INTERVAL + 1);

	for (off = 0; off < src->size; off += OBS_CHECKPOINT_INTERVAL, k++)
	{
		gsize block_len = (gsize) MIN (OBS_CHECKPOINT_INTERVAL, src->size - off);
		gsize n = obs_source_read (src, off, buf, block_len + 1);
		gsize i = 0;

		if (n < block_len)
		{
			block_len = n; /* file shrank underneath us: index what we have */
		}

		while (i < block_len)
		{
			const guint8 *hit = memchr (buf + i, '\n', block_len - i);
			guint64 abs;

			if (hit == NULL)
			{
				break;
			}

			abs = off + (guint64) (hit - buf);
			i = (gsize) (hit - buf) + 1;

			if (abs < src->bom_len || !is_newline_unit (enc, buf, off, n, abs))
			{
				continue;
			}

			{
				guint64 start = newline_unit_start (enc, abs);

				if (start - line_start > max_len)
				{
					max_len = start - line_start;
				}
				line_start = start + idx->unit;
				count++;
			}
		}

		/* The current (unterminated) line also counts, so that byte
		 * addressing can be selected before the scan completes.
		 */
		if (off + block_len - line_start > max_len && off + block_len >= line_start)
		{
			max_len = off + block_len - line_start;
		}

		g_mutex_lock (&idx->lock);
		idx->indexed_bytes = off + block_len;
		idx->newlines_so_far = count;
		idx->max_line_len = max_len;
		g_mutex_unlock (&idx->lock);

		if (k + 1 < idx->n_cp_alloc && off + OBS_CHECKPOINT_INTERVAL < src->size)
		{
			idx->cp[k + 1].byte_off = off + OBS_CHECKPOINT_INTERVAL;
			idx->cp[k + 1].line_no = count;
			g_atomic_int_set (&idx->n_cp, k + 2);
		}

		if (progress != NULL)
		{
			progress (off + block_len, src->size, user_data);
		}

		if (g_cancellable_is_cancelled (cancellable) || block_len < MIN (OBS_CHECKPOINT_INTERVAL, src->size - off))
		{
			g_free (buf);
			return;
		}
	}

	g_free (buf);
	g_atomic_int_set (&idx->complete, 1);
}

gboolean
obs_line_index_is_complete (ObsLineIndex *idx)
{
	return g_atomic_int_get (&idx->complete) != 0;
}

guint64
obs_line_index_get_indexed_bytes (ObsLineIndex *idx)
{
	guint64 v;

	if (obs_line_index_is_complete (idx))
	{
		return idx->src->size;
	}
	g_mutex_lock (&idx->lock);
	v = idx->indexed_bytes;
	g_mutex_unlock (&idx->lock);
	return v;
}

guint64
obs_line_index_get_n_lines (ObsLineIndex *idx)
{
	guint64 v;

	g_mutex_lock (&idx->lock);
	v = idx->newlines_so_far;
	g_mutex_unlock (&idx->lock);
	return v + 1;
}

guint64
obs_line_index_estimate_n_lines (ObsLineIndex *idx)
{
	guint64 nl;
	guint64 done;

	if (obs_line_index_is_complete (idx))
	{
		return obs_line_index_get_n_lines (idx);
	}

	g_mutex_lock (&idx->lock);
	nl = idx->newlines_so_far;
	done = idx->indexed_bytes;
	g_mutex_unlock (&idx->lock);

	if (done == 0)
	{
		return 1;
	}

	return (guint64) ((long double) nl * (long double) idx->src->size / (long double) done) + 1;
}

guint64
obs_line_index_get_max_line_len (ObsLineIndex *idx)
{
	guint64 v;

	g_mutex_lock (&idx->lock);
	v = idx->max_line_len;
	g_mutex_unlock (&idx->lock);
	return v;
}

/* Finds the @need-th newline unit (1-based) at or after @start; scans at most
 * @limit bytes. Returns the offset just after it.
 */
static gboolean
scan_newlines (ObsSource *src,
               guint64    start,
               guint64    need,
               guint64    limit,
               guint64   *after)
{
	ObsEncoding enc = src->enc;
	guint unit = obs_encoding_unit (enc);
	gsize step = 4096;
	guint8 *buf = g_malloc (step + 1);
	guint64 off = start;
	guint64 end = (limit == G_MAXUINT64 || start + limit > src->size) ? src->size : start + limit;
	gboolean found = FALSE;

	/* Adaptive read size: most lookups end within a few KiB. */
	while (off < end && !found)
	{
		gsize chunk = (gsize) MIN ((guint64) step, end - off);
		gsize n = obs_source_read (src, off, buf, chunk + 1);
		gsize i = 0;

		if (n == 0)
		{
			break;
		}
		chunk = MIN (chunk, n);

		while (i < chunk)
		{
			const guint8 *hit = memchr (buf + i, '\n', chunk - i);
			guint64 abs;

			if (hit == NULL)
			{
				break;
			}
			abs = off + (guint64) (hit - buf);
			i = (gsize) (hit - buf) + 1;

			if (abs < src->bom_len || !is_newline_unit (enc, buf, off, n, abs))
			{
				continue;
			}
			if (--need == 0)
			{
				*after = newline_unit_start (enc, abs) + unit;
				found = TRUE;
				break;
			}
		}
		off += chunk;
		if (step < SCAN_CHUNK)
		{
			step *= 2;
			buf = g_realloc (buf, step + 1);
		}
	}

	g_free (buf);
	return found;
}

gboolean
obs_line_index_line_to_offset (ObsLineIndex *idx,
                               guint64       line,
                               guint64      *offset)
{
	gint n;
	gint lo;
	gint hi;
	gboolean complete;
	guint64 limit;

	if (line == 0)
	{
		*offset = idx->src->bom_len;
		return TRUE;
	}

	complete = obs_line_index_is_complete (idx);
	if (complete && line >= obs_line_index_get_n_lines (idx))
	{
		return FALSE;
	}

	n = g_atomic_int_get (&idx->n_cp);

	/* Largest k with cp[k].line_no < line. cp[0].line_no == 0 < line. */
	lo = 0;
	hi = n - 1;
	while (lo < hi)
	{
		gint mid = lo + (hi - lo + 1) / 2;

		if (idx->cp[mid].line_no < line)
		{
			lo = mid;
		}
		else
		{
			hi = mid - 1;
		}
	}

	/* Bounded scan: inside one block when a later checkpoint exists. */
	if (lo + 1 < n)
	{
		limit = OBS_CHECKPOINT_INTERVAL;
	}
	else if (complete)
	{
		limit = G_MAXUINT64;
	}
	else
	{
		guint64 indexed = obs_line_index_get_indexed_bytes (idx);
		limit = indexed > idx->cp[lo].byte_off ? indexed - idx->cp[lo].byte_off : 0;
	}

	return scan_newlines (idx->src, idx->cp[lo].byte_off,
	                      line - idx->cp[lo].line_no, limit, offset);
}

static guint64
count_newlines (ObsSource *src,
                guint64    start,
                guint64    end)
{
	ObsEncoding enc = src->enc;
	gsize step = 4096;
	guint8 *buf = g_malloc (step + 1);
	guint64 off = start;
	guint64 count = 0;

	while (off < end)
	{
		gsize chunk = (gsize) MIN ((guint64) step, end - off);
		gsize n = obs_source_read (src, off, buf, chunk + 1);
		gsize i = 0;

		if (n == 0)
		{
			break;
		}
		chunk = MIN (chunk, n);

		while (i < chunk)
		{
			const guint8 *hit = memchr (buf + i, '\n', chunk - i);
			guint64 abs;

			if (hit == NULL)
			{
				break;
			}
			abs = off + (guint64) (hit - buf);
			i = (gsize) (hit - buf) + 1;

			if (abs < src->bom_len || !is_newline_unit (enc, buf, off, n, abs))
			{
				continue;
			}
			/* BE: the unit starts one byte before the 0x0A; it belongs
			 * to [start, end) only if it starts before end.
			 */
			if (newline_unit_start (enc, abs) < end)
			{
				count++;
			}
		}
		off += chunk;
		if (step < SCAN_CHUNK)
		{
			step *= 2;
			buf = g_realloc (buf, step + 1);
		}
	}

	g_free (buf);
	return count;
}

gboolean
obs_line_index_offset_to_line (ObsLineIndex *idx,
                               guint64       offset,
                               guint64      *line)
{
	gint n = g_atomic_int_get (&idx->n_cp);
	guint64 k = offset / OBS_CHECKPOINT_INTERVAL;

	if (offset > idx->src->size)
	{
		return FALSE;
	}
	if (k >= (guint64) n)
	{
		if (!obs_line_index_is_complete (idx))
		{
			return FALSE;
		}
		k = (guint64) (n - 1);
	}

	*line = idx->cp[k].line_no + count_newlines (idx->src, idx->cp[k].byte_off, offset);
	return TRUE;
}

gboolean
obs_line_end (ObsSource *src,
              guint64    start,
              guint64    max_scan,
              guint64   *end)
{
	guint64 after;

	if (start >= src->size)
	{
		*end = src->size;
		return TRUE;
	}

	if (scan_newlines (src, start, 1, max_scan, &after))
	{
		*end = after - obs_encoding_unit (src->enc);
		return TRUE;
	}

	if (max_scan == G_MAXUINT64 || start + max_scan >= src->size)
	{
		*end = src->size;
		return TRUE;
	}

	*end = start + max_scan;
	return FALSE;
}

/* ======================================================================== */
/* Search                                                                    */
/* ======================================================================== */

static void
ascii_fold (guint8 *p,
            gsize   len)
{
	gsize i;

	for (i = 0; i < len; i++)
	{
		p[i] = (guint8) g_ascii_tolower (p[i]);
	}
}

static gboolean
encode_needle (ObsSource    *src,
               const gchar  *needle_utf8,
               gboolean      fold,
               guint8      **out,
               gsize        *out_len)
{
	gsize len = strlen (needle_utf8);

	if (len == 0)
	{
		return FALSE;
	}

	if (src->enc == OBS_ENC_UTF8)
	{
		*out = (guint8 *) g_strndup (needle_utf8, len);
		*out_len = len;
	}
	else
	{
		gsize w = 0;
		gchar *c = g_convert (needle_utf8, (gssize) len,
		                      obs_encoding_to_charset (src->enc), "UTF-8",
		                      NULL, &w, NULL);
		if (c == NULL || w == 0)
		{
			g_free (c);
			return FALSE;
		}
		*out = (guint8 *) c;
		*out_len = w;
	}

	if (fold)
	{
		ascii_fold (*out, *out_len);
	}

	return TRUE;
}

static gboolean
aligned (ObsSource *src,
         guint64    pos)
{
	if (obs_encoding_unit (src->enc) == 2)
	{
		return ((pos - src->bom_len) % 2) == 0;
	}
	return TRUE;
}

gboolean
obs_search (ObsSource    *src,
            const gchar  *needle_utf8,
            guint64       from,
            gboolean      backward,
            gboolean      case_insensitive,
            GCancellable *cancellable,
            guint64      *match_off,
            guint64      *match_len)
{
	gboolean fold = case_insensitive && src->enc != OBS_ENC_UTF16LE && src->enc != OBS_ENC_UTF16BE;
	guint8 *needle = NULL;
	gsize nlen = 0;
	guint8 *buf;
	gboolean found = FALSE;
	guint64 begin = src->bom_len;

	if (!encode_needle (src, needle_utf8, fold, &needle, &nlen))
	{
		return FALSE;
	}
	if (nlen > src->size)
	{
		g_free (needle);
		return FALSE;
	}

	buf = g_malloc (SEARCH_CHUNK + nlen);

	if (!backward)
	{
		guint64 pos = MAX (from, begin);
		gsize step = 65536;

		/* Adaptive window: consecutive matches are usually close, so the
		 * cost per match stays small; far matches grow the window up to
		 * SEARCH_CHUNK.
		 */
		while (pos < src->size && !found)
		{
			gsize want = (gsize) MIN ((guint64) step + nlen - 1, src->size - pos);
			gsize n = obs_source_read (src, pos, buf, want);
			gsize i = 0;

			if (n < nlen)
			{
				break;
			}
			if (fold)
			{
				ascii_fold (buf, n);
			}

			while (i + nlen <= n)
			{
				const guint8 *hit = memmem (buf + i, n - i, needle, nlen);
				guint64 abs;

				if (hit == NULL)
				{
					break;
				}
				abs = pos + (guint64) (hit - buf);
				if (aligned (src, abs))
				{
					*match_off = abs;
					*match_len = nlen;
					found = TRUE;
					break;
				}
				i = (gsize) (hit - buf) + 1;
			}

			pos += step;
			step = MIN (step * 2, SEARCH_CHUNK);
			if (g_cancellable_is_cancelled (cancellable))
			{
				break;
			}
		}
	}
	else
	{
		/* Last match with start < from. Windows walk backwards. */
		guint64 end = MIN (from, src->size);

		while (end > begin && !found)
		{
			guint64 wstart = end > begin + SEARCH_CHUNK ? end - SEARCH_CHUNK : begin;
			gsize want = (gsize) MIN ((guint64) (end - wstart) + nlen - 1, src->size - wstart);
			gsize n = obs_source_read (src, wstart, buf, want);
			gsize i = 0;

			if (fold)
			{
				ascii_fold (buf, n);
			}

			while (i + nlen <= n)
			{
				const guint8 *hit = memmem (buf + i, n - i, needle, nlen);
				guint64 abs;

				if (hit == NULL)
				{
					break;
				}
				abs = wstart + (guint64) (hit - buf);
				if (abs >= end)
				{
					break;
				}
				if (aligned (src, abs))
				{
					*match_off = abs;
					*match_len = nlen;
					found = TRUE;
				}
				i = (gsize) (hit - buf) + 1;
			}

			end = wstart;
			if (g_cancellable_is_cancelled (cancellable))
			{
				break;
			}
		}
	}

	g_free (buf);
	g_free (needle);
	return found;
}

/* ======================================================================== */
/* Piece table                                                               */
/* ======================================================================== */

#define PT_BLOCK_MAX 256
#define PT_ORIG_PIECE_MAX ((guint64) 1 << 30)

typedef struct
{
	guint n;
	guint64 bytes;
	ObsPiece p[PT_BLOCK_MAX];
} PtBlock;

typedef enum
{
	EDIT_INSERT,
	EDIT_DELETE
} EditKind;

typedef struct
{
	EditKind kind;
	guint64 pos;
	guint64 len;
	guint n;
	ObsPiece *pieces;
} PtEdit;

struct _ObsPieceTable
{
	ObsSource *orig;
	GPtrArray *blocks;
	guint64 length;
	guint n_pieces;

	int add_fd;
	GByteArray *add_mem;
	guint64 add_len;

	GArray *undo;
	GArray *redo;
};

static void
edit_clear (gpointer p)
{
	PtEdit *e = p;
	g_free (e->pieces);
}

static void
block_recount (PtBlock *b)
{
	guint i;

	b->bytes = 0;
	for (i = 0; i < b->n; i++)
	{
		b->bytes += b->p[i].len;
	}
}

static int
open_add_file (const gchar *dir)
{
	int fd;
	gchar *tmpl;

#ifdef O_TMPFILE
	fd = open (dir, O_TMPFILE | O_RDWR | O_CLOEXEC | O_EXCL, 0600);
	if (fd >= 0)
	{
		return fd;
	}
#endif

	tmpl = g_build_filename (dir, ".obs-add-XXXXXX", NULL);
	fd = g_mkstemp_full (tmpl, O_RDWR | O_CLOEXEC, 0600);
	if (fd >= 0)
	{
		g_unlink (tmpl);
	}
	g_free (tmpl);
	return fd;
}

ObsPieceTable *
obs_piece_table_new (ObsSource    *orig,
                     const gchar  *add_dir,
                     GError      **error)
{
	ObsPieceTable *pt = g_new0 (ObsPieceTable, 1);
	PtBlock *b = g_new0 (PtBlock, 1);
	guint64 off;

	pt->orig = obs_source_ref (orig);
	pt->blocks = g_ptr_array_new_with_free_func (g_free);
	g_ptr_array_add (pt->blocks, b);
	pt->add_fd = -1;
	pt->undo = g_array_new (FALSE, FALSE, sizeof (PtEdit));
	pt->redo = g_array_new (FALSE, FALSE, sizeof (PtEdit));
	g_array_set_clear_func (pt->undo, edit_clear);
	g_array_set_clear_func (pt->redo, edit_clear);

	if (add_dir != NULL)
	{
		pt->add_fd = open_add_file (add_dir);
		if (pt->add_fd < 0)
		{
			int errsv = errno;
			g_set_error (error, OBS_ERROR, OBS_ERROR_IO,
			             "add buffer: %s", g_strerror (errsv));
			obs_piece_table_free (pt);
			return NULL;
		}
	}
	else
	{
		pt->add_mem = g_byte_array_new ();
	}

	/* Piece lengths are 32-bit: split the original into 1 GiB pieces. */
	for (off = 0; off < orig->size; off += PT_ORIG_PIECE_MAX)
	{
		ObsPiece pc;

		pc.off = off;
		pc.len = (guint32) MIN (PT_ORIG_PIECE_MAX, orig->size - off);
		pc.src = OBS_PIECE_ORIG;

		if (b->n == PT_BLOCK_MAX)
		{
			b = g_new0 (PtBlock, 1);
			g_ptr_array_add (pt->blocks, b);
		}
		b->p[b->n++] = pc;
		b->bytes += pc.len;
		pt->n_pieces++;
	}
	pt->length = orig->size;

	return pt;
}

void
obs_piece_table_free (ObsPieceTable *pt)
{
	if (pt == NULL)
	{
		return;
	}
	if (pt->add_fd >= 0)
	{
		close (pt->add_fd);
	}
	if (pt->add_mem != NULL)
	{
		g_byte_array_unref (pt->add_mem);
	}
	g_array_unref (pt->undo);
	g_array_unref (pt->redo);
	g_ptr_array_unref (pt->blocks);
	obs_source_unref (pt->orig);
	g_free (pt);
}

guint64 obs_piece_table_get_length (ObsPieceTable *pt) { return pt->length; }
guint obs_piece_table_get_n_pieces (ObsPieceTable *pt) { return pt->n_pieces; }

/* Locates @pos: block @bi, piece @pi, offset @o inside the piece. For
 * pos == length: last block, pi == n, o == 0.
 */
static void
locate (ObsPieceTable *pt,
        guint64        pos,
        guint         *bi,
        guint         *pi,
        guint64       *o)
{
	guint b;

	for (b = 0; b < pt->blocks->len; b++)
	{
		PtBlock *blk = g_ptr_array_index (pt->blocks, b);
		guint i;

		if (pos >= blk->bytes && b + 1 < pt->blocks->len)
		{
			pos -= blk->bytes;
			continue;
		}

		for (i = 0; i < blk->n; i++)
		{
			if (pos < blk->p[i].len)
			{
				*bi = b;
				*pi = i;
				*o = pos;
				return;
			}
			pos -= blk->p[i].len;
		}

		*bi = b;
		*pi = blk->n;
		*o = 0;
		return;
	}

	g_assert_not_reached ();
}

/* Inserts @pc before index @pi of block @bi. Updates @bi/@pi to the
 * position of the inserted piece.
 */
static void
block_insert (ObsPieceTable *pt,
              guint         *bi,
              guint         *pi,
              ObsPiece       pc)
{
	PtBlock *b = g_ptr_array_index (pt->blocks, *bi);

	if (b->n == PT_BLOCK_MAX)
	{
		PtBlock *nb = g_new0 (PtBlock, 1);
		guint half = PT_BLOCK_MAX / 2;

		memcpy (nb->p, b->p + half, (PT_BLOCK_MAX - half) * sizeof (ObsPiece));
		nb->n = PT_BLOCK_MAX - half;
		b->n = half;
		block_recount (b);
		block_recount (nb);
		g_ptr_array_insert (pt->blocks, (gint) (*bi + 1), nb);

		if (*pi > half)
		{
			*bi += 1;
			*pi -= half;
			b = nb;
		}
	}

	memmove (b->p + *pi + 1, b->p + *pi, (b->n - *pi) * sizeof (ObsPiece));
	b->p[*pi] = pc;
	b->n++;
	b->bytes += pc.len;
	pt->n_pieces++;
}

/* Ensures a piece boundary at @pos; returns the location of the piece that
 * starts at @pos (or the end position).
 */
static void
split_at (ObsPieceTable *pt,
          guint64        pos,
          guint         *bi,
          guint         *pi)
{
	guint64 o;
	PtBlock *b;
	ObsPiece right;

	locate (pt, pos, bi, pi, &o);
	if (o == 0)
	{
		return;
	}

	b = g_ptr_array_index (pt->blocks, *bi);
	right = b->p[*pi];
	right.off += o;
	right.len -= (guint32) o;
	b->p[*pi].len = (guint32) o;
	b->bytes -= right.len;

	*pi += 1;
	block_insert (pt, bi, pi, right);
}

static void
insert_pieces (ObsPieceTable  *pt,
               guint64         pos,
               const ObsPiece *pieces,
               guint           n)
{
	guint bi;
	guint pi;
	guint k;

	split_at (pt, pos, &bi, &pi);

	for (k = 0; k < n; k++)
	{
		if (pieces[k].len == 0)
		{
			continue;
		}
		block_insert (pt, &bi, &pi, pieces[k]);
		pt->length += pieces[k].len;
		pi++;
	}
}

static void
delete_range (ObsPieceTable *pt,
              guint64        pos,
              guint64        len,
              GArray        *removed)
{
	guint bi;
	guint pi;
	guint dummy_b;
	guint dummy_p;
	guint64 left = len;

	if (len == 0)
	{
		return;
	}

	split_at (pt, pos + len, &dummy_b, &dummy_p);
	split_at (pt, pos, &bi, &pi);

	while (left > 0)
	{
		PtBlock *b = g_ptr_array_index (pt->blocks, bi);

		if (pi >= b->n)
		{
			bi++;
			pi = 0;
			g_assert (bi < pt->blocks->len);
			continue;
		}

		g_assert (b->p[pi].len <= left);

		if (removed != NULL)
		{
			g_array_append_val (removed, b->p[pi]);
		}

		left -= b->p[pi].len;
		pt->length -= b->p[pi].len;
		b->bytes -= b->p[pi].len;
		memmove (b->p + pi, b->p + pi + 1, (b->n - pi - 1) * sizeof (ObsPiece));
		b->n--;
		pt->n_pieces--;

		if (b->n == 0 && pt->blocks->len > 1)
		{
			g_ptr_array_remove_index (pt->blocks, bi);
			pi = 0;
			if (bi >= pt->blocks->len)
			{
				g_assert (left == 0);
				break;
			}
		}
	}
}

static gboolean
add_append (ObsPieceTable  *pt,
            const guint8   *data,
            gsize           len,
            GError        **error)
{
	if (pt->add_fd >= 0)
	{
		gsize done = 0;

		while (done < len)
		{
			ssize_t w = pwrite (pt->add_fd, data + done, len - done,
			                    (off_t) (pt->add_len + done));
			if (w < 0)
			{
				int errsv = errno;

				if (errsv == EINTR)
				{
					continue;
				}
				g_set_error (error, OBS_ERROR, OBS_ERROR_IO,
				             "add buffer: %s", g_strerror (errsv));
				return FALSE;
			}
			done += (gsize) w;
		}
	}
	else
	{
		g_byte_array_append (pt->add_mem, data, (guint) len);
	}

	pt->add_len += len;
	return TRUE;
}

static void
push_edit (GArray  *stack,
           EditKind kind,
           guint64  pos,
           guint64  len,
           ObsPiece *pieces,
           guint    n)
{
	PtEdit e;

	e.kind = kind;
	e.pos = pos;
	e.len = len;
	e.n = n;
	e.pieces = pieces;
	g_array_append_val (stack, e);
}

gboolean
obs_piece_table_insert (ObsPieceTable  *pt,
                        guint64         pos,
                        const guint8   *data,
                        gsize           len,
                        GError        **error)
{
	ObsPiece pc;

	g_return_val_if_fail (pos <= pt->length, FALSE);

	if (len == 0)
	{
		return TRUE;
	}
	if (len > G_MAXUINT32)
	{
		g_set_error_literal (error, OBS_ERROR, OBS_ERROR_INVALID, "insertion too large");
		return FALSE;
	}

	pc.off = pt->add_len;
	pc.len = (guint32) len;
	pc.src = OBS_PIECE_ADD;

	if (!add_append (pt, data, len, error))
	{
		return FALSE;
	}

	insert_pieces (pt, pos, &pc, 1);

	g_array_set_size (pt->redo, 0);
	push_edit (pt->undo, EDIT_INSERT, pos, len, g_memdup2 (&pc, sizeof pc), 1);
	return TRUE;
}

gboolean
obs_piece_table_delete (ObsPieceTable *pt,
                        guint64        pos,
                        guint64        len)
{
	GArray *removed;
	guint n;

	if (pos > pt->length || len > pt->length - pos)
	{
		return FALSE;
	}
	if (len == 0)
	{
		return TRUE;
	}

	removed = g_array_new (FALSE, FALSE, sizeof (ObsPiece));
	delete_range (pt, pos, len, removed);
	n = removed->len;

	g_array_set_size (pt->redo, 0);
	push_edit (pt->undo, EDIT_DELETE, pos, len,
	           (ObsPiece *) g_array_free (removed, FALSE), n);
	return TRUE;
}

static void
apply_inverse (ObsPieceTable *pt,
               PtEdit        *e)
{
	if (e->kind == EDIT_INSERT)
	{
		delete_range (pt, e->pos, e->len, NULL);
	}
	else
	{
		insert_pieces (pt, e->pos, e->pieces, e->n);
	}
}

static void
apply_forward (ObsPieceTable *pt,
               PtEdit        *e)
{
	if (e->kind == EDIT_INSERT)
	{
		insert_pieces (pt, e->pos, e->pieces, e->n);
	}
	else
	{
		delete_range (pt, e->pos, e->len, NULL);
	}
}

gboolean obs_piece_table_can_undo (ObsPieceTable *pt) { return pt->undo->len > 0; }
gboolean obs_piece_table_can_redo (ObsPieceTable *pt) { return pt->redo->len > 0; }

static void
move_top (GArray *from,
          GArray *to)
{
	PtEdit e = g_array_index (from, PtEdit, from->len - 1);

	g_array_append_val (to, e);
	/* Remove without running the clear func: ownership moved. */
	from->len--;
}

gboolean
obs_piece_table_undo (ObsPieceTable *pt)
{
	if (pt->undo->len == 0)
	{
		return FALSE;
	}
	apply_inverse (pt, &g_array_index (pt->undo, PtEdit, pt->undo->len - 1));
	move_top (pt->undo, pt->redo);
	return TRUE;
}

gboolean
obs_piece_table_redo (ObsPieceTable *pt)
{
	if (pt->redo->len == 0)
	{
		return FALSE;
	}
	apply_forward (pt, &g_array_index (pt->redo, PtEdit, pt->redo->len - 1));
	move_top (pt->redo, pt->undo);
	return TRUE;
}

static gsize
read_piece (ObsPieceTable  *pt,
            const ObsPiece *pc,
            guint64         o,
            guint8         *buf,
            gsize           len)
{
	guint64 avail = pc->len - o;

	if (len > avail)
	{
		len = (gsize) avail;
	}

	if (pc->src == OBS_PIECE_ORIG)
	{
		return obs_source_read (pt->orig, pc->off + o, buf, len);
	}

	if (pt->add_fd >= 0)
	{
		gsize done = 0;

		while (done < len)
		{
			ssize_t r = pread (pt->add_fd, buf + done, len - done,
			                   (off_t) (pc->off + o + done));
			if (r < 0 && errno == EINTR)
			{
				continue;
			}
			if (r <= 0)
			{
				break;
			}
			done += (gsize) r;
		}
		return done;
	}

	memcpy (buf, pt->add_mem->data + pc->off + o, len);
	return len;
}

gsize
obs_piece_table_read (ObsPieceTable *pt,
                      guint64        pos,
                      guint8        *buf,
                      gsize          len)
{
	guint bi;
	guint pi;
	guint64 o;
	gsize done = 0;

	if (pos >= pt->length || len == 0)
	{
		return 0;
	}
	if (len > pt->length - pos)
	{
		len = (gsize) (pt->length - pos);
	}

	locate (pt, pos, &bi, &pi, &o);

	while (done < len && bi < pt->blocks->len)
	{
		PtBlock *b = g_ptr_array_index (pt->blocks, bi);

		if (pi >= b->n)
		{
			bi++;
			pi = 0;
			continue;
		}

		{
			gsize r = read_piece (pt, &b->p[pi], o, buf + done, len - done);

			if (r == 0)
			{
				break;
			}
			done += r;
		}
		o = 0;
		pi++;
	}

	return done;
}

static gboolean
write_all (int           fd,
           const guint8 *data,
           gsize         len)
{
	gsize done = 0;

	while (done < len)
	{
		ssize_t w = write (fd, data + done, len - done);

		if (w < 0)
		{
			if (errno == EINTR)
			{
				continue;
			}
			return FALSE;
		}
		done += (gsize) w;
	}
	return TRUE;
}

gboolean
obs_piece_table_save_atomic (ObsPieceTable  *pt,
                             const gchar    *target_path,
                             GError        **error)
{
	gchar *real_target = NULL;
	gchar *dir = NULL;
	gchar *base = NULL;
	gchar *tmp = NULL;
	guint8 *buf = NULL;
	struct stat st;
	gboolean have_st;
	guint64 pos = 0;
	int fd = -1;
	int dfd;
	gboolean ok = FALSE;
	int errsv = 0;

	/* Write through a symlink to its target, as GIO does. */
	real_target = g_file_test (target_path, G_FILE_TEST_IS_SYMLINK)
		? realpath (target_path, NULL) : NULL;
	if (real_target == NULL)
	{
		real_target = g_strdup (target_path);
	}

	have_st = stat (real_target, &st) == 0;
	dir = g_path_get_dirname (real_target);
	base = g_path_get_basename (real_target);
	tmp = g_strdup_printf ("%s/.%s.obs-save-XXXXXX", dir, base);

	fd = g_mkstemp_full (tmp, O_RDWR | O_CLOEXEC, 0600);
	if (fd < 0)
	{
		errsv = errno;
		goto out;
	}

	buf = g_malloc (SCAN_CHUNK);
	while (pos < pt->length)
	{
		gsize n = obs_piece_table_read (pt, pos, buf, SCAN_CHUNK);

		if (n == 0 || !write_all (fd, buf, n))
		{
			errsv = n == 0 ? EIO : errno;
			goto out;
		}
		pos += n;
	}

	if (fsync (fd) != 0)
	{
		errsv = errno;
		goto out;
	}

	if (have_st)
	{
		if (fchmod (fd, st.st_mode & 07777) != 0)
		{
			errsv = errno;
			goto out;
		}
		if ((st.st_uid != geteuid () || st.st_gid != getegid ()) &&
		    fchown (fd, st.st_uid, st.st_gid) != 0 && errno != EPERM)
		{
			errsv = errno;
			goto out;
		}
	}

	if (close (fd) != 0)
	{
		fd = -1;
		errsv = errno;
		goto out;
	}
	fd = -1;

	if (rename (tmp, real_target) != 0)
	{
		errsv = errno;
		goto out;
	}

	dfd = open (dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (dfd >= 0)
	{
		(void) fsync (dfd);
		close (dfd);
	}

	ok = TRUE;

out:
	if (!ok)
	{
		if (fd >= 0)
		{
			close (fd);
		}
		if (tmp != NULL)
		{
			g_unlink (tmp);
		}
		g_set_error (error, OBS_ERROR, OBS_ERROR_IO, "save: %s", g_strerror (errsv));
	}

	g_free (buf);
	g_free (tmp);
	g_free (base);
	g_free (dir);
	g_free (real_target);
	return ok;
}
