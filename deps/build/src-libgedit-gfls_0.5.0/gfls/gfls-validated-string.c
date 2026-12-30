/* SPDX-FileCopyrightText: 2026 - Sébastien Wilmet
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "gfls-validated-string.h"

/**
 * SECTION:gfls-validated-string
 * @Title: GflsValidatedString
 * @Short_description: A string after a pass of validation
 *
 * A string after a pass (or several passes) of validation.
 *
 * The use-case for #GflsValidatedString is when you have raw data that must be
 * validated before being used elsewhere (for example, to insert it into a
 * #GtkTextBuffer). The initially invalid regions in the data have been made
 * valid and are marked as such by having separate #GflsValidatedStringChunk's.
 * See gfls_validated_string_chunk_get_valid().
 *
 * Each chunk is also nul-terminated.
 */

/* API design:
 *
 * Each chunk is nul-terminated because of this requirement for
 * libgedit-gtksourceview:
 *
 * When calling gtk_text_buffer_insert() or a variant of it (with GTK 3 at
 * least), the UTF-8 string needs to be nul-terminated, for PyGObject
 * support. To avoid a crash when sending the GtkTextBuffer::insert-text
 * signal to Python code.
 * https://gitlab.gnome.org/GNOME/pygobject/-/work_items/68
 * "Signal marshalling of string + length (GtkTextBuffer::insert-text)"
 *
 * In all cases, it's nicer to have nul-termination. If the GBytes is valid
 * UTF-8, it can also be treated as a C string.
 */

struct _GflsValidatedStringPrivate
{
	GflsValidatedStringChunk **chunks;
};

G_DEFINE_TYPE_WITH_PRIVATE (GflsValidatedString, gfls_validated_string, G_TYPE_OBJECT)

static void
gfls_validated_string_finalize (GObject *object)
{
	GflsValidatedString *validated_string = GFLS_VALIDATED_STRING (object);

	if (validated_string->priv->chunks != NULL)
	{
		gint i;

		for (i = 0; validated_string->priv->chunks[i] != NULL; i++)
		{
			GflsValidatedStringChunk *cur_chunk = validated_string->priv->chunks[i];

			gfls_validated_string_chunk_unref (cur_chunk);
		}

		g_free (validated_string->priv->chunks);
	}

	G_OBJECT_CLASS (gfls_validated_string_parent_class)->finalize (object);
}

static void
gfls_validated_string_class_init (GflsValidatedStringClass *klass)
{
	GObjectClass *object_class = G_OBJECT_CLASS (klass);

	object_class->finalize = gfls_validated_string_finalize;
}

static void
gfls_validated_string_init (GflsValidatedString *validated_string)
{
	validated_string->priv = gfls_validated_string_get_instance_private (validated_string);
}

GflsValidatedString *
_gfls_validated_string_new (GflsValidatedStringChunk **chunks)
{
	GflsValidatedString *validated_string;

	validated_string = g_object_new (GFLS_TYPE_VALIDATED_STRING, NULL);
	validated_string->priv->chunks = chunks;

	return validated_string;
}

/**
 * gfls_validated_string_get_chunks:
 * @validated_string: a #GflsValidatedString.
 *
 * Returns: (nullable) (transfer none) (array zero-terminated=1): the chunks.
 * Since: 0.5
 */
GflsValidatedStringChunk **
gfls_validated_string_get_chunks (GflsValidatedString *validated_string)
{
	g_return_val_if_fail (GFLS_IS_VALIDATED_STRING (validated_string), NULL);
	return validated_string->priv->chunks;
}
