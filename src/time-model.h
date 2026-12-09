// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef TIME_MODEL_H
#define TIME_MODEL_H

#include <gio/gio.h>
#include <time.h>
#include "player.h"

typedef enum { TIME_TIMER, TIME_STOPWATCH, TIME_ALARM } TimeKind;
typedef enum { TIME_READY, TIME_RUNNING, TIME_PAUSED, TIME_FINISHED } TimePhase;

typedef struct {
    gboolean sound;
    gboolean loop;
    gboolean launch;
    gchar *sound_uri;
    gchar *app_id;
    gchar *command;
    gboolean done_sound_disabled;
    gchar *done_sound_uri;
} TimeActions;

typedef struct {
    MediaPlayer *player;
    gchar *error;
    gchar *id;
    const gchar *storage_error;
    gboolean write_pending;
    gboolean launch_pending;
    gboolean launch_attempted;
    gchar *launch_app_id;
    gchar *launch_command;
    time_t at;
    guint sound_timeout;
} TimeEvent;

typedef struct {
    time_t started_at;
    gint64 wall_due_us;
    gint64 due_us;
} TimeSnooze;

typedef struct {
    guint id;
    TimeKind kind;
    gchar *name;
    gint64 seconds;
    guint days;
    gboolean enabled;
    TimeActions actions;
    TimeEvent event;
    gchar *generation;
    guint64 revision;
    time_t deadline;
    time_t started_at;
    time_t delivered_at;
    GHashTable *deliveries;
    TimeSnooze snooze;
    TimePhase phase;
    gint64 elapsed_us;
    gint64 anchor_us;
} TimeEntry;

typedef struct {
    TimeEntry snapshot;
    guint timer_id;
    gint64 remaining_us;
    gint64 due_us;
} TimeRun;

typedef struct _TimeModel TimeModel;
typedef void (*TimeEventFunc)(TimeKind kind, guint id, const gchar *name, gpointer data);

TimeModel *time_model_new(GSettings *settings, TimeEventFunc event, gpointer data);
void time_model_set_sound_defaults(TimeModel *model, const gchar *timer, const gchar *alarm,
                                   const gchar *done, const gchar *legacy_signal);
const gchar *time_model_signal_uri(const TimeModel *model, TimeKind kind, const gchar *uri);
const gchar *time_model_default_done_sound(const TimeModel *model);
void time_model_free(TimeModel *model);
const GList *time_model_entries(TimeModel *model);
const GList *time_model_runs(TimeModel *model);
TimeEntry *time_model_find(TimeModel *model, TimeKind kind, guint id);
TimeRun *time_model_run(TimeModel *model, guint id);
gboolean time_model_timer_has_runs(TimeModel *model, guint timer_id);
gboolean time_model_save(TimeModel *model, const TimeEntry *draft, gboolean create, guint *id);
gboolean time_model_move_timer(TimeModel *model, guint id, guint target_id, gboolean after);
gboolean time_model_delete(TimeModel *model, TimeKind kind, guint id);
gboolean time_model_enable(TimeModel *model, guint id, gboolean enabled);
TimeRun *time_model_start(TimeModel *model, guint timer_id);
gboolean time_model_run_toggle(TimeModel *model, guint id);
gboolean time_model_stop(TimeModel *model, guint id);
gboolean time_model_confirm_timer(TimeModel *model, guint id);
gboolean time_model_stopwatch_toggle(TimeModel *model, guint id);
gboolean time_model_stopwatch_reset(TimeModel *model, guint id);
gboolean time_model_confirm_alarm(TimeModel *model, guint id);
void time_model_clear_events(TimeModel *model, gboolean snooze);
void time_model_tick(TimeModel *model);
gboolean time_model_has_events(TimeModel *model);
gint64 time_model_timer_overdue(TimeModel *model);
gint64 time_run_remaining(const TimeRun *run);
gint64 time_run_overdue(const TimeRun *run);
gint time_run_compare(gconstpointer first, gconstpointer second);
gint64 time_stopwatch_elapsed(const TimeEntry *entry);
gboolean time_event_playing(const TimeEvent *event);
time_t time_next_alarm(gint64 seconds, guint days, time_t after);
time_t time_next_alarm_for_entry(const TimeEntry *entry, gint64 seconds, guint days, time_t after);
gchar *time_alarm_label(time_t at, gboolean seconds);
void time_model_add_status(TimeModel *model, GVariantBuilder *result);
const TimeEntry *time_model_nearest(TimeModel *model, gint64 *remaining);

#endif
