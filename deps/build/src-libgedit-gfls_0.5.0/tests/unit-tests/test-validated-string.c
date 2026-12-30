/* SPDX-FileCopyrightText: 2026 - Sébastien Wilmet
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include <gfls/gfls.h>

static void
append_chunk (GflsValidatedStringBuilder *builder,
	      gboolean                    valid)
{
	GBytes *bytes;
	GflsValidatedStringChunk *chunk;

	bytes = g_bytes_new_static ("a", 1);
	chunk = gfls_validated_string_chunk_new (bytes);
	g_bytes_unref (bytes);

	gfls_validated_string_chunk_set_valid (chunk, valid);

	gfls_validated_string_builder_append_chunk (builder, chunk);
	gfls_validated_string_chunk_unref (chunk);
}

static void
test_chunk_standalone (void)
{
	GBytes *bytes;
	GBytes *bytes_got;
	GflsValidatedStringChunk *chunk;
	GflsValidatedStringChunk *chunk_reffed;

	bytes = g_bytes_new_static ("a", 1);

	chunk = gfls_validated_string_chunk_new (bytes);
	g_assert_nonnull (chunk);

	chunk_reffed = gfls_validated_string_chunk_ref (chunk);
	g_assert_true (chunk == chunk_reffed);

	gfls_validated_string_chunk_unref (chunk);

	bytes_got = gfls_validated_string_chunk_get_bytes (chunk);
	g_assert_true (bytes == bytes_got);

	gfls_validated_string_chunk_set_valid (chunk, FALSE);
	g_assert_false (gfls_validated_string_chunk_get_valid (chunk));

	gfls_validated_string_chunk_set_valid (chunk, TRUE);
	g_assert_true (gfls_validated_string_chunk_get_valid (chunk));

	gfls_validated_string_chunk_unref (chunk);
	gfls_validated_string_chunk_unref (NULL);

	g_bytes_unref (bytes);
}

static void
test_zero_chunks (void)
{
	GflsValidatedStringBuilder *builder;
	GflsValidatedString *validated_string;

	builder = gfls_validated_string_builder_new ();
	validated_string = gfls_validated_string_builder_free_to_validated_string (builder);
	g_assert_null (validated_string);
}

static void
test_one_chunk (void)
{
	GflsValidatedStringBuilder *builder;
	GBytes *bytes;
	GflsValidatedStringChunk *chunk;
	GflsValidatedString *validated_string;
	GflsValidatedStringChunk **chunks;

	builder = gfls_validated_string_builder_new ();

	bytes = g_bytes_new_static ("b", 1);
	chunk = gfls_validated_string_chunk_new (bytes);
	gfls_validated_string_builder_append_chunk (builder, chunk);

	validated_string = gfls_validated_string_builder_free_to_validated_string (builder);
	g_assert_nonnull (validated_string);

	chunks = gfls_validated_string_get_chunks (validated_string);
	g_assert_nonnull (chunks);
	g_assert_true (chunks[0] == chunk);
	g_assert_null (chunks[1]);

	g_bytes_unref (bytes);
	gfls_validated_string_chunk_unref (chunk);
	g_object_unref (validated_string);
}

static void
test_several_chunks (void)
{
	GflsValidatedStringBuilder *builder;
	GBytes *bytes1;
	GBytes *bytes2;
	GflsValidatedStringChunk *chunk1;
	GflsValidatedStringChunk *chunk2;
	GflsValidatedString *validated_string;
	GflsValidatedStringChunk **chunks;

	builder = gfls_validated_string_builder_new ();

	bytes1 = g_bytes_new_static ("c", 1);
	chunk1 = gfls_validated_string_chunk_new (bytes1);
	gfls_validated_string_builder_append_chunk (builder, chunk1);

	bytes2 = g_bytes_new_static ("d", 1);
	chunk2 = gfls_validated_string_chunk_new (bytes2);
	gfls_validated_string_builder_append_chunk (builder, chunk2);

	validated_string = gfls_validated_string_builder_free_to_validated_string (builder);
	g_assert_nonnull (validated_string);

	chunks = gfls_validated_string_get_chunks (validated_string);
	g_assert_nonnull (chunks);
	g_assert_true (chunks[0] == chunk1);
	g_assert_true (chunks[1] == chunk2);
	g_assert_null (chunks[2]);

	g_bytes_unref (bytes1);
	g_bytes_unref (bytes2);
	gfls_validated_string_chunk_unref (chunk1);
	gfls_validated_string_chunk_unref (chunk2);
	g_object_unref (validated_string);
}

static void
test_simplify_empty (void)
{
	GflsValidatedStringBuilder *builder;
	GflsValidatedString *validated_string;

	builder = gfls_validated_string_builder_new ();
	gfls_validated_string_builder_simplify (builder);
	validated_string = gfls_validated_string_builder_free_to_validated_string (builder);
	g_assert_null (validated_string);
}

static void
check_simplify_one_chunk (gboolean valid)
{
	GflsValidatedStringBuilder *builder;
	GBytes *bytes;
	GflsValidatedStringChunk *chunk;
	GflsValidatedString *validated_string;
	GflsValidatedStringChunk **chunks;

	builder = gfls_validated_string_builder_new ();

	bytes = g_bytes_new_static ("b", 1);
	chunk = gfls_validated_string_chunk_new (bytes);
	gfls_validated_string_chunk_set_valid (chunk, valid);
	gfls_validated_string_builder_append_chunk (builder, chunk);

	gfls_validated_string_builder_simplify (builder);

	validated_string = gfls_validated_string_builder_free_to_validated_string (builder);
	chunks = gfls_validated_string_get_chunks (validated_string);
	g_assert_nonnull (chunks);
	g_assert_true (chunks[0] == chunk);
	g_assert_null (chunks[1]);

	g_bytes_unref (bytes);
	gfls_validated_string_chunk_unref (chunk);
	g_object_unref (validated_string);
}

static void
test_simplify_one_chunk (void)
{
	check_simplify_one_chunk (TRUE);
	check_simplify_one_chunk (FALSE);
}

static void
test_simplify_several_chunks (void)
{
	GflsValidatedStringBuilder *builder;
	GflsValidatedString *validated_string;
	GflsValidatedStringChunk **chunks;

	builder = gfls_validated_string_builder_new ();
	append_chunk (builder, TRUE);
	append_chunk (builder, TRUE);
	gfls_validated_string_builder_simplify (builder);
	validated_string = gfls_validated_string_builder_free_to_validated_string (builder);
	chunks = gfls_validated_string_get_chunks (validated_string);
	g_assert_nonnull (chunks);
	g_assert_nonnull (chunks[0]);
	g_assert_true (gfls_validated_string_chunk_get_valid (chunks[0]));
	g_assert_null (chunks[1]);
	g_object_unref (validated_string);

	builder = gfls_validated_string_builder_new ();
	append_chunk (builder, FALSE);
	append_chunk (builder, FALSE);
	gfls_validated_string_builder_simplify (builder);
	validated_string = gfls_validated_string_builder_free_to_validated_string (builder);
	chunks = gfls_validated_string_get_chunks (validated_string);
	g_assert_nonnull (chunks);
	g_assert_nonnull (chunks[0]);
	g_assert_false (gfls_validated_string_chunk_get_valid (chunks[0]));
	g_assert_null (chunks[1]);
	g_object_unref (validated_string);

	builder = gfls_validated_string_builder_new ();
	append_chunk (builder, TRUE);
	append_chunk (builder, FALSE);
	append_chunk (builder, TRUE);
	append_chunk (builder, TRUE);
	append_chunk (builder, TRUE);
	append_chunk (builder, TRUE);
	append_chunk (builder, FALSE);
	append_chunk (builder, FALSE);
	append_chunk (builder, FALSE);
	append_chunk (builder, TRUE);
	append_chunk (builder, TRUE);
	append_chunk (builder, FALSE);
	gfls_validated_string_builder_simplify (builder);
	validated_string = gfls_validated_string_builder_free_to_validated_string (builder);
	chunks = gfls_validated_string_get_chunks (validated_string);
	g_assert_nonnull (chunks);
	g_assert_true (chunks[0] != NULL && gfls_validated_string_chunk_get_valid (chunks[0]));
	g_assert_true (chunks[1] != NULL && !gfls_validated_string_chunk_get_valid (chunks[1]));
	g_assert_true (chunks[2] != NULL && gfls_validated_string_chunk_get_valid (chunks[2]));
	g_assert_true (chunks[3] != NULL && !gfls_validated_string_chunk_get_valid (chunks[3]));
	g_assert_true (chunks[4] != NULL && gfls_validated_string_chunk_get_valid (chunks[4]));
	g_assert_true (chunks[5] != NULL && !gfls_validated_string_chunk_get_valid (chunks[5]));
	g_assert_null (chunks[6]);
	g_object_unref (validated_string);
}

static void
test_append_validated_string (void)
{
	GflsValidatedStringBuilder *sub_builder;
	GflsValidatedString *sub_validated_string;
	GflsValidatedStringBuilder *super_builder;
	GflsValidatedString *super_validated_string;
	GflsValidatedStringChunk **chunks;

	sub_builder = gfls_validated_string_builder_new ();
	append_chunk (sub_builder, TRUE);
	append_chunk (sub_builder, TRUE);
	append_chunk (sub_builder, FALSE);
	sub_validated_string = gfls_validated_string_builder_free_to_validated_string (sub_builder);

	super_builder = gfls_validated_string_builder_new ();
	gfls_validated_string_builder_append_validated_string (super_builder, sub_validated_string);
	g_object_unref (sub_validated_string);

	append_chunk (super_builder, FALSE);
	gfls_validated_string_builder_simplify (super_builder);
	super_validated_string = gfls_validated_string_builder_free_to_validated_string (super_builder);

	g_assert_nonnull (super_validated_string);
	chunks = gfls_validated_string_get_chunks (super_validated_string);
	g_assert_nonnull (chunks);
	g_assert_true (chunks[0] != NULL && gfls_validated_string_chunk_get_valid (chunks[0]));
	g_assert_true (chunks[1] != NULL && !gfls_validated_string_chunk_get_valid (chunks[1]));
	g_assert_null (chunks[2]);
	g_object_unref (super_validated_string);
}

int
main (int    argc,
      char **argv)
{
	int exit_status;

	gfls_init ();
	g_test_init (&argc, &argv, NULL);

	g_test_add_func ("/ValidatedString/chunk_standalone", test_chunk_standalone);
	g_test_add_func ("/ValidatedString/zero_chunks", test_zero_chunks);
	g_test_add_func ("/ValidatedString/one_chunk", test_one_chunk);
	g_test_add_func ("/ValidatedString/several_chunks", test_several_chunks);
	g_test_add_func ("/ValidatedString/simplify_empty", test_simplify_empty);
	g_test_add_func ("/ValidatedString/simplify_one_chunk", test_simplify_one_chunk);
	g_test_add_func ("/ValidatedString/simplify_several_chunks", test_simplify_several_chunks);
	g_test_add_func ("/ValidatedString/append_validated_string", test_append_validated_string);

	exit_status = g_test_run ();
	gfls_finalize ();

	return exit_status;
}
