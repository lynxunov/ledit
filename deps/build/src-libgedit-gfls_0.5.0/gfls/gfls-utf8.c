/* SPDX-FileCopyrightText: 2023-2026 - Sébastien Wilmet
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "gfls-utf8.h"
#include "gfls-utils.h"
#include "gfls-validated-string-builder.h"

/**
 * SECTION:gfls-utf8
 * @Title: GflsUtf8
 * @Short_description: Functions for UTF-8 strings
 *
 * Additional functions for UTF-8 strings, to complement what is provided by
 * GLib.
 */

/**
 * gfls_utf8_find_very_long_line:
 * @str: a UTF-8 nul-terminated string.
 * @max_n_bytes_per_line: the maximum number of bytes per line, without counting
 *   the newline character(s).
 *
 * Finds if a line in @str exceeds @max_n_bytes_per_line.
 *
 * For performance reasons, @str is not checked whether it is a valid UTF-8
 * string. So you must call for example g_utf8_validate() beforehand.
 *
 * Returns: a pointer to the beginning of the first very long line found, or
 *   %NULL if not found.
 * Since: 0.3
 */
const gchar *
gfls_utf8_find_very_long_line (const gchar *str,
			       guint        max_n_bytes_per_line)
{
	guint cur_pos;
	guint line_length = 0;

	g_return_val_if_fail (str != NULL, NULL);

	for (cur_pos = 0; str[cur_pos] != '\0'; cur_pos++)
	{
		gchar ch = str[cur_pos];

		if (ch == '\n' || ch == '\r')
		{
			line_length = 0;
		}
		else
		{
			line_length++;

			if (line_length > max_n_bytes_per_line)
			{
				guint line_start_pos = cur_pos - line_length + 1;
				return str + line_start_pos;
			}
		}
	}

	return NULL;
}

/**
 * gfls_utf8_validate: (skip)
 * @bytes: a nul-terminated #GBytes.
 *
 * Validates @bytes. The invalid bytes will be escaped with
 * gfls_utils_bytes_to_hex_representation() and will be located in separate
 * (invalid) #GflsValidatedStringChunk's.
 *
 * The format of the input @bytes is important: the data contained in @bytes
 * must always be nul-terminated, but this must not be included in the #GBytes
 * length. (The reason is to accommodate the convention of
 * #GflsValidatedStringChunk, to avoid a copy if the whole @bytes is valid).
 *
 * The returned #GflsValidatedString has already been simplified; see
 * gfls_validated_string_builder_simplify().
 *
 * Returns: (transfer full) (nullable): a new #GflsValidatedString, or %NULL if
 *   @bytes is empty.
 * Since: 0.5
 */
GflsValidatedString *
gfls_utf8_validate (GBytes *bytes)
{
	GflsValidatedStringBuilder *builder;
	const gchar *str_current_position;
	gsize n_bytes_left = 0;
	gsize total_n_bytes;

	g_return_val_if_fail (bytes != NULL, NULL);

	builder = gfls_validated_string_builder_new ();

	str_current_position = g_bytes_get_data (bytes, &n_bytes_left);
	total_n_bytes = n_bytes_left;

	while (n_bytes_left > 0)
	{
		const gchar *str_end_position = NULL;
		gsize n_valid_bytes;

		g_utf8_validate_len (str_current_position,
				     n_bytes_left,
				     &str_end_position);

		n_valid_bytes = str_end_position - str_current_position;

		/* Fast track, when everything is valid */
		if (n_valid_bytes == total_n_bytes)
		{
			GflsValidatedStringChunk *valid_chunk;

			valid_chunk = gfls_validated_string_chunk_new (bytes);
			gfls_validated_string_chunk_set_valid (valid_chunk, TRUE);

			gfls_validated_string_builder_append_chunk (builder, valid_chunk);
			gfls_validated_string_chunk_unref (valid_chunk);
			break;
		}

		/* Create a valid chunk */
		if (n_valid_bytes != 0)
		{
			gchar *valid_sub_str;
			GBytes *valid_bytes;
			GflsValidatedStringChunk *valid_chunk;

			valid_sub_str = g_malloc (n_valid_bytes + 1);
			memcpy (valid_sub_str, str_current_position, n_valid_bytes);
			valid_sub_str[n_valid_bytes] = '\0';

			valid_bytes = g_bytes_new_take (valid_sub_str, n_valid_bytes);

			valid_chunk = gfls_validated_string_chunk_new (valid_bytes);
			g_bytes_unref (valid_bytes);

			gfls_validated_string_chunk_set_valid (valid_chunk, TRUE);

			gfls_validated_string_builder_append_chunk (builder, valid_chunk);
			gfls_validated_string_chunk_unref (valid_chunk);

			n_bytes_left -= n_valid_bytes;
			str_current_position = str_end_position;
		}

		/* Create an invalid chunk */
		else
		{
			gchar *invalid_sub_str;
			GBytes *invalid_bytes;
			GflsValidatedStringChunk *invalid_chunk;

			invalid_sub_str = gfls_utils_bytes_to_hex_representation ((const guint8 *) str_current_position, 1);

			invalid_bytes = g_bytes_new_take (invalid_sub_str,
							  strlen (invalid_sub_str));

			invalid_chunk = gfls_validated_string_chunk_new (invalid_bytes);
			g_bytes_unref (invalid_bytes);

			gfls_validated_string_chunk_set_valid (invalid_chunk, FALSE);

			gfls_validated_string_builder_append_chunk (builder, invalid_chunk);
			gfls_validated_string_chunk_unref (invalid_chunk);

			n_bytes_left--;
			str_current_position++;
		}
	}

	gfls_validated_string_builder_simplify (builder);

	return gfls_validated_string_builder_free_to_validated_string (builder);
}
