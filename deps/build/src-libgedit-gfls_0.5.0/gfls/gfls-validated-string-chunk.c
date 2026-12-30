/* SPDX-FileCopyrightText: 2026 - Sébastien Wilmet
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "gfls-validated-string-chunk.h"

/**
 * SECTION:gfls-validated-string-chunk
 * @Title: GflsValidatedStringChunk
 * @Short_description: A chunk of a #GflsValidatedString
 *
 * A chunk of a #GflsValidatedString.
 */

/* API design:
 *
 * Immutability (possible task):
 * - Add sealing?
 * - Or put the setters in a separate GflsValidatedStringChunkBuilder class?
 * - Distinguish between const and non-const pointers to Chunk?
 *
 * To extend it: add more public functions here.
 *
 * For *external* extensibility:
 * - Either do it by composition (create a new semi-OOP class with a getter for
 *   the "base class").
 * - Or do an heavier OOP design with GObjects, maybe using a design pattern (an
 *   Abstract Factory may be useful, because there is a family of related
 *   (sub-)classes to create).
 */

struct _GflsValidatedStringChunk
{
	/* Never NULL. */
	GBytes *bytes;

	grefcount ref_count;

	guint valid : 1;
};

G_DEFINE_BOXED_TYPE (GflsValidatedStringChunk,
		     gfls_validated_string_chunk,
		     gfls_validated_string_chunk_ref,
		     gfls_validated_string_chunk_unref)

/**
 * gfls_validated_string_chunk_new:
 * @bytes: the chunk data.
 *
 * Creates a new chunk.
 *
 * The format of @bytes is important: the data contained in @bytes must always
 * be nul-terminated, but this must not be included in the #GBytes length.
 *
 * Returns: (transfer full): a new #GflsValidatedStringChunk with a reference
 *   count of one.
 * Since: 0.5
 */
GflsValidatedStringChunk *
gfls_validated_string_chunk_new (GBytes *bytes)
{
	GflsValidatedStringChunk *chunk;

	g_return_val_if_fail (bytes != NULL, NULL);

	chunk = g_new0 (GflsValidatedStringChunk, 1);

	chunk->bytes = g_bytes_ref (bytes);

	g_ref_count_init (&chunk->ref_count);

	return chunk;
}

/**
 * gfls_validated_string_chunk_ref:
 * @chunk: a #GflsValidatedStringChunk.
 *
 * Increases the reference count of @chunk by one.
 *
 * Returns: (transfer full): the passed in @chunk.
 * Since: 0.5
 */
GflsValidatedStringChunk *
gfls_validated_string_chunk_ref (GflsValidatedStringChunk *chunk)
{
	g_return_val_if_fail (chunk != NULL, NULL);

	g_ref_count_inc (&chunk->ref_count);

	return chunk;
}

/**
 * gfls_validated_string_chunk_unref:
 * @chunk: (nullable): a #GflsValidatedStringChunk.
 *
 * Decreases the reference count of @chunk by one. If the reference count drops
 * to 0, @chunk is freed.
 *
 * Since: 0.5
 */
void
gfls_validated_string_chunk_unref (GflsValidatedStringChunk *chunk)
{
	if (chunk == NULL)
	{
		return;
	}

	if (g_ref_count_dec (&chunk->ref_count))
	{
		g_bytes_unref (chunk->bytes);
		g_free (chunk);
	}
}

/**
 * gfls_validated_string_chunk_get_bytes:
 * @chunk: a #GflsValidatedStringChunk.
 *
 * The data contained in the #GBytes is always nul-terminated, but this is not
 * included in the #GBytes length.
 *
 * Returns: (transfer none): the @chunk data.
 * Since: 0.5
 */
GBytes *
gfls_validated_string_chunk_get_bytes (GflsValidatedStringChunk *chunk)
{
	g_return_val_if_fail (chunk != NULL, NULL);
	return chunk->bytes;
}

/**
 * gfls_validated_string_chunk_get_valid:
 * @chunk: a #GflsValidatedStringChunk.
 *
 * Semantics:
 * - If the chunk data is “valid”, it means that all the characters in it were
 *   and are valid.
 * - If the chunk data is “invalid”, it means that all the characters in it were
 *   initially invalid, but have been validated (e.g., by escaping them).
 *
 * So, a chunk is either all valid, or all invalid. There can't be a mix of
 * both. To mix both valid and invalid characters in a string, you need to
 * create several chunks.
 *
 * Returns: whether @chunk contains valid data.
 * Since: 0.5
 */
gboolean
gfls_validated_string_chunk_get_valid (GflsValidatedStringChunk *chunk)
{
	g_return_val_if_fail (chunk != NULL, FALSE);
	return chunk->valid;
}

/**
 * gfls_validated_string_chunk_set_valid:
 * @chunk: a #GflsValidatedStringChunk.
 * @valid: the value.
 *
 * See gfls_validated_string_chunk_get_valid() for the semantics of the @valid
 * value.
 *
 * Since: 0.5
 */
void
gfls_validated_string_chunk_set_valid (GflsValidatedStringChunk *chunk,
				       gboolean                  valid)
{
	g_return_if_fail (chunk != NULL);

	chunk->valid = valid != FALSE;
}
