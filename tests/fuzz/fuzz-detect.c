/* SPDX-License-Identifier: GPL-2.0-or-later
 * Fuzz (1.7.0): the type detection, the JSON check, the modeline check and
 * the suggested file name, on any bytes. */
#include "obs-detect.h"
#include "obs-save-name.h"
#include <string.h>

int LLVMFuzzerTestOneInput (const guint8 *data, size_t size);

int
LLVMFuzzerTestOneInput (const guint8 *data, size_t size)
{
	const gchar *text = (const gchar *) data;
	const gchar *id = obs_detect_language (text, size);
	gchar *name;

	(void) obs_detect_has_modeline (text, size);
	/* JSON is judged on its own as well (invalid UTF-8 included) */
	if (obs_detect_is_json (text, size) && g_utf8_validate_len (text, size, NULL))
	{
		const gchar *p = text;

		while (p < text + size && g_ascii_isspace (*p))
		{
			p++;
		}
		/* a whole JSON value at the start is always named JSON */
		if (p == text && id != NULL && strcmp (id, "json") != 0 && strncmp (text, "#!", 2) != 0)
		{
			__builtin_trap ();
		}
	}
	if (g_utf8_validate_len (text, size, NULL))
	{
		gchar *s = g_strndup (text, size);

		name = obs_save_name_suggest (s, -1, id, NULL, "Untitled Document 1");
		/* a name, never a path, never hidden */
		if (name == NULL || strchr (name, '/') != NULL || name[0] == '.' ||
		    !g_utf8_validate (name, -1, NULL) || g_utf8_strlen (name, -1) > OBS_SAVE_NAME_MAX_CHARS + 12)
		{
			__builtin_trap ();
		}
		g_free (name);
		g_free (s);
	}
	return 0;
}
