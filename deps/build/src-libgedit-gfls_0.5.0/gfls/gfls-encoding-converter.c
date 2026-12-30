/* SPDX-FileCopyrightText: 2026 - Sébastien Wilmet <swilmet@gnome.org>
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "gfls-config.h"
#include "gfls-encoding-converter.h"
#include <glib/gi18n-lib.h>
#include "gfls-iconv.h"

/**
 * SECTION:gfls-encoding-converter
 * @Title: GflsEncodingConverter
 * @Short_description: Character encoding converter
 *
 * A utility class to convert from one character encoding to another.
 *
 * A #GflsEncodingConverter object can be used only for one conversion. Call the
 * functions in this order:
 * - gfls_encoding_converter_new()
 * - gfls_encoding_converter_set_allow_invalid_bytes()
 * - gfls_encoding_converter_set_callback() to get the output.
 * - gfls_encoding_converter_open()
 * - gfls_encoding_converter_feed(), several times if streaming is desired.
 * - gfls_encoding_converter_finish_feeding()
 * - Finally gfls_encoding_converter_get_lossy_conversion() can be called to
 *   know more about how the conversion was performed.
 */

/* 8 KiB */
#define OUTPUT_BUFFER_SIZE (8192)

typedef struct
{
	/* Points to the beginning of the buffer data. */
	guint8 *data;

	/* Points to the current position in @data. */
	guint8 *position;

	/* The total size of the memory allocation of @data. */
	gsize size;

	/* Whether @data needs to be freed. */
	guint free_data : 1;
} InputBuffer;

typedef struct
{
	/* Points to the beginning of the buffer data. */
	guint8 *data;

	/* Points to the current position in @data. */
	guint8 *position;

	/* The total size of the memory allocation of @data.
	 * It must be possible to nul-terminate @data.
	 */
	gsize size;
} OutputBuffer;

struct _GflsEncodingConverterPrivate
{
	GflsIconv *conv;

	GflsEncodingConverterCallback callback;
	gpointer callback_data;

	GBytes *incomplete_input_bytes;

	guint allow_invalid_bytes : 1;
	guint lossy_conversion : 1;
};

G_DEFINE_TYPE_WITH_PRIVATE (GflsEncodingConverter, gfls_encoding_converter, G_TYPE_OBJECT)

static InputBuffer *
input_buffer_new_static (const guint8 *data,
			 gsize         size)
{
	InputBuffer *input_buffer;

	input_buffer = g_new0 (InputBuffer, 1);

	input_buffer->data = (guint8 *) data;
	input_buffer->position = (guint8 *) data;
	input_buffer->size = size;
	input_buffer->free_data = FALSE;

	return input_buffer;
}

static InputBuffer *
input_buffer_new_full (GflsEncodingConverter *converter,
		       const guint8          *new_data,
		       gsize                  new_data_size)
{
	const guint8 *previous_data = NULL;
	gsize previous_data_size = 0;
	InputBuffer *input_buffer;
	gsize total_size;

	if (converter->priv->incomplete_input_bytes != NULL)
	{
		previous_data = g_bytes_get_data (converter->priv->incomplete_input_bytes,
						  &previous_data_size);
	}

	if (previous_data_size == 0)
	{
		g_bytes_unref (converter->priv->incomplete_input_bytes);
		converter->priv->incomplete_input_bytes = NULL;

		return input_buffer_new_static (new_data, new_data_size);
	}

	input_buffer = g_new0 (InputBuffer, 1);

	total_size = previous_data_size + new_data_size;

	input_buffer->data = g_malloc (total_size);

	/* Concatenation */
	memcpy (input_buffer->data,
		previous_data,
		previous_data_size);

	memcpy (input_buffer->data + previous_data_size,
		new_data,
		new_data_size);

	input_buffer->position = input_buffer->data;
	input_buffer->size = total_size;
	input_buffer->free_data = TRUE;

	g_bytes_unref (converter->priv->incomplete_input_bytes);
	converter->priv->incomplete_input_bytes = NULL;

	return input_buffer;
}

static void
input_buffer_free (InputBuffer *input_buffer)
{
	if (input_buffer != NULL)
	{
		if (input_buffer->free_data)
		{
			g_free (input_buffer->data);
		}

		g_free (input_buffer);
	}
}

static gsize
input_buffer_get_n_bytes_left (InputBuffer *input_buffer)
{
	gsize n_bytes_consumed;

	n_bytes_consumed = input_buffer->position - input_buffer->data;
	return input_buffer->size - n_bytes_consumed;
}

static OutputBuffer *
output_buffer_new (void)
{
	OutputBuffer *output_buffer;

	output_buffer = g_new0 (OutputBuffer, 1);

	output_buffer->data = g_malloc (OUTPUT_BUFFER_SIZE);
	output_buffer->position = output_buffer->data;
	output_buffer->size = OUTPUT_BUFFER_SIZE;

	return output_buffer;
}

static void
output_buffer_free (OutputBuffer *output_buffer)
{
	if (output_buffer != NULL)
	{
		g_free (output_buffer->data);
		g_free (output_buffer);
	}
}

static GBytes *
output_buffer_free_to_bytes (OutputBuffer *output_buffer)
{
	gsize n_bytes_written;
	GBytes *bytes;

	n_bytes_written = output_buffer->position - output_buffer->data;

	if (n_bytes_written == 0)
	{
		output_buffer_free (output_buffer);
		return NULL;
	}

	/* Nul-terminate the buffer. */
	output_buffer->position[0] = '\0';

	/* Re-alloc at the right size to not consume more memory than necessary. */
	output_buffer->data = g_realloc (output_buffer->data,
					 n_bytes_written + 1);

	bytes = g_bytes_new_take (output_buffer->data, n_bytes_written);

	g_free (output_buffer);
	return bytes;
}

/* Does *not* include the terminating nullable byte. */
static gsize
output_buffer_get_n_bytes_left (OutputBuffer *output_buffer)
{
	gsize n_bytes_written;

	n_bytes_written = output_buffer->position - output_buffer->data;
	return output_buffer->size - n_bytes_written - 1;
}

static GflsIconvResult
my_iconv_feed (GflsIconv     *conv,
	       InputBuffer   *input_buffer,
	       OutputBuffer  *output_buffer,
	       GError       **error)
{
	gchar *input_buffer_pos;
	gsize input_buffer_n_bytes_left;
	gchar *output_buffer_pos;
	gsize output_buffer_n_bytes_left;
	GflsIconvResult result;

	input_buffer_pos = (gchar *) input_buffer->position;
	input_buffer_n_bytes_left = input_buffer_get_n_bytes_left (input_buffer);

	output_buffer_pos = (gchar *) output_buffer->position;
	output_buffer_n_bytes_left = output_buffer_get_n_bytes_left (output_buffer);

	result = gfls_iconv_feed (conv,
				  &input_buffer_pos, &input_buffer_n_bytes_left,
				  &output_buffer_pos, &output_buffer_n_bytes_left,
				  error);

	input_buffer->position = (guint8 *) input_buffer_pos;
	output_buffer->position = (guint8 *) output_buffer_pos;

	return result;
}

static GflsIconvResult
my_iconv_finish_feeding (GflsIconv     *conv,
			 OutputBuffer  *output_buffer,
			 GError       **error)
{
	gchar *output_buffer_pos;
	gsize output_buffer_n_bytes_left;
	GflsIconvResult result;

	output_buffer_pos = (gchar *) output_buffer->position;
	output_buffer_n_bytes_left = output_buffer_get_n_bytes_left (output_buffer);

	result = gfls_iconv_feed (conv,
				  NULL, NULL,
				  &output_buffer_pos, &output_buffer_n_bytes_left,
				  error);

	output_buffer->position = (guint8 *) output_buffer_pos;

	return result;
}

static void
send_output (GflsEncodingConverter *converter,
	     GBytes                *bytes,
	     gboolean               is_valid)
{
	if (converter->priv->callback != NULL &&
	    bytes != NULL)
	{
		converter->priv->callback (bytes,
					   is_valid,
					   converter->priv->callback_data);
	}
}

/* @output_buffer: (transfer full) */
static void
send_successfully_converted_output (GflsEncodingConverter *converter,
				    OutputBuffer          *output_buffer)
{
	GBytes *output_bytes;

	output_bytes = output_buffer_free_to_bytes (output_buffer);
	send_output (converter, output_bytes, TRUE);
	g_bytes_unref (output_bytes);
}

static void
set_invalid_byte_error (GError **error)
{
	g_set_error_literal (error,
			     G_CONVERT_ERROR,
			     G_CONVERT_ERROR_ILLEGAL_SEQUENCE,
			     _("An invalid byte has been encountered during character set conversion."));
}

static void
gfls_encoding_converter_finalize (GObject *object)
{
	GflsEncodingConverter *converter = GFLS_ENCODING_CONVERTER (object);

	gfls_iconv_free (converter->priv->conv);
	g_bytes_unref (converter->priv->incomplete_input_bytes);

	G_OBJECT_CLASS (gfls_encoding_converter_parent_class)->finalize (object);
}

static void
gfls_encoding_converter_class_init (GflsEncodingConverterClass *klass)
{
	GObjectClass *object_class = G_OBJECT_CLASS (klass);

	object_class->finalize = gfls_encoding_converter_finalize;
}

static void
gfls_encoding_converter_init (GflsEncodingConverter *converter)
{
	converter->priv = gfls_encoding_converter_get_instance_private (converter);

	converter->priv->conv = gfls_iconv_new ();
	converter->priv->allow_invalid_bytes = TRUE;
}

/**
 * gfls_encoding_converter_new:
 *
 * Returns: (transfer full): a new #GflsEncodingConverter.
 * Since: 0.5
 */
GflsEncodingConverter *
gfls_encoding_converter_new (void)
{
	return g_object_new (GFLS_TYPE_ENCODING_CONVERTER, NULL);
}

/**
 * gfls_encoding_converter_get_allow_invalid_bytes:
 * @converter: a #GflsEncodingConverter.
 *
 * Returns: whether invalid bytes are allowed during the conversion.
 * Since: 0.5
 */
gboolean
gfls_encoding_converter_get_allow_invalid_bytes (GflsEncodingConverter *converter)
{
	g_return_val_if_fail (GFLS_IS_ENCODING_CONVERTER (converter), TRUE);
	return converter->priv->allow_invalid_bytes;
}

/**
 * gfls_encoding_converter_set_allow_invalid_bytes:
 * @converter: a #GflsEncodingConverter.
 * @allow_invalid_bytes: whether to allow invalid bytes.
 *
 * Sets whether to allow invalid bytes during the conversion.
 *
 * Since: 0.5
 */
void
gfls_encoding_converter_set_allow_invalid_bytes (GflsEncodingConverter *converter,
						 gboolean               allow_invalid_bytes)
{
	g_return_if_fail (GFLS_IS_ENCODING_CONVERTER (converter));
	converter->priv->allow_invalid_bytes = allow_invalid_bytes != FALSE;
}

/**
 * gfls_encoding_converter_set_callback: (skip)
 * @converter: a #GflsEncodingConverter.
 * @callback: function to call back to provide the output.
 * @user_data: user data to pass to @callback.
 *
 * Sets the #GflsEncodingConverterCallback.
 *
 * Since: 0.5
 */
void
gfls_encoding_converter_set_callback (GflsEncodingConverter         *converter,
				      GflsEncodingConverterCallback  callback,
				      gpointer                       user_data)
{
	g_return_if_fail (GFLS_IS_ENCODING_CONVERTER (converter));

	converter->priv->callback = callback;
	converter->priv->callback_data = user_data;
}

/**
 * gfls_encoding_converter_open:
 * @converter: a #GflsEncodingConverter.
 * @from_charset: source charset.
 * @to_charset: destination charset.
 * @error: location to a #GError, or %NULL to ignore errors.
 *
 * Similar to gfls_iconv_open().
 *
 * Returns: %TRUE on success, %FALSE on error.
 * Since: 0.5
 */
gboolean
gfls_encoding_converter_open (GflsEncodingConverter  *converter,
			      const gchar            *from_charset,
			      const gchar            *to_charset,
			      GError                **error)
{
	g_return_val_if_fail (GFLS_IS_ENCODING_CONVERTER (converter), FALSE);
	g_return_val_if_fail (from_charset != NULL, FALSE);
	g_return_val_if_fail (to_charset != NULL, FALSE);
	g_return_val_if_fail (error == NULL || *error == NULL, FALSE);

	return gfls_iconv_open (converter->priv->conv,
				to_charset,
				from_charset,
				error);
}

/**
 * gfls_encoding_converter_feed:
 * @converter: a #GflsEncodingConverter.
 * @data: input bytes.
 * @n_bytes: the number of input bytes.
 * @error: location to a #GError, or %NULL to ignore errors.
 *
 * Feeds some input bytes to the @converter.
 *
 * Can be called several times (useful for streaming scenarios).
 *
 * The output is sent with the #GflsEncodingConverterCallback.
 *
 * Returns: %TRUE on success, %FALSE on error.
 * Since: 0.5
 */
gboolean
gfls_encoding_converter_feed (GflsEncodingConverter  *converter,
			      const guint8           *data,
			      gsize                   n_bytes,
			      GError                **error)
{
	InputBuffer *input_buffer;
	gboolean success = TRUE;

	g_return_val_if_fail (GFLS_IS_ENCODING_CONVERTER (converter), FALSE);
	g_return_val_if_fail (data != NULL, FALSE);
	g_return_val_if_fail (n_bytes > 0, FALSE);
	g_return_val_if_fail (error == NULL || *error == NULL, FALSE);

	input_buffer = input_buffer_new_full (converter, data, n_bytes);

	while (input_buffer_get_n_bytes_left (input_buffer) > 0)
	{
		OutputBuffer *output_buffer;
		GflsIconvResult result;

		output_buffer = output_buffer_new ();

		result = my_iconv_feed (converter->priv->conv,
					input_buffer,
					output_buffer,
					error);

		if (result == GFLS_ICONV_RESULT_OK)
		{
			send_successfully_converted_output (converter, output_buffer);
			output_buffer = NULL;
		}
		else if (result == GFLS_ICONV_RESULT_ERROR)
		{
			output_buffer_free (output_buffer);
			success = FALSE;
			break;
		}
		else if (result == GFLS_ICONV_RESULT_ILLEGAL_SEQUENCE)
		{
			guint8 invalid_data[2];
			GBytes *invalid_bytes;

			if (!converter->priv->allow_invalid_bytes)
			{
				set_invalid_byte_error (error);
				output_buffer_free (output_buffer);
				success = FALSE;
				break;
			}

			send_successfully_converted_output (converter, output_buffer);
			output_buffer = NULL;

			invalid_data[0] = input_buffer->position[0];
			invalid_data[1] = '\0';
			invalid_bytes = g_bytes_new (invalid_data, 1);
			send_output (converter, invalid_bytes, FALSE);
			g_bytes_unref (invalid_bytes);

			input_buffer->position++;

			/* The loop continues for the remaining input. */
		}
		else if (result == GFLS_ICONV_RESULT_INCOMPLETE_INPUT)
		{
			gsize incomplete_input_size;
			guint8 *incomplete_input_data;

			send_successfully_converted_output (converter, output_buffer);
			output_buffer = NULL;

			incomplete_input_size = input_buffer_get_n_bytes_left (input_buffer);
			incomplete_input_data = g_malloc (incomplete_input_size + 1);

			memcpy (incomplete_input_data,
				input_buffer->position,
				incomplete_input_size);

			/* Nul-terminate the GBytes, to be able to send it as-is
			 * later on if needed.
			 */
			incomplete_input_data[incomplete_input_size] = '\0';

			g_bytes_unref (converter->priv->incomplete_input_bytes);
			converter->priv->incomplete_input_bytes = g_bytes_new_take (incomplete_input_data,
										    incomplete_input_size);
			break;
		}
		else if (result == GFLS_ICONV_RESULT_OUTPUT_BUFFER_FULL)
		{
			send_successfully_converted_output (converter, output_buffer);
			output_buffer = NULL;

			/* The loop continues with a new output buffer. */
		}
		else if (result == GFLS_ICONV_RESULT_LOSSY_CONVERSION)
		{
			send_successfully_converted_output (converter, output_buffer);
			output_buffer = NULL;

			converter->priv->lossy_conversion = TRUE;
		}
	}

	input_buffer_free (input_buffer);
	return success;
}

/**
 * gfls_encoding_converter_finish_feeding:
 * @converter: a #GflsEncodingConverter.
 * @error: location to a #GError, or %NULL to ignore errors.
 *
 * Finishes the input feeding.
 *
 * Note that the #GflsEncodingConverterCallback can be called by this function
 * too.
 *
 * Returns: %TRUE on success, %FALSE on error.
 * Since: 0.5
 */
gboolean
gfls_encoding_converter_finish_feeding (GflsEncodingConverter  *converter,
					GError                **error)
{
	OutputBuffer *output_buffer;
	GflsIconvResult result;
	gboolean success = TRUE;

	g_return_val_if_fail (GFLS_IS_ENCODING_CONVERTER (converter), FALSE);
	g_return_val_if_fail (error == NULL || *error == NULL, FALSE);

	if (converter->priv->incomplete_input_bytes != NULL)
	{
		if (!converter->priv->allow_invalid_bytes)
		{
			set_invalid_byte_error (error);
			return FALSE;
		}

		send_output (converter,
			     converter->priv->incomplete_input_bytes,
			     FALSE);

		g_bytes_unref (converter->priv->incomplete_input_bytes);
		converter->priv->incomplete_input_bytes = NULL;
	}

	output_buffer = output_buffer_new ();

	result = my_iconv_finish_feeding (converter->priv->conv,
					  output_buffer,
					  error);

	if (result == GFLS_ICONV_RESULT_OK)
	{
		send_successfully_converted_output (converter, output_buffer);
		output_buffer = NULL;
	}
	else if (result == GFLS_ICONV_RESULT_ERROR)
	{
		success = FALSE;
	}
	else if (result == GFLS_ICONV_RESULT_ILLEGAL_SEQUENCE ||
		 result == GFLS_ICONV_RESULT_INCOMPLETE_INPUT ||
		 result == GFLS_ICONV_RESULT_OUTPUT_BUFFER_FULL)
	{
		g_warn_if_reached ();
		success = FALSE;
	}
	else if (result == GFLS_ICONV_RESULT_LOSSY_CONVERSION)
	{
		send_successfully_converted_output (converter, output_buffer);
		output_buffer = NULL;

		converter->priv->lossy_conversion = TRUE;
	}

	output_buffer_free (output_buffer);

	if (success)
	{
		success = gfls_iconv_close (converter->priv->conv, error);
	}

	return success;
}

/**
 * gfls_encoding_converter_get_lossy_conversion:
 * @converter: a #GflsEncodingConverter.
 *
 * Returns: whether %GFLS_ICONV_RESULT_LOSSY_CONVERSION was encountered.
 * Since: 0.5
 */
gboolean
gfls_encoding_converter_get_lossy_conversion (GflsEncodingConverter *converter)
{
	g_return_val_if_fail (GFLS_IS_ENCODING_CONVERTER (converter), FALSE);
	return converter->priv->lossy_conversion;
}
