/* SPDX-FileCopyrightText: 2026 - Sébastien Wilmet
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "gfls-utils.h"

/**
 * SECTION:gfls-utils
 * @Title: GflsUtils
 * @Short_description: Utility functions
 *
 * Utility functions.
 */

/**
 * gfls_utils_bytes_to_hex_representation:
 * @bytes: the bytes.
 * @n_bytes: the number of bytes.
 *
 * Returns an ASCII string with each byte taking three characters: backslash
 * followed by the two hex digits.
 *
 * A use-case is for inserting invalid characters into a GTK widget or anything
 * else that accepts only valid UTF-8 strings.
 *
 * Returns: (transfer full): an hexadecimal string representation of @bytes. The
 *   string is nul-terminated.
 * Since: 0.5
 */
gchar *
gfls_utils_bytes_to_hex_representation (const guint8 *bytes,
					gsize         n_bytes)
{
	gchar *str;
	gchar *str_pos;
	gsize byte_num;

	g_return_val_if_fail (bytes != NULL, NULL);

	/* +1 for nul-terminating the string. */
	str = g_malloc (n_bytes * 3 + 1);
	str_pos = str;

	for (byte_num = 0; byte_num < n_bytes; byte_num++)
	{
		guint8 cur_value = bytes[byte_num];
		const gchar hex[] = "0123456789ABCDEF";

		str_pos[0] = '\\';
		str_pos[1] = hex[(cur_value & 0xf0) >> 4];
		str_pos[2] = hex[(cur_value & 0x0f) >> 0];

		str_pos += 3;
	}

	str_pos[0] = '\0';

	return str;
}

/**
 * gfls_utils_find_nearest_power_of_two:
 * @number: a number.
 *
 * One use-case is for memory (re-)allocations.
 *
 * Returns: the smallest power of 2 greater than or equal to @number, or 0 if
 *   such power does not fit in a gsize.
 * Since: 0.5
 */
gsize
gfls_utils_find_nearest_power_of_two (gsize number)
{
	/* Note that GLib has a private function doing the same thing, and which
	 * is better optimized, but which uses private stuff and which is more
	 * tricky to understand: g_nearest_pow() from gutilsprivate.h.
	 */

	gsize power_of_two = 1;

	while (power_of_two < number)
	{
		/* Do an addition, not a multiplication. Probably faster. */
		if (!g_size_checked_add (&power_of_two, power_of_two, power_of_two))
		{
			return 0;
		}
	}

	return power_of_two;
}
