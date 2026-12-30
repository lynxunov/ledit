/* SPDX-FileCopyrightText: 2026 ledit contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * T-LAZY-9 (1.7.1): line breaks for minified code (obs-reflow.c): the exact
 * output for small cases, and over the detection corpus and generated
 * input: only inserted runs (removing them gives the input back), JSON
 * stays JSON.
 */

#include <glib.h>
#include <string.h>
#include "obs-reflow.h"
#include "obs-detect.h"

static gchar *
unmark (const gchar *marked)
{
	GRegex *re = g_regex_new ("\x01(\n *| )", G_REGEX_RAW, 0, NULL);
	gchar *back = g_regex_replace_literal (re, marked, -1, 0, "", 0, NULL);

	g_regex_unref (re);
	return back;
}

static void
check_insert_only (const gchar *text, ObsReflowKind kind)
{
	gchar *marked = obs_reflow (text, strlen (text), kind, "\x01");
	gchar *back;

	g_assert_nonnull (marked);
	back = unmark (marked);
	g_assert_cmpstr (back, ==, text);
	g_free (back);
	g_free (marked);
}

static void
expect (const gchar *in, ObsReflowKind kind, const gchar *want)
{
	gchar *out = obs_reflow (in, strlen (in), kind, NULL);

	if (g_strcmp0 (out, want) != 0)
	{
		g_error ("reflow of %s\n got:\n%s\n want:\n%s", in, out, want);
	}
	g_free (out);
	check_insert_only (in, kind);
}

static void
test_json (void)
{
	expect ("{\"a\":1,\"b\":[1,2],\"c\":{},\"d\":\"x,{y}[z]:\\\"\"}", OBS_REFLOW_JSON,
	        "{\n  \"a\": 1,\n  \"b\": [\n    1,\n    2\n  ],\n  \"c\": {},\n  \"d\": \"x,{y}[z]:\\\"\"\n}");
	/* not JSON: reflowed as JavaScript */
	expect ("{a:1;b:2}", OBS_REFLOW_JSON, "{\n  a:1;\n  b:2\n}");
	/* already formatted: nothing inserted */
	expect ("{\n  \"a\": 1\n}\n", OBS_REFLOW_JSON, "{\n  \"a\": 1\n}\n");
}

static void
test_js (void)
{
	expect ("function f(a){if(a){return 1}for(var i=0;i<3;i++){g(i)}return/;{}/.test(a)}", OBS_REFLOW_JS,
	        "function f(a){\n  if(a){\n    return 1\n  }\n  for(var i=0;i<3;i++){\n    g(i)\n  }\n  return/;{}/.test(a)\n}");
	/* strings, templates with ${…}, comments: untouched */
	expect ("var s='a;{b}',t=`x;{${a?{b:1}:2};}`;/* c;{} */x=1;// d;{}\ny=2", OBS_REFLOW_JS,
	        "var s='a;{b}',t=`x;{${a?{b:1}:2};}`;\n/* c;{} */x=1;\n// d;{}\ny=2");
	/* division after ) and identifiers */
	expect ("a=(b)/2;c=d/e/f;", OBS_REFLOW_JS, "a=(b)/2;\nc=d/e/f;");
	/* "})" stays together */
	expect ("(function(){a()})();b()", OBS_REFLOW_JS, "(function(){\n  a()\n})();\nb()");
}

static void
test_css (void)
{
	expect ("a,b{color:red;background:url(data:x,y;z)}@media (x){c{d:e}}", OBS_REFLOW_CSS,
	        "a,b{\n  color:red;\n  background:url(data:x,y;z)\n}\n@media (x){\n  c{\n    d:e\n  }\n}");
	expect ("a{content:\"};{\"}", OBS_REFLOW_CSS, "a{\n  content:\"};{\"\n}");
}

static void
test_corpus (void)
{
	const gchar *dir = g_getenv ("OBS_DETECT_CORPUS");
	GDir *d = g_dir_open (dir, 0, NULL);
	const gchar *name;
	gint n = 0;

	while ((name = g_dir_read_name (d)) != NULL)
	{
		gchar *path = g_build_filename (dir, name, NULL);
		gchar *text = NULL;
		ObsReflowKind k;

		g_file_get_contents (path, &text, NULL, NULL);
		for (k = OBS_REFLOW_JSON; k <= OBS_REFLOW_JS; k++)
		{
			check_insert_only (text, k);
		}
		if (obs_detect_is_json (text, strlen (text)))
		{
			gchar *out = obs_reflow (text, strlen (text), OBS_REFLOW_JSON, NULL);

			g_assert_true (obs_detect_is_json (out, strlen (out)));
			g_free (out);
		}
		g_free (text);
		g_free (path);
		n++;
	}
	g_dir_close (d);
	g_assert_cmpint (n, >=, 80);
}

/* generated minified JSON and JS: lines stay short, JSON stays JSON */
static void
test_generated (void)
{
	GString *j = g_string_new ("[");
	GString *js = g_string_new ("(function(){");
	gchar *out;
	gchar **lines;
	gint i;
	gsize longest = 0;

	for (i = 0; i < 5000; i++)
	{
		g_string_append_printf (j, "%s{\"id\":%d,\"s\":\"v%d,{}\",\"a\":[%d,%d]}", i ? "," : "", i, i, i, i + 1);
		g_string_append_printf (js, "var a%d={k:%d,s:\"%d;{}\"};if(a%d.k>%d){f(a%d)}", i, i, i, i, i, i);
	}
	g_string_append (j, "]");
	g_string_append (js, "})();");

	out = obs_reflow (j->str, j->len, OBS_REFLOW_JSON, NULL);
	g_assert_true (obs_detect_is_json (out, strlen (out)));
	g_free (out);
	check_insert_only (j->str, OBS_REFLOW_JSON);

	out = obs_reflow (js->str, js->len, OBS_REFLOW_JS, NULL);
	lines = g_strsplit (out, "\n", -1);
	for (i = 0; lines[i] != NULL; i++)
	{
		longest = MAX (longest, strlen (lines[i]));
	}
	g_assert_cmpuint (longest, <, 200);
	g_assert_cmpuint (g_strv_length (lines), >, 10000);
	g_strfreev (lines);
	g_free (out);
	check_insert_only (js->str, OBS_REFLOW_JS);
	g_string_free (j, TRUE);
	g_string_free (js, TRUE);
}

static void
test_kinds (void)
{
	g_assert_cmpint (obs_reflow_kind_for_language ("json"), ==, OBS_REFLOW_JSON);
	g_assert_cmpint (obs_reflow_kind_for_language ("js"), ==, OBS_REFLOW_JS);
	g_assert_cmpint (obs_reflow_kind_for_language ("typescript"), ==, OBS_REFLOW_JS);
	g_assert_cmpint (obs_reflow_kind_for_language ("css"), ==, OBS_REFLOW_CSS);
	g_assert_cmpint (obs_reflow_kind_for_language ("python3"), ==, OBS_REFLOW_NONE);
	g_assert_null (obs_reflow ("\xff", 1, OBS_REFLOW_JS, NULL));
}

int
main (int argc, char **argv)
{
	g_test_init (&argc, &argv, NULL);
	g_test_add_func ("/reflow/json", test_json);
	g_test_add_func ("/reflow/js", test_js);
	g_test_add_func ("/reflow/css", test_css);
	g_test_add_func ("/reflow/corpus", test_corpus);
	g_test_add_func ("/reflow/generated", test_generated);
	g_test_add_func ("/reflow/kinds", test_kinds);
	return g_test_run ();
}
