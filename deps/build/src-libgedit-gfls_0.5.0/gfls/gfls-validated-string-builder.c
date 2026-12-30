/* SPDX-FileCopyrightText: 2026 - Sébastien Wilmet
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "gfls-validated-string-builder.h"
#include "gfls-byte-array.h"

/**
 * SECTION:gfls-validated-string-builder
 * @Title: GflsValidatedStringBuilder
 * @Short_description: Builds #GflsValidatedString objects
 *
 * Builds #GflsValidatedString objects.
 */

struct _GflsValidatedStringBuilder
{
	/* (nullable) (element-type GflsValidatedStringChunk) (owned full) */
	GPtrArray *chunks;
};

static GPtrArray *
create_chunks_ptr_array (void)
{
	return g_ptr_array_new_null_terminated (0,
						(GDestroyNotify) gfls_validated_string_chunk_unref,
						TRUE);
}

/**
 * gfls_validated_string_builder_new: (skip)
 *
 * Returns: (transfer full): a new #GflsValidatedStringBuilder. Free with
 *   gfls_validated_string_builder_free_to_validated_string().
 * Since: 0.5
 */
GflsValidatedStringBuilder *
gfls_validated_string_builder_new (void)
{
	return g_new0 (GflsValidatedStringBuilder, 1);
}

/**
 * gfls_validated_string_builder_free_to_validated_string: (skip)
 * @builder: (nullable): a #GflsValidatedStringBuilder.
 *
 * Transfers the data from @builder into a new immutable #GflsValidatedString,
 * and frees @builder.
 *
 * Returns %NULL if no chunks have been added to @builder.
 *
 * Returns: (nullable) (transfer full): a new #GflsValidatedString, or %NULL.
 * Since: 0.5
 */
GflsValidatedString *
gfls_validated_string_builder_free_to_validated_string (GflsValidatedStringBuilder *builder)
{
	GflsValidatedString *validated_string = NULL;

	g_return_val_if_fail (builder != NULL, NULL);

	if (builder->chunks != NULL)
	{
		GflsValidatedStringChunk **chunks;

		chunks = (GflsValidatedStringChunk **) g_ptr_array_free (builder->chunks, FALSE);
		validated_string = _gfls_validated_string_new (chunks);
	}

	g_free (builder);
	return validated_string;
}

/**
 * gfls_validated_string_builder_free:
 * @builder: (nullable): a #GflsValidatedStringBuilder.
 *
 * Frees @builder.
 *
 * Call this function if you don't need the resulting #GflsValidatedString.
 *
 * Since: 0.5
 */
void
gfls_validated_string_builder_free (GflsValidatedStringBuilder *builder)
{
	GflsValidatedString *validated_string;

	validated_string = gfls_validated_string_builder_free_to_validated_string (builder);
	g_object_unref (validated_string);
}

/**
 * gfls_validated_string_builder_append_chunk:
 * @builder: a #GflsValidatedStringBuilder.
 * @chunk: a #GflsValidatedStringChunk.
 *
 * Adds @chunk to the end of the string.
 *
 * Since: 0.5
 */
void
gfls_validated_string_builder_append_chunk (GflsValidatedStringBuilder *builder,
					    GflsValidatedStringChunk   *chunk)
{
	g_return_if_fail (builder != NULL);
	g_return_if_fail (chunk != NULL);

	if (builder->chunks == NULL)
	{
		builder->chunks = create_chunks_ptr_array ();
	}

	g_ptr_array_add (builder->chunks,
			 gfls_validated_string_chunk_ref (chunk));
}

/**
 * gfls_validated_string_builder_append_validated_string:
 * @builder: a #GflsValidatedStringBuilder.
 * @validated_string: a #GflsValidatedString.
 *
 * Adds all the chunks of @validated_string to the end of the string.
 *
 * Since: 0.5
 */
void
gfls_validated_string_builder_append_validated_string (GflsValidatedStringBuilder *builder,
						       GflsValidatedString        *validated_string)
{
	GflsValidatedStringChunk **chunks;
	gint i;

	g_return_if_fail (builder != NULL);
	g_return_if_fail (validated_string != NULL);

	chunks = gfls_validated_string_get_chunks (validated_string);
	if (chunks == NULL)
	{
		return;
	}

	for (i = 0; chunks[i] != NULL; i++)
	{
		GflsValidatedStringChunk *cur_chunk = chunks[i];

		gfls_validated_string_builder_append_chunk (builder, cur_chunk);
	}
}

static void
byte_array_append_chunk_data (GflsByteArray            *byte_array,
			      GflsValidatedStringChunk *chunk)
{
	GBytes *bytes;

	bytes = gfls_validated_string_chunk_get_bytes (chunk);

	gfls_byte_array_append (byte_array,
				g_bytes_get_data (bytes, NULL),
				g_bytes_get_size (bytes));
}

static gboolean
chunks_can_be_merged (GflsValidatedStringChunk *chunk1,
		      GflsValidatedStringChunk *chunk2)
{
	gboolean chunk1_is_valid = gfls_validated_string_chunk_get_valid (chunk1) != FALSE;
	gboolean chunk2_is_valid = gfls_validated_string_chunk_get_valid (chunk2) != FALSE;

	return (chunk1_is_valid == chunk2_is_valid);
}

/**
 * gfls_validated_string_builder_simplify:
 * @builder: a #GflsValidatedStringBuilder.
 *
 * Merges contiguous chunks of the same kind.
 *
 * Since: 0.5
 */
void
gfls_validated_string_builder_simplify (GflsValidatedStringBuilder *builder)
{
	GPtrArray *new_chunks;
	GflsByteArray *byte_array = NULL;
	guint current_chunk_num;

	g_return_if_fail (builder != NULL);

	if (builder->chunks == NULL)
	{
		return;
	}

	new_chunks = create_chunks_ptr_array ();

	for (current_chunk_num = 0; current_chunk_num < builder->chunks->len; current_chunk_num++)
	{
		/* At each iteration, consume the current chunk, and peek at the
		 * next chunk to know what to do. At the last iteration, the
		 * next chunk is NULL.
		 */
		GflsValidatedStringChunk *current_chunk_from_old_array;
		guint next_chunk_num = current_chunk_num + 1;
		GflsValidatedStringChunk *next_chunk_from_old_array = NULL;

		current_chunk_from_old_array = g_ptr_array_index (builder->chunks, current_chunk_num);

		if (next_chunk_num < builder->chunks->len)
		{
			next_chunk_from_old_array = g_ptr_array_index (builder->chunks, next_chunk_num);
		}

		if (next_chunk_from_old_array != NULL &&
		    chunks_can_be_merged (current_chunk_from_old_array, next_chunk_from_old_array))
		{
			if (byte_array == NULL)
			{
				/* If we are here, it means that:
				 * @current_chunk_from_old_array is the _first_
				 * chunk to merge in this series.
				 */
				byte_array = gfls_byte_array_new ();
			}

			byte_array_append_chunk_data (byte_array, current_chunk_from_old_array);
		}
		else if (byte_array != NULL)
		{
			/* If we are here, it means that:
			 * @current_chunk_from_old_array is the _last_ chunk to
			 * merge in this series.
			 */
			GBytes *bytes;

			byte_array_append_chunk_data (byte_array, current_chunk_from_old_array);

			bytes = gfls_byte_array_free_to_bytes (byte_array);
			byte_array = NULL;

			if (bytes != NULL)
			{
				GflsValidatedStringChunk *new_chunk;
				gboolean valid;

				new_chunk = gfls_validated_string_chunk_new (bytes);
				g_bytes_unref (bytes);

				valid = gfls_validated_string_chunk_get_valid (current_chunk_from_old_array);
				gfls_validated_string_chunk_set_valid (new_chunk, valid);

				g_ptr_array_add (new_chunks, new_chunk);
			}
		}
		else
		{
			g_ptr_array_add (new_chunks,
					 gfls_validated_string_chunk_ref (current_chunk_from_old_array));
		}
	}

	g_ptr_array_unref (builder->chunks);
	builder->chunks = new_chunks;
}
