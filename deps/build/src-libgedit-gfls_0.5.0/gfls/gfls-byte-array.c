/* SPDX-FileCopyrightText: 2026 - Sébastien Wilmet
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "gfls-byte-array.h"
#include "gfls-utils.h"

/**
 * SECTION:gfls-byte-array
 * @Title: GflsByteArray
 * @Short_description: Builds an array of bytes
 *
 * Builds an array of bytes.
 *
 * #GflsByteArray is similar to #GByteArray and #GString but with a smaller and
 * different API, and ensures that at the end of the operation, the resulting
 * #GBytes doesn't consume more memory than necessary by doing a reallocation at
 * the final size.
 */

struct _GflsByteArray
{
	/* Can be NULL. */
	guint8 *data;

	/* Does _not_ include the terminating nul byte. */
	gsize n_bytes_written;

	/* Class invariant:
	 * if (data != NULL)
	 *	n_bytes_written + 1 <= n_bytes_allocated
	 */
	gsize n_bytes_allocated;

	/* For the begin/end write operation. */
	gsize n_bytes_reserved_for_write_operation;
};

/* To consume less memory. */
static void
realloc_at_perfect_fit (GflsByteArray *byte_array)
{
	gsize exact_num_bytes_needed;

	exact_num_bytes_needed = byte_array->n_bytes_written + 1;

	if (exact_num_bytes_needed != byte_array->n_bytes_allocated)
	{
		byte_array->data = g_realloc (byte_array->data, exact_num_bytes_needed);
		byte_array->n_bytes_allocated = exact_num_bytes_needed;
	}
}

static gboolean
write_operation_is_running (GflsByteArray *byte_array)
{
	return byte_array->n_bytes_reserved_for_write_operation != 0;
}

/**
 * gfls_byte_array_new: (skip)
 *
 * Returns: (transfer full): a new and empty #GflsByteArray. Free with
 *   gfls_byte_array_free_to_bytes().
 * Since: 0.5
 */
GflsByteArray *
gfls_byte_array_new (void)
{
	return g_new0 (GflsByteArray, 1);
}

/**
 * gfls_byte_array_free_to_bytes:
 * @byte_array: a #GflsByteArray.
 *
 * Transfers the data from @byte_array into a new immutable #GBytes, and frees
 * @byte_array.
 *
 * If no bytes have been added to @byte_array, %NULL is returned.
 *
 * A nul byte is added at the end, but should not be seen as part of the “real”
 * data. In other words, the data contained in the resulting #GBytes is always
 * nul-terminated, but this is not included in the #GBytes length.
 *
 * Note that embedded nul bytes can also be present inside the “real” data.
 *
 * This function ensures that the resulting #GBytes doesn't consume more memory
 * than necessary.
 *
 * Returns: (transfer full) (nullable): a #GBytes, or %NULL.
 * Since: 0.5
 */
GBytes *
gfls_byte_array_free_to_bytes (GflsByteArray *byte_array)
{
	GBytes *bytes;

	g_return_val_if_fail (byte_array != NULL, NULL);

	if (byte_array->data == NULL)
	{
		return NULL;
	}

	/* Nul-terminate. */
	byte_array->data[byte_array->n_bytes_written] = '\0';

	realloc_at_perfect_fit (byte_array);

	bytes = g_bytes_new_take (byte_array->data,
				  byte_array->n_bytes_written);

	g_free (byte_array);
	return bytes;
}

/**
 * gfls_byte_array_begin_write:
 * @byte_array: a #GflsByteArray.
 * @n_bytes_to_reserve: the maximum number of bytes that this write operation
 *   will support.
 *
 * Begins a new write operation, to add bytes to the end of @byte_array.
 *
 * When a successful write operation is finished, call
 * gfls_byte_array_end_write(). If this function returns %NULL, don't call
 * gfls_byte_array_end_write().
 *
 * Only one write operation at a time is supported.
 *
 * Be careful and avoid out-of-bounds writes! For a simpler method that copies
 * the bytes, see gfls_byte_array_append().
 *
 * Returns: (nullable): the buffer position where to begin to write the new
 *   bytes, or %NULL on failure.
 * Since: 0.5
 */
guint8 *
gfls_byte_array_begin_write (GflsByteArray *byte_array,
			     gsize          n_bytes_to_reserve)
{
	gsize n_bytes_required = 0;

	g_return_val_if_fail (byte_array != NULL, NULL);
	g_return_val_if_fail (n_bytes_to_reserve != 0, NULL);
	g_return_val_if_fail (!write_operation_is_running (byte_array), NULL);

	if (!g_size_checked_add (&n_bytes_required,
				 byte_array->n_bytes_written,
				 n_bytes_to_reserve))
	{
		return NULL;
	}

	/* +1 for the terminating nul. */
	if (!g_size_checked_add (&n_bytes_required,
				 n_bytes_required,
				 1))
	{
		return NULL;
	}

	if (n_bytes_required > byte_array->n_bytes_allocated)
	{
		gsize n_bytes_to_allocate;

		/* It's probably better to allocate at a size equal to a power
		 * of two. At least, that's how GString and GByteArray are
		 * currently implemented.
		 */
		n_bytes_to_allocate = gfls_utils_find_nearest_power_of_two (n_bytes_required);

		if (n_bytes_to_allocate == 0)
		{
			n_bytes_to_allocate = n_bytes_required;
		}

		byte_array->data = g_realloc (byte_array->data, n_bytes_to_allocate);
		byte_array->n_bytes_allocated = n_bytes_to_allocate;
	}

	byte_array->n_bytes_reserved_for_write_operation = n_bytes_to_reserve;

	return byte_array->data + byte_array->n_bytes_written;
}

/**
 * gfls_byte_array_end_write:
 * @byte_array: a #GflsByteArray.
 * @n_bytes_written: the number of bytes added during this write operation.
 *
 * Ends a successful write operation that was started with
 * gfls_byte_array_begin_write().
 *
 * @n_bytes_written must be less than or equal to @n_bytes_to_reserve that was
 * provided at the beginning of this write operation.
 *
 * After calling this function, you can call again gfls_byte_array_begin_write()
 * if you need to write more data to the @byte_array.
 *
 * Since: 0.5
 */
void
gfls_byte_array_end_write (GflsByteArray *byte_array,
			   gsize          n_bytes_written)
{
	g_return_if_fail (byte_array != NULL);
	g_return_if_fail (write_operation_is_running (byte_array));
	g_return_if_fail (n_bytes_written <= byte_array->n_bytes_reserved_for_write_operation);

	byte_array->n_bytes_written += n_bytes_written;

	byte_array->n_bytes_reserved_for_write_operation = 0;
}

/**
 * gfls_byte_array_append:
 * @byte_array: a #GflsByteArray.
 * @data: (nullable): the byte data to be added.
 * @size: the number of bytes to add.
 *
 * Adds the given bytes to the end of @byte_array, by doing a copy.
 *
 * If @data is %NULL or if @size is 0, it will return immediately.
 *
 * A write operation - as started with gfls_byte_array_begin_write() - must not
 * be ongoing.
 *
 * Since: 0.5
 */
void
gfls_byte_array_append (GflsByteArray *byte_array,
			const guint8  *data,
			gsize          size)
{
	guint8 *buffer_pos;

	g_return_if_fail (byte_array != NULL);
	g_return_if_fail (!write_operation_is_running (byte_array));

	if (data == NULL || size == 0)
	{
		return;
	}

	buffer_pos = gfls_byte_array_begin_write (byte_array, size);
	if (buffer_pos == NULL)
	{
		return;
	}

	memcpy (buffer_pos, data, size);
	gfls_byte_array_end_write (byte_array, size);
}
