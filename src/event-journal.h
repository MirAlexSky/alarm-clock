// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef EVENT_JOURNAL_H
#define EVENT_JOURNAL_H

#include <glib.h>

typedef struct _EventJournal EventJournal;

EventJournal *event_journal_new(void);
GVariant *event_journal_lookup(EventJournal *journal, guint kind, guint id);
void event_journal_record(EventJournal *journal, guint kind, guint id, GVariant *state);
GVariant *event_journal_poll(EventJournal *journal, gint64 now);
const gchar *event_journal_error(const EventJournal *journal);
void event_journal_free(EventJournal *journal);

#endif
