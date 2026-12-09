// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Copyright (C) 2007-2008 Johannes H. Jensen <joh@pseudoberries.com>
 * Copyright (C) 2022 Tasos Sahanidis <code@tasossah.com>
 */

#include "alarm-applet.h"
#include "prefs.h"
#include "time-style.h"
#include "util.h"

#ifdef GDK_WINDOWING_WAYLAND
#include <gdk/gdkwayland.h>
#endif

#define APP_ID "io.github.alarm-clock-applet"
#define STATUS_INTERFACE "io.github.alarm_clock_applet.TimerStatus"
#define NOTIFICATION_SERVICE "org.freedesktop.Notifications"
#define NOTIFICATION_PATH "/org/freedesktop/Notifications"
#define NOTIFICATION_CAPABILITIES_TIMEOUT_MS 1000
#define NOTIFICATION_SEND_TIMEOUT_MS 5000
#define TRAY_TIMER_ARRAY "a(uxsssb)"
#define RINGING_FRAME_COUNT 12
#define RINGING_FRAME_DURATION_MS 50

typedef struct {
    TimeKind kind;
    guint id;
    gchar *event_id;
} NoticeTarget;

typedef struct {
    AlarmApplet *applet;
    GCancellable *cancel;
    NoticeTarget *target;
    gchar *summary;
    gchar *owner;
    guint generation;
} NoticeRequest;

static const gchar *const preferred_sound_paths[] = {
    "sounds/mate/default/alerts",
    "sounds/gnome/default/alerts",
    "sounds/ubuntu/notifications",
    NULL,
};

static const gchar *const generic_sound_paths[] = {
    "sounds/freedesktop/stereo",
    NULL,
};

static const gchar *const ignored_sounds[] = {
    "audio-channel", "network", "device", "trash", "suspend", "dialog",
    "power", "screen-capture", "window-question", "onboard", NULL,
};

static GList *load_sounds(const gchar *const *paths, const gchar *const *ignore)
{
    const gchar *supported[] = { "audio", "video", "application/ogg", NULL };
    GList *sounds = NULL;
    for(const gchar *const *dir = g_get_system_data_dirs(); *dir; dir++) {
        for(const gchar *const *path = paths; *path; path++) {
            g_autofree gchar *filename = g_build_filename(*dir, *path, NULL);
            if(!g_file_test(filename, G_FILE_TEST_IS_DIR))
                continue;

            g_autoptr(GFile) folder = g_file_new_for_path(filename);
            g_autofree gchar *uri = g_file_get_uri(folder);
            GList *additional = alarm_list_entry_list_new(NULL, uri, supported, ignore);
            sounds = g_list_concat(sounds, additional);
        }
    }
    return sounds;
}

static AlarmListEntry *builtin_sound(const gchar *resource, const gchar *name)
{
    g_autofree gchar *filename = alarm_applet_get_data_path(resource);
    if(!filename)
        return NULL;

    g_autoptr(GFile) file = g_file_new_for_path(filename);
    AlarmListEntry *sound = g_new0(AlarmListEntry, 1);
    sound->name = g_strdup(name);
    sound->data = g_file_get_uri(file);
    sound->icon = g_strdup("audio-x-generic-symbolic");
    return sound;
}

static void init_sounds(AlarmApplet *applet)
{
    applet->sounds = load_sounds(preferred_sound_paths, NULL);
    if(!applet->sounds)
        applet->sounds = load_sounds(generic_sound_paths, ignored_sounds);

    const AlarmListEntry *system_sound = applet->sounds ? applet->sounds->data : NULL;
    AlarmListEntry *classic_blip = builtin_sound("time-done-blip.wav", _("Classic blip"));
    AlarmListEntry *soft_chime = builtin_sound("time-soft-chime.wav", _("Soft chime"));
    AlarmListEntry *standard = builtin_sound("standard.ogg", _("Standard"));
    AlarmListEntry *blip = builtin_sound("blip.ogg", _("Blip"));
    if(classic_blip)
        applet->sounds = g_list_prepend(applet->sounds, classic_blip);
    if(soft_chime)
        applet->sounds = g_list_prepend(applet->sounds, soft_chime);
    if(standard)
        applet->sounds = g_list_prepend(applet->sounds, standard);
    if(blip)
        applet->sounds = g_list_prepend(applet->sounds, blip);

    const gchar *alarm_uri = soft_chime ? soft_chime->data : system_sound ? system_sound->data : NULL;
    const gchar *timer_uri = blip ? blip->data : alarm_uri;
    const gchar *done_uri = standard ? standard->data : classic_blip ? classic_blip->data : timer_uri;

    /* The old form stored the bundled sound URI even when the default was selected. */
    g_autoptr(GFile) chime_file = soft_chime ? g_file_new_for_uri(soft_chime->data) : NULL;
    g_autoptr(GFile) directory = chime_file ? g_file_get_parent(chime_file) : NULL;
    g_autoptr(GFile) legacy_file = directory ? g_file_get_child(directory, "time-signal.wav") : NULL;
    g_autofree gchar *legacy_uri = legacy_file ? g_file_get_uri(legacy_file) : NULL;
    time_model_set_sound_defaults(applet->model, timer_uri, alarm_uri, done_uri, legacy_uri);
}

gboolean alarm_applet_indicator_supports_label(AlarmApplet *applet)
{
    if(!applet->indicator_connected)
        return FALSE;

    const gchar *desktop = g_getenv("XDG_CURRENT_DESKTOP");
    if(desktop) {
        g_auto(GStrv) environments = g_strsplit(desktop, ":", -1);
        for(gchar **entry = environments; *entry; entry++) {
            if(!g_ascii_strcasecmp(*entry, "KDE") || !g_ascii_strcasecmp(*entry, "Plasma"))
                return FALSE;
        }
    }
    return TRUE;
}

static void set_ringing_frame(AlarmApplet *applet)
{
    g_autofree gchar *name = g_strdup_printf(APP_ICON ".ringing-%02u", applet->ringing_frame);
    app_indicator_set_attention_icon(applet->app_indicator, name);
}

static gboolean advance_ringing_frame(gpointer data)
{
    AlarmApplet *applet = data;
    applet->ringing_frame = (applet->ringing_frame + 1) % RINGING_FRAME_COUNT;
    set_ringing_frame(applet);
    return G_SOURCE_CONTINUE;
}

static void refresh_ringing_animation(AlarmApplet *applet, gboolean pending)
{
    gboolean animate = FALSE;
    if(pending)
        g_object_get(gtk_settings_get_default(), "gtk-enable-animations", &animate, NULL);

    if(animate && !applet->ringing_id) {
        applet->ringing_id = g_timeout_add(RINGING_FRAME_DURATION_MS, advance_ringing_frame, applet);
    } else if(!animate && applet->ringing_id) {
        g_clear_handle_id(&applet->ringing_id, g_source_remove);
        applet->ringing_frame = 0;
        set_ringing_frame(applet);
    }
}

static void refresh_status(AlarmApplet *applet)
{
    const gboolean pending = time_model_has_events(applet->model);
    g_simple_action_set_enabled(applet->action_stop_all, pending);
    g_simple_action_set_enabled(applet->action_snooze_all, pending);
    app_indicator_set_status(applet->app_indicator,
                             pending ? APP_INDICATOR_STATUS_ATTENTION : APP_INDICATOR_STATUS_ACTIVE);
    refresh_ringing_animation(applet, pending);

    const gboolean supports_label = alarm_applet_indicator_supports_label(applet);
    const gint64 overdue = pending && supports_label ? time_model_timer_overdue(applet->model) : -1;
    if(overdue >= 0) {
        g_autofree gchar *label = format_overdue(overdue);
        app_indicator_set_label(applet->app_indicator, label, overdue >= 3600 ? "+00:00:00" : "+00:00");
        return;
    }

    gint64 remaining;
    const TimeEntry *nearest = supports_label && prefs_show_label_get(applet)
        ? time_model_nearest(applet->model, &remaining)
        : NULL;
    const gboolean short_timer = nearest && nearest->kind == TIME_TIMER && nearest->seconds < 3600;
    g_autofree gchar *label = nearest ? format_duration(remaining, !short_timer) : NULL;
    app_indicator_set_label(applet->app_indicator, label, short_timer ? "00:00" : "00:00:00");
}

static void indicator_connection_changed(AppIndicator *indicator, gboolean connected, gpointer data)
{
    AlarmApplet *applet = data;
    applet->indicator_connected = connected;
    refresh_status(applet);
}

static gboolean tick(gpointer data)
{
    AlarmApplet *applet = data;
    time_model_tick(applet->model);
    time_window_refresh(applet->window);
    refresh_status(applet);
    return G_SOURCE_CONTINUE;
}

static gboolean window_background(AlarmApplet *applet)
{
    GtkWindow *window = time_window_widget(applet->window);
    if(!gtk_widget_get_mapped(GTK_WIDGET(window)))
        return TRUE;

    GdkWindow *surface = gtk_widget_get_window(GTK_WIDGET(window));
    if(surface && (gdk_window_get_state(surface) & GDK_WINDOW_STATE_ICONIFIED))
        return TRUE;

    if(gtk_window_is_active(window))
        return FALSE;

    /* A modal form counts as part of the active window. */
    g_autoptr(GList) windows = gtk_window_list_toplevels();
    for(const GList *item = windows; item; item = item->next) {
        GtkWindow *active = item->data;
        if(!gtk_window_is_active(active))
            continue;
        for(GtkWindow *owner = gtk_window_get_transient_for(active); owner; owner = gtk_window_get_transient_for(owner)) {
            if(owner == window)
                return FALSE;
        }
    }
    return TRUE;
}

static const gchar *notification_event_id(TimeModel *model, TimeKind kind, guint id)
{
    if(kind == TIME_TIMER) {
        const TimeRun *run = time_model_run(model, id);
        return run ? run->snapshot.event.id : NULL;
    }
    const TimeEntry *entry = time_model_find(model, kind, id);
    return entry ? entry->event.id : NULL;
}

static void notice_target_free(gpointer data)
{
    NoticeTarget *target = data;
    g_free(target->event_id);
    g_free(target);
}

static void notice_request_free(NoticeRequest *request)
{
    g_clear_pointer(&request->target, notice_target_free);
    g_object_unref(request->cancel);
    g_free(request->summary);
    g_free(request->owner);
    g_free(request);
}

static void notification_sent(GObject *source, GAsyncResult *result, gpointer data)
{
    NoticeRequest *request = data;
    g_autoptr(GError) error = NULL;
    g_autoptr(GVariant) reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, &error);
    if(!g_cancellable_is_cancelled(request->cancel)) {
        AlarmApplet *applet = request->applet;
        if(!reply) {
            g_debug("Notification delivery failed (%s, %d)", g_quark_to_string(error->domain), error->code);
        } else if(request->owner && request->generation == applet->notification_generation &&
                  g_strcmp0(request->owner, applet->notification_owner) == 0) {
            guint32 id;
            g_variant_get(reply, "(u)", &id);
            g_hash_table_replace(applet->notification_targets, GUINT_TO_POINTER(id),
                                 g_steal_pointer(&request->target));
        }
    }
    notice_request_free(request);
}

static void notification_capabilities(GObject *source, GAsyncResult *result, gpointer data)
{
    NoticeRequest *request = data;
    GDBusConnection *connection = G_DBUS_CONNECTION(source);
    g_autoptr(GDBusMessage) reply = g_dbus_connection_send_message_with_reply_finish(connection, result, NULL);
    if(g_cancellable_is_cancelled(request->cancel)) {
        notice_request_free(request);
        return;
    }

    AlarmApplet *applet = request->applet;
    const gchar *actions[] = { NULL, NULL, NULL };
    if(reply && g_dbus_message_get_message_type(reply) == G_DBUS_MESSAGE_TYPE_METHOD_RETURN) {
        const gchar *sender = g_dbus_message_get_sender(reply);
        GVariant *body = g_dbus_message_get_body(reply);
        if(sender && g_strcmp0(sender, applet->notification_owner) == 0 &&
           body && g_variant_is_of_type(body, G_VARIANT_TYPE("(as)"))) {
            g_autofree const gchar **capabilities = NULL;
            g_variant_get(body, "(^a&s)", &capabilities);
            if(g_strv_contains(capabilities, "actions")) {
                actions[0] = "open";
                actions[1] = _("Open");
                request->owner = g_strdup(sender);
                request->generation = applet->notification_generation;
            }
        }
    }

    GVariantBuilder hints;
    g_variant_builder_init(&hints, G_VARIANT_TYPE_VARDICT);
    g_dbus_connection_call(connection, request->owner ? request->owner : NOTIFICATION_SERVICE,
                           NOTIFICATION_PATH, NOTIFICATION_SERVICE, "Notify",
                           g_variant_new("(susss^asa{sv}i)", _("Alarm Clock"), 0u,
                                         ALARM_CLOCK_DATADIR "/icons/hicolor/96x96/apps/" APP_ICON ".png",
                                         request->summary, "", actions, &hints, -1),
                           G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, NOTIFICATION_SEND_TIMEOUT_MS,
                           request->cancel, notification_sent, request);
}

static void notification_signal(GDBusConnection *connection, const gchar *sender, const gchar *path,
                                const gchar *interface, const gchar *signal, GVariant *parameters,
                                gpointer data)
{
    AlarmApplet *applet = data;
    if(g_strcmp0(sender, applet->notification_owner) != 0)
        return;

    guint32 id;
    if(g_str_equal(signal, "NotificationClosed") && g_variant_is_of_type(parameters, G_VARIANT_TYPE("(uu)"))) {
        g_variant_get_child(parameters, 0, "u", &id);
        g_hash_table_remove(applet->notification_targets, GUINT_TO_POINTER(id));
    } else if(g_str_equal(signal, "ActionInvoked") && g_variant_is_of_type(parameters, G_VARIANT_TYPE("(us)"))) {
        const gchar *action;
        g_variant_get(parameters, "(u&s)", &id, &action);
        const NoticeTarget *target = g_hash_table_lookup(applet->notification_targets, GUINT_TO_POINTER(id));
        if(target && g_str_equal(action, "open")) {
            const gchar *current = notification_event_id(applet->model, target->kind, target->id);
            const guint entry_id = current && g_strcmp0(current, target->event_id) == 0 ? target->id : G_MAXUINT;
            time_window_open_event(applet->window, target->kind, entry_id);
        }
    }
}

static void notification_owner_appeared(GDBusConnection *connection, const gchar *name,
                                        const gchar *owner, gpointer data)
{
    AlarmApplet *applet = data;
    applet->notification_owner = g_strdup(owner);
}

static void notification_owner_vanished(GDBusConnection *connection, const gchar *name, gpointer data)
{
    AlarmApplet *applet = data;
    g_clear_pointer(&applet->notification_owner, g_free);
    applet->notification_generation++;
    g_hash_table_remove_all(applet->notification_targets);
}

static void init_notifications(AlarmApplet *applet)
{
    GDBusConnection *connection = g_application_get_dbus_connection(G_APPLICATION(applet->application));
    if(!connection)
        return;

    applet->notification_cancel = g_cancellable_new();
    applet->notification_targets = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, notice_target_free);
    applet->notification_watch = g_bus_watch_name_on_connection(connection, NOTIFICATION_SERVICE,
        G_BUS_NAME_WATCHER_FLAGS_NONE, notification_owner_appeared, notification_owner_vanished, applet, NULL);
    applet->notification_subscription = g_dbus_connection_signal_subscribe(connection, NOTIFICATION_SERVICE,
        NOTIFICATION_SERVICE, NULL, NOTIFICATION_PATH, NULL, G_DBUS_SIGNAL_FLAGS_NONE, notification_signal, applet, NULL);
}

static void stop_notifications(AlarmApplet *applet)
{
    if(!applet->notification_cancel)
        return;

    g_cancellable_cancel(applet->notification_cancel);
    g_clear_object(&applet->notification_cancel);
    g_bus_unwatch_name(applet->notification_watch);
    GDBusConnection *connection = g_application_get_dbus_connection(G_APPLICATION(applet->application));
    g_dbus_connection_signal_unsubscribe(connection, applet->notification_subscription);
    g_clear_pointer(&applet->notification_targets, g_hash_table_unref);
    g_clear_pointer(&applet->notification_owner, g_free);
}

static void show_event(TimeKind kind, guint id, const gchar *name, gpointer data)
{
    AlarmApplet *applet = data;
    if(!applet->notification_cancel || !window_background(applet))
        return;

    const gboolean timer = kind == TIME_TIMER;
    NoticeRequest *request = g_new0(NoticeRequest, 1);
    request->applet = applet;
    request->cancel = g_object_ref(applet->notification_cancel);
    request->target = g_new(NoticeTarget, 1);
    *request->target = (NoticeTarget) { kind, id, g_strdup(notification_event_id(applet->model, kind, id)) };
    request->summary = g_strdup_printf(timer ? _("Time is up · %s") : _("Alarm rang · %s"),
                                       name && *name ? name : _("Untitled"));
    GDBusConnection *connection = g_application_get_dbus_connection(G_APPLICATION(applet->application));
    /* Keep the reply sender so actions are only sent to the server that advertised them. */
    g_autoptr(GDBusMessage) call = g_dbus_message_new_method_call(NOTIFICATION_SERVICE, NOTIFICATION_PATH,
                                                                NOTIFICATION_SERVICE, "GetCapabilities");
    g_dbus_connection_send_message_with_reply(connection, call, G_DBUS_SEND_MESSAGE_FLAGS_NONE,
        NOTIFICATION_CAPABILITIES_TIMEOUT_MS, NULL, request->cancel, notification_capabilities, request);
}

static void action_clear(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    AlarmApplet *applet = data;
    time_model_clear_events(applet->model, action == applet->action_snooze_all);
    tick(applet);
}

static void action_show_window(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    AlarmApplet *applet = data;
    GtkWindow *window = time_window_widget(applet->window);
    guint32 timestamp = gtk_get_current_event_time();
#ifdef GDK_WINDOWING_WAYLAND
    /* AppIndicators can omit the click timestamp. Mutter uses monotonic milliseconds. */
    if(timestamp == GDK_CURRENT_TIME && GDK_IS_WAYLAND_DISPLAY(gtk_widget_get_display(GTK_WIDGET(window))))
        timestamp = (guint32)(g_get_monotonic_time() / G_TIME_SPAN_MILLISECOND);
#endif
    time_window_refresh(applet->window);
    gtk_widget_show(GTK_WIDGET(window));
    gtk_window_present_with_time(window, timestamp);
}

static void action_settings(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    AlarmApplet *applet = data;
    time_window_show(applet->window);
    time_window_show_settings(applet->window);
}

static void action_about(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    AlarmApplet *applet = data;
    if(applet->about_dialog) {
        gtk_window_present(GTK_WINDOW(applet->about_dialog));
        return;
    }

    static const gchar *const authors[] = {
        "Alexander Sinyagin",
        "Johannes H. Jensen",
        "Tasos Sahanidis",
        "Arnaud Soyez",
        "Chow Loong Jin",
        "Kamal Mostafa",
        NULL,
    };
    g_autofree gchar *comments = g_strdup_printf(
        "%s\n\n%s",
        _("Timers, stopwatches, and alarms for Linux."),
        _("AI-assisted development"));
    GtkWidget *dialog = g_object_new(GTK_TYPE_ABOUT_DIALOG,
                                     "transient-for", time_window_widget(applet->window),
                                     "modal", TRUE, "destroy-with-parent", TRUE,
                                     "program-name", _("Alarm Clock"),
                                     "version", VERSION, "logo-icon-name", APP_ICON,
                                     "comments", comments,
                                     "website", "https://miralexsky.github.io/alarm-clock/",
                                     "website-label", _("Project website"),
                                     "copyright", "© Alexander Sinyagin\n"
                                                  "© 2007–2015 Johannes H. Jensen\n"
                                                  "© 2022–2023 Tasos Sahanidis",
                                     "authors", authors, "license-type", GTK_LICENSE_GPL_2_0, NULL);
    applet->about_dialog = dialog;
    g_signal_connect(dialog, "destroy", G_CALLBACK(gtk_widget_destroyed), &applet->about_dialog);
    g_signal_connect(dialog, "response", G_CALLBACK(gtk_widget_destroy), NULL);

    GtkWidget *source_link = gtk_link_button_new_with_label("https://github.com/MirAlexSky/alarm-clock",
                                                           _("Source code on GitHub"));
    gtk_widget_set_halign(source_link, GTK_ALIGN_CENTER);
    GtkWidget *content = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
    gtk_box_pack_end(GTK_BOX(content), source_link, FALSE, FALSE, 0);
    gtk_widget_show(source_link);
    gtk_window_present(GTK_WINDOW(dialog));
}

static void action_quit(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    AlarmApplet *applet = data;
    GList *windows = gtk_window_list_toplevels();
    for(GList *item = windows; item; item = item->next)
        g_object_ref(item->data);

    /* Let the nested dialog loops return to the main loop first. */
    for(GList *item = windows; item; item = item->next) {
        if(GTK_IS_DIALOG(item->data) && gtk_widget_get_visible(item->data))
            gtk_dialog_response(GTK_DIALOG(item->data), GTK_RESPONSE_CANCEL);
    }
    g_list_free_full(windows, g_object_unref);
    g_application_quit(G_APPLICATION(applet->application));
}

static void append_menu_item(GtkWidget *menu, const gchar *label, const gchar *action)
{
    GtkWidget *item = gtk_menu_item_new_with_mnemonic(label);
    gtk_actionable_set_action_name(GTK_ACTIONABLE(item), action);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
}

static void init_indicator(AlarmApplet *applet)
{
    const GActionEntry actions[] = {
        { "stop_all", action_clear },
        { "snooze_all", action_clear },
        { "show_alarms_list", action_show_window },
        { "settings", action_settings },
        { "about", action_about },
        { "quit", action_quit },
    };
    GActionMap *map = G_ACTION_MAP(applet->application);
    g_action_map_add_action_entries(map, actions, G_N_ELEMENTS(actions), applet);
    applet->action_stop_all = G_SIMPLE_ACTION(g_action_map_lookup_action(map, "stop_all"));
    applet->action_snooze_all = G_SIMPLE_ACTION(g_action_map_lookup_action(map, "snooze_all"));

    applet->status_menu = g_object_ref_sink(gtk_menu_new());
    gtk_widget_insert_action_group(applet->status_menu, "app", G_ACTION_GROUP(applet->application));
    append_menu_item(applet->status_menu, _("Snooze all alarms"), "app.snooze_all");
    append_menu_item(applet->status_menu, _("Stop all alarms"), "app.stop_all");
    gtk_menu_shell_append(GTK_MENU_SHELL(applet->status_menu), gtk_separator_menu_item_new());
    append_menu_item(applet->status_menu, C_("tray menu", "Open"), "app.show_alarms_list");
    append_menu_item(applet->status_menu, _("Settings"), "app.settings");
    gtk_menu_shell_append(GTK_MENU_SHELL(applet->status_menu), gtk_separator_menu_item_new());
    append_menu_item(applet->status_menu, _("Quit"), "app.quit");
    gtk_widget_show_all(applet->status_menu);

    applet->app_indicator = app_indicator_new_with_path(PACKAGE_NAME, APP_ICON,
                                                        APP_INDICATOR_CATEGORY_APPLICATION_STATUS,
                                                        ALARM_CLOCK_DATADIR "/icons");
    app_indicator_set_title(applet->app_indicator, _("Alarm Clock"));
    set_ringing_frame(applet);
    app_indicator_set_menu(applet->app_indicator, GTK_MENU(applet->status_menu));
    g_signal_connect(applet->app_indicator, "connection-changed", G_CALLBACK(indicator_connection_changed), applet);
}

typedef enum { TRAY_SOUNDING, TRAY_FINISHED, TRAY_RUNNING, TRAY_PAUSED } TrayTimerGroup;

typedef struct {
    const TimeRun *run;
    TrayTimerGroup group;
} TrayTimer;

static TrayTimerGroup tray_timer_group(const TimeEntry *entry)
{
    if(entry->phase == TIME_FINISHED)
        return time_event_playing(&entry->event) ? TRAY_SOUNDING : TRAY_FINISHED;
    return entry->phase == TIME_RUNNING ? TRAY_RUNNING : TRAY_PAUSED;
}

static gint compare_tray_timers(gconstpointer first, gconstpointer second)
{
    const TrayTimer *a = first, *b = second;
    if(a->group != b->group)
        return a->group < b->group ? -1 : 1;
    if(a->group == TRAY_RUNNING) {
        gint64 a_due = a->run->due_us, b_due = b->run->due_us;
        return (a_due > b_due) - (a_due < b_due);
    }
    return 0;
}

static GVariant *tray_timers(TimeModel *model)
{
    const gchar *const statuses[] = {
        [TRAY_SOUNDING] = N_("Signal is playing"),
        [TRAY_FINISHED] = N_("Time is up"),
        [TRAY_RUNNING] = N_("Counting down"),
        [TRAY_PAUSED] = N_("Paused"),
    };
    g_autoptr(GArray) timers = g_array_new(FALSE, FALSE, sizeof(TrayTimer));
    for(const GList *item = time_model_runs(model); item; item = item->next) {
        const TimeRun *run = item->data;
        TrayTimer timer = { run, tray_timer_group(&run->snapshot) };
        g_array_append_val(timers, timer);
    }
    g_array_sort(timers, compare_tray_timers);

    GVariantBuilder rows;
    g_variant_builder_init(&rows, G_VARIANT_TYPE(TRAY_TIMER_ARRAY));
    for(guint i = 0; i < timers->len; i++) {
        const TrayTimer *timer = &g_array_index(timers, TrayTimer, i);
        const TimeEntry *entry = &timer->run->snapshot;
        g_autofree gchar *digits = entry->phase == TIME_FINISHED ? format_overdue(time_run_overdue(timer->run)) :
            format_duration(time_run_remaining(timer->run), entry->seconds >= 3600);
        g_variant_builder_add(&rows, "(uxsssb)", entry->id, (gint64)entry->started_at,
                              entry->name && *entry->name ? entry->name : _("Untitled"),
                              _(statuses[timer->group]), digits, timer->group == TRAY_SOUNDING);
    }
    /* The extension needs the old labels until GNOME reloads it. */
    return g_variant_new("(sss" TRAY_TIMER_ARRAY ")", _("Running timers"), _("No running timers"),
                         _("Open timers"), &rows);
}

static void status_method_call(GDBusConnection *connection, const gchar *sender, const gchar *object_path,
                               const gchar *interface_name, const gchar *method_name, GVariant *parameters,
                               GDBusMethodInvocation *invocation, gpointer data)
{
    AlarmApplet *applet = data;
    if(g_str_equal(method_name, "GetTrayTimers")) {
        g_dbus_method_invocation_return_value(invocation, tray_timers(applet->model));
        return;
    }
    if(g_str_equal(method_name, "OpenTrayTimer")) {
        guint32 id;
        gint64 started_at;
        g_variant_get(parameters, "(ux)", &id, &started_at);
        const TimeRun *run = time_model_run(applet->model, id);
        /* Selecting the legacy row opens the list of timer runs. */
        time_window_open_event(applet->window, TIME_TIMER,
                               run && run->snapshot.started_at == started_at ? id : G_MAXUINT);
        g_dbus_method_invocation_return_value(invocation, NULL);
        return;
    }
    GVariantBuilder result;
    g_variant_builder_init(&result, G_VARIANT_TYPE("aa{sv}"));
    time_model_add_status(applet->model, &result);
    g_dbus_method_invocation_return_value(invocation, g_variant_new("(aa{sv})", &result));
}

static void register_status(AlarmApplet *applet)
{
    GApplication *application = G_APPLICATION(applet->application);
    GDBusConnection *connection = g_application_get_dbus_connection(application);
    if(!connection)
        return;

    static const GDBusInterfaceVTable vtable = { .method_call = status_method_call };
    g_autoptr(GError) error = NULL;
    g_autoptr(GDBusNodeInfo) info = g_dbus_node_info_new_for_xml(
        "<node><interface name='" STATUS_INTERFACE "'>"
        "<method name='GetActiveTimers'><arg name='timers' type='aa{sv}' direction='out'/></method>"
        "<method name='GetTrayTimers'>"
        "<arg name='title' type='s' direction='out'/>"
        "<arg name='empty' type='s' direction='out'/>"
        "<arg name='open' type='s' direction='out'/>"
        "<arg name='runs' type='" TRAY_TIMER_ARRAY "' direction='out'/>"
        "</method>"
        "<method name='OpenTrayTimer'>"
        "<arg name='id' type='u' direction='in'/>"
        "<arg name='started_at' type='x' direction='in'/>"
        "</method>"
        "</interface></node>", &error);
    if(info) {
        applet->status_registration = g_dbus_connection_register_object(
            connection, g_application_get_dbus_object_path(application), info->interfaces[0],
            &vtable, applet, NULL, &error);
    }

    if(error)
        g_warning("Timer status API: %s", error->message);
}

static void startup(GApplication *application, gpointer data)
{
    AlarmApplet *applet = data;
    g_application_hold(application);

#ifdef ENABLE_GCONF_MIGRATION
    if(!g_spawn_command_line_sync("alarm-clock-applet-gconf-migration", NULL, NULL, NULL, NULL))
        g_spawn_command_line_sync("./gconf-migration/alarm-clock-applet-gconf-migration", NULL, NULL, NULL, NULL);
#endif

    gst_init(NULL, NULL);
    init_notifications(applet);
    applet->settings_global = g_settings_new(APP_ID);
    applet->model = time_model_new(applet->settings_global, show_event, applet);
    init_sounds(applet);
    time_style_init(applet->settings_global);
    init_indicator(applet);
    applet->window = time_window_new(applet, applet->model);

    register_status(applet);
    tick(applet);
    applet->tick_id = g_timeout_add(250, tick, applet);
}

static void shutdown(GApplication *application, gpointer data)
{
    AlarmApplet *applet = data;
    if(applet->tick_id)
        g_source_remove(applet->tick_id);
    g_clear_handle_id(&applet->ringing_id, g_source_remove);
    if(applet->status_registration)
        g_dbus_connection_unregister_object(g_application_get_dbus_connection(application), applet->status_registration);

    stop_notifications(applet);

    if(applet->window)
        gtk_widget_destroy(GTK_WIDGET(time_window_widget(applet->window)));
    if(applet->app_indicator)
        g_signal_handlers_disconnect_by_data(applet->app_indicator, applet);
    g_clear_object(&applet->app_indicator);
    if(applet->status_menu)
        gtk_widget_destroy(applet->status_menu);
    g_clear_object(&applet->status_menu);
    alarm_list_entry_list_free(&applet->sounds);
    time_model_free(applet->model);
    g_clear_object(&applet->settings_global);
    g_application_release(application);
}

static void activate(GApplication *application, gpointer data)
{
    AlarmApplet *applet = data;
    time_window_show(applet->window);
}

static gint handle_local_options(GApplication *application, GVariantDict *options, gpointer data)
{
    if(g_variant_dict_contains(options, "version")) {
        g_print(PACKAGE_NAME " " VERSION "\n");
        return 0;
    }
    return -1;
}

static gint handle_command_line(GApplication *application, GApplicationCommandLine *command, gpointer data)
{
    AlarmApplet *applet = data;
    GVariantDict *options = g_application_command_line_get_options_dict(command);
    const gboolean stop = g_variant_dict_contains(options, "stop-all");
    const gboolean snooze = g_variant_dict_contains(options, "snooze-all");
    if(stop)
        g_action_activate(G_ACTION(applet->action_stop_all), NULL);
    if(snooze)
        g_action_activate(G_ACTION(applet->action_snooze_all), NULL);
    if(!stop && !snooze && !g_variant_dict_contains(options, "hidden"))
        g_application_activate(application);

    return 0;
}

int main(int argc, char **argv)
{
    prefs_language_init();
    bindtextdomain(GETTEXT_PACKAGE, ALARM_CLOCK_DATADIR "/locale");
    bind_textdomain_codeset(GETTEXT_PACKAGE, "UTF-8");
    textdomain(GETTEXT_PACKAGE);

    g_autoptr(GtkApplication) application = gtk_application_new(APP_ID, G_APPLICATION_HANDLES_COMMAND_LINE);
    AlarmApplet applet = { .application = application };
    const GOptionEntry options[] = {
        { "hidden", 'h', G_OPTION_FLAG_NONE, G_OPTION_ARG_NONE, NULL, _("Start hidden"), NULL },
        { "stop-all", 's', G_OPTION_FLAG_NONE, G_OPTION_ARG_NONE, NULL, _("Stop all alarms"), NULL },
        { "snooze-all", 'z', G_OPTION_FLAG_NONE, G_OPTION_ARG_NONE, NULL, _("Snooze all alarms"), NULL },
        { "version", 'v', G_OPTION_FLAG_NONE, G_OPTION_ARG_NONE, NULL, _("Display version information"), NULL },
        { NULL },
    };
    g_application_add_main_option_entries(G_APPLICATION(application), options);
    g_signal_connect(application, "startup", G_CALLBACK(startup), &applet);
    g_signal_connect(application, "shutdown", G_CALLBACK(shutdown), &applet);
    g_signal_connect(application, "activate", G_CALLBACK(activate), &applet);
    g_signal_connect(application, "handle-local-options", G_CALLBACK(handle_local_options), &applet);
    g_signal_connect(application, "command-line", G_CALLBACK(handle_command_line), &applet);
    return g_application_run(G_APPLICATION(application), argc, argv);
}
