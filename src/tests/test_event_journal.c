// SPDX-License-Identifier: GPL-2.0-or-later
#include <glib/gstdio.h>
#include <unistd.h>

#include "time-model.h"

#define SCHEMA "io.github.alarm-clock-applet"

static GSettings *settings;
static gchar *profile;
static gchar *journal_path;
static gchar *launch_log;
static gchar *launch_command;
static const gchar *signal_file;
static guint events;
static guint sound_starts;
static gboolean refuse_run_write;
static gboolean refuse_clock_write;

gboolean __real_g_settings_set_value(GSettings *settings, const gchar *key, GVariant *value);
void __real_g_settings_apply(GSettings *settings);

gboolean __wrap_g_settings_set_value(GSettings *config, const gchar *key, GVariant *value)
{
    if (refuse_run_write && g_str_equal(key, "timer-runs")) {
        g_variant_unref(g_variant_ref_sink(value));
        return FALSE;
    }
    return __real_g_settings_set_value(config, key, value);
}

void __wrap_g_settings_apply(GSettings *config)
{
    if (!refuse_clock_write)
        __real_g_settings_apply(config);
}

MediaPlayer *__wrap_media_player_new(const gchar *uri, gboolean loop, MediaPlayerStateChangeCallback state_callback,
                                    gpointer data, MediaPlayerErrorHandler error_handler, gpointer error_data)
{
    return g_new0(MediaPlayer, 1);
}

void __wrap_media_player_start(MediaPlayer *player)
{
    sound_starts++;
    media_player_set_state(player, MEDIA_PLAYER_PLAYING);
}

static void count_event(TimeKind kind, guint id, const gchar *name, gpointer data)
{
    events++;
}

static void reset(void)
{
    g_unlink(journal_path);
    g_unlink(launch_log);
    g_settings_reset(settings, "alarms");
    g_settings_reset(settings, "timer-runs");
    events = 0;
    sound_starts = 0;
}

static guint launches(void)
{
    g_autofree gchar *contents = NULL;
    gsize size = 0;
    g_file_get_contents(launch_log, &contents, &size, NULL);
    return size;
}

static void tick_until(TimeModel *model, gboolean (*condition)(TimeEvent *), TimeEvent *event)
{
    gint64 deadline = g_get_monotonic_time() + 5 * G_USEC_PER_SEC;
    while (!condition(event) && g_get_monotonic_time() < deadline) {
        g_usleep(10000);
        time_model_tick(model);
    }
    g_assert_true(condition(event));
}

static gboolean had_error(TimeEvent *event)
{
    return event->storage_error != NULL;
}

static gboolean launched_once(TimeEvent *event)
{
    return launches() >= 1;
}

static gboolean launched_twice(TimeEvent *event)
{
    return launches() >= 2;
}

static gboolean journal_exists(TimeEvent *event)
{
    return g_file_test(journal_path, G_FILE_TEST_IS_REGULAR);
}

static void block_journal(void)
{
    g_assert_cmpint(g_mkdir(journal_path, 0700), ==, 0);
    g_test_expect_message(NULL, G_LOG_LEVEL_WARNING, "Event journal write failed:*");
}

static void unblock_journal(void)
{
    g_test_assert_expected_messages();
    g_assert_cmpint(g_rmdir(journal_path), ==, 0);
}

static TimeRun *start_timer(TimeModel *model)
{
    const TimeEntry timer = {.kind = TIME_TIMER, .seconds = 30, .name = "Private Timer",
        .actions = {.sound = TRUE, .sound_uri = (gchar *)signal_file,
            .launch = TRUE, .command = launch_command, .done_sound_disabled = TRUE}};
    guint id;
    g_assert_true(time_model_save(model, &timer, TRUE, &id));
    TimeRun *run = time_model_start(model, id);
    g_assert_nonnull(run);
    return run;
}

static TimeEntry *start_alarm(TimeModel *model)
{
    const TimeEntry alarm = {.kind = TIME_ALARM, .seconds = 9 * 3600, .name = "Private Alarm",
        .actions = {.sound = TRUE, .sound_uri = (gchar *)signal_file, .launch = TRUE, .command = launch_command}};
    guint id;
    g_assert_true(time_model_save(model, &alarm, TRUE, &id));
    TimeEntry *entry = time_model_find(model, TIME_ALARM, id);
    entry->deadline = time(NULL) - 1;
    g_autofree gchar *path = g_strdup_printf("/io/github/alarm-clock-applet/alarm-%u/", id);
    g_autoptr(GSettings) config = g_settings_new_with_path(SCHEMA ".alarm", path);
    g_assert_true(g_settings_set_int64(config, "timestamp", entry->deadline));
    return entry;
}

static void retry_and_replay(void)
{
    reset();
    TimeModel *model = time_model_new(settings, count_event, NULL);
    TimeRun *timer = start_timer(model);
    TimeEntry *alarm = start_alarm(model);
    guint run_id = timer->snapshot.id, alarm_id = alarm->id;
    g_autoptr(GVariant) before = g_settings_get_value(settings, "timer-runs");
    timer->due_us = 1;

    refuse_run_write = refuse_clock_write = TRUE;
    block_journal();
    time_model_tick(model);
    g_assert_cmpuint(events, ==, 2);
    g_assert_cmpuint(sound_starts, ==, 2);
    g_assert_cmpint(timer->snapshot.phase, ==, TIME_FINISHED);
    g_assert_cmpint(alarm->event.at, >, 0);
    g_assert_nonnull(timer->snapshot.event.id);
    g_assert_nonnull(alarm->event.id);
    g_autofree gchar *timer_id = g_strdup(timer->snapshot.event.id);
    g_autofree gchar *clock_id = g_strdup(alarm->event.id);
    tick_until(model, had_error, &timer->snapshot.event);
    g_assert_nonnull(alarm->event.storage_error);
    g_assert_cmpuint(launches(), ==, 0);
    unblock_journal();

    tick_until(model, launched_twice, NULL);
    g_assert_cmpuint(events, ==, 2);
    g_assert_cmpuint(launches(), ==, 2);
    g_assert_cmpuint(sound_starts, ==, 2);
    g_assert_null(timer->snapshot.event.storage_error);
    g_assert_null(alarm->event.storage_error);
    g_autofree gchar *contents = NULL;
    g_assert_true(g_file_get_contents(journal_path, &contents, NULL, NULL));
    g_assert_null(strstr(contents, "Private"));
    g_assert_null(strstr(contents, launch_command));

    time_model_free(model);
    refuse_run_write = refuse_clock_write = FALSE;
    g_assert_true(g_settings_set_value(settings, "timer-runs", before));
    model = time_model_new(settings, count_event, NULL);
    timer = time_model_run(model, run_id);
    alarm = time_model_find(model, TIME_ALARM, alarm_id);
    g_assert_cmpstr(timer->snapshot.event.id, ==, timer_id);
    g_assert_cmpstr(alarm->event.id, ==, clock_id);
    g_assert_false(alarm->enabled);
    g_assert_cmpint(timer->snapshot.phase, ==, TIME_FINISHED);
    for (guint i = 0; i < 10; i++) {
        time_model_tick(model);
        g_usleep(10000);
    }
    g_assert_cmpuint(events, ==, 2);
    g_assert_cmpuint(launches(), ==, 2);

    g_assert_true(time_model_confirm_timer(model, run_id));
    guint preset_id = 0;
    TimeRun *next = time_model_start(model, preset_id);
    g_assert_nonnull(next);
    g_assert_cmpuint(next->snapshot.id, ==, run_id);
    next->due_us = 1;
    time_model_tick(model);
    g_assert_cmpstr(next->snapshot.event.id, !=, timer_id);
    time_model_free(model);
}

static void replace_while_waiting(void)
{
    reset();
    TimeModel *model = time_model_new(settings, count_event, NULL);
    TimeEntry *alarm = start_alarm(model);
    block_journal();
    time_model_tick(model);
    tick_until(model, had_error, &alarm->event);
    g_autofree gchar *first_id = g_strdup(alarm->event.id);

    alarm->snooze = (TimeSnooze) {.started_at = time(NULL) - 540,
        .wall_due_us = g_get_real_time(), .due_us = 1};
    time_model_tick(model);
    g_assert_cmpuint(events, ==, 2);
    g_assert_cmpuint(sound_starts, ==, 2);
    g_assert_cmpstr(alarm->event.id, !=, first_id);
    g_assert_cmpuint(launches(), ==, 0);

    unblock_journal();
    tick_until(model, launched_once, NULL);
    for (guint i = 0; i < 10; i++) {
        time_model_tick(model);
        g_usleep(10000);
    }
    g_assert_cmpuint(events, ==, 2);
    g_assert_cmpuint(sound_starts, ==, 2);
    g_assert_cmpuint(launches(), ==, 1);
    time_model_free(model);
}

static void close_while_waiting(gconstpointer data)
{
    const gboolean delete_alarm = GPOINTER_TO_INT(data);
    reset();
    TimeModel *model = time_model_new(settings, count_event, NULL);
    TimeRun *timer = start_timer(model);
    TimeEntry *alarm = start_alarm(model);
    const guint run_id = timer->snapshot.id, alarm_id = alarm->id;
    g_autoptr(GVariant) before_run = g_settings_get_value(settings, "timer-runs");
    g_autoptr(GVariant) before_alarm = g_settings_get_value(settings, "alarms");
    timer->due_us = 1;

    refuse_run_write = refuse_clock_write = TRUE;
    block_journal();
    time_model_tick(model);
    g_assert_cmpuint(events, ==, 2);
    tick_until(model, had_error, &alarm->event);
    g_assert_true(time_model_confirm_timer(model, run_id));
    if (delete_alarm)
        g_assert_true(time_model_delete(model, TIME_ALARM, alarm_id));
    else
        g_assert_true(time_model_confirm_alarm(model, alarm_id));
    g_assert_false(time_model_has_events(model));

    unblock_journal();
    tick_until(model, journal_exists, NULL);
    time_model_free(model);
    refuse_run_write = refuse_clock_write = FALSE;
    g_assert_true(g_settings_set_value(settings, "timer-runs", before_run));
    g_assert_true(g_settings_set_value(settings, "alarms", before_alarm));
    model = time_model_new(settings, count_event, NULL);
    time_model_tick(model);
    g_assert_null(time_model_run(model, run_id));
    alarm = time_model_find(model, TIME_ALARM, alarm_id);
    if (delete_alarm) {
        g_assert_null(alarm);
        TimeEntry new_alarm = {.kind = TIME_ALARM, .seconds = 10 * 3600, .name = "New alarm"};
        guint new_id;
        g_assert_true(time_model_save(model, &new_alarm, TRUE, &new_id));
        g_assert_cmpuint(new_id, ==, alarm_id);
        time_model_free(model);
        model = time_model_new(settings, count_event, NULL);
        g_assert_nonnull(time_model_find(model, TIME_ALARM, alarm_id));
    } else {
        g_assert_nonnull(alarm);
        g_assert_cmpint(alarm->event.at, ==, 0);
        g_assert_false(alarm->enabled);
    }
    g_assert_false(time_model_has_events(model));
    g_assert_cmpuint(events, ==, 2);
    g_assert_cmpuint(launches(), ==, 0);
    time_model_free(model);
}

int main(int argc, char **argv)
{
    profile = g_dir_make_tmp("alarm-clock-journal-test.XXXXXX", NULL);
    g_assert_nonnull(profile);
    g_setenv("XDG_CONFIG_HOME", profile, TRUE);
    g_setenv("GSETTINGS_BACKEND", "memory", TRUE);
    g_setenv("TZ", "Europe/Paris", TRUE);
    g_test_init(&argc, &argv, NULL);
    settings = g_settings_new(SCHEMA);
    g_autofree gchar *directory = g_build_filename(profile, "alarm-clock-applet", NULL);
    g_assert_cmpint(g_mkdir(directory, 0700), ==, 0);
    journal_path = g_build_filename(directory, "event-journal", NULL);
    launch_log = g_build_filename(profile, "launched", NULL);
    g_autofree gchar *script = g_build_filename(profile, "launch.sh", NULL);
    g_assert_true(g_file_set_contents(script, "printf x >> \"$1\"\n", -1, NULL));
    signal_file = script;
    g_autofree gchar *quoted_script = g_shell_quote(script);
    g_autofree gchar *quoted_log = g_shell_quote(launch_log);
    launch_command = g_strdup_printf("/bin/sh %s %s", quoted_script, quoted_log);

    g_test_add_func("/journal/retry-and-replay", retry_and_replay);
    g_test_add_data_func("/journal/confirm-while-waiting", GINT_TO_POINTER(FALSE), close_while_waiting);
    g_test_add_data_func("/journal/delete-while-waiting", GINT_TO_POINTER(TRUE), close_while_waiting);
    g_test_add_func("/journal/replace-while-waiting", replace_while_waiting);
    int result = g_test_run();

    g_object_unref(settings);
    g_unlink(script);
    g_unlink(launch_log);
    g_unlink(journal_path);
    g_rmdir(directory);
    g_rmdir(profile);
    g_free(launch_command);
    g_free(launch_log);
    g_free(journal_path);
    g_free(profile);
    return result;
}
