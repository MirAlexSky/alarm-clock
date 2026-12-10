// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef TIME_STYLE_H
#define TIME_STYLE_H

#include <gtk/gtk.h>

void time_style_init(GSettings *settings);
void time_style_add(GtkWidget *widget, const gchar *css_class);
void time_style_set(GtkWidget *widget, const gchar *css_class, gboolean enabled);
void time_style_root(GtkWidget *widget, const gchar *css_class);
GtkWidget *time_style_switch_target(GtkWidget *toggle);

#endif
