// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef TIME_WINDOW_H
#define TIME_WINDOW_H

#include <gtk/gtk.h>
#include "time-model.h"

typedef struct _TimeWindow TimeWindow;
struct _AlarmApplet;

TimeWindow *time_window_new(struct _AlarmApplet *applet, TimeModel *model);
GtkWindow *time_window_widget(TimeWindow *window);
void time_window_show(TimeWindow *window);
void time_window_refresh(TimeWindow *window);
void time_window_open_event(TimeWindow *window, TimeKind kind, guint id);
void time_window_show_settings(TimeWindow *window);

#endif
