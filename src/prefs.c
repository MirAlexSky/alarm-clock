// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Copyright (C) 2007-2008 Johannes H. Jensen <joh@pseudoberries.com>
 * Copyright (C) 2022 Tasos Sahanidis <code@tasossah.com>
 */

#include <errno.h>
#include <locale.h>
#include <string.h>
#include <glib/gstdio.h>

#include "prefs.h"

#define DESKTOP_GROUP "Desktop Entry"
#define AUTOSTART_FILE ALARM_PROFILE_DIR ".desktop"

static gchar *autostart_path(const gchar *config_dir)
{
    return g_build_filename(config_dir, "autostart", AUTOSTART_FILE, NULL);
}

static gchar *current_autostart_path(void)
{
    g_autofree gchar *user_file = autostart_path(g_get_user_config_dir());
    if(g_file_test(user_file, G_FILE_TEST_EXISTS))
        return g_steal_pointer(&user_file);

    for(const gchar *const *dir = g_get_system_config_dirs(); *dir; dir++) {
        g_autofree gchar *file = autostart_path(*dir);
        if(g_file_test(file, G_FILE_TEST_EXISTS))
            return g_steal_pointer(&file);
    }

    return NULL;
}

gboolean prefs_autostart_get_state(void)
{
    g_autofree gchar *file = current_autostart_path();
    if(!file)
        return FALSE;

    g_autoptr(GKeyFile) entry = g_key_file_new();
    if(!g_key_file_load_from_file(entry, file, G_KEY_FILE_NONE, NULL))
        return FALSE;

    if(g_key_file_get_boolean(entry, DESKTOP_GROUP, "Hidden", NULL))
        return FALSE;

    return !g_key_file_has_key(entry, DESKTOP_GROUP, "X-GNOME-Autostart-enabled", NULL)
        || g_key_file_get_boolean(entry, DESKTOP_GROUP, "X-GNOME-Autostart-enabled", NULL);
}

static gchar *autostart_exec(void)
{
    g_autofree gchar *executable = g_file_read_link("/proc/self/exe", NULL);
    if(!executable)
        return g_strdup(PACKAGE " --hidden");

    /* Escape the Exec argument for the Desktop Entry format. */
    GString *command = g_string_new("\"");
    for(const gchar *p = executable; *p; p++) {
        if(strchr("\"\\`$", *p))
            g_string_append_c(command, '\\');
        if(*p == '%')
            g_string_append_c(command, '%');
        g_string_append_c(command, *p);
    }
    g_string_append(command, "\" --hidden");
    return g_string_free(command, FALSE);
}

gboolean prefs_autostart_set_state(gboolean enabled)
{
    if(prefs_autostart_get_state() == enabled)
        return TRUE;

    g_autofree gchar *target = autostart_path(g_get_user_config_dir());
    g_autofree gchar *current = current_autostart_path();
    const gchar *source = current;
    if(!source && g_file_test(ALARM_CLOCK_DESKTOP_FILE, G_FILE_TEST_EXISTS))
        source = ALARM_CLOCK_DESKTOP_FILE;

    g_autoptr(GKeyFile) entry = g_key_file_new();
    g_autoptr(GError) error = NULL;
    if(source) {
        if(!g_key_file_load_from_file(entry, source, G_KEY_FILE_KEEP_COMMENTS | G_KEY_FILE_KEEP_TRANSLATIONS, &error)) {
            g_warning("%s", error->message);
            return FALSE;
        }
    } else {
        g_key_file_set_string(entry, DESKTOP_GROUP, "Name", "Alarm Clock");
        g_key_file_set_string(entry, DESKTOP_GROUP, "Type", "Application");
        g_key_file_set_string(entry, DESKTOP_GROUP, "Icon", APP_ICON);
        g_key_file_set_boolean(entry, DESKTOP_GROUP, "Terminal", FALSE);
    }

    if(enabled) {
        g_autofree gchar *exec = autostart_exec();
        g_key_file_set_string(entry, DESKTOP_GROUP, "Exec", exec);
        g_key_file_remove_key(entry, DESKTOP_GROUP, "Hidden", NULL);
        g_key_file_remove_key(entry, DESKTOP_GROUP, "X-GNOME-Autostart-enabled", NULL);
    } else {
        g_key_file_set_boolean(entry, DESKTOP_GROUP, "Hidden", TRUE);
    }

    g_autofree gchar *directory = g_path_get_dirname(target);
    if(g_mkdir_with_parents(directory, 0755) != 0) {
        g_warning("Autostart directory %s: %s", directory, g_strerror(errno));
        return FALSE;
    }

    gsize length = 0;
    g_autofree gchar *contents = g_key_file_to_data(entry, &length, NULL);
    g_autoptr(GFile) file = g_file_new_for_path(target);
    if(!g_file_replace_contents(file, contents, length, NULL, FALSE, G_FILE_CREATE_NONE, NULL, NULL, &error)) {
        g_warning("%s", error->message);
        return FALSE;
    }
    return TRUE;
}

gboolean prefs_show_label_get(AlarmApplet *applet)
{
    return g_settings_get_boolean(applet->settings_global, "show-label");
}

gboolean prefs_show_label_set(AlarmApplet *applet, gboolean enabled)
{
    return g_settings_set_boolean(applet->settings_global, "show-label", enabled);
}

static gchar *language_path(void)
{
    return g_build_filename(g_get_user_config_dir(), ALARM_PROFILE_DIR, "interface-language", NULL);
}

gchar *prefs_language_get(void)
{
    g_autofree gchar *path = language_path();
    g_autofree gchar *language = NULL;
    if(g_file_get_contents(path, &language, NULL, NULL)) {
        g_strstrip(language);
        if(g_str_equal(language, "en") || g_str_equal(language, "ru"))
            return g_steal_pointer(&language);
    }
    return g_strdup("system");
}

gboolean prefs_language_set(const gchar *language)
{
    g_autofree gchar *path = language_path();
    g_autofree gchar *directory = g_path_get_dirname(path);
    return g_mkdir_with_parents(directory, 0700) == 0 &&
        g_file_set_contents(path, language, -1, NULL);
}

void prefs_language_init(void)
{
    setlocale(LC_ALL, "");
    g_autofree gchar *language = prefs_language_get();
    if(g_str_equal(language, "system"))
        return;

    /* gettext ignores LANGUAGE in the C locale. Keep the session's other locale categories. */
    if(g_strcmp0(setlocale(LC_MESSAGES, NULL), "C") == 0)
        setlocale(LC_MESSAGES, "C.UTF-8");
    /* Translated command-line help needs UTF-8 when LC_CTYPE is C. */
    if(g_strcmp0(setlocale(LC_CTYPE, NULL), "C") == 0)
        setlocale(LC_CTYPE, "C.UTF-8");
    g_setenv("LANGUAGE", language, TRUE);
    gtk_disable_setlocale();
}
