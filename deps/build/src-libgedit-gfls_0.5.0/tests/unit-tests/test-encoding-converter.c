/* SPDX-FileCopyrightText: 2026 - Sébastien Wilmet
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include <gfls/gfls.h>

typedef struct
{
	GBytes *expected_bytes;
	guint expected_is_valid : 1;
} ExpectedCallbackOutput;

typedef struct
{
	ExpectedCallbackOutput **expected_callback_output;
	guint current_callback_num;
	guint expected_total_callbacks_count;
} CallbackData;

static ExpectedCallbackOutput *
expected_callback_output_new_simple (const gchar *data,
				     gboolean     is_valid)
{
	ExpectedCallbackOutput *expected_callback_output;

	expected_callback_output = g_new0 (ExpectedCallbackOutput, 1);

	expected_callback_output->expected_bytes = g_bytes_new (data, strlen (data));
	expected_callback_output->expected_is_valid = is_valid != FALSE;

	return expected_callback_output;
}

static void
expected_callback_output_free (ExpectedCallbackOutput *expected_callback_output)
{
	if (expected_callback_output != NULL)
	{
		g_bytes_unref (expected_callback_output->expected_bytes);
		g_free (expected_callback_output);
	}
}

static CallbackData *
callback_data_new (guint expected_total_callbacks_count)
{
	CallbackData *data;

	data = g_new0 (CallbackData, 1);

	/* +1 for NULL-termination. */
	data->expected_callback_output = g_new0 (ExpectedCallbackOutput*, expected_total_callbacks_count + 1);

	data->current_callback_num = 0;
	data->expected_total_callbacks_count = expected_total_callbacks_count;

	return data;
}

static void
callback_data_free (CallbackData *data)
{
	guint i;

	if (data == NULL)
	{
		return;
	}

	for (i = 0; data->expected_callback_output[i] != NULL; i++)
	{
		expected_callback_output_free (data->expected_callback_output[i]);
	}

	g_free (data->expected_callback_output);
	g_free (data);
}

static void
converter_cb (GBytes   *bytes,
	      gboolean  is_valid,
	      gpointer  user_data)
{
	CallbackData *callback_data = user_data;
	ExpectedCallbackOutput *expected_callback_output;

	g_assert_cmpuint (callback_data->current_callback_num, <, callback_data->expected_total_callbacks_count);

	expected_callback_output = callback_data->expected_callback_output[callback_data->current_callback_num];

	g_assert_true (g_bytes_equal (bytes, expected_callback_output->expected_bytes));
	g_assert_cmpint (is_valid, ==, expected_callback_output->expected_is_valid);

	callback_data->current_callback_num++;
}

static void
test_new_and_free (void)
{
	GflsEncodingConverter *converter;

	converter = gfls_encoding_converter_new ();
	g_object_unref (converter);
}

static void
test_set_and_get_allow_invalid_bytes (void)
{
	GflsEncodingConverter *converter;

	converter = gfls_encoding_converter_new ();

	gfls_encoding_converter_set_allow_invalid_bytes (converter, TRUE);
	g_assert_true (gfls_encoding_converter_get_allow_invalid_bytes (converter));

	gfls_encoding_converter_set_allow_invalid_bytes (converter, FALSE);
	g_assert_false (gfls_encoding_converter_get_allow_invalid_bytes (converter));

	g_object_unref (converter);
}

static void
test_lossy_conversion_after_no_input (void)
{
	GflsEncodingConverter *converter;

	converter = gfls_encoding_converter_new ();
	g_assert_false (gfls_encoding_converter_get_lossy_conversion (converter));
	g_object_unref (converter);
}

static void
test_open (void)
{
	GflsEncodingConverter *converter;
	gboolean ok;
	GError *error = NULL;

	converter = gfls_encoding_converter_new ();
	ok = gfls_encoding_converter_open (converter, "UTF-8", "UTF-8", &error);
	g_assert_true (ok);
	g_assert_no_error (error);
	g_object_unref (converter);

	converter = gfls_encoding_converter_new ();
	ok = gfls_encoding_converter_open (converter, "UTF-8", "CANNOT_POSSIBLY_WORK", &error);
	g_assert_false (ok);
	g_assert_nonnull (error);
	g_clear_error (&error);
	g_object_unref (converter);
}

static void
test_basic_feed (void)
{
	GflsEncodingConverter *converter;
	CallbackData *data;
	gboolean ok;
	GError *error = NULL;

	converter = gfls_encoding_converter_new ();

	data = callback_data_new (1);
	data->expected_callback_output[0] = expected_callback_output_new_simple ("abc", TRUE);

	gfls_encoding_converter_set_allow_invalid_bytes (converter, FALSE);
	gfls_encoding_converter_set_callback (converter, converter_cb, data);

	ok = gfls_encoding_converter_open (converter, "UTF-8", "ASCII", &error);
	g_assert_true (ok);
	g_assert_no_error (error);

	ok = gfls_encoding_converter_feed (converter,
					   (const guint8 *) "abc", 3,
					   &error);
	g_assert_true (ok);
	g_assert_no_error (error);

	ok = gfls_encoding_converter_finish_feeding (converter, &error);
	g_assert_true (ok);
	g_assert_no_error (error);

	g_assert_cmpuint (data->current_callback_num, ==, data->expected_total_callbacks_count);

	g_assert_false (gfls_encoding_converter_get_lossy_conversion (converter));

	g_object_unref (converter);
	callback_data_free (data);
}

static void
test_feed_incomplete_multi_byte_sequence (void)
{
	GflsEncodingConverter *converter;
	CallbackData *data;
	gboolean ok;
	GError *error = NULL;

	converter = gfls_encoding_converter_new ();

	data = callback_data_new (1);

	/* "é" in UTF-8 (two bytes). */
	data->expected_callback_output[0] = expected_callback_output_new_simple ("\xC3\xA9", TRUE);

	gfls_encoding_converter_set_allow_invalid_bytes (converter, TRUE);
	gfls_encoding_converter_set_callback (converter, converter_cb, data);

	ok = gfls_encoding_converter_open (converter, "UTF-8", "UTF-8", &error);
	g_assert_true (ok);
	g_assert_no_error (error);

	ok = gfls_encoding_converter_feed (converter, (const guint8 *) "\xC3", 1, &error);
	g_assert_true (ok);
	g_assert_no_error (error);
	g_assert_cmpuint (data->current_callback_num, ==, 0);

	ok = gfls_encoding_converter_feed (converter, (const guint8 *) "\xA9", 1, &error);
	g_assert_true (ok);
	g_assert_no_error (error);
	g_assert_cmpuint (data->current_callback_num, ==, 1);

	ok = gfls_encoding_converter_finish_feeding (converter, &error);
	g_assert_true (ok);
	g_assert_no_error (error);

	g_assert_cmpuint (data->current_callback_num, ==, data->expected_total_callbacks_count);
	g_assert_false (gfls_encoding_converter_get_lossy_conversion (converter));

	g_object_unref (converter);
	callback_data_free (data);
}

static void
test_invalid_byte_error_during_feed (void)
{
	GflsEncodingConverter *converter;
	GError *error = NULL;
	gboolean ok;

	converter = gfls_encoding_converter_new ();
	gfls_encoding_converter_set_allow_invalid_bytes (converter, FALSE);

	ok = gfls_encoding_converter_open (converter, "UTF-8", "UTF-8", &error);
	g_assert_true (ok);
	g_assert_no_error (error);

	/* This is an invalid byte in UTF-8. See test-iconv.c for more infos. */
	ok = gfls_encoding_converter_feed (converter, (const guint8 *) "\xFF", 1, &error);
	g_assert_false (ok);
	g_assert_nonnull (error);
	g_clear_error (&error);

	g_object_unref (converter);
}

static void
test_invalid_byte_error_during_finish_feeding (void)
{
	GflsEncodingConverter *converter;
	GError *error = NULL;
	gboolean ok;

	converter = gfls_encoding_converter_new ();
	gfls_encoding_converter_set_allow_invalid_bytes (converter, FALSE);

	ok = gfls_encoding_converter_open (converter, "UTF-8", "UTF-8", &error);
	g_assert_true (ok);
	g_assert_no_error (error);

	/* Feed an incomplete multi-byte sequence. */
	ok = gfls_encoding_converter_feed (converter, (const guint8 *) "\xC3", 1, &error);
	g_assert_true (ok);
	g_assert_no_error (error);

	ok = gfls_encoding_converter_finish_feeding (converter, &error);
	g_assert_false (ok);
	g_assert_nonnull (error);
	g_clear_error (&error);

	g_object_unref (converter);
}

static void
test_invalid_chunk_during_feed (void)
{
	GflsEncodingConverter *converter;
	CallbackData *data;
	GError *error = NULL;
	gboolean ok;

	converter = gfls_encoding_converter_new ();
	gfls_encoding_converter_set_allow_invalid_bytes (converter, TRUE);

	data = callback_data_new (2);
	data->expected_callback_output[0] = expected_callback_output_new_simple ("abc", TRUE);
	data->expected_callback_output[1] = expected_callback_output_new_simple ("\xFF", FALSE);

	gfls_encoding_converter_set_callback (converter, converter_cb, data);

	ok = gfls_encoding_converter_open (converter, "UTF-8", "UTF-8", &error);
	g_assert_true (ok);
	g_assert_no_error (error);

	/* 0xFF is an invalid byte in UTF-8. */
	ok = gfls_encoding_converter_feed (converter, (const guint8 *) "abc\xFF", 4, &error);
	g_assert_true (ok);
	g_assert_no_error (error);
	g_assert_cmpuint (data->current_callback_num, ==, 2);

	ok = gfls_encoding_converter_finish_feeding (converter, &error);
	g_assert_true (ok);
	g_assert_no_error (error);

	g_assert_cmpuint (data->current_callback_num, ==, data->expected_total_callbacks_count);
	g_assert_false (gfls_encoding_converter_get_lossy_conversion (converter));

	g_object_unref (converter);
	callback_data_free (data);
}

static void
test_invalid_chunk_during_finish_feeding (void)
{
	GflsEncodingConverter *converter;
	CallbackData *data;
	GError *error = NULL;
	gboolean ok;

	converter = gfls_encoding_converter_new ();
	gfls_encoding_converter_set_allow_invalid_bytes (converter, TRUE);

	data = callback_data_new (1);
	/* The first byte of "é" in UTF-8 (two bytes). */
	data->expected_callback_output[0] = expected_callback_output_new_simple ("\xC3", FALSE);

	gfls_encoding_converter_set_callback (converter, converter_cb, data);

	ok = gfls_encoding_converter_open (converter, "UTF-8", "UTF-8", &error);
	g_assert_true (ok);
	g_assert_no_error (error);

	/* Feed an incomplete multi-byte sequence. */
	ok = gfls_encoding_converter_feed (converter, (const guint8 *) "\xC3", 1, &error);
	g_assert_true (ok);
	g_assert_no_error (error);
	g_assert_cmpuint (data->current_callback_num, ==, 0);

	ok = gfls_encoding_converter_finish_feeding (converter, &error);
	g_assert_true (ok);
	g_assert_no_error (error);
	g_assert_cmpuint (data->current_callback_num, ==, 1);

	g_assert_cmpuint (data->current_callback_num, ==, data->expected_total_callbacks_count);
	g_assert_false (gfls_encoding_converter_get_lossy_conversion (converter));

	g_object_unref (converter);
	callback_data_free (data);
}

static void
test_output_buffer_full (void)
{
	GflsEncodingConverter *converter;
	CallbackData *data;
	gchar *first_chunk_str;
	gchar *input_str;
	GError *error = NULL;
	gboolean ok;

	converter = gfls_encoding_converter_new ();
	gfls_encoding_converter_set_allow_invalid_bytes (converter, TRUE);

	data = callback_data_new (2);

	/* 8 KiB - 1 (this is an implementation detail). */
	first_chunk_str = g_strnfill (8191, 'a');

	data->expected_callback_output[0] = expected_callback_output_new_simple (first_chunk_str, TRUE);
	data->expected_callback_output[1] = expected_callback_output_new_simple ("bcd", TRUE);

	gfls_encoding_converter_set_callback (converter, converter_cb, data);

	ok = gfls_encoding_converter_open (converter, "ASCII", "ASCII", &error);
	g_assert_true (ok);
	g_assert_no_error (error);

	input_str = g_strconcat (first_chunk_str, "bcd", NULL);
	ok = gfls_encoding_converter_feed (converter, (const guint8 *) input_str, strlen (input_str), &error);
	g_assert_true (ok);
	g_assert_no_error (error);
	g_assert_cmpuint (data->current_callback_num, ==, 2);

	ok = gfls_encoding_converter_finish_feeding (converter, &error);
	g_assert_true (ok);
	g_assert_no_error (error);

	g_assert_cmpuint (data->current_callback_num, ==, data->expected_total_callbacks_count);
	g_assert_false (gfls_encoding_converter_get_lossy_conversion (converter));

	g_object_unref (converter);
	callback_data_free (data);
	g_free (first_chunk_str);
	g_free (input_str);
}

static void
test_lossy_conversion (void)
{
	GflsEncodingConverter *converter;
	CallbackData *data;
	GError *error = NULL;
	gboolean ok;

	converter = gfls_encoding_converter_new ();
	gfls_encoding_converter_set_allow_invalid_bytes (converter, TRUE);

	data = callback_data_new (1);
	/* Depends on the iconv implementation. The '?' could be something else. */
	data->expected_callback_output[0] = expected_callback_output_new_simple ("?", TRUE);

	gfls_encoding_converter_set_callback (converter, converter_cb, data);

	ok = gfls_encoding_converter_open (converter, "UTF-8", "ASCII//TRANSLIT", &error);
	g_assert_true (ok);
	g_assert_no_error (error);

	/* Feed "é" in UTF-8. */
	ok = gfls_encoding_converter_feed (converter, (const guint8 *) "\xC3\xA9", 2, &error);
	g_assert_true (ok);
	g_assert_no_error (error);
	g_assert_cmpuint (data->current_callback_num, ==, 1);

	ok = gfls_encoding_converter_finish_feeding (converter, &error);
	g_assert_true (ok);
	g_assert_no_error (error);

	g_assert_cmpuint (data->current_callback_num, ==, data->expected_total_callbacks_count);
	g_assert_true (gfls_encoding_converter_get_lossy_conversion (converter));

	g_object_unref (converter);
	callback_data_free (data);
}

int
main (int    argc,
      char **argv)
{
	int exit_status;

	gfls_init ();
	g_test_init (&argc, &argv, NULL);

	g_test_add_func ("/EncodingConverter/new_and_free", test_new_and_free);
	g_test_add_func ("/EncodingConverter/set_and_get_allow_invalid_bytes", test_set_and_get_allow_invalid_bytes);
	g_test_add_func ("/EncodingConverter/lossy_conversion_after_no_input", test_lossy_conversion_after_no_input);
	g_test_add_func ("/EncodingConverter/open", test_open);
	g_test_add_func ("/EncodingConverter/basic_feed", test_basic_feed);
	g_test_add_func ("/EncodingConverter/feed_incomplete_multi_byte_sequence", test_feed_incomplete_multi_byte_sequence);
	g_test_add_func ("/EncodingConverter/invalid_byte_error_during_feed", test_invalid_byte_error_during_feed);
	g_test_add_func ("/EncodingConverter/invalid_byte_error_during_finish_feeding", test_invalid_byte_error_during_finish_feeding);
	g_test_add_func ("/EncodingConverter/invalid_chunk_during_feed", test_invalid_chunk_during_feed);
	g_test_add_func ("/EncodingConverter/invalid_chunk_during_finish_feeding", test_invalid_chunk_during_finish_feeding);
	g_test_add_func ("/EncodingConverter/output_buffer_full", test_output_buffer_full);
	g_test_add_func ("/EncodingConverter/lossy_conversion", test_lossy_conversion);

	exit_status = g_test_run ();
	gfls_finalize ();

	return exit_status;
}
