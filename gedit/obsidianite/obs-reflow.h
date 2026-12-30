/* SPDX-FileCopyrightText: 2026 ledit contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * 1.7.1: line breaks for minified code (D-LAZY-9). GtkTextView lays out a
 * whole line on every change, so a line of hundreds of kilobytes makes
 * typing take seconds; the fast viewer shows such files, and "Open
 * Formatted Copy" opens an editable copy with line breaks.
 *
 * The reflow only INSERTS a line break and indentation where white space
 * means the same as no white space; every byte of the input stays, in
 * order (tested: removing the inserted runs gives the input back). It never
 * breaks inside a string, template literal, comment or regular expression.
 *   JSON: after { [ , and before } ] (outside strings), a space after
 *         a colon: pretty-printed.
 *   CSS:  after { ; and before/after } outside parentheses.
 *   JS/TS: after { ; and before/after }, not in a for (...) header or a
 *         template literal's ${...}; regular expressions are told from
 *         division by the token before them.
 */

#ifndef OBS_REFLOW_H
#define OBS_REFLOW_H

#include <glib.h>

G_BEGIN_DECLS

typedef enum
{
	OBS_REFLOW_NONE,
	OBS_REFLOW_JSON,
	OBS_REFLOW_CSS,
	OBS_REFLOW_JS
} ObsReflowKind;

/* The kind for a GtkSourceView language id ("json", "css", "js", …). */
ObsReflowKind obs_reflow_kind_for_language (const gchar *lang_id);

/* The text with line breaks; @marker (NULL: none) is put before each
 * inserted run (a line break with indentation, or JSON's space after a
 * colon), for the tests. NULL if @text is not valid UTF-8. JSON that
 * does not parse is reflowed as JS. */
gchar        *obs_reflow (const gchar  *text,
                          gsize         len,
                          ObsReflowKind kind,
                          const gchar  *marker);

G_END_DECLS

#endif /* OBS_REFLOW_H */
