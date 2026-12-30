/* SPDX-FileCopyrightText: 2026 ledit contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * 1.7.0: session restore (D-SES-1), the persistent list of closed tabs
 * (D-SES-2) and "Forget everything now" (D-SES-3).
 */

#ifndef GEDIT_OBS_SESSION_H
#define GEDIT_OBS_SESSION_H

#include <gtk/gtk.h>

G_BEGIN_DECLS

struct _GeditApp;
struct _GeditWindow;

#define GEDIT_TYPE_OBS_SESSION (gedit_obs_session_get_type ())
G_DECLARE_FINAL_TYPE (GeditObsSession, gedit_obs_session, GEDIT, OBS_SESSION, GObject)

/* The singleton; ::closed-changed when the list of closed tabs changes. */
GeditObsSession      *gedit_obs_session_get_default   (void);

/* At start-up: the lock (one instance owns the session), the tracking of
 * the windows of @app. */
void                  gedit_obs_session_start         (struct _GeditApp *app);

/* Once, when the first window is needed: the windows and tabs of the last
 * session. Returns the window to use (the one active last), or NULL. */
struct _GeditWindow  *gedit_obs_session_restore       (struct _GeditApp *app);

/* Closing @window ends the session (the last window, or quitting all):
 * TRUE if the session, unsaved texts included, is stored, and then frozen
 * (closing needs no questions). FALSE: close as usual, with questions. */
gboolean              gedit_obs_session_hot_exit      (struct _GeditWindow *window,
                                                       gboolean             quitting_all);

/* Stores the session now (also for the tests); TRUE if all unsaved texts
 * were stored. */
gboolean              gedit_obs_session_save_now      (void);

/* Reopen Closed Tab: the last 20 files, across restarts. */
void                  gedit_obs_session_push_closed   (GFile *location);
GFile                *gedit_obs_session_pop_closed    (void);
gboolean              gedit_obs_session_has_closed    (void);

/* Positions in documents, the recent and closed lists, the stored unsaved
 * texts (and their key). */
void                  gedit_obs_session_forget_all    (void);

G_END_DECLS

#endif /* GEDIT_OBS_SESSION_H */
