/* SPDX-FileCopyrightText: 2026 - Sébastien Wilmet
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include <gfls/gfls.h>

static void
test_empty (void)
{
	GflsByteArray *byte_array;
	GBytes *bytes;
	const guint8 data = 'a';

	/* Don't append */
	byte_array = gfls_byte_array_new ();
	bytes = gfls_byte_array_free_to_bytes (byte_array);
	g_assert_null (bytes);

	/* Append nothing */
	byte_array = gfls_byte_array_new ();
	gfls_byte_array_append (byte_array, NULL, 0);
	gfls_byte_array_append (byte_array, NULL, 1);
	gfls_byte_array_append (byte_array, &data, 0);
	bytes = gfls_byte_array_free_to_bytes (byte_array);
	g_assert_null (bytes);
}

static void
test_single_byte (void)
{
	GflsByteArray *byte_array;
	GBytes *bytes;
	const guint8 data = 'a';
	const guint8 *result_data;

	byte_array = gfls_byte_array_new ();
	gfls_byte_array_append (byte_array, &data, 1);
	bytes = gfls_byte_array_free_to_bytes (byte_array);

	g_assert_nonnull (bytes);
	g_assert_cmpuint (g_bytes_get_size (bytes), ==, 1);

	result_data = g_bytes_get_data (bytes, NULL);
	g_assert_cmpuint (result_data[0], ==, 'a');
	g_assert_cmpuint (result_data[1], ==, '\0');

	g_bytes_unref (bytes);
}

static void
test_several_appends (void)
{
	GflsByteArray *byte_array;
	GBytes *bytes;
	gchar *str;
	const guint8 nul_byte = '\0';
	const guint8 *result_data;
	gint i;

	byte_array = gfls_byte_array_new ();

	str = g_strnfill (1024, 'b');

	gfls_byte_array_append (byte_array, (const guint8 *) str, 1024);
	gfls_byte_array_append (byte_array, &nul_byte, 1);

	g_free (str);
	str = g_strnfill (1024, 'c');
	gfls_byte_array_append (byte_array, (const guint8 *) str, 1024);

	bytes = gfls_byte_array_free_to_bytes (byte_array);

	g_assert_nonnull (bytes);
	g_assert_cmpuint (g_bytes_get_size (bytes), ==, 2049);

	result_data = g_bytes_get_data (bytes, NULL);

	for (i = 0; i < 1024; i++)
	{
		g_assert_cmpuint (result_data[i], ==, 'b');
	}
	g_assert_cmpuint (result_data[1024], ==, '\0');
	for (i = 1025; i < 2049; i++)
	{
		g_assert_cmpuint (result_data[i], ==, 'c');
	}
	g_assert_cmpuint (result_data[2049], ==, '\0');

	g_bytes_unref (bytes);
}

int
main (int    argc,
      char **argv)
{
	int exit_status;

	gfls_init ();
	g_test_init (&argc, &argv, NULL);

	g_test_add_func ("/ByteArray/empty", test_empty);
	g_test_add_func ("/ByteArray/single_byte", test_single_byte);
	g_test_add_func ("/ByteArray/several_appends", test_several_appends);

	exit_status = g_test_run ();
	gfls_finalize ();

	return exit_status;
}
