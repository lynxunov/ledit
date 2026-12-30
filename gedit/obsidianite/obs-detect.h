/* SPDX-FileCopyrightText: 2026 ledit contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * 1.7.0: automatic type detection of new documents while writing (D-DET-1).
 * Pure GLib: the text in, a GtkSourceView language id (or NULL) out.
 *
 * Conservative by design: a type is named only when several independent
 * signs point to it (or one definitive sign: a "#!" line, "<?php", "<?xml",
 * a whole JSON value, "\documentclass", a git diff header), and no other
 * type comes close. Unclear text, or two candidates: NULL.
 */

#ifndef OBS_DETECT_H
#define OBS_DETECT_H

#include <glib.h>

G_BEGIN_DECLS

/* JSON is parsed whole up to this many characters (bytes here: an upper
 * bound of characters); the other types are judged on the first
 * OBS_DETECT_SAMPLE characters. */
#define OBS_DETECT_JSON_MAX   (2 * 1024 * 1024)
#define OBS_DETECT_SAMPLE     60000

/* The language id ("python3", "markdown", "json", …) or NULL. @text need
 * not be NUL-terminated; invalid UTF-8 gives NULL. The returned string is
 * static. */
const gchar *obs_detect_language   (const gchar *text,
                                    gsize        len);

/* TRUE if @text (valid UTF-8; else FALSE) names a type in a modeline (Vim "ft=", "filetype=",
 * "syntax="; Emacs "-*- mode: … -*-"; Kate "hl"), in its first or last
 * five lines, as the modelines plugin reads them. */
gboolean     obs_detect_has_modeline (const gchar *text,
                                      gsize        len);

/* TRUE if @text is one JSON value (RFC 8259), an object or array. */
gboolean     obs_detect_is_json      (const gchar *text,
                                      gsize        len);

G_END_DECLS

#endif /* OBS_DETECT_H */
