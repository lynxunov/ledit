/* SPDX-FileCopyrightText: 2026 ledit contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "obs-session-crypt.h"
#include <string.h>
#include <gcrypt.h>

#define MAGIC     "LEDS1"
#define MAGIC_LEN 5
#define NONCE_LEN 12
#define TAG_LEN   16

gboolean
obs_session_crypt_init (void)
{
	static gsize done = 0;
	static gboolean ok = FALSE;

	if (g_once_init_enter (&done))
	{
		/* libsecret may have initialised libgcrypt already */
		if (gcry_control (GCRYCTL_INITIALIZATION_FINISHED_P))
		{
			ok = TRUE;
		}
		else if (gcry_check_version ("1.8.0") != NULL)
		{
			gcry_control (GCRYCTL_DISABLE_SECMEM, 0);
			gcry_control (GCRYCTL_INITIALIZATION_FINISHED, 0);
			ok = TRUE;
		}
		g_once_init_leave (&done, 1);
	}
	return ok;
}

void
obs_session_crypt_new_key (guint8 key[OBS_SESSION_KEY_LEN])
{
	obs_session_crypt_init ();
	gcry_randomize (key, OBS_SESSION_KEY_LEN, GCRY_STRONG_RANDOM);
}

static gcry_cipher_hd_t
open_cipher (const guint8 key[OBS_SESSION_KEY_LEN],
             const guint8 nonce[NONCE_LEN],
             const gchar *id)
{
	gcry_cipher_hd_t h = NULL;

	if (!obs_session_crypt_init () ||
	    gcry_cipher_open (&h, GCRY_CIPHER_AES256, GCRY_CIPHER_MODE_GCM, 0) != 0)
	{
		return NULL;
	}
	if (gcry_cipher_setkey (h, key, OBS_SESSION_KEY_LEN) != 0 ||
	    gcry_cipher_setiv (h, nonce, NONCE_LEN) != 0 ||
	    gcry_cipher_authenticate (h, MAGIC, MAGIC_LEN) != 0 ||
	    gcry_cipher_authenticate (h, id, strlen (id)) != 0)
	{
		gcry_cipher_close (h);
		return NULL;
	}
	return h;
}

GBytes *
obs_session_encrypt (const guint8 key[OBS_SESSION_KEY_LEN],
                     const gchar *id,
                     const guint8 *plain,
                     gsize         len)
{
	gsize total = MAGIC_LEN + NONCE_LEN + len + TAG_LEN;
	guint8 *out;
	guint8 *nonce;
	gcry_cipher_hd_t h;

	if (len > G_MAXSIZE - (MAGIC_LEN + NONCE_LEN + TAG_LEN) || !obs_session_crypt_init ())
	{
		return NULL;
	}
	out = g_malloc (total);
	memcpy (out, MAGIC, MAGIC_LEN);
	nonce = out + MAGIC_LEN;
	gcry_create_nonce (nonce, NONCE_LEN);
	h = open_cipher (key, nonce, id);
	if (h == NULL ||
	    gcry_cipher_final (h) != 0 ||
	    gcry_cipher_encrypt (h, out + MAGIC_LEN + NONCE_LEN, len, plain, len) != 0 ||
	    gcry_cipher_gettag (h, out + MAGIC_LEN + NONCE_LEN + len, TAG_LEN) != 0)
	{
		if (h != NULL)
		{
			gcry_cipher_close (h);
		}
		g_free (out);
		return NULL;
	}
	gcry_cipher_close (h);
	return g_bytes_new_take (out, total);
}

GBytes *
obs_session_decrypt (const guint8 key[OBS_SESSION_KEY_LEN],
                     const gchar *id,
                     const guint8 *blob,
                     gsize         len)
{
	gsize n;
	guint8 *plain;
	gcry_cipher_hd_t h;

	if (len < MAGIC_LEN + NONCE_LEN + TAG_LEN || memcmp (blob, MAGIC, MAGIC_LEN) != 0)
	{
		return NULL;
	}
	n = len - (MAGIC_LEN + NONCE_LEN + TAG_LEN);
	h = open_cipher (key, blob + MAGIC_LEN, id);
	if (h == NULL)
	{
		return NULL;
	}
	plain = g_malloc (n + 1);
	if (gcry_cipher_final (h) != 0 ||
	    gcry_cipher_decrypt (h, plain, n, blob + MAGIC_LEN + NONCE_LEN, n) != 0 ||
	    gcry_cipher_checktag (h, blob + MAGIC_LEN + NONCE_LEN + n, TAG_LEN) != 0)
	{
		gcry_cipher_close (h);
		/* nothing of a forged text leaves this function */
		memset (plain, 0, n);
		g_free (plain);
		return NULL;
	}
	gcry_cipher_close (h);
	plain[n] = '\0';
	return g_bytes_new_take (plain, n);
}
