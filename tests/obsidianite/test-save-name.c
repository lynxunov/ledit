/* SPDX-FileCopyrightText: 2026 ledit contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * T-UI-3 (1.7.0): the name suggested when a new document is saved.
 */

#include <glib.h>
#include "obs-save-name.h"

static void
check (const gchar *text, const gchar *lang, const gchar *globs, const gchar *want)
{
	gchar *got = obs_save_name_suggest (text, -1, lang, globs, "Untitled Document 1");

	if (g_strcmp0 (got, want) != 0)
	{
		g_error ("'%s' (%s): got '%s', want '%s'", text, lang, got, want);
	}
	g_free (got);
}

static void
test_names (void)
{
	check ("Shopping list\nmilk\n", NULL, NULL, "Shopping list.txt");
	check ("\n\n   Notes: a/b <c> \"d\" | e?*\n", NULL, NULL, "Notes ab c d e.txt");
	check ("# My *great* `plan`\n", "markdown", NULL, "My great plan.md");
	check ("> - [x] done item\n", "markdown", NULL, "done item.md");
	check ("---\n\n## Second\n", "markdown", NULL, "Second.md");
	check ("", NULL, NULL, "Untitled Document 1.txt");
	check ("...\n.hidden name.\n", NULL, NULL, "hidden name.txt");
	check ("{\"a\": 1}\n", "json", "*.json", "Untitled Document 1.json");
	check ("print('x')\n", "python3", "*.py3;*.py", "Untitled Document 1.py");
	check ("print('x')\n", "python", "*.py", "Untitled Document 1.py");
	check ("x\n", "fortran", "*.f90;*.f", "Untitled Document 1.f90");
	check ("x\n", "weird", "Makefile;*.[ch]", "Untitled Document 1.txt");
	/* 50 characters at most, cut at a word */
	check ("The quick brown fox jumps over the lazy dog and keeps running far away\n", NULL, NULL,
	       "The quick brown fox jumps over the lazy dog and.txt");
	/* one long word: cut at 50 characters */
	check ("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n", NULL, NULL,
	       "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa.txt");
	/* non-ASCII kept, counted as characters */
	check ("Привет мир — ćwiczenie ą\n", NULL, NULL, "Привет мир — ćwiczenie ą.txt");
	check ("Grüße an Ɐ ı ț\n", NULL, NULL, "Grüße an Ɐ ı ț.txt");
}

static void
test_ext (void)
{
	gchar *e = obs_save_name_extension ("python3", "*.py3");

	g_assert_cmpstr (e, ==, "py");
	g_free (e);
	e = obs_save_name_extension (NULL, NULL);
	g_assert_cmpstr (e, ==, "txt");
	g_free (e);
	e = obs_save_name_extension ("markdown", "*.markdown;*.md");
	g_assert_cmpstr (e, ==, "md");
	g_free (e);
}

int
main (int argc, char **argv)
{
	g_test_init (&argc, &argv, NULL);
	g_test_add_func ("/save-name/names", test_names);
	g_test_add_func ("/save-name/ext", test_ext);
	return g_test_run ();
}
