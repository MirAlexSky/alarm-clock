// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef TIME_PREFS_H
#define TIME_PREFS_H

#include "alarm-applet.h"

gboolean prefs_autostart_get_state(void);
gboolean prefs_autostart_set_state(gboolean enabled);
gboolean prefs_show_label_get(AlarmApplet *applet);
gboolean prefs_show_label_set(AlarmApplet *applet, gboolean enabled);
gchar *prefs_language_get(void);
gboolean prefs_language_set(const gchar *language);
void prefs_language_init(void);

#endif
