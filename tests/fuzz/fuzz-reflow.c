/* SPDX-License-Identifier: GPL-2.0-or-later
 * Fuzz (1.7.1): line breaks for minified code (obs-reflow.c) on any bytes,
 * as JSON, CSS and JavaScript (the first byte picks): invalid UTF-8 gives
 * NULL; otherwise only marked runs are inserted, so removing them gives the
 * input back. */
#include "obs-reflow.h"
#include <string.h>

int LLVMFuzzerTestOneInput (const guint8 *data, size_t size);

int
LLVMFuzzerTestOneInput (const guint8 *data, size_t size)
{
	ObsReflowKind kind;
	const gchar *text;
	gchar *out;
	GString *back;
	const gchar *p;

	if (size < 1)
	{
		return 0;
	}
	kind = OBS_REFLOW_JSON + data[0] % 3;
	text = (const gchar *) data + 1;
	size--;
	out = obs_reflow (text, size, kind, "\x01");
	if (!g_utf8_validate_len (text, size, NULL))
	{
		if (out != NULL)
		{
			__builtin_trap ();
		}
		return 0;
	}
	if (out == NULL)
	{
		__builtin_trap ();
	}
	/* remove "\x01" + ("\n" + spaces | " "): checked when the input
	 * itself has no \x01 */
	if (memchr (text, 1, size) == NULL)
	{
		back = g_string_sized_new (size);
		for (p = out; *p != '\0'; p++)
		{
			if (*p == '\x01')
			{
				p++;
				if (*p == '\n')
				{
					while (p[1] == ' ')
					{
						p++;
					}
				}
				else if (*p != ' ')
				{
					__builtin_trap ();
				}
				continue;
			}
			g_string_append_c (back, *p);
		}
		/* valid UTF-8 here has no NUL bytes */
		if (back->len != size || memcmp (back->str, text, size) != 0)
		{
			__builtin_trap ();
		}
		g_string_free (back, TRUE);
	}
	g_free (out);
	return 0;
}
