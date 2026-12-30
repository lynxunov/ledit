/* SPDX-FileCopyrightText: 2025-2026 - Sébastien Wilmet <swilmet@gnome.org>
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "gfls-encoding-conversion.h"
#include "gfls-encoding-converter.h"
#include "gfls-iconv.h"
#include "gfls-utils.h"
#include "gfls-validated-string-builder.h"

/**
 * SECTION:gfls-encoding-conversion
 * @Title: GflsEncodingConversion
 * @Short_description: High-level character encoding conversion
 *
 * High-level character encoding conversion functions.
 *
 * If you need more flexibility, there are lower-level utilities:
 * - #GflsEncodingConverter
 * - #GflsIconv
 */

static GBytes *
escape_invalid_bytes (GBytes *input_bytes)
{
	const guint8 *input_data;
	gsize input_size = 0;
	gchar *output_str;

	input_data = g_bytes_get_data (input_bytes, &input_size);
	output_str = gfls_utils_bytes_to_hex_representation (input_data, input_size);

	return g_bytes_new_take (output_str,
				 strlen (output_str));
}

static void
converter_cb (GBytes   *bytes,
	      gboolean  is_valid,
	      gpointer  user_data)
{
	GflsValidatedStringBuilder *builder = user_data;
	GflsValidatedStringChunk *chunk = NULL;

	if (is_valid)
	{
		chunk = gfls_validated_string_chunk_new (bytes);
		gfls_validated_string_chunk_set_valid (chunk, TRUE);
	}
	else
	{
		GBytes *escaped_bytes;

		escaped_bytes = escape_invalid_bytes (bytes);
		chunk = gfls_validated_string_chunk_new (escaped_bytes);
		g_bytes_unref (escaped_bytes);

		gfls_validated_string_chunk_set_valid (chunk, FALSE);
	}

	gfls_validated_string_builder_append_chunk (builder, chunk);
	gfls_validated_string_chunk_unref (chunk);
}

/**
 * gfls_encoding_convert: (skip)
 * @input_bytes: the input #GBytes.
 * @from_encoding: source encoding.
 * @to_encoding: destination encoding.
 * @allow_invalid_bytes: whether to allow invalid bytes during the conversion.
 * @lossy_conversion: (out) (optional): whether
 *   %GFLS_ICONV_RESULT_LOSSY_CONVERSION was encountered.
 * @error: location to a #GError, or %NULL to ignore errors.
 *
 * High-level function to convert a single #GBytes.
 *
 * Returns: (transfer full) (nullable): the #GflsValidatedString, or %NULL on
 *   error.
 * Since: 0.5
 */
GflsValidatedString *
gfls_encoding_convert (GBytes              *input_bytes,
		       const GflsEncoding  *from_encoding,
		       const GflsEncoding  *to_encoding,
		       gboolean             allow_invalid_bytes,
		       gboolean            *lossy_conversion,
		       GError             **error)
{
	GflsEncodingConverter *converter;
	GflsValidatedStringBuilder *builder;

	if (lossy_conversion != NULL)
	{
		*lossy_conversion = FALSE;
	}

	g_return_val_if_fail (input_bytes != NULL, NULL);
	g_return_val_if_fail (from_encoding != NULL, NULL);
	g_return_val_if_fail (to_encoding != NULL, NULL);
	g_return_val_if_fail (error == NULL || *error == NULL, NULL);

	converter = gfls_encoding_converter_new ();
	gfls_encoding_converter_set_allow_invalid_bytes (converter, allow_invalid_bytes);

	builder = gfls_validated_string_builder_new ();
	gfls_encoding_converter_set_callback (converter, converter_cb, builder);

	if (!gfls_encoding_converter_open (converter,
					   gfls_encoding_get_charset (from_encoding),
					   gfls_encoding_get_charset (to_encoding),
					   error))
	{
		g_object_unref (converter);
		gfls_validated_string_builder_free (builder);
		return NULL;
	}

	if (!gfls_encoding_converter_feed (converter,
					   g_bytes_get_data (input_bytes, NULL),
					   g_bytes_get_size (input_bytes),
					   error))
	{
		g_object_unref (converter);
		gfls_validated_string_builder_free (builder);
		return NULL;
	}

	if (!gfls_encoding_converter_finish_feeding (converter, error))
	{
		g_object_unref (converter);
		gfls_validated_string_builder_free (builder);
		return NULL;
	}

	if (lossy_conversion != NULL)
	{
		*lossy_conversion = gfls_encoding_converter_get_lossy_conversion (converter);
	}

	g_object_unref (converter);

	gfls_validated_string_builder_simplify (builder);
	return gfls_validated_string_builder_free_to_validated_string (builder);
}

/**
 * gfls_encoding_try_convert:
 * @input_bytes: a #GBytes.
 * @to_codeset: destination codeset.
 * @from_codeset: source codeset.
 *
 * Tries a conversion on @input_bytes, discarding the output.
 *
 * @from_codeset and @to_codeset must be compatible with iconv, see
 * gfls_iconv_open().
 *
 * If @input_bytes ends with an incomplete multi-byte character, that part is
 * ignored. So @input_bytes can be for example the first chunk of a file when
 * loading it.
 *
 * Returns: %TRUE if and only if @input_bytes can be converted without errors,
 *   without invalid characters and without fallback characters.
 * Since: 0.4
 */
gboolean
gfls_encoding_try_convert (GBytes      *input_bytes,
			   const gchar *to_codeset,
			   const gchar *from_codeset)
{
	GflsIconv *conv;
	const gchar *input_buffer;
	gsize input_buffer_size = 0;
	gchar *input_buffer_pos;
	gsize input_buffer_n_bytes_left;
	GflsIconvResult conv_result;
	gboolean success = FALSE;

	g_return_val_if_fail (input_bytes != NULL, FALSE);
	g_return_val_if_fail (to_codeset != NULL, FALSE);
	g_return_val_if_fail (from_codeset != NULL, FALSE);

	conv = gfls_iconv_new ();

	if (!gfls_iconv_open (conv, to_codeset, from_codeset, NULL))
	{
		success = FALSE;
		goto out;
	}

	input_buffer = g_bytes_get_data (input_bytes, &input_buffer_size);

	input_buffer_pos = (gchar *) input_buffer;
	input_buffer_n_bytes_left = input_buffer_size;

	conv_result = gfls_iconv_feed_discard_output (conv,
						      &input_buffer_pos, &input_buffer_n_bytes_left,
						      NULL);

	switch (conv_result)
	{
		case GFLS_ICONV_RESULT_OK:
		case GFLS_ICONV_RESULT_INCOMPLETE_INPUT:
			success = TRUE;
			break;

		case GFLS_ICONV_RESULT_ERROR:
		case GFLS_ICONV_RESULT_ILLEGAL_SEQUENCE:
		case GFLS_ICONV_RESULT_OUTPUT_BUFFER_FULL:
		case GFLS_ICONV_RESULT_LOSSY_CONVERSION:
		default:
			success = FALSE;
			break;
	}

	/* TODO: call gfls_iconv_feed_discard_output() with @inbuf and
	 * @inbytes_left set to NULL. (But testing it completely is more
	 * difficult).
	 */

out:
	gfls_iconv_free (conv);
	return success;
}
