// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef TIME_FORM_H
#define TIME_FORM_H

#include <gtk/gtk.h>
#include "time-model.h"

/* Возвращает TRUE после сохранения. id получает идентификатор записи. */
gboolean time_form_run(GtkWindow *parent, TimeModel *model, TimeKind kind,
                       const TimeEntry *entry, const GList *sounds, guint *id);

#endif
