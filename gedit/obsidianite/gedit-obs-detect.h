/* SPDX-FileCopyrightText: 2026 ledit contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef GEDIT_OBS_DETECT_H
#define GEDIT_OBS_DETECT_H

#include <gtk/gtk.h>

G_BEGIN_DECLS

struct _GeditTab;

#define GEDIT_TYPE_OBS_DETECT (gedit_obs_detect_get_type ())
G_DECLARE_FINAL_TYPE (GeditObsDetect, gedit_obs_detect, GEDIT, OBS_DETECT, GObject)

GeditObsDetect *gedit_obs_detect_new        (struct _GeditTab *tab);
/* TRUE while a change waits to be judged (for the tests) */
gboolean        gedit_obs_detect_is_pending (GeditObsDetect   *self);

/* Adds ledit's own languages (TypeScript) to the default language manager;
 * before it loads any language (at start-up). */
void            gedit_obs_detect_init_languages (void);

G_END_DECLS

#endif /* GEDIT_OBS_DETECT_H */
