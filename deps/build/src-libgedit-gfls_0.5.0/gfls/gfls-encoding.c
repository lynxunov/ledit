/* SPDX-FileCopyrightText: 2002-2005 - Paolo Maggi
 * SPDX-FileCopyrightText: 2014-2026 - Sébastien Wilmet <swilmet@gnome.org>
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "gfls-config.h"
#include "gfls-encoding.h"
#include <glib/gi18n-lib.h>

/**
 * SECTION:gfls-encoding
 * @Title: GflsEncoding
 * @Short_description: Character encoding
 *
 * The #GflsEncoding boxed type represents a character encoding.
 *
 * Note that the text in GTK widgets is always encoded in UTF-8.
 */

/* API design:
 *
 * Why not using a simple string to store a charset? With for example a
 * GflsEncodingTable singleton to retrieve the information from the table.
 * An API like that would have some ugliness:
 * - To compare charsets, g_ascii_strcasecmp() must be used. GflsEncoding hides
 *   that with gfls_encoding_equals().
 * - The result of `iconv --list` contains duplicates, for example "UTF8" and
 *   "UTF-8". Since UTF-8 is an important case, GflsEncoding has special cases
 *   and special functions for it: gfls_encoding_new_utf8() and
 *   gfls_encoding_is_utf8().
 *
 * An earlier implementation of this class (the first implementation of
 * GtkSourceEncoding, which in turn came from gedit) didn't support other
 * charsets than those listed in the table (plus UTF-8 and the locale encoding).
 * gtk_source_encoding_get_from_charset() returned NULL in case the charset was
 * not found. The problem is that the table is not complete, it just contains
 * common encodings. For GtkSourceEncoding and the implementation of
 * GtkSourceFileLoader, this was not a problem: the file loader tried each
 * candidate encoding one by one. But it would be desirable to use an external
 * library like uchardet to determine the encoding. uchardet returns an
 * iconv-compatible charset, as a string, which is not guaranteed to be in the
 * table. So the charset passed to gfls_encoding_new() is copied as-is, to not
 * loose any information from uchardet. If the table contains that charset,
 * fine, we also have a name like "Unicode"; otherwise it's not a problem, we
 * have a GflsEncoding encapsulating the charset.
 *
 * It's a boxed type, not a GObject. Because signals are not needed, so a boxed
 * type is lighter. gfls_encoding_get_all() creates a lot of GflsEncoding's. It
 * would be slightly more convenient to have ref counting, but GflsEncoding can
 * be seen as a string: instead of g_strdup() / g_free(), it's
 * gfls_encoding_copy() / gfls_encoding_free().
 */

struct _GflsEncoding
{
	/* Must never be NULL. */
	gchar *charset;

	/* The name stored here must already be translated.
	 * NULL if unknown.
	 */
	gchar *translated_name;
};

typedef struct _EncodingData EncodingData;
struct _EncodingData
{
	const gchar *charset;

	/* The name stored here is not yet translated and must be translated. */
	const gchar *name_to_translate;
};

#define UTF8_CANONICAL_FORM "UTF-8"

G_DEFINE_BOXED_TYPE (GflsEncoding, gfls_encoding,
		     gfls_encoding_copy,
		     gfls_encoding_free)

/* This table should not contain duplicates: iconv supports for example "utf8",
 * "UTF8", "utf-8" and "UTF-8", they are equivalent (as far as I've tested) but
 * the table contains only "UTF-8". As a result, a function like
 * gfls_encoding_get_all() doesn't return duplicates, which is important
 * to not try several times the same encoding when loading a file, or to not
 * show duplicated encodings in a GtkComboBox when choosing manually an
 * encoding.
 *
 * The original version of this table comes from profterm.
 * SPDX-FileCopyrightText: 2002 - Red Hat, Inc.
 */
static const EncodingData encodings_table[] =
{
	/* UTF-8 first, so that it's the first encoding returned by
	 * gfls_encoding_get_all().
	 */
	{ UTF8_CANONICAL_FORM, N_("Unicode") },

	{ "ISO-8859-1", N_("Western") },
	{ "ISO-8859-2", N_("Central European") },
	{ "ISO-8859-3", N_("South European") },
	{ "ISO-8859-4", N_("Baltic") },
	{ "ISO-8859-5", N_("Cyrillic") },
	{ "ISO-8859-6", N_("Arabic") },
	{ "ISO-8859-7", N_("Greek") },
	{ "ISO-8859-8", N_("Hebrew Visual") },
	{ "ISO-8859-9", N_("Turkish") },
	{ "ISO-8859-10", N_("Nordic") },
	{ "ISO-8859-13", N_("Baltic") },
	{ "ISO-8859-14", N_("Celtic") },
	{ "ISO-8859-15", N_("Western") },
	{ "ISO-8859-16", N_("Romanian") },

	{ "UTF-7", N_("Unicode") },
	{ "UTF-16", N_("Unicode") },
	{ "UTF-16BE", N_("Unicode") },
	{ "UTF-16LE", N_("Unicode") },
	{ "UTF-32", N_("Unicode") },
	{ "UCS-2", N_("Unicode") },
	{ "UCS-4", N_("Unicode") },

	{ "ARMSCII-8", N_("Armenian") },
	{ "BIG5", N_("Chinese Traditional") },
	{ "BIG5-HKSCS", N_("Chinese Traditional") },
	{ "CP866", N_("Cyrillic/Russian") },

	{ "EUC-JP", N_("Japanese") },
	{ "EUC-JP-MS", N_("Japanese") },
	{ "CP932", N_("Japanese") },

	{ "EUC-KR", N_("Korean") },
	{ "EUC-TW", N_("Chinese Traditional") },

	{ "GB18030", N_("Chinese Simplified") },
	{ "GB2312", N_("Chinese Simplified") },
	{ "GBK", N_("Chinese Simplified") },
	{ "GEORGIAN-ACADEMY", N_("Georgian") }, /* FIXME GEOSTD8 ? */

	{ "IBM850", N_("Western") },
	{ "IBM852", N_("Central European") },
	{ "IBM855", N_("Cyrillic") },
	{ "IBM857", N_("Turkish") },
	{ "IBM862", N_("Hebrew") },
	{ "IBM864", N_("Arabic") },

	{ "ISO-2022-JP", N_("Japanese") },
	{ "ISO-2022-KR", N_("Korean") },
	{ "ISO-IR-111", N_("Cyrillic") },
	{ "JOHAB", N_("Korean") },
	{ "KOI8R", N_("Cyrillic") },
	{ "KOI8-R", N_("Cyrillic") },
	{ "KOI8U", N_("Cyrillic/Ukrainian") },

	{ "SHIFT_JIS", N_("Japanese") },
	{ "TCVN", N_("Vietnamese") },
	{ "TIS-620", N_("Thai") },
	{ "UHC", N_("Korean") },
	{ "VISCII", N_("Vietnamese") },

	{ "WINDOWS-1250", N_("Central European") },
	{ "WINDOWS-1251", N_("Cyrillic") },
	{ "WINDOWS-1252", N_("Western") },
	{ "WINDOWS-1253", N_("Greek") },
	{ "WINDOWS-1254", N_("Turkish") },
	{ "WINDOWS-1255", N_("Hebrew") },
	{ "WINDOWS-1256", N_("Arabic") },
	{ "WINDOWS-1257", N_("Baltic") },
	{ "WINDOWS-1258", N_("Vietnamese") }
};

static GflsEncoding *
_gfls_encoding_new_full (const gchar *charset,
			 const gchar *translated_name)
{
	GflsEncoding *enc;

	g_assert (charset != NULL);

	enc = g_new (GflsEncoding, 1);
	enc->charset = g_strdup (charset);
	enc->translated_name = g_strdup (translated_name);

	return enc;
}

/**
 * gfls_encoding_copy:
 * @enc: a #GflsEncoding.
 *
 * Returns: (transfer full): a copy of @enc.
 * Since: 0.5
 */
GflsEncoding *
gfls_encoding_copy (const GflsEncoding *enc)
{
	g_return_val_if_fail (enc != NULL, NULL);

	return _gfls_encoding_new_full (enc->charset,
					enc->translated_name);
}

/**
 * gfls_encoding_copy_func:
 * @src: a #GflsEncoding.
 * @data: Additional data (ignored).
 *
 * A #GCopyFunc provided for convenience. It does the same as
 * gfls_encoding_copy(). It is useful for example for g_slist_copy_deep().
 *
 * Returns: a copy of @src.
 * Since: 0.5
 */
gpointer
gfls_encoding_copy_func (gconstpointer src,
			 gpointer      data)
{
	return gfls_encoding_copy (src);
}

/**
 * gfls_encoding_free:
 * @enc: (nullable): a #GflsEncoding, or %NULL.
 *
 * Since: 0.5
 */
void
gfls_encoding_free (GflsEncoding *enc)
{
	if (enc != NULL)
	{
		g_free (enc->charset);
		g_free (enc->translated_name);
		g_free (enc);
	}
}

static gboolean
charset_is_utf8 (const gchar *charset)
{
	return (g_ascii_strcasecmp (charset, "UTF-8") == 0 ||
		g_ascii_strcasecmp (charset, "UTF8") == 0);
}

static gboolean
charset_equals (const gchar *charset1,
		const gchar *charset2)
{
	if (charset_is_utf8 (charset1) &&
	    charset_is_utf8 (charset2))
	{
		return TRUE;
	}

	return g_ascii_strcasecmp (charset1, charset2) == 0;
}

static const gchar *
get_locale_charset (void)
{
	const gchar *locale_charset;

	if (g_get_charset (&locale_charset))
	{
		return UTF8_CANONICAL_FORM;
	}

	return locale_charset;
}

static const gchar *
get_translated_name (const gchar *charset)
{
	guint i;

	for (i = 0; i < G_N_ELEMENTS (encodings_table); i++)
	{
		const EncodingData *cur_data = encodings_table + i;

		if (charset_equals (cur_data->charset, charset))
		{
			return _(cur_data->name_to_translate);
		}
	}

	/* If setlocale (LC_ALL, ""); is *not* called early in main(), we can
	 * get "ANSI_X3.4-1968" as the locale charset.
	 * (If setlocale (LC_ALL, ""); *is* called, we normally get "UTF-8" as
	 * the locale charset).
	 */
	if (charset_equals (charset, "ANSI_X3.4-1968"))
	{
		/* US-ASCII is an equivalent charset. Since it's a charset, we
		 * do not translate it.
		 */
		return "US-ASCII";
	}

	return NULL;
}

/**
 * gfls_encoding_new:
 * @charset: a character set.
 *
 * Creates a new #GflsEncoding from a character set such as "UTF-8" or
 * "ISO-8859-1".
 *
 * The gfls_encoding_get_charset() function will return exactly the same string
 * as the @charset passed in to this constructor.
 *
 * Returns: (transfer full): the new #GflsEncoding. Free with
 *   gfls_encoding_free().
 * Since: 0.5
 */
GflsEncoding *
gfls_encoding_new (const gchar *charset)
{
	const gchar *translated_name;

	g_return_val_if_fail (charset != NULL, NULL);

	translated_name = get_translated_name (charset);

	return _gfls_encoding_new_full (charset, translated_name);
}

/**
 * gfls_encoding_new_utf8:
 *
 * Creates a new #GflsEncoding with the "UTF-8" character set.
 *
 * Returns: (transfer full): the new #GflsEncoding. Free with
 *   gfls_encoding_free().
 * Since: 0.5
 */
GflsEncoding *
gfls_encoding_new_utf8 (void)
{
	return gfls_encoding_new (UTF8_CANONICAL_FORM);
}

/**
 * gfls_encoding_new_from_locale:
 *
 * Creates a new #GflsEncoding from the current locale, as returned by
 * g_get_charset().
 *
 * Returns: (transfer full): the new #GflsEncoding. Free with
 *   gfls_encoding_free().
 * Since: 0.5
 */
GflsEncoding *
gfls_encoding_new_from_locale (void)
{
	return gfls_encoding_new (get_locale_charset ());
}

/**
 * gfls_encoding_get_charset:
 * @enc: a #GflsEncoding.
 *
 * Gets the character set of the #GflsEncoding, such as "UTF-8" or "ISO-8859-1".
 *
 * Returns: the character set of the #GflsEncoding.
 * Since: 0.5
 */
const gchar *
gfls_encoding_get_charset (const GflsEncoding *enc)
{
	g_return_val_if_fail (enc != NULL, NULL);
	g_assert (enc->charset != NULL);

	return enc->charset;
}

/**
 * gfls_encoding_has_known_charset:
 * @enc: a #GflsEncoding.
 *
 * Returns %TRUE if @enc has a charset known by #GflsEncoding. In other words:
 * if @enc is equal to an encoding returned by gfls_encoding_get_all().
 *
 * When the charset string comes from an untrusted source, it can be desirable
 * to check it.
 *
 * Returns: whether @enc has a charset known by #GflsEncoding.
 * Since: 0.5
 */
gboolean
gfls_encoding_has_known_charset (const GflsEncoding *enc)
{
	guint i;

	g_return_val_if_fail (enc != NULL, FALSE);
	g_assert (enc->charset != NULL);

	if (charset_equals (enc->charset, get_locale_charset ()))
	{
		/* Even if the locale charset is not in the table, it is
		 * desirable to treat it as 'known': at least it should work
		 * with iconv, and it comes from a trusted source.
		 */
		return TRUE;
	}

	for (i = 0; i < G_N_ELEMENTS (encodings_table); i++)
	{
		const EncodingData *cur_data = encodings_table + i;

		if (charset_equals (cur_data->charset, enc->charset))
		{
			return TRUE;
		}
	}

	return FALSE;
}

/**
 * gfls_encoding_get_name:
 * @enc: a #GflsEncoding.
 *
 * Gets the name of the #GflsEncoding such as "Unicode" or "Western". If the
 * charset is unknown by #GflsEncoding, "Unknown" is returned. The return value
 * is already translated by gettext.
 *
 * Returns: the name of the #GflsEncoding.
 * Since: 0.5
 */
const gchar *
gfls_encoding_get_name (const GflsEncoding *enc)
{
	g_return_val_if_fail (enc != NULL, NULL);

	return (enc->translated_name != NULL) ? enc->translated_name : _("Unknown");
}

/**
 * gfls_encoding_to_string:
 * @enc: a #GflsEncoding.
 *
 * Returns the encoding name with the charset in parenthesis, for example
 * "Unicode (UTF-8)". If the name is unknown, just the charset is returned. The
 * name is translated by gettext.
 *
 * Returns: a string representation. Free with g_free() when no longer needed.
 * Since: 0.5
 */
gchar *
gfls_encoding_to_string (const GflsEncoding *enc)
{
	g_return_val_if_fail (enc != NULL, NULL);
	g_assert (enc->charset != NULL);

	if (enc->translated_name != NULL)
	{
		return g_strdup_printf ("%s (%s)", enc->translated_name, enc->charset);
	}

	return g_strdup (enc->charset);
}

/**
 * gfls_encoding_is_utf8:
 * @enc: a #GflsEncoding.
 *
 * Returns whether @enc is a UTF-8 encoding.
 *
 * If @enc was created with gfls_encoding_new_utf8(), the charset is "UTF-8".
 * But iconv supports other variants: "UTF8", "utf-8" and "utf8". This function
 * returns %TRUE for all UTF-8 variants supported by iconv.
 *
 * Returns: whether @enc is a UTF-8 encoding.
 * Since: 0.5
 */
gboolean
gfls_encoding_is_utf8 (const GflsEncoding *enc)
{
	g_return_val_if_fail (enc != NULL, FALSE);
	g_assert (enc->charset != NULL);

	return charset_is_utf8 (enc->charset);
}

/**
 * gfls_encoding_is_locale:
 * @enc: a #GflsEncoding.
 *
 * Returns: whether @enc is the locale encoding (see
 *   gfls_encoding_new_from_locale()).
 * Since: 0.5
 */
gboolean
gfls_encoding_is_locale (const GflsEncoding *enc)
{
	g_return_val_if_fail (enc != NULL, FALSE);
	g_assert (enc->charset != NULL);

	return charset_equals (enc->charset, get_locale_charset ());
}

/**
 * gfls_encoding_equals:
 * @enc1: (nullable): a #GflsEncoding, or %NULL.
 * @enc2: (nullable): a #GflsEncoding, or %NULL.
 *
 * Returns whether @enc1 and @enc2 are equal. It returns %TRUE if and only if:
 * - Both @enc1 and @enc2 are %NULL;
 * - Or both @enc1 and @enc2 have a UTF-8 charset (see
 *   gfls_encoding_is_utf8());
 * - Or the charsets are equal according to g_ascii_strcasecmp() (because
 *   iconv-compatible charsets are case insensitive).
 *
 * Returns: whether @enc1 and @enc2 are equal.
 * Since: 0.5
 */
gboolean
gfls_encoding_equals (const GflsEncoding *enc1,
		      const GflsEncoding *enc2)
{
	if (enc1 == NULL || enc2 == NULL)
	{
		return enc1 == NULL && enc2 == NULL;
	}

	g_assert (enc1->charset != NULL);
	g_assert (enc2->charset != NULL);

	return charset_equals (enc1->charset, enc2->charset);
}

/**
 * gfls_encoding_compare_func:
 * @a: (nullable): a #GflsEncoding.
 * @b: (nullable): a #GflsEncoding.
 *
 * A #GCompareFunc provided for convenience. When 0 is returned it means that
 * the two encodings are equal according to gfls_encoding_equals().
 *
 * It is useful for example for g_slist_find_custom().
 *
 * Returns: an integer according to #GCompareFunc.
 * Since: 0.5
 */
gint
gfls_encoding_compare_func (gconstpointer a,
			    gconstpointer b)
{
	const GflsEncoding *enc_a = a;
	const GflsEncoding *enc_b = b;

	if (gfls_encoding_equals (enc_a, enc_b))
	{
		return 0;
	}

	/* Handle NULL gracefully by sorting it before non-NULL encodings.
	 * Like g_strcmp0() is for strings.
	 */
	if (enc_a == NULL)
	{
		return -1;
	}
	if (enc_b == NULL)
	{
		return 1;
	}

	/* Another possibility would be to do the comparison on the return
	 * values of gfls_encoding_to_string(), but this is slightly more
	 * costly, and what matters most is when enc_a and enc_b are *equal*.
	 */
	return g_strcmp0 (enc_a->charset, enc_b->charset);
}

static gboolean
present_in_list (GSList             *list,
		 const GflsEncoding *enc)
{
	return g_slist_find_custom (list, enc, gfls_encoding_compare_func) != NULL;
}

/**
 * gfls_encoding_get_all:
 *
 * Gets a list of all encodings known by #GflsEncoding.
 *
 * Returns: (transfer full) (element-type GflsEncoding): a list of
 *   #GflsEncoding's.
 * Since: 0.5
 */
GSList *
gfls_encoding_get_all (void)
{
	GSList *list = NULL;
	GflsEncoding *locale_enc;
	gint i;

	for (i = G_N_ELEMENTS (encodings_table) - 1; i >= 0; i--)
	{
		const EncodingData *cur_data = encodings_table + i;
		GflsEncoding *enc;

		enc = _gfls_encoding_new_full (cur_data->charset,
					       _(cur_data->name_to_translate));

		list = g_slist_prepend (list, enc);
	}

	/* Add locale encoding first. */

	locale_enc = gfls_encoding_new_from_locale ();

	if (present_in_list (list, locale_enc))
	{
		gfls_encoding_free (locale_enc);
	}
	else
	{
		list = g_slist_prepend (list, locale_enc);
	}

	return list;
}

static GSList *
remove_duplicates_keep_first (GSList *list)
{
	GSList *new_list = NULL;
	GSList *l;

	for (l = list; l != NULL; l = l->next)
	{
		GflsEncoding *cur_enc = l->data;

		if (present_in_list (new_list, cur_enc))
		{
			gfls_encoding_free (cur_enc);
		}
		else
		{
			new_list = g_slist_prepend (new_list, cur_enc);
		}
	}

	new_list = g_slist_reverse (new_list);

	g_slist_free (list);
	return new_list;
}

static GSList *
remove_duplicates_keep_last (GSList *list)
{
	GSList *new_list = NULL;
	GSList *l;

	list = g_slist_reverse (list);

	for (l = list; l != NULL; l = l->next)
	{
		GflsEncoding *cur_enc = l->data;

		if (present_in_list (new_list, cur_enc))
		{
			gfls_encoding_free (cur_enc);
		}
		else
		{
			new_list = g_slist_prepend (new_list, cur_enc);
		}
	}

	g_slist_free (list);
	return new_list;
}

/**
 * gfls_encoding_remove_duplicates:
 * @list: (transfer full) (element-type GflsEncoding): a list of
 *   #GflsEncoding's.
 * @removal_type: the #GflsEncodingDuplicates.
 *
 * A convenience function to remove duplicated encodings in a list.
 *
 * Returns: (transfer full) (element-type GflsEncoding): the new start of
 *   the #GSList.
 * Since: 0.5
 */
GSList *
gfls_encoding_remove_duplicates (GSList                 *list,
				 GflsEncodingDuplicates  removal_type)
{
	switch (removal_type)
	{
		case GFLS_ENCODING_DUPLICATES_KEEP_FIRST:
			return remove_duplicates_keep_first (list);

		case GFLS_ENCODING_DUPLICATES_KEEP_LAST:
			return remove_duplicates_keep_last (list);

		default:
			break;
	}

	g_return_val_if_reached (list);
}

/* Returns: (transfer full) (element-type GflsEncoding). */
static GSList *
default_candidates_strv_to_list (const gchar * const *enc_str)
{
	GSList *list = NULL;
	gchar **p;

	for (p = (gchar **)enc_str; p != NULL && *p != NULL; p++)
	{
		const gchar *charset = *p;
		GflsEncoding *enc;

		if (g_str_equal (charset, "CURRENT"))
		{
			enc = gfls_encoding_new_from_locale ();
		}
		else
		{
			enc = gfls_encoding_new (charset);
		}

		if (present_in_list (list, enc))
		{
			gfls_encoding_free (enc);
			continue;
		}

		/* If the translator has not translated correctly the list of
		 * default candidate encodings, ensure that it won't trigger a
		 * file loading error.
		 */
		if (!gfls_encoding_has_known_charset (enc))
		{
			g_warning ("GflsEncoding: unknown charset '%s', "
				   "ignoring it for the default candidates.",
				   charset);

			gfls_encoding_free (enc);
			continue;
		}

		list = g_slist_prepend (list, enc);
	}

	return g_slist_reverse (list);
}

/**
 * gfls_encoding_get_default_candidates:
 *
 * Gets the list of default candidate encodings to try when loading a file.
 *
 * This function returns a different list depending on the current locale (i.e.,
 * language, country and default encoding). The UTF-8 encoding and the current
 * locale encoding are guaranteed to be present in the returned list.
 *
 * Note that the returned list doesn't contain all encodings known by
 * #GflsEncoding, it is a limited list that contains only the encodings that
 * have the most likelihood to fit for the current locale.
 *
 * Returns: (transfer full) (element-type GflsEncoding): the list of default
 *   candidate encodings.
 * Since: 0.5
 */
GSList *
gfls_encoding_get_default_candidates (void)
{
	const gchar *encodings_str;
	const gchar *encodings_str_translated;
	GVariant *encodings_variant;
	const gchar **encodings_strv;
	GSList *encodings_list;
	GError *error = NULL;

	/* Translators: This is the sorted list of encodings used by
	 * libgedit-gfls for automatic detection of the file encoding. You may
	 * want to customize it adding encodings that are common in your
	 * country, for instance the GB18030 encoding for the Chinese
	 * translation. You may also want to remove the ISO-8859-15 encoding
	 * (covering English and most Western European languages) if you think
	 * people in your country will rarely use it. 'CURRENT' is a magic value
	 * used by libgedit-gfls and it represents the encoding for the current
	 * locale, so please don't translate the 'CURRENT' term. Keep the same
	 * format: square brackets, single quotes, commas.
	 */
	encodings_str = N_("['UTF-8', 'CURRENT', 'ISO-8859-15', 'UTF-16']");

	encodings_str_translated = _(encodings_str);

	encodings_variant = g_variant_parse (G_VARIANT_TYPE_STRING_ARRAY,
					     encodings_str_translated,
					     NULL,
					     NULL,
					     &error);

	if (error != NULL)
	{
		const gchar * const *language_names = g_get_language_names ();

		g_warning ("Error while parsing encodings list for locale %s:\n"
			   "Translated list: %s\n"
			   "Error message: %s",
			   language_names[0],
			   encodings_str_translated,
			   error->message);

		g_clear_error (&error);

		encodings_variant = g_variant_parse (G_VARIANT_TYPE_STRING_ARRAY,
						     encodings_str,
						     NULL,
						     NULL,
						     &error);

		g_assert_no_error (error);
	}

	g_variant_ref_sink (encodings_variant);

	encodings_strv = g_variant_get_strv (encodings_variant, NULL);
	encodings_list = default_candidates_strv_to_list (encodings_strv);
	g_free ((gpointer) encodings_strv);

	/* Ensure that UTF-8 and CURRENT are present. */
	encodings_list = g_slist_prepend (encodings_list, gfls_encoding_new_from_locale ());
	encodings_list = g_slist_prepend (encodings_list, gfls_encoding_new_utf8 ());
	encodings_list = gfls_encoding_remove_duplicates (encodings_list,
							  GFLS_ENCODING_DUPLICATES_KEEP_LAST);

	g_variant_unref (encodings_variant);
	return encodings_list;
}
