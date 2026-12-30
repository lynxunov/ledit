/* SPDX-FileCopyrightText: 2026 ledit contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * 1.7.0: the file name suggested when a document without a file is saved
 * (D-UI-3). Pure GLib, tested in test-save-name.c.
 */

#ifndef OBS_SAVE_NAME_H
#define OBS_SAVE_NAME_H

#include <glib.h>

G_BEGIN_DECLS

#define OBS_SAVE_NAME_MAX_CHARS 50

/* The extension (without dot) for a GtkSourceView language id, or for its
 * globs ("*.py;*.py3", as the language's "globs" metadata) when the id is
 * not in ledit's table; "txt" for no language. Never NULL. */
gchar *obs_save_name_extension (const gchar *lang_id,
                                const gchar *globs);

/* The suggested name: for plain text and Markdown, the first line with
 * words of @text (Markdown heading and list markers dropped, characters
 * not allowed in file names removed, at most OBS_SAVE_NAME_MAX_CHARS
 * characters, cut at a word); else, or when that leaves nothing,
 * @fallback. Then "." and the extension. */
gchar *obs_save_name_suggest   (const gchar *text,
                                gssize       len,
                                const gchar *lang_id,
                                const gchar *globs,
                                const gchar *fallback);

G_END_DECLS

#endif /* OBS_SAVE_NAME_H */
