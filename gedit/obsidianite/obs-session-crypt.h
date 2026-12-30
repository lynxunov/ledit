/* SPDX-FileCopyrightText: 2026 ledit contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * 1.7.0: encryption of the unsaved texts the session stores (D-SES-1):
 * AES-256-GCM (libgcrypt), a random 96-bit nonce per write, the blob's id
 * as associated data (a blob cannot be passed off as another one).
 *
 * Blob: "LEDS1" (5) | nonce (12) | ciphertext | tag (16).
 */

#ifndef OBS_SESSION_CRYPT_H
#define OBS_SESSION_CRYPT_H

#include <glib.h>

G_BEGIN_DECLS

#define OBS_SESSION_KEY_LEN 32

gboolean obs_session_crypt_init     (void);
/* 32 random bytes (GCRY_STRONG_RANDOM). */
void     obs_session_crypt_new_key  (guint8       key[OBS_SESSION_KEY_LEN]);
GBytes  *obs_session_encrypt        (const guint8 key[OBS_SESSION_KEY_LEN],
                                     const gchar *id,
                                     const guint8 *plain,
                                     gsize         len);
/* NULL if the blob is damaged, from another key or another id. */
GBytes  *obs_session_decrypt        (const guint8 key[OBS_SESSION_KEY_LEN],
                                     const gchar *id,
                                     const guint8 *blob,
                                     gsize         len);

G_END_DECLS

#endif /* OBS_SESSION_CRYPT_H */
