/* SPDX-FileCopyrightText: 2014-2026 - Sébastien Wilmet <swilmet@gnome.org>
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include <gfls/gfls.h>

static void
test_remove_duplicates (void)
{
	GSList *list = NULL;
	GflsEncoding *utf8;
	GflsEncoding *iso;

	utf8 = gfls_encoding_new_utf8 ();
	iso = gfls_encoding_new ("ISO-8859-15");

	/* Before: [UTF-8, ISO-8859-15, UTF-8] */
	list = g_slist_prepend (list, gfls_encoding_copy (utf8));
	list = g_slist_prepend (list, gfls_encoding_copy (iso));
	list = g_slist_prepend (list, gfls_encoding_copy (utf8));

	/* After: [UTF-8, ISO-8859-15] */
	list = gfls_encoding_remove_duplicates (list, GFLS_ENCODING_DUPLICATES_KEEP_FIRST);

	g_assert_cmpint (2, ==, g_slist_length (list));
	g_assert_true (gfls_encoding_equals (list->data, utf8));
	g_assert_true (gfls_encoding_equals (list->next->data, iso));

	/* Before: [UTF-8, ISO-8859-15, UTF-8] */
	list = g_slist_append (list, gfls_encoding_copy (utf8));

	/* After: [ISO-8859-15, UTF-8] */
	list = gfls_encoding_remove_duplicates (list, GFLS_ENCODING_DUPLICATES_KEEP_LAST);

	g_assert_cmpint (2, ==, g_slist_length (list));
	g_assert_true (gfls_encoding_equals (list->data, iso));
	g_assert_true (gfls_encoding_equals (list->next->data, utf8));

	g_slist_free_full (list, (GDestroyNotify)gfls_encoding_free);
	gfls_encoding_free (utf8);
	gfls_encoding_free (iso);
}

int
main (int    argc,
      char **argv)
{
	int exit_status;

	gfls_init ();
	g_test_init (&argc, &argv, NULL);

	g_test_add_func ("/Encoding/remove_duplicates", test_remove_duplicates);

	exit_status = g_test_run ();
	gfls_finalize ();

	return exit_status;
}
