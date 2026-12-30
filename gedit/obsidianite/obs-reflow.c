/* SPDX-FileCopyrightText: 2026 ledit contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "obs-reflow.h"
#include "obs-detect.h"
#include <string.h>

#define MAX_INDENT 40
/* JS/CSS: a line longer than this also breaks after a comma */
#define SOFT_WIDTH 160

ObsReflowKind
obs_reflow_kind_for_language (const gchar *lang_id)
{
	static const gchar *const js[] = { "js", "javascript", "typescript", "jsx", "json5", NULL };
	static const gchar *const css[] = { "css", "scss", "less", NULL };
	gint i;

	if (lang_id == NULL)
	{
		return OBS_REFLOW_NONE;
	}
	if (strcmp (lang_id, "json") == 0)
	{
		return OBS_REFLOW_JSON;
	}
	for (i = 0; js[i] != NULL; i++)
	{
		if (strcmp (lang_id, js[i]) == 0)
		{
			return OBS_REFLOW_JS;
		}
	}
	for (i = 0; css[i] != NULL; i++)
	{
		if (strcmp (lang_id, css[i]) == 0)
		{
			return OBS_REFLOW_CSS;
		}
	}
	return OBS_REFLOW_NONE;
}

typedef struct
{
	const gchar *t;
	gsize n;
	gsize i;
	GString *out;
	const gchar *marker;
	ObsReflowKind kind;
	gint depth;          /* indentation */
	gboolean pending;    /* a break wanted before the next token */
	gsize line_start;    /* in out: after its last line break */
	/* JS */
	GArray *parens;      /* gboolean per open paren: a for (...) header */
	GArray *tmpl;        /* depth of braces at each open ${ */
	gint braces;         /* braces open (all, for ${ matching) */
	gchar last;          /* last significant char of code, 0 at the start */
	gchar word[12];      /* last identifier, if the last token was one */
} R;

static gboolean
is_ident (gchar c)
{
	return g_ascii_isalnum (c) || c == '_' || c == '$' || (guchar) c >= 0x80;
}

/* the next byte that is not a space or tab, or 0 */
static gchar
next_sig (R *r,
          gsize from)
{
	gsize j;

	for (j = from; j < r->n; j++)
	{
		if (r->t[j] != ' ' && r->t[j] != '\t')
		{
			return r->t[j];
		}
	}
	return 0;
}

/* only spaces since the last line break of the output */
static gboolean
at_line_start (R *r)
{
	gssize k;

	for (k = (gssize) r->out->len - 1; k >= 0; k--)
	{
		gchar c = r->out->str[k];

		if (c == '\n')
		{
			return TRUE;
		}
		if (c != ' ' && c != '\t')
		{
			return FALSE;
		}
	}
	return TRUE;
}

static void
emit_break (R  *r,
            gint depth)
{
	gint k;

	if (r->marker != NULL)
	{
		g_string_append (r->out, r->marker);
	}
	g_string_append_c (r->out, '\n');
	r->line_start = r->out->len;
	for (k = 0; k < MIN (MAX (depth, 0), MAX_INDENT); k++)
	{
		g_string_append (r->out, "  ");
	}
}

/* a break before the token at r->i if one is pending */
static void
flush_pending (R   *r,
               gint depth)
{
	if (r->pending)
	{
		r->pending = FALSE;
		if (!at_line_start (r))
		{
			emit_break (r, depth);
		}
	}
}

static void
copy (R    *r,
      gsize k)
{
	const gchar *nl = NULL;
	gsize j;

	for (j = k; j > 0; j--)
	{
		if (r->t[r->i + j - 1] == '\n')
		{
			nl = r->t + r->i + j - 1;
			break;
		}
	}

	g_string_append_len (r->out, r->t + r->i, (gssize) k);
	if (nl != NULL)
	{
		r->line_start = r->out->len - (k - (gsize) (nl - (r->t + r->i)) - 1);
	}
	r->i += k;
}

/* a string or template body from r->i (at the quote); for a template,
 * stops after "${" (returns TRUE) or after the closing quote */
static gboolean
copy_string (R    *r,
             gchar q)
{
	gsize j = r->i + 1;

	while (j < r->n)
	{
		gchar c = r->t[j];

		if (c == '\\')
		{
			j += 2;
			continue;
		}
		if (c == q)
		{
			j++;
			break;
		}
		if (q == '`' && c == '$' && j + 1 < r->n && r->t[j + 1] == '{')
		{
			copy (r, j + 2 - r->i);
			return TRUE;
		}
		/* an ordinary string ends at a line break (invalid input) */
		if (q != '`' && c == '\n')
		{
			break;
		}
		j++;
	}
	copy (r, MIN (j, r->n) - r->i);
	return FALSE;
}

static gboolean
regex_allowed (R *r)
{
	static const gchar *const kw[] = {
		"return", "typeof", "case", "do", "else", "in", "of", "new", "delete",
		"void", "throw", "yield", "await", "instanceof", NULL,
	};
	gint k;

	if (r->last == 0)
	{
		return TRUE;
	}
	if (is_ident (r->last))
	{
		for (k = 0; kw[k] != NULL; k++)
		{
			if (strcmp (r->word, kw[k]) == 0)
			{
				return TRUE;
			}
		}
		return FALSE;
	}
	/* after ) ] a / divides; after } it is taken as division too (an
	 * expression's end is the common case in minified code) */
	return strchr (")]}", r->last) == NULL;
}

/* a regular expression literal from r->i (at '/'); FALSE (nothing copied)
 * if none ends on this line */
static gboolean
copy_regex (R *r)
{
	gsize j = r->i + 1;
	gboolean klass = FALSE;

	while (j < r->n && r->t[j] != '\n')
	{
		gchar c = r->t[j];

		if (c == '\\')
		{
			j += 2;
			continue;
		}
		if (c == '[')
		{
			klass = TRUE;
		}
		else if (c == ']')
		{
			klass = FALSE;
		}
		else if (c == '/' && !klass)
		{
			j++;
			while (j < r->n && is_ident (r->t[j]))
			{
				j++;
			}
			copy (r, j - r->i);
			return TRUE;
		}
		j++;
	}
	return FALSE;
}

static void
note_token (R          *r,
            const gchar *start,
            gsize        len)
{
	r->last = start[len - 1];
	if (is_ident (start[0]))
	{
		gsize k = MIN (len, sizeof r->word - 1);

		memcpy (r->word, start, k);
		r->word[k] = '\0';
	}
	else
	{
		r->word[0] = '\0';
	}
}

static void
reflow_code (R *r)
{
	while (r->i < r->n)
	{
		gchar c = r->t[r->i];
		gchar nx = r->i + 1 < r->n ? r->t[r->i + 1] : 0;
		gboolean in_tmpl_expr = r->tmpl->len > 0;

		/* white space: kept; a line break of the input cancels ours */
		if (c == ' ' || c == '\t' || c == '\r')
		{
			copy (r, 1);
			continue;
		}
		if (c == '\n')
		{
			r->pending = FALSE;
			copy (r, 1);
			continue;
		}

		/* comments */
		if (c == '/' && nx == '*')
		{
			const gchar *e = g_strstr_len (r->t + r->i + 2, (gssize) (r->n - r->i - 2), "*/");
			gsize end = e != NULL ? (gsize) (e - r->t) + 2 : r->n;

			flush_pending (r, r->depth);
			copy (r, end - r->i);
			continue;
		}
		if (c == '/' && nx == '/' && r->kind == OBS_REFLOW_JS)
		{
			const gchar *e = memchr (r->t + r->i, '\n', r->n - r->i);
			gsize end = e != NULL ? (gsize) (e - r->t) : r->n;

			flush_pending (r, r->depth);
			copy (r, end - r->i);
			continue;
		}

		flush_pending (r, c == '}' || (r->kind == OBS_REFLOW_JSON && c == ']') ? r->depth - 1 : r->depth);

		/* strings and templates */
		if (c == '"' || c == '\'' || (c == '`' && r->kind == OBS_REFLOW_JS))
		{
			gsize s = r->i;

			if (copy_string (r, c))
			{
				/* "${": code until its "}" */
				g_array_append_val (r->tmpl, r->braces);
				r->last = '{';
				r->word[0] = '\0';
			}
			else
			{
				note_token (r, r->t + s, 1);
				r->last = 'a';
			}
			continue;
		}
		if (c == '/' && r->kind == OBS_REFLOW_JS && regex_allowed (r) && copy_regex (r))
		{
			r->last = 'a';
			r->word[0] = '\0';
			continue;
		}

		/* a template's "${...}" ends here: back into the template */
		if (c == '}' && in_tmpl_expr && g_array_index (r->tmpl, gint, r->tmpl->len - 1) == r->braces)
		{
			g_array_set_size (r->tmpl, r->tmpl->len - 1);
			/* continue the template body as a string after the brace */
			{
				gsize j = r->i + 1;

				while (j < r->n)
				{
					gchar d = r->t[j];

					if (d == '\\')
					{
						j += 2;
						continue;
					}
					if (d == '`')
					{
						j++;
						break;
					}
					if (d == '$' && j + 1 < r->n && r->t[j + 1] == '{')
					{
						j += 2;
						copy (r, j - r->i);
						g_array_append_val (r->tmpl, r->braces);
						r->last = '{';
						goto next;
					}
					j++;
				}
				copy (r, MIN (j, r->n) - r->i);
				r->last = 'a';
				r->word[0] = '\0';
			}
			continue;
		}

		/* identifiers and numbers: as one token */
		if (is_ident (c))
		{
			gsize s = r->i;

			while (r->i < r->n && is_ident (r->t[r->i]))
			{
				r->i++;
			}
			g_string_append_len (r->out, r->t + s, (gssize) (r->i - s));
			note_token (r, r->t + s, r->i - s);
			continue;
		}

		switch (c)
		{
			case '{':
			case '[':
				if (c == '[' && r->kind != OBS_REFLOW_JSON)
				{
					break;
				}
				copy (r, 1);
				r->braces += c == '{';
				r->depth++;
				r->last = c;
				r->word[0] = '\0';
				/* "{}" and "[]" stay together; no breaks inside a
				 * template's ${…} or (CSS) parentheses */
				if (next_sig (r, r->i) != (c == '{' ? '}' : ']') && !in_tmpl_expr &&
				    !(r->kind == OBS_REFLOW_CSS && r->parens->len > 0))
				{
					r->pending = TRUE;
				}
				continue;
			case '}':
			case ']':
				if (c == ']' && r->kind != OBS_REFLOW_JSON)
				{
					break;
				}
				if (!in_tmpl_expr && !(r->kind == OBS_REFLOW_CSS && r->parens->len > 0) &&
				    r->last != '{' && r->last != '[' && !at_line_start (r))
				{
					emit_break (r, r->depth - 1);
				}
				copy (r, 1);
				r->braces -= c == '}';
				r->depth = MAX (r->depth - 1, 0);
				r->last = c;
				r->word[0] = '\0';
				{
					gchar n2 = next_sig (r, r->i);

					if (!in_tmpl_expr && n2 != 0 && strchr (")];,.:?}`", n2) == NULL &&
					    !(r->kind == OBS_REFLOW_CSS && r->parens->len > 0) &&
					    !(r->kind == OBS_REFLOW_JSON))
					{
						r->pending = TRUE;
					}
				}
				continue;
			case '(':
				{
					gboolean for_header = r->kind == OBS_REFLOW_JS && strcmp (r->word, "for") == 0;

					g_array_append_val (r->parens, for_header);
				}
				break;
			case ')':
				if (r->parens->len > 0)
				{
					g_array_set_size (r->parens, r->parens->len - 1);
				}
				break;
			case ';':
				copy (r, 1);
				r->last = c;
				r->word[0] = '\0';
				if (!in_tmpl_expr && next_sig (r, r->i) != '}' &&
				    (r->kind == OBS_REFLOW_JS ? r->parens->len == 0 ||
				                                !g_array_index (r->parens, gboolean, r->parens->len - 1)
				                              : r->parens->len == 0))
				{
					r->pending = TRUE;
				}
				continue;
			case ':':
				/* JSON: "key": value */
				copy (r, 1);
				r->last = c;
				r->word[0] = '\0';
				if (r->kind == OBS_REFLOW_JSON && r->i < r->n && r->t[r->i] != ' ' &&
				    r->t[r->i] != '\n' && r->t[r->i] != '\t' && r->t[r->i] != '\r')
				{
					if (r->marker != NULL)
					{
						g_string_append (r->out, r->marker);
					}
					g_string_append_c (r->out, ' ');
				}
				continue;
			case ',':
				copy (r, 1);
				r->last = c;
				r->word[0] = '\0';
				/* a comma is always a place for white space; JS and
				 * CSS break there once a line gets long */
				if (r->kind == OBS_REFLOW_JSON ||
				    (!in_tmpl_expr && r->out->len - r->line_start > SOFT_WIDTH &&
				     /* CSS: no white space in url(…) */
				     !(r->kind == OBS_REFLOW_CSS && r->parens->len > 0)))
				{
					r->pending = TRUE;
				}
				continue;
			default:
				break;
		}
		/* any other character (a UTF-8 sequence's bytes one by one) */
		copy (r, 1);
		if ((guchar) c < 0x80)
		{
			r->last = c;
			r->word[0] = '\0';
		}
next:
		;
	}
}

gchar *
obs_reflow (const gchar  *text,
            gsize         len,
            ObsReflowKind kind,
            const gchar  *marker)
{
	R r = { 0 };

	if (text == NULL || !g_utf8_validate_len (text, len, NULL))
	{
		return NULL;
	}
	if (kind == OBS_REFLOW_NONE)
	{
		return g_strndup (text, len);
	}
	if (kind == OBS_REFLOW_JSON && !obs_detect_is_json (text, len))
	{
		kind = OBS_REFLOW_JS;
	}
	r.t = text;
	r.n = len;
	r.kind = kind;
	r.marker = marker;
	r.out = g_string_sized_new (len + len / 8 + 16);
	r.parens = g_array_new (FALSE, FALSE, sizeof (gboolean));
	r.tmpl = g_array_new (FALSE, FALSE, sizeof (gint));
	reflow_code (&r);
	g_array_free (r.parens, TRUE);
	g_array_free (r.tmpl, TRUE);
	return g_string_free (r.out, FALSE);
}
