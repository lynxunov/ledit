/* SPDX-FileCopyrightText: 2026 ledit contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * T-DET-1 (1.7.0): automatic type detection over a corpus
 * (detect-corpus/<expected id>__<name>.txt; "none": no type), modelines,
 * JSON limits, prefixes while typing, and time per call.
 */

#include <glib.h>
#include <string.h>
#include "obs-detect.h"

static gchar *corpus_dir;

static void
test_corpus (void)
{
	GDir *d = g_dir_open (corpus_dir, 0, NULL);
	const gchar *name;
	gint n = 0;
	gint bad = 0;

	g_assert_nonnull (d);
	while ((name = g_dir_read_name (d)) != NULL)
	{
		gchar *path = g_build_filename (corpus_dir, name, NULL);
		gchar *text = NULL;
		gsize len = 0;
		gchar *want = g_strndup (name, strstr (name, "__") - name);
		const gchar *got;

		g_assert_true (g_file_get_contents (path, &text, &len, NULL));
		got = obs_detect_language (text, len);
		if (g_strcmp0 (got != NULL ? got : "none", want) != 0)
		{
			g_printerr ("%s: got %s\n", name, got != NULL ? got : "none");
			bad++;
		}
		n++;
		g_free (want);
		g_free (text);
		g_free (path);
	}
	g_dir_close (d);
	g_assert_cmpint (n, >=, 60);
	g_assert_cmpint (bad, ==, 0);
}

static void
test_modeline (void)
{
	const gchar *a = "some text\n# vim: set ft=python :\n";
	const gchar *b = "/* -*- mode: c -*- */\nint x;\n";
	const gchar *c = "a\nb\nc\nd\ne\nf\ng\nkate: hl Python;\n";
	const gchar *n = "nothing here\n";

	g_assert_true (obs_detect_has_modeline (a, strlen (a)));
	g_assert_true (obs_detect_has_modeline (b, strlen (b)));
	g_assert_true (obs_detect_has_modeline (c, strlen (c)));
	g_assert_false (obs_detect_has_modeline (n, strlen (n)));
}

static void
test_json (void)
{
	const gchar *const bad[] = {
		"{\"a\":1,}", "[1,2", "{'a':1}", "{\"a\":01}", "[1,2]x", "{\"a\":\"\\q\"}", "{\"a\" 1}", "[1.]",
	};
	GString *big;
	gsize i;

	for (i = 0; i < G_N_ELEMENTS (bad); i++)
	{
		g_assert_false (obs_detect_is_json (bad[i], strlen (bad[i])));
	}
	{
		const gchar *ok = "{\"a\":[1,2,{\"b\":null}],\"c\":\"\\u00e4\"}";

		g_assert_true (obs_detect_is_json (ok, strlen (ok)));
	}
	/* deep nesting is refused, not a crash */
	big = g_string_new (NULL);
	for (i = 0; i < 100000; i++)
	{
		g_string_append_c (big, '[');
	}
	g_assert_false (obs_detect_is_json (big->str, big->len));
	g_assert_null (obs_detect_language (big->str, big->len));
	g_string_free (big, TRUE);

	/* JSON is parsed whole up to the limit: an error at the end counts */
	big = g_string_new ("[");
	while (big->len < 1024 * 1024)
	{
		g_string_append (big, "{\"k\": \"value\", \"n\": 12345},\n");
	}
	g_string_append (big, "{\"k\": 1}]");
	g_assert_cmpstr (obs_detect_language (big->str, big->len), ==, "json");
	big->str[big->len - 1] = ',';
	g_assert_null (obs_detect_language (big->str, big->len));
	g_string_free (big, TRUE);
}

/* While typing, a prefix of a document may be unclear, but must never name
 * a wrong type once it names one (checked on each line's end). */
static void
test_prefixes (void)
{
	GDir *d = g_dir_open (corpus_dir, 0, NULL);
	const gchar *name;

	while ((name = g_dir_read_name (d)) != NULL)
	{
		gchar *path = g_build_filename (corpus_dir, name, NULL);
		gchar *text = NULL;
		gsize len = 0;
		gchar *want = g_strndup (name, strstr (name, "__") - name);
		const gchar *p;

		g_assert_true (g_file_get_contents (path, &text, &len, NULL));
		for (p = text; (p = strchr (p, '\n')) != NULL; p++)
		{
			const gchar *got = obs_detect_language (text, (gsize) (p - text) + 1);

			if (got != NULL && strcmp (want, "none") != 0 && strcmp (got, want) != 0)
			{
				g_error ("%s: prefix of %d bytes gives %s", name, (gint) (p - text) + 1, got);
			}
		}
		g_free (want);
		g_free (text);
		g_free (path);
	}
	g_dir_close (d);
}

static void
test_speed (void)
{
	GString *s = g_string_new (NULL);
	gint64 t0;
	gint64 dt;

	while (s->len < 200000)
	{
		g_string_append (s, "Some ordinary prose with words, and: punctuation; nothing more.\n");
	}
	(void) obs_detect_language ("x", 1);
	t0 = g_get_monotonic_time ();
	(void) obs_detect_language (s->str, s->len);
	dt = g_get_monotonic_time () - t0;
	g_test_message ("detection of 200 kB: %" G_GINT64_FORMAT " µs", dt);
	g_print ("# detection of 200 kB (judged on 60 000 characters): %" G_GINT64_FORMAT " us\n", dt);
	/* generous: the detection runs in a worker thread anyway */
	g_assert_cmpint (dt, <, 500000);
	g_string_free (s, TRUE);
}

int
main (int argc, char **argv)
{
	g_test_init (&argc, &argv, NULL);
	corpus_dir = g_strdup (g_getenv ("OBS_DETECT_CORPUS"));
	g_assert_nonnull (corpus_dir);
	g_test_add_func ("/detect/corpus", test_corpus);
	g_test_add_func ("/detect/modeline", test_modeline);
	g_test_add_func ("/detect/json", test_json);
	g_test_add_func ("/detect/prefixes", test_prefixes);
	g_test_add_func ("/detect/speed", test_speed);
	return g_test_run ();
}
