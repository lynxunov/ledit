/* SPDX-FileCopyrightText: 2026 - Sébastien Wilmet
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "gfls-utf8-auto-converter.h"
#include "gfls-encoding.h"

/**
 * SECTION:gfls-utf8-auto-converter
 * @Title: GflsUtf8AutoConverter
 * @Short_description: Encoding auto-detection and conversion to UTF-8
 *
 * Work-in-progress.
 */

struct _GflsUtf8AutoConverter
{
	GBytes *input_bytes;
	GSList *candidate_encodings;
	guint allow_invalid_bytes : 1;
};

/**
 * gfls_utf8_auto_converter_new: (skip)
 * @input_bytes: the input data.
 * @candidate_encodings: (element-type GflsEncoding): a list of #GflsEncoding's.
 * @allow_invalid_bytes: whether to allow invalid bytes during the conversion.
 *
 * Returns: (transfer full): a new #GflsUtf8AutoConverter.
 * Since: 0.5
 */
GflsUtf8AutoConverter *
gfls_utf8_auto_converter_new (GBytes   *input_bytes,
			      GSList   *candidate_encodings,
			      gboolean  allow_invalid_bytes)
{
	GflsUtf8AutoConverter *auto_converter;

	g_return_val_if_fail (input_bytes != NULL, NULL);

	auto_converter = g_new0 (GflsUtf8AutoConverter, 1);

	auto_converter->input_bytes = g_bytes_ref (input_bytes);

	auto_converter->candidate_encodings = g_slist_copy_deep (candidate_encodings,
								 gfls_encoding_copy_func,
								 NULL);

	auto_converter->allow_invalid_bytes = allow_invalid_bytes != FALSE;

	return auto_converter;
}

/**
 * gfls_utf8_auto_converter_free:
 * @auto_converter: (nullable): a #GflsUtf8AutoConverter.
 *
 * Frees @auto_converter.
 *
 * Since: 0.5
 */
void
gfls_utf8_auto_converter_free (GflsUtf8AutoConverter *auto_converter)
{
	if (auto_converter == NULL)
	{
		return;
	}

	g_bytes_unref (auto_converter->input_bytes);
	g_slist_free_full (auto_converter->candidate_encodings, (GDestroyNotify) gfls_encoding_free);
	g_free (auto_converter);
}

/**
 * gfls_utf8_auto_converter_get_validated_string:
 * @auto_converter: a #GflsUtf8AutoConverter.
 *
 * Returns the converted data.
 *
 * %NULL can be returned if invalid bytes are disallowed.
 *
 * Returns: (transfer none) (nullable): the converted data.
 * Since: 0.5
 */
GflsValidatedString *
gfls_utf8_auto_converter_get_validated_string (GflsUtf8AutoConverter *auto_converter)
{
	g_return_val_if_fail (auto_converter != NULL, NULL);
	/* TODO */
	return NULL;
}

/**
 * gfls_utf8_auto_converter_get_chosen_encoding:
 * @auto_converter: a #GflsUtf8AutoConverter.
 *
 * Returns the auto-detected #GflsEncoding.
 *
 * %NULL can be returned if invalid bytes are disallowed.
 *
 * Returns: (transfer none) (nullable): the auto-detected #GflsEncoding.
 * Since: 0.5
 */
const GflsEncoding *
gfls_utf8_auto_converter_get_chosen_encoding (GflsUtf8AutoConverter *auto_converter)
{
	g_return_val_if_fail (auto_converter != NULL, NULL);
	/* TODO */
	return NULL;
}

/**
 * gfls_utf8_auto_converter_get_lossy_conversion:
 * @auto_converter: a #GflsUtf8AutoConverter.
 *
 * Returns whether the conversion was lossy for the result as returned by
 * gfls_utf8_auto_converter_get_validated_string().
 *
 * Returns: whether %GFLS_ICONV_RESULT_LOSSY_CONVERSION was encountered.
 * Since: 0.5
 */
gboolean
gfls_utf8_auto_converter_get_lossy_conversion (GflsUtf8AutoConverter *auto_converter)
{
	g_return_val_if_fail (auto_converter != NULL, FALSE);
	/* TODO */
	return FALSE;
}
