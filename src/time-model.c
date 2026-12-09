// SPDX-License-Identifier: GPL-2.0-or-later
#include "time-model.h"

#include <gio/gdesktopappinfo.h>
#include <glib/gi18n.h>
#include <glib/gstdio.h>
#include <stdlib.h>
#include <string.h>

#include "alarm-enums.h"

#define APP_SCHEMA "io.github.alarm-clock-applet"
#define ENTRY_SCHEMA APP_SCHEMA ".alarm"
#define SECOND ((gint64) G_USEC_PER_SEC)
#define SOUND_LIMIT (20 * 60)

struct _TimeModel {
    GSettings *settings;
    GList *entries;
    GList *runs;
    TimeEventFunc event;
    gpointer data;
    gchar *default_timer_sound;
    gchar *default_alarm_sound;
    gchar *default_done_sound;
    gchar *legacy_signal;
    TimeEvent done_sound;
    gchar *boot_id;
    gchar *zone;
    gint64 last_boot;
    gint64 last_wall;
};

static gint64 boot_now(void)
{
    struct timespec time;
    if (clock_gettime(CLOCK_BOOTTIME, &time) == 0)
        return time.tv_sec * SECOND + time.tv_nsec / 1000;
    return g_get_monotonic_time();
}

static gchar *calendar_zone(void)
{
    const gchar *explicit_zone = g_getenv("TZ");
    if (explicit_zone)
        return g_strdup_printf("TZ=%s", explicit_zone);

    g_autofree gchar *link = g_file_read_link("/etc/localtime", NULL);
    GStatBuf file;
    if (g_stat("/etc/localtime", &file) == 0) {
        return g_strdup_printf("%s:%" G_GUINT64_FORMAT ":%" G_GINT64_FORMAT ":%ld",
            link ? link : "", (guint64)file.st_ino, (gint64)file.st_mtime, file.st_mtim.tv_nsec);
    }
    return g_strdup(link ? link : "");
}

static GSettings *entry_settings(guint id)
{
    g_autofree gchar *path = g_strdup_printf("/io/github/alarm-clock-applet/alarm-%u/", id);
    return g_settings_new_with_path(ENTRY_SCHEMA, path);
}

static void event_stop_sound(TimeEvent *event)
{
    if (event->sound_timeout) {
        g_source_remove(event->sound_timeout);
        event->sound_timeout = 0;
    }
    if (event->player) {
        media_player_stop(event->player);
        g_clear_pointer(&event->player, media_player_free);
    }
}

static void event_clear(TimeEvent *event)
{
    event_stop_sound(event);
    g_free(event->error);
    *event = (TimeEvent) {0};
}

static void entry_clear(TimeEntry *entry)
{
    event_clear(&entry->event);
    g_clear_pointer(&entry->deliveries, g_hash_table_unref);
    g_free(entry->name);
    g_free(entry->actions.sound_uri);
    g_free(entry->actions.app_id);
    g_free(entry->actions.command);
    g_free(entry->actions.done_sound_uri);
}

static void entry_free(gpointer data)
{
    entry_clear(data);
    g_free(data);
}

static void run_free(gpointer data)
{
    TimeRun *run = data;
    entry_clear(&run->snapshot);
    g_free(run);
}

static void copy_settings(TimeEntry *target, const TimeEntry *source)
{
    target->id = source->id;
    target->kind = source->kind;
    target->seconds = source->seconds;
    target->days = source->days;
    g_free(target->name);
    target->name = g_strdup(source->name);
    g_free(target->actions.sound_uri);
    g_free(target->actions.app_id);
    g_free(target->actions.command);
    g_free(target->actions.done_sound_uri);
    target->actions = (TimeActions) {
        .sound = source->actions.sound,
        .loop = source->actions.loop,
        .launch = source->actions.launch,
        .sound_uri = g_strdup(source->actions.sound_uri),
        .app_id = g_strdup(source->actions.app_id),
        .command = g_strdup(source->actions.command),
        .done_sound_disabled = source->actions.done_sound_disabled,
        .done_sound_uri = g_strdup(source->actions.done_sound_uri),
    };
}

/* Construct the calendar date in the local time zone, including DST transition days. */
static time_t alarm_on_day(GTimeZone *zone, GDateTime *day, gint64 seconds)
{
    g_autoptr(GDateTime) local = g_date_time_new(zone,
        g_date_time_get_year(day), g_date_time_get_month(day), g_date_time_get_day_of_month(day),
        seconds / 3600, seconds / 60 % 60, seconds % 60);
    if (!local || g_date_time_get_day_of_month(local) != g_date_time_get_day_of_month(day))
        return 0;
    return g_date_time_to_unix(local);
}

static time_t calendar_alarm(GTimeZone *zone, gint64 seconds, guint days, time_t from, gboolean forward)
{
    if (seconds < 0 || seconds >= 86400)
        return 0;

    g_autoptr(GDateTime) utc = g_date_time_new_from_unix_utc(from);
    if (!utc)
        return 0;
    g_autoptr(GDateTime) local = g_date_time_to_timezone(utc, zone);
    g_autoptr(GDateTime) noon = g_date_time_new_utc(g_date_time_get_year(local),
        g_date_time_get_month(local), g_date_time_get_day_of_month(local), 12, 0, 0);

    for (gint offset = 0; offset <= 7; offset++) {
        g_autoptr(GDateTime) day = g_date_time_add_days(noon, forward ? offset : -offset);
        guint bit = 1u << (g_date_time_get_day_of_week(day) % 7);
        if (days && !(days & bit))
            continue;
        time_t at = alarm_on_day(zone, day, seconds);
        if (at && (forward ? at > from : at <= from))
            return at;
    }
    return 0;
}

static guint calendar_day(GTimeZone *zone, time_t at)
{
    if (at <= 0)
        return 0;
    g_autoptr(GDateTime) utc = g_date_time_new_from_unix_utc(at);
    if (!utc)
        return 0;
    g_autoptr(GDateTime) day = g_date_time_to_timezone(utc, zone);
    return (guint)(g_date_time_get_year(day) * 10000 + g_date_time_get_month(day) * 100 +
        g_date_time_get_day_of_month(day));
}

static guint64 delivery_key(const TimeEntry *entry, GTimeZone *zone, time_t at)
{
    /* The date and scheduled time distinguish two alarms on the same calendar day. */
    guint day = calendar_day(zone, at);
    return day ? (guint64)day * 86400 + entry->seconds : 0;
}

static gboolean was_delivered(const TimeEntry *entry, GTimeZone *zone, time_t at)
{
    guint64 key = delivery_key(entry, zone, at);
    return entry->deliveries && g_hash_table_contains(entry->deliveries, &key);
}

static void remember_delivery(TimeEntry *entry, guint64 key)
{
    if (!key)
        return;
    if (!entry->deliveries)
        entry->deliveries = g_hash_table_new_full(g_int64_hash, g_int64_equal, g_free, NULL);
    guint64 *stored = g_new(guint64, 1);
    *stored = key;
    g_hash_table_add(entry->deliveries, stored);
}

static time_t next_unfired(const TimeEntry *entry, GTimeZone *zone, time_t after)
{
    time_t at = calendar_alarm(zone, entry->seconds, entry->days, after, TRUE);
    while (at && was_delivered(entry, zone, at))
        at = calendar_alarm(zone, entry->seconds, entry->days, at, TRUE);
    return at;
}

time_t time_next_alarm_for_entry(const TimeEntry *entry, gint64 seconds, guint days, time_t after)
{
    g_autoptr(GTimeZone) zone = g_time_zone_new_local();
    TimeEntry schedule = {.seconds = seconds, .days = days, .deliveries = entry ? entry->deliveries : NULL};
    return next_unfired(&schedule, zone, after);
}

time_t time_next_alarm(gint64 seconds, guint days, time_t after)
{
    return time_next_alarm_for_entry(NULL, seconds, days, after);
}

gchar *time_alarm_label(time_t at, gboolean seconds)
{
    g_autoptr(GDateTime) date = g_date_time_new_from_unix_local(at);
    if (!date)
        return g_strdup("");
    g_autofree gchar *value = g_date_time_format(date, seconds ? "%H:%M:%S" : "%H:%M");
    g_autoptr(GDateTime) now = g_date_time_new_now_local();
    g_autoptr(GDateTime) tomorrow = g_date_time_add_days(now, 1);
    g_autofree gchar *day = NULL;
    if (g_date_time_get_year(date) == g_date_time_get_year(now) &&
        g_date_time_get_day_of_year(date) == g_date_time_get_day_of_year(now))
        day = g_strdup(_("today"));
    else if (g_date_time_get_year(date) == g_date_time_get_year(tomorrow) &&
             g_date_time_get_day_of_year(date) == g_date_time_get_day_of_year(tomorrow))
        day = g_strdup(_("tomorrow"));
    else
        day = g_date_time_format(date, _("%a, %d %b"));
    return g_strdup_printf(_("%s, %s"), day, value);
}

const GList *time_model_entries(TimeModel *model) { return model->entries; }
const GList *time_model_runs(TimeModel *model) { return model->runs; }

TimeEntry *time_model_find(TimeModel *model, TimeKind kind, guint id)
{
    for (GList *item = model->entries; item; item = item->next) {
        TimeEntry *entry = item->data;
        if (entry->kind == kind && entry->id == id)
            return entry;
    }
    return NULL;
}

TimeRun *time_model_run(TimeModel *model, guint id)
{
    for (GList *item = model->runs; item; item = item->next) {
        TimeRun *run = item->data;
        if (run->snapshot.id == id)
            return run;
    }
    return NULL;
}

gboolean time_model_timer_has_runs(TimeModel *model, guint timer_id)
{
    for (const GList *item = model->runs; item; item = item->next) {
        const TimeRun *run = item->data;
        if (run->timer_id == timer_id)
            return TRUE;
    }
    return FALSE;
}

static gint64 remaining_us(const TimeRun *run)
{
    return run->snapshot.phase == TIME_RUNNING ? MAX(0, run->due_us - boot_now()) : run->remaining_us;
}

gint64 time_run_remaining(const TimeRun *run)
{
    gint64 left = remaining_us(run);
    return left / SECOND + (left % SECOND != 0);
}

gint64 time_run_overdue(const TimeRun *run)
{
    if (run->snapshot.phase != TIME_FINISHED)
        return -1;
    if (run->due_us)
        return MAX(0, boot_now() - run->due_us) / SECOND;

    const time_t at = run->snapshot.event.at;
    return at > 0 ? MAX(0, time(NULL) - at) : 0;
}

gint time_run_compare(gconstpointer first, gconstpointer second)
{
    const TimeRun *a = first, *b = second;
    const TimePhase a_phase = a->snapshot.phase, b_phase = b->snapshot.phase;
    if (a_phase != b_phase) {
        if (a_phase == TIME_FINISHED || b_phase == TIME_FINISHED)
            return a_phase == TIME_FINISHED ? -1 : 1;
        return a_phase == TIME_RUNNING ? -1 : 1;
    }
    if (a_phase == TIME_PAUSED)
        return 0;
    gint64 a_due = a->due_us, b_due = b->due_us;
    if (a_phase == TIME_FINISHED && !a_due && !b_due) {
        a_due = a->snapshot.event.at;
        b_due = b->snapshot.event.at;
    }
    return (a_due > b_due) - (a_due < b_due);
}

gint64 time_stopwatch_elapsed(const TimeEntry *entry)
{
    gint64 segment = entry->phase == TIME_RUNNING ? MAX(0, boot_now() - entry->anchor_us) : 0;
    return (entry->elapsed_us + segment) / SECOND;
}

gboolean time_event_playing(const TimeEvent *event)
{
    return event->player && event->player->state == MEDIA_PLAYER_PLAYING;
}

static void add_string(GVariantBuilder *row, const gchar *key, const gchar *value)
{
    g_variant_builder_add(row, "{sv}", key, g_variant_new_string(value ? value : ""));
}

static const gchar *get_string(GVariant *row, const gchar *key)
{
    const gchar *value = "";
    g_variant_lookup(row, key, "&s", &value);
    return value;
}

static gboolean write_runs(TimeModel *model)
{
    GVariantBuilder list;
    g_variant_builder_init(&list, G_VARIANT_TYPE("aa{sv}"));
    for (GList *item = model->runs; item; item = item->next) {
        TimeRun *run = item->data;
        TimeEntry *entry = &run->snapshot;
        GVariantBuilder row;
        g_variant_builder_init(&row, G_VARIANT_TYPE_VARDICT);
        g_variant_builder_add(&row, "{sv}", "id", g_variant_new_uint32(entry->id));
        g_variant_builder_add(&row, "{sv}", "timer-id", g_variant_new_uint32(run->timer_id));
        add_string(&row, "name", entry->name);
        add_string(&row, "sound-uri", entry->actions.sound_uri);
        add_string(&row, "app-id", entry->actions.app_id);
        add_string(&row, "command", entry->actions.command);
        add_string(&row, "boot-id", model->boot_id);
        g_variant_builder_add(&row, "{sv}", "options", g_variant_new("(bbb)",
            entry->actions.sound, entry->actions.loop, entry->actions.launch));
        g_variant_builder_add(&row, "{sv}", "done-sound", g_variant_new("(bs)",
            entry->actions.done_sound_disabled, entry->actions.done_sound_uri ? entry->actions.done_sound_uri : ""));
        g_variant_builder_add(&row, "{sv}", "state", g_variant_new("(uxxxxxx)",
            (guint)entry->phase, (gint64)entry->started_at, entry->seconds, remaining_us(run),
            run->due_us, g_get_real_time(), (gint64)entry->event.at));
        g_variant_builder_add_value(&list, g_variant_builder_end(&row));
    }

    return g_settings_set_value(model->settings, "timer-runs", g_variant_builder_end(&list));
}

static void read_runs(TimeModel *model)
{
    g_autoptr(GVariant) list = g_settings_get_value(model->settings, "timer-runs");
    const gint64 boot = boot_now(), wall = g_get_real_time();
    for (gsize i = 0; i < g_variant_n_children(list); i++) {
        g_autoptr(GVariant) row = g_variant_get_child_value(list, i);
        guint id, phase;
        gint64 started, total, left, due, saved, event_at;
        if (!g_variant_lookup(row, "id", "u", &id) || time_model_run(model, id) ||
            !g_variant_lookup(row, "state", "(uxxxxxx)", &phase, &started, &total, &left, &due, &saved, &event_at) ||
            phase < TIME_RUNNING || phase > TIME_FINISHED || left < 0 || total <= 0 ||
            total > G_MAXINT64 / SECOND || left > total * SECOND)
            continue;

        TimeRun *run = g_new0(TimeRun, 1);
        if (!g_variant_lookup(row, "timer-id", "u", &run->timer_id))
            run->timer_id = id;
        TimeEntry *entry = &run->snapshot;
        entry->kind = TIME_TIMER;
        entry->id = id;
        entry->phase = phase;
        entry->started_at = started;
        entry->seconds = total;
        entry->name = g_strdup(get_string(row, "name"));
        entry->actions.sound_uri = g_strdup(get_string(row, "sound-uri"));
        entry->actions.app_id = g_strdup(get_string(row, "app-id"));
        entry->actions.command = g_strdup(get_string(row, "command"));
        g_variant_lookup(row, "options", "(bbb)", &entry->actions.sound,
            &entry->actions.loop, &entry->actions.launch);
        g_variant_lookup(row, "done-sound", "(bs)", &entry->actions.done_sound_disabled, &entry->actions.done_sound_uri);
        entry->event.at = event_at;
        run->remaining_us = left;
        if (phase == TIME_RUNNING || phase == TIME_FINISHED) {
            if (due && model->boot_id && g_str_equal(model->boot_id, get_string(row, "boot-id")))
                run->due_us = due;
            else if (phase == TIME_RUNNING)
                run->due_us = boot + left - MAX(0, wall - saved);
            else if (event_at > 0)
                run->due_us = boot + event_at * SECOND - wall;
        }
        model->runs = g_list_prepend(model->runs, run);
    }
    model->runs = g_list_reverse(model->runs);
}

static gboolean write_stopwatches(TimeModel *model)
{
    GVariantBuilder list;
    g_variant_builder_init(&list, G_VARIANT_TYPE("aa{sv}"));
    for (GList *item = model->entries; item; item = item->next) {
        TimeEntry *entry = item->data;
        if (entry->kind != TIME_STOPWATCH)
            continue;
        GVariantBuilder row;
        g_variant_builder_init(&row, G_VARIANT_TYPE_VARDICT);
        g_variant_builder_add(&row, "{sv}", "id", g_variant_new_uint32(entry->id));
        add_string(&row, "name", entry->name);
        add_string(&row, "boot-id", model->boot_id);
        const gint64 now = boot_now();
        g_variant_builder_add(&row, "{sv}", "state", g_variant_new("(uxxx)",
            (guint)entry->phase, entry->elapsed_us, entry->anchor_us,
            g_get_real_time() - (now - entry->anchor_us)));
        g_variant_builder_add_value(&list, g_variant_builder_end(&row));
    }
    return g_settings_set_value(model->settings, "stopwatches", g_variant_builder_end(&list));
}

static void read_stopwatches(TimeModel *model)
{
    g_autoptr(GVariant) list = g_settings_get_value(model->settings, "stopwatches");
    for (gsize i = 0; i < g_variant_n_children(list); i++) {
        g_autoptr(GVariant) row = g_variant_get_child_value(list, i);
        guint id, phase;
        gint64 elapsed, anchor, wall_anchor;
        if (!g_variant_lookup(row, "id", "u", &id) || time_model_find(model, TIME_STOPWATCH, id) ||
            !g_variant_lookup(row, "state", "(uxxx)", &phase, &elapsed, &anchor, &wall_anchor) ||
            phase > TIME_PAUSED || elapsed < 0)
            continue;
        TimeEntry *entry = g_new0(TimeEntry, 1);
        entry->kind = TIME_STOPWATCH;
        entry->id = id;
        entry->phase = phase;
        entry->name = g_strdup(get_string(row, "name"));
        entry->elapsed_us = elapsed;
        if (phase == TIME_RUNNING)
            entry->anchor_us = model->boot_id && g_str_equal(model->boot_id, get_string(row, "boot-id"))
                ? anchor : boot_now() - MAX(0, g_get_real_time() - wall_anchor);
        model->entries = g_list_append(model->entries, entry);
    }
}

static GVariant *write_deliveries(const TimeEntry *entry)
{
    GVariantBuilder values;
    g_variant_builder_init(&values, G_VARIANT_TYPE("at"));
    if (entry->deliveries) {
        GHashTableIter iter;
        gpointer key;
        g_hash_table_iter_init(&iter, entry->deliveries);
        while (g_hash_table_iter_next(&iter, &key, NULL))
            g_variant_builder_add(&values, "t", *(guint64 *)key);
    }
    return g_variant_builder_end(&values);
}

static gboolean write_clock_state(GSettings *config, const TimeEntry *entry, const gchar *zone)
{
    return g_settings_set_boolean(config, "active", entry->enabled) &&
        g_settings_set_int64(config, "timestamp", entry->deadline) &&
        g_settings_set_int64(config, "started-at", entry->started_at) &&
        g_settings_set(config, "clock-state", "(xxb)", (gint64)entry->delivered_at,
            (gint64)entry->event.at, entry->snoozed) &&
        g_settings_set_value(config, "clock-deliveries", write_deliveries(entry)) &&
        g_settings_set_string(config, "clock-zone", zone);
}

static gboolean save_clock_state(TimeModel *model, const TimeEntry *entry)
{
    g_autoptr(GSettings) config = entry_settings(entry->id);
    g_settings_delay(config);
    if (!write_clock_state(config, entry, model->zone))
        return FALSE;
    g_settings_apply(config);
    return TRUE;
}

static gboolean write_definitions(TimeModel *model, const TimeEntry *omit, const TimeEntry *append)
{
    GVariantBuilder ids;
    g_variant_builder_init(&ids, G_VARIANT_TYPE("au"));
    for (GList *item = model->entries; item; item = item->next) {
        const TimeEntry *entry = item->data;
        if (entry->kind != TIME_STOPWATCH && entry != omit)
            g_variant_builder_add(&ids, "u", entry->id);
    }
    if (append)
        g_variant_builder_add(&ids, "u", append->id);
    return g_settings_set_value(model->settings, "alarms", g_variant_builder_end(&ids));
}

static TimeEntry *read_definition(guint id, GSettings *config)
{
    TimeEntry *entry = g_new0(TimeEntry, 1);
    entry->id = id;
    entry->kind = g_settings_get_enum(config, "type") == ALARM_TYPE_TIMER ? TIME_TIMER : TIME_ALARM;
    entry->name = g_settings_get_string(config, "message");
    entry->seconds = g_settings_get_int64(config, "time");
    entry->days = g_settings_get_flags(config, "repeat");
    entry->enabled = g_settings_get_boolean(config, "active");
    entry->deadline = g_settings_get_int64(config, "timestamp");
    entry->started_at = g_settings_get_int64(config, "started-at");
    entry->actions.sound_uri = g_settings_get_string(config, "sound-file");
    entry->actions.loop = g_settings_get_boolean(config, "sound-repeat");
    entry->actions.command = g_settings_get_string(config, "command");
    if (entry->kind == TIME_TIMER)
        g_settings_get(config, "done-sound", "(bs)", &entry->actions.done_sound_disabled, &entry->actions.done_sound_uri);

    g_autoptr(GVariant) options = g_settings_get_user_value(config, "completion-actions");
    if (options) {
        g_variant_get(options, "(bbs)", &entry->actions.sound, &entry->actions.launch, &entry->actions.app_id);
    } else {
        const gint old = g_settings_get_enum(config, "notify-type");
        entry->actions.sound = old == ALARM_NOTIFY_SOUND;
        entry->actions.launch = old == ALARM_NOTIFY_COMMAND;
        entry->actions.app_id = g_strdup("");
        g_settings_set(config, "completion-actions", "(bbs)", entry->actions.sound, entry->actions.launch, "");
    }

    if (entry->kind == TIME_ALARM) {
        gint64 last, pending;
        g_settings_get(config, "clock-state", "(xxb)", &last, &pending, &entry->snoozed);
        entry->delivered_at = last;
        entry->event.at = pending;
        g_autoptr(GVariant) deliveries = g_settings_get_value(config, "clock-deliveries");
        GVariantIter iter;
        g_variant_iter_init(&iter, deliveries);
        guint64 key;
        while (g_variant_iter_next(&iter, "t", &key))
            remember_delivery(entry, key);
    }
    return entry;
}

static gint by_start(gconstpointer first, gconstpointer second)
{
    const TimeRun *a = first, *b = second;
    return (a->snapshot.started_at < b->snapshot.started_at) - (a->snapshot.started_at > b->snapshot.started_at);
}

static void import_run(TimeModel *model, const TimeEntry *entry)
{
    const gint64 deadline = entry->deadline;
    gint64 started = entry->started_at;
    if (!started && entry->seconds > 0 && entry->seconds < deadline)
        started = deadline - entry->seconds;
    if (deadline <= 0 || started <= 0 || started >= deadline ||
        deadline - started > G_MAXINT64 / SECOND || time_model_run(model, entry->id) ||
        time_model_timer_has_runs(model, entry->id))
        return;

    TimeRun *run = g_new0(TimeRun, 1);
    run->timer_id = entry->id;
    copy_settings(&run->snapshot, entry);
    run->snapshot.seconds = deadline - started;
    run->snapshot.started_at = started;
    run->snapshot.phase = TIME_RUNNING;
    const gint64 wall = g_get_real_time();
    const gint64 left = CLAMP(deadline - wall / SECOND, 0, run->snapshot.seconds);
    run->due_us = boot_now() + MAX(0, left * SECOND - wall % SECOND);
    model->runs = g_list_insert_sorted(model->runs, run, by_start);
}

TimeModel *time_model_new(GSettings *settings, TimeEventFunc event, gpointer data)
{
    TimeModel *model = g_new0(TimeModel, 1);
    model->settings = g_object_ref(settings);
    model->event = event;
    model->data = data;
    if (g_file_get_contents("/proc/sys/kernel/random/boot_id", &model->boot_id, NULL, NULL))
        g_strstrip(model->boot_id);

    model->zone = calendar_zone();
    model->last_boot = boot_now();
    model->last_wall = g_get_real_time();
    const time_t now = model->last_wall / SECOND;
    g_autoptr(GTimeZone) zone = g_time_zone_new_local();
    read_runs(model);
    read_stopwatches(model);
    g_autoptr(GVariant) ids = g_settings_get_value(settings, "alarms");
    gsize count;
    const guint32 *values = g_variant_get_fixed_array(ids, &count, sizeof(guint32));
    for (gsize i = 0; i < count; i++) {
        if (time_model_find(model, TIME_TIMER, values[i]) || time_model_find(model, TIME_ALARM, values[i]))
            continue;
        g_autoptr(GSettings) config = entry_settings(values[i]);
        TimeEntry *entry = read_definition(values[i], config);
        model->entries = g_list_append(model->entries, entry);
        if (entry->kind == TIME_TIMER && entry->enabled) {
            import_run(model, entry);
            if (write_runs(model)) {
                g_settings_sync();
                g_settings_set_boolean(config, "active", FALSE);
            }
            entry->enabled = FALSE;
        } else if (entry->kind == TIME_ALARM) {
            g_autofree gchar *previous_zone = g_settings_get_string(config, "clock-zone");
            const gboolean zone_changed = g_strcmp0(previous_zone, model->zone) != 0;
            const gboolean legacy = !*previous_zone;
            if (!entry->deliveries && entry->delivered_at)
                remember_delivery(entry, delivery_key(entry, zone, entry->delivered_at));
            gboolean changed = zone_changed;
            if (entry->enabled && !entry->snoozed) {
                time_t next = next_unfired(entry, zone, now);
                if (entry->deadline <= 0 ||
                    (!legacy && (zone_changed || (next && next < entry->deadline)))) {
                    entry->started_at = now;
                    entry->deadline = next;
                    changed = TRUE;
                }
            }
            if (changed)
                save_clock_state(model, entry);
        }
    }
    return model;
}

void time_model_set_sound_defaults(TimeModel *model, const gchar *timer, const gchar *alarm,
                                   const gchar *done, const gchar *legacy_signal)
{
    g_free(model->default_timer_sound);
    g_free(model->default_alarm_sound);
    g_free(model->default_done_sound);
    g_free(model->legacy_signal);
    model->default_timer_sound = g_strdup(timer);
    model->default_alarm_sound = g_strdup(alarm);
    model->default_done_sound = g_strdup(done);
    model->legacy_signal = g_strdup(legacy_signal);
}

const gchar *time_model_signal_uri(const TimeModel *model, TimeKind kind, const gchar *uri)
{
    if (uri && *uri && g_strcmp0(uri, model->legacy_signal) != 0)
        return uri;
    return kind == TIME_TIMER ? model->default_timer_sound : model->default_alarm_sound;
}

const gchar *time_model_default_done_sound(const TimeModel *model)
{
    return model->default_done_sound;
}

void time_model_free(TimeModel *model)
{
    if (!model)
        return;
    write_runs(model);
    write_stopwatches(model);
    g_settings_sync();
    g_list_free_full(model->runs, run_free);
    g_list_free_full(model->entries, entry_free);
    g_object_unref(model->settings);
    g_free(model->default_timer_sound);
    g_free(model->default_alarm_sound);
    g_free(model->default_done_sound);
    g_free(model->legacy_signal);
    event_clear(&model->done_sound);
    g_free(model->boot_id);
    g_free(model->zone);
    g_free(model);
}

static guint available_id(TimeModel *model, TimeKind kind)
{
    for (guint id = 0; ; id++) {
        if (kind == TIME_STOPWATCH) {
            if (!time_model_find(model, kind, id))
                return id;
        } else if (!time_model_find(model, TIME_TIMER, id) && !time_model_find(model, TIME_ALARM, id) &&
                   !time_model_run(model, id) && !time_model_timer_has_runs(model, id)) {
            return id;
        }
    }
}

static gboolean write_definition(GSettings *config, const TimeEntry *entry, const gchar *zone)
{
    const TimeActions *actions = &entry->actions;
    return g_settings_set_enum(config, "type", entry->kind == TIME_TIMER ? ALARM_TYPE_TIMER : ALARM_TYPE_CLOCK) &&
        g_settings_set_string(config, "message", entry->name) &&
        g_settings_set_int64(config, "time", entry->seconds) &&
        g_settings_set_flags(config, "repeat", entry->days) &&
        g_settings_set_string(config, "sound-file", actions->sound_uri ? actions->sound_uri : "") &&
        g_settings_set_boolean(config, "sound-repeat", actions->loop) &&
        g_settings_set_string(config, "command", actions->command ? actions->command : "") &&
        g_settings_set_enum(config, "notify-type", actions->launch && !actions->sound ? ALARM_NOTIFY_COMMAND : ALARM_NOTIFY_SOUND) &&
        g_settings_set(config, "completion-actions", "(bbs)", actions->sound, actions->launch,
            actions->app_id ? actions->app_id : "") &&
        (entry->kind != TIME_TIMER || g_settings_set(config, "done-sound", "(bs)",
            actions->done_sound_disabled, actions->done_sound_uri ? actions->done_sound_uri : "")) &&
        write_clock_state(config, entry, zone);
}

gboolean time_model_save(TimeModel *model, const TimeEntry *draft, gboolean create, guint *id)
{
    TimeEntry *old = create ? NULL : time_model_find(model, draft->kind, draft->id);
    if (!create && !old)
        return FALSE;
    TimeEntry value = *draft;
    value.id = create ? available_id(model, draft->kind) : draft->id;

    if (draft->kind == TIME_STOPWATCH) {
        if (create) {
            old = g_new0(TimeEntry, 1);
            old->id = value.id;
            old->kind = TIME_STOPWATCH;
            model->entries = g_list_prepend(model->entries, old);
        }
        gchar *previous = old->name;
        old->name = g_strdup(value.name);
        if (!write_stopwatches(model)) {
            g_free(old->name);
            old->name = previous;
            if (create) {
                model->entries = g_list_remove(model->entries, old);
                entry_free(old);
            }
            return FALSE;
        }
        g_free(previous);
    } else {
        if (create && !g_settings_is_writable(model->settings, "alarms"))
            return FALSE;
        if (old) {
            value.enabled = old->enabled;
            value.event = old->event;
            value.delivered_at = old->delivered_at;
            value.deliveries = old->deliveries;
            value.deadline = old->deadline;
            value.started_at = old->started_at;
            value.snoozed = old->snoozed;
        } else if (value.kind == TIME_ALARM) {
            value.enabled = TRUE;
        }
        if (value.kind == TIME_ALARM &&
            (!old || old->seconds != value.seconds || old->days != value.days)) {
            value.delivered_at = 0;
            if (value.enabled) {
                value.started_at = time(NULL);
                value.deadline = time_next_alarm_for_entry(&value, value.seconds, value.days, value.started_at);
                value.snoozed = FALSE;
            }
        }

        g_autoptr(GSettings) config = entry_settings(value.id);
        g_settings_delay(config);
        if (!write_definition(config, &value, model->zone))
            return FALSE;
        g_settings_apply(config);
        if (create && !write_definitions(model, NULL, &value))
            return FALSE;
        if (!old) {
            old = g_new0(TimeEntry, 1);
            model->entries = g_list_append(model->entries, old);
        }
        copy_settings(old, &value);
        old->enabled = value.enabled;
        old->deadline = value.deadline;
        old->started_at = value.started_at;
        old->snoozed = value.snoozed;
        old->delivered_at = value.delivered_at;

    }
    if (id)
        *id = value.id;
    return TRUE;
}

gboolean time_model_delete(TimeModel *model, TimeKind kind, guint id)
{
    TimeEntry *entry = time_model_find(model, kind, id);
    if (!entry)
        return FALSE;
    if (kind == TIME_STOPWATCH) {
        GList *link = g_list_find(model->entries, entry);
        gint position = g_list_position(model->entries, link);
        model->entries = g_list_delete_link(model->entries, link);
        if (!write_stopwatches(model)) {
            model->entries = g_list_insert(model->entries, entry, position);
            return FALSE;
        }
    } else {
        if (!write_definitions(model, entry, NULL))
            return FALSE;
        model->entries = g_list_remove(model->entries, entry);
    }
    entry_free(entry);
    return TRUE;
}

gboolean time_model_move_timer(TimeModel *model, guint id, guint target_id, gboolean after)
{
    TimeEntry *entry = time_model_find(model, TIME_TIMER, id);
    TimeEntry *target = time_model_find(model, TIME_TIMER, target_id);
    if (!entry || !target)
        return FALSE;
    if (entry == target)
        return TRUE;

    GList *source = g_list_find(model->entries, entry);
    GList *before = g_list_find(model->entries, target);
    if (after)
        before = before->next;
    if (source == before || source->next == before)
        return TRUE;

    gint position = g_list_position(model->entries, source);
    model->entries = g_list_delete_link(model->entries, source);
    model->entries = g_list_insert_before(model->entries, before, entry);
    if (write_definitions(model, NULL, NULL))
        return TRUE;

    model->entries = g_list_remove(model->entries, entry);
    model->entries = g_list_insert(model->entries, entry, position);
    return FALSE;
}

gboolean time_model_enable(TimeModel *model, guint id, gboolean enabled)
{
    TimeEntry *entry = time_model_find(model, TIME_ALARM, id);
    if (!entry)
        return FALSE;
    if (entry->enabled == enabled)
        return TRUE;
    TimeEntry state = *entry;
    state.enabled = enabled;
    state.snoozed = FALSE;
    state.started_at = enabled ? time(NULL) : 0;
    g_autoptr(GTimeZone) zone = g_time_zone_new_local();
    state.deadline = enabled ? next_unfired(&state, zone, state.started_at) : 0;
    if (!save_clock_state(model, &state))
        return FALSE;
    *entry = state;
    return TRUE;
}

TimeRun *time_model_start(TimeModel *model, guint timer_id)
{
    TimeEntry *setting = time_model_find(model, TIME_TIMER, timer_id);
    if (!setting || setting->seconds < 1 || setting->seconds > 359999)
        return NULL;
    TimeRun *run = g_new0(TimeRun, 1);
    run->timer_id = timer_id;
    copy_settings(&run->snapshot, setting);
    if (time_model_run(model, timer_id))
        run->snapshot.id = available_id(model, TIME_TIMER);
    run->snapshot.started_at = time(NULL);
    run->snapshot.phase = TIME_RUNNING;
    run->due_us = boot_now() + setting->seconds * SECOND;
    model->runs = g_list_prepend(model->runs, run);
    if (!write_runs(model)) {
        model->runs = g_list_delete_link(model->runs, model->runs);
        run_free(run);
        return NULL;
    }
    return run;
}

gboolean time_model_run_toggle(TimeModel *model, guint id)
{
    TimeRun *run = time_model_run(model, id);
    if (!run || run->snapshot.phase == TIME_FINISHED)
        return FALSE;

    TimePhase phase = run->snapshot.phase;
    gint64 left = run->remaining_us, due = run->due_us;
    if (phase == TIME_RUNNING) {
        const gint64 next = remaining_us(run);
        if (!next) {
            time_model_tick(model);
            return FALSE;
        }
        run->remaining_us = next;
        run->snapshot.phase = TIME_PAUSED;
    } else {
        run->due_us = boot_now() + left;
        run->snapshot.phase = TIME_RUNNING;
    }
    if (write_runs(model))
        return TRUE;
    run->snapshot.phase = phase;
    run->remaining_us = left;
    run->due_us = due;
    return FALSE;
}

gboolean time_model_stop(TimeModel *model, guint id)
{
    TimeRun *run = time_model_run(model, id);
    if (!run)
        return FALSE;
    GList *link = g_list_find(model->runs, run);
    gint position = g_list_position(model->runs, link);
    model->runs = g_list_delete_link(model->runs, link);
    if (!write_runs(model)) {
        model->runs = g_list_insert(model->runs, run, position);
        return FALSE;
    }
    run_free(run);
    return TRUE;
}

static gboolean stopwatch_set(TimeModel *model, guint id, gboolean reset)
{
    TimeEntry *entry = time_model_find(model, TIME_STOPWATCH, id);
    if (!entry)
        return FALSE;
    TimeEntry old = *entry;
    if (reset) {
        entry->elapsed_us = 0;
        entry->anchor_us = 0;
        entry->phase = TIME_READY;
    } else if (entry->phase == TIME_RUNNING) {
        entry->elapsed_us += MAX(0, boot_now() - entry->anchor_us);
        entry->phase = TIME_PAUSED;
    } else {
        entry->anchor_us = boot_now();
        entry->phase = TIME_RUNNING;
    }
    if (write_stopwatches(model))
        return TRUE;
    *entry = old;
    return FALSE;
}

gboolean time_model_stopwatch_toggle(TimeModel *model, guint id)
{
    return stopwatch_set(model, id, FALSE);
}

gboolean time_model_stopwatch_reset(TimeModel *model, guint id)
{
    return stopwatch_set(model, id, TRUE);
}

static void event_error(TimeEvent *event, const gchar *message, GError *error)
{
    const gchar *detail = error ? error->message : NULL;
    g_autofree gchar *current = detail ? g_strdup_printf("%s\n%s", message, detail) : g_strdup(message);
    gchar *next = event->error ? g_strjoin("\n", event->error, current, NULL) : g_strdup(current);
    g_free(event->error);
    event->error = next;
}

static void play_error(MediaPlayer *player, GError *error, gpointer data)
{
    event_error(data, _("Could not play the signal."), error);
}

static gboolean stop_sound(gpointer data)
{
    TimeEvent *event = data;
    event->sound_timeout = 0;
    if (event->player)
        media_player_stop(event->player);
    return G_SOURCE_REMOVE;
}

static void start_sound(TimeEvent *event, const gchar *uri, gboolean loop)
{
    if (uri && *uri) {
        g_autoptr(GFile) file = g_file_new_for_commandline_arg(uri);
        if (g_file_is_native(file) && g_file_query_exists(file, NULL)) {
            g_autofree gchar *normalized = g_file_get_uri(file);
            event->player = media_player_new(normalized, loop, NULL, NULL, play_error, event);
        }
    }
    if (event->player) {
        media_player_start(event->player);
        event->sound_timeout = g_timeout_add_seconds(SOUND_LIMIT, stop_sound, event);
    } else {
        event_error(event, _("The selected sound is unavailable."), NULL);
    }
}

gboolean time_model_confirm_timer(TimeModel *model, guint id)
{
    TimeRun *run = time_model_run(model, id);
    if (!run || run->snapshot.phase != TIME_FINISHED)
        return FALSE;

    const TimeActions *actions = &run->snapshot.actions;
    gboolean play = !actions->done_sound_disabled;
    g_autofree gchar *uri = g_strdup(actions->done_sound_uri);
    if (!time_model_stop(model, id))
        return FALSE;
    if (play) {
        event_clear(&model->done_sound);
        start_sound(&model->done_sound, uri && *uri ? uri : model->default_done_sound, FALSE);
    }
    return TRUE;
}

static void start_actions(TimeModel *model, TimeEntry *entry, gboolean play_sound)
{
    const TimeActions *actions = &entry->actions;
    if (play_sound && actions->sound)
        start_sound(&entry->event, time_model_signal_uri(model, entry->kind, actions->sound_uri), actions->loop);
    if (actions->launch) {
        g_autoptr(GError) error = NULL;
        gboolean success = FALSE;
        if (actions->app_id && *actions->app_id) {
            g_autoptr(GDesktopAppInfo) app = g_desktop_app_info_new(actions->app_id);
            if (app)
                success = g_app_info_launch(G_APP_INFO(app), NULL, NULL, &error);
        } else if (actions->command && *actions->command) {
            success = g_spawn_command_line_async(actions->command, &error);
        }
        if (!success)
            event_error(&entry->event, _("Could not launch the application."), error);
    }
    if (model->event)
        model->event(entry->kind, entry->id, entry->name, model->data);
}

gboolean time_model_confirm_alarm(TimeModel *model, guint id)
{
    TimeEntry *entry = time_model_find(model, TIME_ALARM, id);
    if (!entry || !entry->event.at)
        return FALSE;
    TimeEntry state = *entry;
    state.event.at = 0;
    if (!save_clock_state(model, &state))
        return FALSE;
    event_clear(&entry->event);
    return TRUE;
}

void time_model_clear_events(TimeModel *model, gboolean snooze)
{
    GList *item = model->runs;
    while (item) {
        TimeRun *run = item->data;
        item = item->next;
        if (run->snapshot.phase != TIME_FINISHED)
            continue;
        if (!snooze) {
            time_model_stop(model, run->snapshot.id);
            continue;
        }
        TimeRun previous = *run;
        run->snapshot.event.at = 0;
        run->snapshot.phase = TIME_RUNNING;
        run->snapshot.started_at = time(NULL);
        run->snapshot.seconds = 5 * 60;
        run->due_us = boot_now() + run->snapshot.seconds * SECOND;
        if (write_runs(model))
            event_clear(&run->snapshot.event);
        else
            *run = previous;
    }

    for (item = model->entries; item; item = item->next) {
        TimeEntry *entry = item->data;
        if (entry->kind != TIME_ALARM || !entry->event.at)
            continue;
        if (!snooze) {
            time_model_confirm_alarm(model, entry->id);
            continue;
        }
        TimeEntry state = *entry;
        state.event = (TimeEvent) {0};
        state.enabled = TRUE;
        state.snoozed = TRUE;
        state.started_at = time(NULL);
        state.deadline = state.started_at + 9 * 60;
        if (save_clock_state(model, &state)) {
            event_clear(&entry->event);
            *entry = state;
        }
    }
}

gboolean time_model_has_events(TimeModel *model)
{
    for (GList *item = model->runs; item; item = item->next) {
        const TimeRun *run = item->data;
        if (run->snapshot.phase == TIME_FINISHED)
            return TRUE;
    }
    for (GList *item = model->entries; item; item = item->next) {
        const TimeEntry *entry = item->data;
        if (entry->kind == TIME_ALARM && entry->event.at)
            return TRUE;
    }
    return FALSE;
}

/* Return the time elapsed since the first unacknowledged expiry, or -1. */
gint64 time_model_timer_overdue(TimeModel *model)
{
    gint64 overdue = -1;
    for (const GList *item = model->runs; item; item = item->next) {
        const gint64 elapsed = time_run_overdue(item->data);
        overdue = MAX(overdue, elapsed);
    }
    return overdue;
}

/* Changing the wall clock changes calendar times. CLOCK_BOOTTIME deadlines are unaffected. */
static gboolean calendar_changed(TimeModel *model, gint64 wall, gint64 boot)
{
    if (model->last_wall && wall / SECOND == model->last_wall / SECOND &&
        boot - model->last_boot < SECOND)
        return FALSE;
    g_autofree gchar *zone = calendar_zone();
    gboolean changed = model->last_wall &&
        (llabs((wall - model->last_wall) - (boot - model->last_boot)) > 2 * SECOND ||
         g_strcmp0(model->zone, zone) != 0);
    g_free(model->zone);
    model->zone = g_steal_pointer(&zone);
    model->last_wall = wall;
    model->last_boot = boot;
    return changed;
}

void time_model_tick(TimeModel *model)
{
    const gint64 wall = g_get_real_time(), boot = boot_now();
    const time_t now = wall / SECOND;
    const gboolean changed = calendar_changed(model, wall, boot);
    if (changed) {
        write_runs(model);
        write_stopwatches(model);
    }
    GQueue expired = G_QUEUE_INIT;
    TimeRun *latest = NULL;
    for (GList *item = model->runs; item; item = item->next) {
        TimeRun *run = item->data;
        if (run->snapshot.phase == TIME_RUNNING && run->due_us <= boot) {
            run->remaining_us = 0;
            run->snapshot.phase = TIME_FINISHED;
            run->snapshot.event.at = MAX(1, now - (boot - run->due_us) / SECOND);
            g_queue_push_tail(&expired, run);
            if (!latest || run->due_us > latest->due_us)
                latest = run;
        }
    }
    if (latest) {
        write_runs(model);
        g_settings_sync();
        /* Replacing the signal preserves the expiry time and pending acknowledgement. */
        for (GList *item = model->runs; item; item = item->next) {
            TimeRun *run = item->data;
            event_stop_sound(&run->snapshot.event);
        }
        while (!g_queue_is_empty(&expired)) {
            TimeRun *run = g_queue_pop_head(&expired);
            start_actions(model, &run->snapshot, run == latest);
        }
    }

    g_autoptr(GTimeZone) zone = NULL;
    for (GList *item = model->entries; item; item = item->next) {
        TimeEntry *entry = item->data;
        if (entry->kind != TIME_ALARM || !entry->enabled)
            continue;
        if (changed && !entry->snoozed) {
            if (!zone)
                zone = g_time_zone_new_local();
            entry->started_at = now;
            entry->deadline = next_unfired(entry, zone, now);
            save_clock_state(model, entry);
            continue;
        }
        if (entry->deadline <= 0 || entry->deadline > now)
            continue;
        if (!zone)
            zone = g_time_zone_new_local();
        time_t at = entry->deadline;
        if (entry->days && !entry->snoozed)
            at = MAX(at, calendar_alarm(zone, entry->seconds, entry->days, now, FALSE));
        gboolean deliver = entry->snoozed || !was_delivered(entry, zone, at);
        if (deliver) {
            event_clear(&entry->event);
            entry->event.at = at;
            entry->delivered_at = at;
            if (!entry->snoozed)
                remember_delivery(entry, delivery_key(entry, zone, at));
        }
        entry->snoozed = FALSE;
        entry->enabled = entry->days != 0;
        entry->started_at = entry->enabled ? now : 0;
        entry->deadline = entry->enabled ? next_unfired(entry, zone, now) : 0;
        save_clock_state(model, entry);
        g_settings_sync();
        if (deliver)
            start_actions(model, entry, TRUE);
    }
}

static void add_status(GVariantBuilder *result, const TimeEntry *entry,
                       gint64 remaining, gint64 total, gint64 elapsed)
{
    GVariantBuilder row;
    g_variant_builder_init(&row, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&row, "{sv}", "id", g_variant_new_int32((gint32)entry->id));
    add_string(&row, "name", entry->name);
    add_string(&row, "type", entry->kind == TIME_TIMER ? "timer" : "clock");
    g_variant_builder_add(&row, "{sv}", "remaining_seconds", g_variant_new_int64(remaining));
    if (entry->started_at > 0) {
        g_variant_builder_add(&row, "{sv}", "started_at", g_variant_new_int64(entry->started_at));
        g_variant_builder_add(&row, "{sv}", "total_seconds", g_variant_new_int64(total));
        g_variant_builder_add(&row, "{sv}", "elapsed_seconds", g_variant_new_int64(elapsed));
    }
    g_variant_builder_add_value(result, g_variant_builder_end(&row));
}

void time_model_add_status(TimeModel *model, GVariantBuilder *result)
{
    const time_t now = time(NULL);
    for (GList *item = model->runs; item; item = item->next) {
        const TimeRun *run = item->data;
        gint64 left = time_run_remaining(run);
        if (run->snapshot.phase == TIME_RUNNING && left > 0)
            add_status(result, &run->snapshot, left, run->snapshot.seconds,
                CLAMP(run->snapshot.seconds - left, 0, run->snapshot.seconds));
    }
    for (GList *item = model->entries; item; item = item->next) {
        const TimeEntry *entry = item->data;
        if (entry->kind != TIME_ALARM || !entry->enabled || entry->deadline <= now)
            continue;
        const gint64 total = MAX(0, entry->deadline - entry->started_at);
        add_status(result, entry, entry->deadline - now, total, CLAMP(now - entry->started_at, 0, total));
    }
}

const TimeEntry *time_model_nearest(TimeModel *model, gint64 *remaining)
{
    const TimeEntry *nearest = NULL;
    *remaining = 0;
    const time_t now = time(NULL);
    for (GList *item = model->runs; item; item = item->next) {
        const TimeRun *run = item->data;
        const gint64 left = time_run_remaining(run);
        if (run->snapshot.phase == TIME_RUNNING && left > 0 && (!nearest || left < *remaining)) {
            nearest = &run->snapshot;
            *remaining = left;
        }
    }
    for (GList *item = model->entries; item; item = item->next) {
        const TimeEntry *entry = item->data;
        if (entry->kind != TIME_ALARM || !entry->enabled || entry->deadline <= now)
            continue;
        const gint64 left = entry->deadline - now;
        if (!nearest || left < *remaining) {
            nearest = entry;
            *remaining = left;
        }
    }
    return nearest;
}
