/* SPDX-FileCopyrightText: 2023-2024 - Sébastien Wilmet
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include <gfls/gfls.h>

static void
check_find_very_long_line (const gchar *str,
			   guint        max_n_bytes_per_line,
			   gint         expected_found_at_pos)
{
	const gchar *result;

	result = gfls_utf8_find_very_long_line (str, max_n_bytes_per_line);

	if (expected_found_at_pos < 0)
	{
		g_assert_null (result);
	}
	else
	{
		gint found_at_pos;

		g_assert_nonnull (result);

		found_at_pos = result - str;
		g_assert_cmpint (found_at_pos, ==, expected_found_at_pos);
	}
}

static void
test_find_very_long_line (void)
{
	/* Without newline chars */
	check_find_very_long_line ("", 0, -1);
	check_find_very_long_line ("a", 0, 0);

	check_find_very_long_line ("", 1, -1);
	check_find_very_long_line ("a", 1, -1);
	check_find_very_long_line ("ab", 1, 0);

	check_find_very_long_line ("é", 1, 0);
	check_find_very_long_line ("é", 2, -1);

	/* With \n */
	check_find_very_long_line ("\n\n\n", 0, -1);
	check_find_very_long_line ("\na\n", 0, 1);
	check_find_very_long_line ("\na", 0, 1);

	check_find_very_long_line ("a\nb\nc\n", 1, -1);
	check_find_very_long_line ("a\nb\nc", 1, -1);
	check_find_very_long_line ("a\nbc\n", 1, 2);
	check_find_very_long_line ("a\nbcd\n", 1, 2);
	check_find_very_long_line ("a\nbcd\n", 2, 2);
	check_find_very_long_line ("a\nbcd", 2, 2);

	check_find_very_long_line ("é\nSé", 2, 3);
	check_find_very_long_line ("é\nSé", 3, -1);
	check_find_very_long_line ("é\nSé\n", 3, -1);

	/* Quick test with \r */
	check_find_very_long_line ("\r\r\r", 0, -1);
	check_find_very_long_line ("\n\r\n\r\n\r", 0, -1);
	check_find_very_long_line ("\r\n\r\n\r\n", 0, -1);

	check_find_very_long_line ("a\rb\nc\rd", 1, -1);

	check_find_very_long_line ("a\ré", 1, 2);
	check_find_very_long_line ("a\ré", 2, -1);
}

static void
test_validate_empty (void)
{
	GBytes *bytes;
	GflsValidatedString *result;

	bytes = g_bytes_new_static ("", 0);
	g_assert_nonnull (bytes);

	result = gfls_utf8_validate (bytes);
	g_assert_null (result);

	g_bytes_unref (bytes);
}

static void
test_validate_all_valid (void)
{
	GBytes *bytes;
	GflsValidatedString *result;
	GflsValidatedStringChunk **chunks;

	// 0xC3 0xA9 is "é" in UTF-8 (it takes two bytes).
	// Latin Small Letter E With Acute (U+00E9)
	bytes = g_bytes_new_static ("abc\xC3\xA9z", 6);
	result = gfls_utf8_validate (bytes);
	chunks = gfls_validated_string_get_chunks (result);
	g_assert_nonnull (chunks);
	g_assert_nonnull (chunks[0]);
	g_assert_null (chunks[1]);
	g_assert_true (gfls_validated_string_chunk_get_valid (chunks[0]));
	g_assert_true (g_bytes_equal (bytes, gfls_validated_string_chunk_get_bytes (chunks[0])));

	g_bytes_unref (bytes);
	g_object_unref (result);
}

static void
test_validate_contains_invalid_bytes (void)
{
	GBytes *bytes;
	GBytes *bytes_to_compare;
	GflsValidatedString *result;
	GflsValidatedStringChunk **chunks;

	// 0xFF or 0x00 are both invalid bytes.
	bytes = g_bytes_new_static ("\xFF\x00zz\x00", 5);
	result = gfls_utf8_validate (bytes);
	chunks = gfls_validated_string_get_chunks (result);
	g_assert_nonnull (chunks);
	g_assert_nonnull (chunks[0]);
	g_assert_nonnull (chunks[1]);
	g_assert_nonnull (chunks[2]);
	g_assert_null (chunks[3]);
	g_assert_false (gfls_validated_string_chunk_get_valid (chunks[0]));
	g_assert_true (gfls_validated_string_chunk_get_valid (chunks[1]));
	g_assert_false (gfls_validated_string_chunk_get_valid (chunks[2]));

	bytes_to_compare = g_bytes_new_static ("\\FF\\00", 6);
	g_assert_true (g_bytes_equal (bytes_to_compare, gfls_validated_string_chunk_get_bytes (chunks[0])));
	g_bytes_unref (bytes_to_compare);

	bytes_to_compare = g_bytes_new_static ("zz", 2);
	g_assert_true (g_bytes_equal (bytes_to_compare, gfls_validated_string_chunk_get_bytes (chunks[1])));
	g_bytes_unref (bytes_to_compare);

	bytes_to_compare = g_bytes_new_static ("\\00", 3);
	g_assert_true (g_bytes_equal (bytes_to_compare, gfls_validated_string_chunk_get_bytes (chunks[2])));
	g_bytes_unref (bytes_to_compare);

	g_bytes_unref (bytes);
	g_object_unref (result);
}

static void
test_validate_ends_with_incomplete_char (void)
{
	GBytes *bytes;
	GBytes *bytes_to_compare;
	GflsValidatedString *result;
	GflsValidatedStringChunk **chunks;

	// 0xC3 0xA9 is "é" in UTF-8 (it takes two bytes).
	// Latin Small Letter E With Acute (U+00E9)
	// End the data with only the first byte.
	bytes = g_bytes_new_static ("abc\xC3", 4);
	result = gfls_utf8_validate (bytes);
	chunks = gfls_validated_string_get_chunks (result);
	g_assert_nonnull (chunks);
	g_assert_nonnull (chunks[0]);
	g_assert_nonnull (chunks[1]);
	g_assert_null (chunks[2]);
	g_assert_true (gfls_validated_string_chunk_get_valid (chunks[0]));
	g_assert_false (gfls_validated_string_chunk_get_valid (chunks[1]));

	bytes_to_compare = g_bytes_new_static ("abc", 3);
	g_assert_true (g_bytes_equal (bytes_to_compare, gfls_validated_string_chunk_get_bytes (chunks[0])));
	g_bytes_unref (bytes_to_compare);

	bytes_to_compare = g_bytes_new_static ("\\C3", 3);
	g_assert_true (g_bytes_equal (bytes_to_compare, gfls_validated_string_chunk_get_bytes (chunks[1])));
	g_bytes_unref (bytes_to_compare);

	g_bytes_unref (bytes);
	g_object_unref (result);
}

static void
test_validate_contains_incomplete_char (void)
{
	GBytes *bytes;
	GBytes *bytes_to_compare;
	GflsValidatedString *result;
	GflsValidatedStringChunk **chunks;

	// For a two-bytes UTF-8 character, refer to Wikipedia:
	// First code point: U+0080
	// Last code point: U+07FF
	// Byte 1: 110xxxyy
	// Byte 2: 10yyzzzz
	// See https://en.wikipedia.org/wiki/UTF-8
	//
	// For example 0xC3 0xA9 is "é".
	// Latin Small Letter E With Acute (U+00E9)
	// Put only the first byte, followed by:
	// 1. A valid byte ('z').
	// 2. An invalid byte (nul).
	bytes = g_bytes_new_static ("ab\xC3zz\xC3\x00", 7);
	result = gfls_utf8_validate (bytes);
	chunks = gfls_validated_string_get_chunks (result);
	g_assert_nonnull (chunks);
	g_assert_nonnull (chunks[0]);
	g_assert_nonnull (chunks[1]);
	g_assert_nonnull (chunks[2]);
	g_assert_nonnull (chunks[3]);
	g_assert_null (chunks[4]);
	g_assert_true (gfls_validated_string_chunk_get_valid (chunks[0]));
	g_assert_false (gfls_validated_string_chunk_get_valid (chunks[1]));
	g_assert_true (gfls_validated_string_chunk_get_valid (chunks[2]));
	g_assert_false (gfls_validated_string_chunk_get_valid (chunks[3]));

	bytes_to_compare = g_bytes_new_static ("ab", 2);
	g_assert_true (g_bytes_equal (bytes_to_compare, gfls_validated_string_chunk_get_bytes (chunks[0])));
	g_bytes_unref (bytes_to_compare);

	bytes_to_compare = g_bytes_new_static ("\\C3", 3);
	g_assert_true (g_bytes_equal (bytes_to_compare, gfls_validated_string_chunk_get_bytes (chunks[1])));
	g_bytes_unref (bytes_to_compare);

	bytes_to_compare = g_bytes_new_static ("zz", 2);
	g_assert_true (g_bytes_equal (bytes_to_compare, gfls_validated_string_chunk_get_bytes (chunks[2])));
	g_bytes_unref (bytes_to_compare);

	bytes_to_compare = g_bytes_new_static ("\\C3\\00", 6);
	g_assert_true (g_bytes_equal (bytes_to_compare, gfls_validated_string_chunk_get_bytes (chunks[3])));
	g_bytes_unref (bytes_to_compare);

	g_bytes_unref (bytes);
	g_object_unref (result);
}

int
main (int    argc,
      char **argv)
{
	int exit_status;

	gfls_init ();
	g_test_init (&argc, &argv, NULL);

	g_test_add_func ("/utf8/find_very_long_line", test_find_very_long_line);
	g_test_add_func ("/utf8/validate/empty", test_validate_empty);
	g_test_add_func ("/utf8/validate/all_valid", test_validate_all_valid);
	g_test_add_func ("/utf8/validate/contains_invalid_bytes", test_validate_contains_invalid_bytes);
	g_test_add_func ("/utf8/validate/ends_with_incomplete_char", test_validate_ends_with_incomplete_char);
	g_test_add_func ("/utf8/validate/contains_incomplete_char", test_validate_contains_incomplete_char);

	exit_status = g_test_run ();
	gfls_finalize ();

	return exit_status;
}
