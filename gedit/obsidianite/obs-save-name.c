/* SPDX-FileCopyrightText: 2026 ledit contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "obs-save-name.h"
#include <string.h>

/* Extensions of the languages people write most; the globs of a language
 * can put a rare one first (python3: "*.py3"), so these win (D-UI-3). */
static const struct { const gchar *id; const gchar *ext; } ext_table[] = {
	{ "markdown", "md" }, { "json", "json" }, { "python", "py" }, { "python3", "py" },
	{ "c", "c" }, { "chdr", "h" }, { "cpp", "cpp" }, { "cpphdr", "hpp" }, { "c-sharp", "cs" },
	{ "java", "java" }, { "kotlin", "kt" }, { "go", "go" }, { "rust", "rs" },
	{ "js", "js" }, { "typescript", "ts" }, { "ruby", "rb" }, { "lua", "lua" }, { "php", "php" },
	{ "html", "html" }, { "xml", "xml" }, { "css", "css" }, { "yaml", "yaml" }, { "toml", "toml" },
	{ "ini", "ini" }, { "sql", "sql" }, { "diff", "diff" }, { "latex", "tex" }, { "sh", "sh" },
	{ "perl", "pl" }, { "makefile", "mk" }, { "meson", "build" }, { "desktop", "desktop" },
};

gchar *
obs_save_name_extension (const gchar *lang_id,
                         const gchar *globs)
{
	gsize i;

	if (lang_id == NULL || *lang_id == '\0')
	{
		return g_strdup ("txt");
	}
	for (i = 0; i < G_N_ELEMENTS (ext_table); i++)
	{
		if (strcmp (ext_table[i].id, lang_id) == 0)
		{
			return g_strdup (ext_table[i].ext);
		}
	}
	if (globs != NULL)
	{
		gchar **list = g_strsplit (globs, ";", -1);
		gchar *ext = NULL;

		for (i = 0; list[i] != NULL && ext == NULL; i++)
		{
			const gchar *g = g_strstrip (list[i]);

			/* "*.ext" with a plain extension only */
			if (g_str_has_prefix (g, "*.") && g[2] != '\0' &&
			    strpbrk (g + 2, "*?[]{}.") == NULL)
			{
				ext = g_ascii_strdown (g + 2, -1);
			}
		}
		g_strfreev (list);
		if (ext != NULL)
		{
			return ext;
		}
	}
	return g_strdup ("txt");
}

static gboolean
char_allowed (gunichar c)
{
	/* not allowed on Linux, Windows or macOS, or awkward in a shell */
	if (g_unichar_iscntrl (c) || c == 0x200B || c == 0xFEFF)
	{
		return FALSE;
	}
	return c >= 128 || strchr ("/\\:*?\"<>|", (gint) c) == NULL;
}

/* The cleaned title of one line, or NULL when nothing is left. */
static gchar *
title_of_line (const gchar *line,
               gboolean markdown)
{
	GString *out = g_string_new (NULL);
	const gchar *p = line;
	gboolean space = FALSE;
	glong n = 0;
	gsize last_word_end = 0;
	gboolean any_alnum = FALSE;

	while (*p == ' ' || *p == '\t')
	{
		p++;
	}
	if (markdown)
	{
		/* heading, quote, list and task markers */
		for (;;)
		{
			if (*p == '#' || *p == '>')
			{
				while (*p == '#' || *p == '>')
				{
					p++;
				}
			}
			else if ((*p == '-' || *p == '*' || *p == '+') && (p[1] == ' ' || p[1] == '\t'))
			{
				p++;
			}
			else if (p[0] == '[' && (p[1] == ' ' || p[1] == 'x' || p[1] == 'X') && p[2] == ']' &&
			         (p[3] == ' ' || p[3] == '\t'))
			{
				/* a task's box */
				p += 3;
			}
			else
			{
				break;
			}
			while (*p == ' ' || *p == '\t')
			{
				p++;
			}
		}
	}
	for (; *p != '\0'; p = g_utf8_next_char (p))
	{
		gunichar c = g_utf8_get_char (p);

		if (!char_allowed (c) || (markdown && (c == '*' || c == '_' || c == '`')))
		{
			continue;
		}
		if (g_unichar_isspace (c))
		{
			space = out->len > 0;
			continue;
		}
		if (space)
		{
			if (n + 1 >= OBS_SAVE_NAME_MAX_CHARS)
			{
				break;
			}
			last_word_end = out->len;
			g_string_append_c (out, ' ');
			n++;
			space = FALSE;
		}
		if (n >= OBS_SAVE_NAME_MAX_CHARS)
		{
			/* cut at the last word when there is one */
			if (last_word_end > 0)
			{
				g_string_truncate (out, last_word_end);
			}
			break;
		}
		any_alnum |= g_unichar_isalnum (c);
		g_string_append_unichar (out, c);
		n++;
	}
	/* no leading dots (hidden files) nor trailing dots or spaces */
	while (out->len > 0 && (out->str[out->len - 1] == '.' || out->str[out->len - 1] == ' '))
	{
		g_string_truncate (out, out->len - 1);
	}
	while (out->len > 0 && out->str[0] == '.')
	{
		g_string_erase (out, 0, 1);
	}
	if (!any_alnum || out->len == 0)
	{
		g_string_free (out, TRUE);
		return NULL;
	}
	return g_string_free (out, FALSE);
}

gchar *
obs_save_name_suggest (const gchar *text,
                       gssize       len,
                       const gchar *lang_id,
                       const gchar *globs,
                       const gchar *fallback)
{
	gboolean markdown = g_strcmp0 (lang_id, "markdown") == 0;
	gboolean prose = markdown || lang_id == NULL || *lang_id == '\0';
	gchar *ext = obs_save_name_extension (lang_id, globs);
	gchar *title = NULL;
	gchar *name;

	if (prose && text != NULL)
	{
		const gchar *p = text;
		const gchar *end = len < 0 ? text + strlen (text) : text + len;
		gint lines = 0;

		/* the first line with words, within the first 64 lines */
		while (p < end && title == NULL && lines++ < 64)
		{
			const gchar *nl = memchr (p, '\n', (gsize) (end - p));
			gchar *line = g_strndup (p, (gsize) ((nl != NULL ? nl : end) - p));

			if (g_utf8_validate (line, -1, NULL))
			{
				title = title_of_line (line, markdown);
			}
			g_free (line);
			p = nl != NULL ? nl + 1 : end;
		}
	}
	if (title == NULL)
	{
		gchar *base = g_strdup (fallback != NULL && *fallback != '\0' ? fallback : "Untitled");
		gchar *dot = strrchr (base, '.');

		/* "Untitled Document 1" stays; a fallback with an extension loses it */
		if (dot != NULL && dot != base && strchr (dot, ' ') == NULL)
		{
			*dot = '\0';
		}
		title = base;
	}
	name = g_strconcat (title, ".", ext, NULL);
	g_free (title);
	g_free (ext);
	return name;
}
