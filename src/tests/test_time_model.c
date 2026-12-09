// SPDX-License-Identifier: GPL-2.0-or-later
#include <glib.h>

#include "time-model.h"
#include "alarm-enums.h"

#define SCHEMA "io.github.alarm-clock-applet"

static GSettings *settings;
static guint events;

static void count_event(TimeKind kind, guint id, const gchar *name, gpointer data)
{
    events++;
}

static void reset(void)
{
    g_settings_reset(settings, "alarms");
    g_settings_reset(settings, "timer-runs");
    g_settings_reset(settings, "stopwatches");
    events = 0;
}

static GVariant *status(TimeModel *model)
{
    GVariantBuilder list;
    g_variant_builder_init(&list, G_VARIANT_TYPE("aa{sv}"));
    time_model_add_status(model, &list);
    return g_variant_ref_sink(g_variant_builder_end(&list));
}

static void import_timer(void)
{
    reset();
    const guint32 id = 19;
    g_autoptr(GSettings) legacy = g_settings_new_with_path(SCHEMA ".alarm",
        "/io/github/alarm-clock-applet/alarm-19/");
    g_settings_reset(legacy, "completion-actions");
    const gint64 now = time(NULL);
    g_settings_set_enum(legacy, "type", ALARM_TYPE_TIMER);
    g_settings_set_enum(legacy, "notify-type", ALARM_NOTIFY_COMMAND);
    g_settings_set_string(legacy, "message", "Legacy timer");
    g_settings_set_string(legacy, "sound-file", "file:///old-sound.wav");
    g_settings_set_string(legacy, "command", "/bin/true");
    g_settings_set_int64(legacy, "time", 13);
    g_settings_set_int64(legacy, "timestamp", now + 90);
    g_settings_set_int64(legacy, "started-at", now - 30);
    g_settings_set_boolean(legacy, "active", TRUE);
    g_settings_set_value(settings, "alarms", g_variant_new_fixed_array(G_VARIANT_TYPE_UINT32, &id, 1, sizeof(id)));

    TimeModel *model = time_model_new(settings, count_event, NULL);
    TimeEntry *saved = time_model_find(model, TIME_TIMER, id);
    TimeRun *run = time_model_run(model, id);
    g_assert_nonnull(saved);
    g_assert_nonnull(run);
    g_assert_false(saved->actions.sound);
    g_assert_true(saved->actions.launch);
    g_assert_cmpstr(saved->actions.sound_uri, ==, "file:///old-sound.wav");
    g_assert_cmpint(run->snapshot.seconds, ==, 120);
    g_assert_cmpint(run->snapshot.started_at, ==, now - 30);
    gint64 initial = time_run_remaining(run);
    g_assert_cmpint(initial, >=, 89);
    g_assert_cmpint(initial, <=, 90);

    g_assert_true(time_model_run_toggle(model, id));
    g_autoptr(GVariant) paused_status = status(model);
    g_assert_cmpuint(g_variant_n_children(paused_status), ==, 0);
    TimeEntry revised = {.id = id, .kind = TIME_TIMER, .seconds = 22, .name = "Edited",
                        .actions = {.sound = TRUE, .sound_uri = "file:///new-sound.wav"}};
    g_assert_true(time_model_save(model, &revised, FALSE, NULL));
    time_model_free(model);

    g_autoptr(GVariant) runs = g_settings_get_value(settings, "timer-runs");
    g_autoptr(GVariant) persisted = g_variant_get_child_value(runs, 0);
    GVariantDict old_run;
    g_variant_dict_init(&old_run, persisted);
    g_assert_true(g_variant_dict_remove(&old_run, "timer-id"));
    GVariant *row_without_timer_id = g_variant_dict_end(&old_run);
    g_assert_true(g_settings_set_value(settings, "timer-runs",
        g_variant_new_array(G_VARIANT_TYPE_VARDICT, &row_without_timer_id, 1)));

    model = time_model_new(settings, NULL, NULL);
    saved = time_model_find(model, TIME_TIMER, id);
    run = time_model_run(model, id);
    g_assert_true(time_model_timer_has_runs(model, id));
    g_assert_cmpint(run->snapshot.phase, ==, TIME_PAUSED);
    g_assert_cmpint(time_run_remaining(run), ==, initial);
    g_assert_true(saved->actions.sound);
    g_assert_false(saved->actions.launch);
    g_assert_true(time_model_delete(model, TIME_TIMER, id));
    g_assert_true(time_model_run_toggle(model, id));
    g_autoptr(GVariant) active_status = status(model);
    g_assert_cmpuint(g_variant_n_children(active_status), ==, 1);
    g_autoptr(GVariant) row = g_variant_get_child_value(active_status, 0);
    gint row_id;
    gint64 total, started;
    const gchar *name;
    g_assert_true(g_variant_lookup(row, "id", "i", &row_id));
    g_assert_true(g_variant_lookup(row, "name", "&s", &name));
    g_assert_true(g_variant_lookup(row, "total_seconds", "x", &total));
    g_assert_true(g_variant_lookup(row, "started_at", "x", &started));
    g_assert_cmpint(row_id, ==, id);
    g_assert_cmpstr(name, ==, "Legacy timer");
    g_assert_cmpint(total, ==, 120);
    g_assert_cmpint(started, ==, now - 30);
    g_assert_true(time_model_stop(model, id));
    g_assert_null(time_model_find(model, TIME_TIMER, id));
    time_model_free(model);
}

static void finish_once(void)
{
    reset();
    TimeModel *model = time_model_new(settings, count_event, NULL);
    TimeEntry draft = {.kind = TIME_TIMER, .seconds = 1, .name = "Silent"};
    guint id;
    g_assert_true(time_model_save(model, &draft, TRUE, &id));
    TimeRun *run = time_model_start(model, id);
    guint run_id = run->snapshot.id;
    g_usleep(1100000);
    time_model_tick(model);
    time_model_tick(model);
    g_assert_cmpint(events, ==, 1);
    g_assert_cmpint(run->snapshot.phase, ==, TIME_FINISHED);
    g_assert_cmpint(time_run_remaining(run), ==, 0);
    time_model_free(model);
    model = time_model_new(settings, count_event, NULL);
    time_model_tick(model);
    g_assert_cmpint(events, ==, 1);
    g_assert_cmpint(time_model_run(model, run_id)->snapshot.phase, ==, TIME_FINISHED);
    g_assert_true(time_model_stop(model, run_id));
    time_model_free(model);
}

static void parallel_runs(void)
{
    reset();
    TimeModel *model = time_model_new(settings, NULL, NULL);
    TimeEntry draft = {.kind = TIME_TIMER, .seconds = 120, .name = "First snapshot"};
    guint timer_id;
    g_assert_true(time_model_save(model, &draft, TRUE, &timer_id));
    TimeRun *first = time_model_start(model, timer_id);
    g_assert_nonnull(first);
    guint first_id = first->snapshot.id;

    draft.id = timer_id;
    draft.seconds = 180;
    draft.name = "Second snapshot";
    g_assert_true(time_model_save(model, &draft, FALSE, NULL));
    TimeRun *second = time_model_start(model, timer_id);
    g_assert_nonnull(second);
    guint second_id = second->snapshot.id;
    g_assert_cmpuint(first_id, !=, second_id);
    g_autoptr(GVariant) active = status(model);
    g_assert_cmpuint(g_variant_n_children(active), ==, 2);
    g_assert_true(time_model_run_toggle(model, first_id));
    time_model_free(model);

    model = time_model_new(settings, NULL, NULL);
    first = time_model_run(model, first_id);
    second = time_model_run(model, second_id);
    g_assert_nonnull(first);
    g_assert_nonnull(second);
    g_assert_cmpuint(first->timer_id, ==, timer_id);
    g_assert_cmpuint(second->timer_id, ==, timer_id);
    g_assert_cmpstr(first->snapshot.name, ==, "First snapshot");
    g_assert_cmpstr(second->snapshot.name, ==, "Second snapshot");
    g_assert_cmpint(first->snapshot.seconds, ==, 120);
    g_assert_cmpint(second->snapshot.seconds, ==, 180);
    g_assert_cmpint(first->snapshot.phase, ==, TIME_PAUSED);
    g_assert_cmpint(second->snapshot.phase, ==, TIME_RUNNING);
    g_assert_true(time_model_run_toggle(model, first_id));
    g_assert_true(time_model_delete(model, TIME_TIMER, timer_id));
    g_assert_true(time_model_stop(model, first_id));
    g_assert_nonnull(time_model_run(model, second_id));
    g_assert_true(time_model_timer_has_runs(model, timer_id));

    guint new_id;
    g_assert_true(time_model_save(model, &draft, TRUE, &new_id));
    g_assert_cmpuint(new_id, !=, timer_id);
    g_assert_cmpuint(new_id, !=, second_id);
    g_assert_false(time_model_timer_has_runs(model, new_id));
    g_assert_true(time_model_stop(model, second_id));
    g_assert_false(time_model_timer_has_runs(model, timer_id));
    time_model_free(model);
}

static gint64 utc(gint month, gint day, gint hour, gint minute)
{
    g_autoptr(GDateTime) date = g_date_time_new_utc(2026, month, day, hour, minute, 0);
    return g_date_time_to_unix(date);
}

static void calendar(void)
{
    /* In Paris, 02:30 becomes the first available time, 03:00, when clocks move forward. */
    gint64 two_thirty = 2 * 3600 + 30 * 60;
    g_assert_cmpint(time_next_alarm(two_thirty, 0, utc(3, 29, 0, 30)), ==, utc(3, 29, 1, 0));
    /* When clocks move back, 02:30 occurs twice and the alarm is scheduled once that day. */
    time_t first = time_next_alarm(two_thirty, 0, utc(10, 25, 0, 0));
    g_assert_true(first == utc(10, 25, 0, 30) || first == utc(10, 25, 1, 30));
    g_assert_cmpint(time_next_alarm(two_thirty, 0, first), ==, utc(10, 26, 1, 30));
}

static GSettings *seed_alarm(guint32 id, gboolean enabled, gint64 seconds)
{
    g_autofree gchar *path = g_strdup_printf("/io/github/alarm-clock-applet/alarm-%u/", id);
    GSettings *entry = g_settings_new_with_path(SCHEMA ".alarm", path);
    g_settings_set_enum(entry, "type", ALARM_TYPE_CLOCK);
    g_settings_set_string(entry, "message", "Daily alarm");
    g_settings_set_int64(entry, "time", seconds);
    g_settings_reset(entry, "clock-deliveries");
    g_settings_set(entry, "clock-state", "(xxb)", (gint64)0, (gint64)0, FALSE);
    g_settings_set_flags(entry, "repeat", 127);
    g_settings_set_boolean(entry, "active", enabled);
    g_settings_set_value(settings, "alarms",
        g_variant_new_fixed_array(G_VARIANT_TYPE_UINT32, &id, 1, sizeof(id)));
    return entry;
}

static void timezone_on_restart(void)
{
    reset();
    const guint32 id = 22;
    const time_t now = time(NULL);
    const gint64 seconds = 9 * 3600;
    const time_t paris = time_next_alarm(seconds, 127, now);
    g_autoptr(GSettings) alarm = seed_alarm(id, TRUE, seconds);
    g_settings_set_string(alarm, "clock-zone", "TZ=UTC");
    g_settings_set_int64(alarm, "timestamp", paris + 3600);
    g_settings_set_int64(alarm, "started-at", now - 1800);

    TimeModel *model = time_model_new(settings, count_event, NULL);
    TimeEntry *entry = time_model_find(model, TIME_ALARM, id);
    g_assert_cmpint(entry->deadline, ==, paris);
    g_assert_true(entry->enabled);
    g_autofree gchar *zone = g_settings_get_string(alarm, "clock-zone");
    g_assert_cmpstr(zone, ==, "TZ=Europe/Paris");
    g_assert_cmpuint(events, ==, 0);
    time_model_free(model);
}

static void calendar_rollback(void)
{
    reset();
    const guint32 id = 23;
    const time_t now = time(NULL);
    const gint64 seconds = 9 * 3600;
    const time_t next = time_next_alarm(seconds, 127, now);
    const time_t later = time_next_alarm(seconds, 127, next);
    g_autoptr(GSettings) alarm = seed_alarm(id, FALSE, seconds);
    g_settings_set_string(alarm, "clock-zone", "TZ=Europe/Paris");

    /* After a clock change, the next alarm date can precede the last delivered alarm. */
    g_settings_set(alarm, "clock-state", "(xxb)", (gint64)later, (gint64)0, FALSE);
    TimeModel *model = time_model_new(settings, count_event, NULL);
    g_assert_true(time_model_enable(model, id, TRUE));
    g_assert_cmpint(time_model_find(model, TIME_ALARM, id)->deadline, ==, next);
    g_assert_true(time_model_enable(model, id, FALSE));
    time_model_free(model);

    /* If the date matches, the alarm for that day has already been delivered. */
    g_settings_set(alarm, "clock-state", "(xxb)", (gint64)next, (gint64)0, FALSE);
    g_settings_reset(alarm, "clock-deliveries");
    model = time_model_new(settings, count_event, NULL);
    g_assert_true(time_model_enable(model, id, TRUE));
    g_assert_cmpint(time_model_find(model, TIME_ALARM, id)->deadline, ==, later);
    time_model_free(model);
}

static guint64 delivery_marker(time_t timestamp, guint seconds)
{
    g_autoptr(GDateTime) date = g_date_time_new_from_unix_local(timestamp);
    guint64 day = g_date_time_get_year(date) * 10000 + g_date_time_get_month(date) * 100 +
        g_date_time_get_day_of_month(date);
    return day * 86400 + seconds;
}

static void delivered_dates_on_restart(void)
{
    reset();
    const guint32 id = 24;
    g_autoptr(GDateTime) local = g_date_time_new_from_unix_local(time(NULL) + 3600);
    const guint seconds = g_date_time_get_hour(local) * 3600 +
        g_date_time_get_minute(local) * 60 + g_date_time_get_second(local);
    const time_t first = time_next_alarm(seconds, 127, time(NULL));
    const time_t second = time_next_alarm(seconds, 127, first);
    const time_t third = time_next_alarm(seconds, 127, second);
    const time_t fourth = time_next_alarm(seconds, 127, third);

    g_autoptr(GSettings) alarm = seed_alarm(id, TRUE, seconds);
    g_settings_set_string(alarm, "clock-zone", "TZ=Europe/Paris");
    g_settings_set_int64(alarm, "timestamp", fourth);
    g_settings_set_int64(alarm, "started-at", second);
    const guint64 later_delivery = delivery_marker(third, seconds);
    g_settings_set_value(alarm, "clock-deliveries",
        g_variant_new_fixed_array(G_VARIANT_TYPE_UINT64, &later_delivery, 1, sizeof(later_delivery)));
    TimeModel *model = time_model_new(settings, count_event, NULL);
    g_assert_cmpint(time_model_find(model, TIME_ALARM, id)->deadline, ==, first);
    time_model_free(model);

    const guint64 deliveries[] = {
        delivery_marker(third, seconds), delivery_marker(first, seconds), delivery_marker(second, seconds)
    };
    g_settings_set_int64(alarm, "timestamp", fourth);
    g_settings_set_value(alarm, "clock-deliveries", g_variant_new_fixed_array(G_VARIANT_TYPE_UINT64,
        deliveries, G_N_ELEMENTS(deliveries), sizeof(deliveries[0])));
    model = time_model_new(settings, count_event, NULL);
    TimeEntry *saved = time_model_find(model, TIME_ALARM, id);
    g_assert_cmpint(saved->deadline, ==, fourth);

    TimeEntry draft = {.id = id, .kind = TIME_ALARM, .name = "One-time alarm", .seconds = seconds};
    g_assert_cmpint(time_next_alarm_for_entry(saved, draft.seconds, draft.days, time(NULL)), ==, fourth);
    g_assert_true(time_model_save(model, &draft, FALSE, NULL));
    g_assert_cmpint(saved->deadline, ==, fourth);
    g_assert_true(saved->enabled);
    g_assert_cmpuint(events, ==, 0);
    time_model_free(model);
}

static void saved_timer_order(void)
{
    reset();
    TimeModel *model = time_model_new(settings, NULL, NULL);
    TimeEntry timer = {.kind = TIME_TIMER, .seconds = 120, .name = "Timer"};
    TimeEntry alarm = {.kind = TIME_ALARM, .seconds = 120, .name = "Alarm"};
    guint first, second, third, alarm_id;
    g_assert_true(time_model_save(model, &timer, TRUE, &first));
    g_assert_true(time_model_save(model, &alarm, TRUE, &alarm_id));
    g_assert_true(time_model_save(model, &timer, TRUE, &second));
    g_assert_true(time_model_save(model, &timer, TRUE, &third));
    TimeRun *run = time_model_start(model, first);
    g_assert_nonnull(run);
    g_assert_true(time_model_move_timer(model, first, third, TRUE));
    g_assert_true(time_model_move_timer(model, third, second, FALSE));
    g_assert_false(time_model_move_timer(model, first, alarm_id, FALSE));
    g_assert_true(time_model_run(model, first) == run);
    time_model_free(model);

    model = time_model_new(settings, NULL, NULL);
    const guint32 expected[] = {alarm_id, third, second, first};
    const GList *item = time_model_entries(model);
    for (guint i = 0; i < G_N_ELEMENTS(expected); i++, item = item->next) {
        g_assert_nonnull(item);
        g_assert_cmpuint(((TimeEntry *)item->data)->id, ==, expected[i]);
    }
    g_assert_null(item);
    g_assert_nonnull(time_model_run(model, first));
    time_model_free(model);
}

static void batch_expiry(void)
{
    reset();
    TimeModel *model = time_model_new(settings, count_event, NULL);
    TimeEntry timer = {.kind = TIME_TIMER, .seconds = 120, .name = "Timer",
        .actions = {.sound = TRUE, .done_sound_disabled = TRUE}};
    guint id;
    g_assert_true(time_model_save(model, &timer, TRUE, &id));
    TimeRun *older = time_model_start(model, id);
    TimeRun *newer = time_model_start(model, id);
    g_assert_nonnull(older);
    g_assert_nonnull(newer);
    older->due_us = 1;
    newer->due_us = 2;
    time_model_tick(model);
    g_assert_cmpuint(events, ==, 2);
    g_assert_cmpint(older->snapshot.phase, ==, TIME_FINISHED);
    g_assert_cmpint(newer->snapshot.phase, ==, TIME_FINISHED);
    g_assert_cmpint(time_run_compare(older, newer), <, 0);
    /* With no default sound, only the run whose signal was requested gets an error. */
    g_assert_null(older->snapshot.event.error);
    g_assert_nonnull(newer->snapshot.event.error);
    g_assert_true(time_model_confirm_timer(model, older->snapshot.id));
    g_assert_true(time_model_run(model, newer->snapshot.id) == newer);
    g_assert_true(time_model_confirm_timer(model, newer->snapshot.id));
    g_assert_null(time_model_runs(model));
    time_model_free(model);
}

int main(int argc, char **argv)
{
    g_setenv("TZ", "Europe/Paris", TRUE);
    g_setenv("GSETTINGS_BACKEND", "memory", TRUE);
    g_test_init(&argc, &argv, NULL);
    settings = g_settings_new(SCHEMA);
    g_test_add_func("/time/legacy-snapshot", import_timer);
    g_test_add_func("/time/completion-once", finish_once);
    g_test_add_func("/time/parallel-runs", parallel_runs);
    g_test_add_func("/time/saved-timer-order", saved_timer_order);
    g_test_add_func("/time/batch-expiry", batch_expiry);
    g_test_add_func("/time/calendar-dst", calendar);
    g_test_add_func("/time/timezone-on-restart", timezone_on_restart);
    g_test_add_func("/time/calendar-rollback", calendar_rollback);
    g_test_add_func("/time/delivered-dates-on-restart", delivered_dates_on_restart);
    int result = g_test_run();
    g_object_unref(settings);
    return result;
}
