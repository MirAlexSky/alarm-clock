// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Copyright (C) 2007-2008 Johannes H. Jensen <joh@pseudoberries.com>
 * Copyright (C) 2022 Tasos Sahanidis <code@tasossah.com>
 */

#ifndef ALARMAPPLET_H_
#define ALARMAPPLET_H_

#include <config.h>
#include <glib/gi18n.h>
#include <gtk/gtk.h>
#include <libayatana-appindicator/app-indicator.h>

#include "list-entry.h"
#include "time-window.h"

#define APP_ICON "io.github.alarm-clock-applet"

typedef struct _AlarmApplet {
    GtkApplication *application;
    GSettings *settings_global;
    TimeModel *model;
    TimeWindow *window;
    GtkWidget *about_dialog;
    AppIndicator *app_indicator;
    GtkWidget *status_menu;
    GList *sounds;
    GHashTable *notification_targets;
    GCancellable *notification_cancel;
    gchar *notification_owner;
    GSimpleAction *action_stop_all;
    GSimpleAction *action_snooze_all;
    guint status_registration;
    guint notification_watch;
    guint notification_subscription;
    guint notification_generation;
    guint tick_id;
    guint ringing_id;
    guint ringing_frame;
    gboolean indicator_connected;
} AlarmApplet;

gboolean alarm_applet_indicator_supports_label(AlarmApplet *applet);

#endif
