/* SPDX-FileCopyrightText: 2026 - Sébastien Wilmet
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */

#pragma once

#include "gtksourcetypes.h"
#include "gtksourcefile.h"

G_BEGIN_DECLS

G_GNUC_INTERNAL
void		_gtk_source_file_loader_utils_prepare_buffer		(GtkSourceBuffer *buffer);

G_GNUC_INTERNAL
void		_gtk_source_file_loader_utils_begin_insertions		(GtkSourceBuffer *buffer);

G_GNUC_INTERNAL
void		_gtk_source_file_loader_utils_end_insertions		(GtkSourceBuffer *buffer,
									 gboolean         remove_trailing_newline);

G_GNUC_INTERNAL
GtkSourceNewlineType
		_gtk_source_file_loader_utils_detect_newline_type	(GtkTextBuffer *buffer);

G_END_DECLS
