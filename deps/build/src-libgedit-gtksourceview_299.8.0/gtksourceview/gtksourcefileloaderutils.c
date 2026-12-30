/* SPDX-FileCopyrightText: 2026 - Sébastien Wilmet
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */

#include "gtksourcefileloaderutils.h"
#include "gtksourcebuffer.h"
#include "gtksourceiter.h"

/* Prepares @buffer before loading content into it. It empties @buffer. */
void
_gtk_source_file_loader_utils_prepare_buffer (GtkSourceBuffer *buffer)
{
	g_return_if_fail (GTK_SOURCE_IS_BUFFER (buffer));

	gtk_source_buffer_begin_not_undoable_action (buffer);

	gtk_text_buffer_set_text (GTK_TEXT_BUFFER (buffer), "", 0);
	gtk_text_buffer_set_modified (GTK_TEXT_BUFFER (buffer), FALSE);

	gtk_source_buffer_end_not_undoable_action (buffer);
}

void
_gtk_source_file_loader_utils_begin_insertions (GtkSourceBuffer *buffer)
{
	g_return_if_fail (GTK_SOURCE_IS_BUFFER (buffer));

	gtk_source_buffer_begin_not_undoable_action (buffer);

	/* Begin also a normal user action, because the content can be inserted
	 * as several chunks and it should be seen as only one action, for the
	 * features that rely on the user action.
	 */
	gtk_text_buffer_begin_user_action (GTK_TEXT_BUFFER (buffer));
}

void
_gtk_source_file_loader_utils_end_insertions (GtkSourceBuffer *buffer,
					      gboolean         remove_trailing_newline)
{
	g_return_if_fail (GTK_SOURCE_IS_BUFFER (buffer));

	if (remove_trailing_newline)
	{
		gtk_source_buffer_remove_trailing_newline (GTK_TEXT_BUFFER (buffer));
	}

	gtk_text_buffer_set_modified (GTK_TEXT_BUFFER (buffer), FALSE);

	gtk_text_buffer_end_user_action (GTK_TEXT_BUFFER (buffer));
	gtk_source_buffer_end_not_undoable_action (buffer);
}

/* This function reads only the CR/LF char(s) from the first line in @buffer. It
 * ignores subsequent lines, and thus doesn't detect inconsistencies.
 */
GtkSourceNewlineType
_gtk_source_file_loader_utils_detect_newline_type (GtkTextBuffer *buffer)
{
	GtkTextIter iter;

	g_return_val_if_fail (GTK_IS_TEXT_BUFFER (buffer), GTK_SOURCE_NEWLINE_TYPE_DEFAULT);

	gtk_text_buffer_get_start_iter (buffer, &iter);

	if (!gtk_text_iter_ends_line (&iter))
	{
		gtk_text_iter_forward_to_line_end (&iter);
	}

	if (gtk_source_iter_starts_string (&iter, "\n", NULL))
	{
		return GTK_SOURCE_NEWLINE_TYPE_LF;
	}
	else if (gtk_source_iter_starts_string (&iter, "\r\n", NULL))
	{
		return GTK_SOURCE_NEWLINE_TYPE_CR_LF;
	}
	else if (gtk_source_iter_starts_string (&iter, "\r", NULL))
	{
		return GTK_SOURCE_NEWLINE_TYPE_CR;
	}

	return GTK_SOURCE_NEWLINE_TYPE_DEFAULT;
}
