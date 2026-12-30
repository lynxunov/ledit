/* SPDX-FileCopyrightText: 2026 - Sébastien Wilmet
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include <gfls/gfls.h>

static void
test_bytes_to_hex_representation (void)
{
	const guint8 bytes[4] = {0xFF, 0x01, 0x00, 0x4A};
	gchar *result;

	result = gfls_utils_bytes_to_hex_representation (bytes, 0);
	g_assert_nonnull (result);
	g_assert_cmpstr (result, ==, "");
	g_free (result);

	result = gfls_utils_bytes_to_hex_representation (bytes, 4);
	g_assert_cmpstr (result, ==, "\\FF\\01\\00\\4A");
	g_free (result);
}

static void
test_find_nearest_power_of_two (void)
{
	g_assert_cmpuint (gfls_utils_find_nearest_power_of_two (0), ==, 1);
	g_assert_cmpuint (gfls_utils_find_nearest_power_of_two (1), ==, 1);
	g_assert_cmpuint (gfls_utils_find_nearest_power_of_two (2), ==, 2);
	g_assert_cmpuint (gfls_utils_find_nearest_power_of_two (3), ==, 4);
	g_assert_cmpuint (gfls_utils_find_nearest_power_of_two (4), ==, 4);
	g_assert_cmpuint (gfls_utils_find_nearest_power_of_two (1000), ==, 1024);
	g_assert_cmpuint (gfls_utils_find_nearest_power_of_two (1023), ==, 1024);
	g_assert_cmpuint (gfls_utils_find_nearest_power_of_two (1024), ==, 1024);
	g_assert_cmpuint (gfls_utils_find_nearest_power_of_two (1025), ==, 2048);
	g_assert_cmpuint (gfls_utils_find_nearest_power_of_two (G_MAXSIZE), ==, 0);
}

int
main (int    argc,
      char **argv)
{
	int exit_status;

	gfls_init ();
	g_test_init (&argc, &argv, NULL);

	g_test_add_func ("/utils/bytes_to_hex_representation", test_bytes_to_hex_representation);
	g_test_add_func ("/utils/find_nearest_power_of_two", test_find_nearest_power_of_two);

	exit_status = g_test_run ();
	gfls_finalize ();

	return exit_status;
}
