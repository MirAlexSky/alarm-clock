// SPDX-License-Identifier: GPL-2.0-or-later

#include "time-form.h"

#include <gio/gdesktopappinfo.h>
#include <glib/gi18n.h>

#include "alarm-enums.h"
#include "list-entry.h"
#include "time-style.h"
#include "util.h"

typedef struct _TimeForm TimeForm;

typedef struct {
    TimeForm *form;
    GtkWidget *toggle;
    GtkWidget *panel;
    GtkWidget *choice;
    GtkWidget *preview_button;
    GtkWidget *error;
    GtkWidget *loop;
    GtkFileChooserNative *chooser;
    gchar *selected_uri;
    gboolean has_custom;
} SoundPicker;

struct _TimeForm {
    TimeModel *model;
    TimeKind kind;
    const TimeEntry *entry;
    GtkWidget *dialog;
    GtkWidget *name;
    GtkWidget *columns;
    GtkWidget *separator;
    GtkWidget *time_panel;
    GtkWidget *time_fields[3];
    GtkWidget *scroll_field;
    gdouble scroll_delta;
    GtkWidget *time_separators[2];
    GtkWidget *repeat_days;
    GtkWidget *days_panel;
    GtkWidget *days[7];
    GtkWidget *next_alarm;
    SoundPicker signal;
    SoundPicker done_sound;
    const gchar *default_done_sound;
    GtkWidget *launch_toggle;
    GtkWidget *launch_panel;
    GtkWidget *app_mode;
    GtkWidget *app_button;
    GtkWidget *command_label;
    GtkWidget *command_stack;
    GtkWidget *command;
    GtkWidget *app_command;
    GtkWidget *error;
    GtkWidget *viewport;
    guint focus_source;
    GList *invalid_fields;
    gchar *app_id;
    MediaPlayer *preview;
    SoundPicker *preview_picker;
    gboolean closing;
    gboolean preview_on_enable;
};

static const gchar * const units[] = { N_("hours"), N_("minutes"), N_("seconds") };
static const gchar choose_sound_row[] = "choose-audio-file";

static GtkWidget *form_label(const gchar *text, const gchar *css_class)
{
    GtkWidget *label = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0);
    gtk_label_set_line_wrap(GTK_LABEL(label), TRUE);
    gtk_label_set_line_wrap_mode(GTK_LABEL(label), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_max_width_chars(GTK_LABEL(label), 56);
    time_style_add(label, css_class);
    return label;
}

static GtkWidget *field_label(GtkBox *box, const gchar *text, GtkWidget *field)
{
    GtkWidget *label = form_label(text, "time-field-label");
    gtk_box_pack_start(box, label, FALSE, FALSE, 0);
    if(field) {
        gtk_label_set_mnemonic_widget(GTK_LABEL(label), field);
        AtkObject *accessible = gtk_widget_get_accessible(field);
        const gchar *name = atk_object_get_name(accessible);
        if(!name || !*name)
            atk_object_set_name(accessible, text);
    }
    return label;
}

static void wrap_button_label(GtkWidget *button)
{
    GtkWidget *label = gtk_bin_get_child(GTK_BIN(button));
    gtk_label_set_line_wrap(GTK_LABEL(label), TRUE);
    gtk_label_set_line_wrap_mode(GTK_LABEL(label), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_max_width_chars(GTK_LABEL(label), 16);
}

static GtkWidget *link_button(const gchar *text)
{
    GtkWidget *button = gtk_button_new_with_label(text);
    wrap_button_label(button);
    gtk_label_set_xalign(GTK_LABEL(gtk_bin_get_child(GTK_BIN(button))), 0);
    time_style_add(button, "time-link");
    gtk_widget_set_halign(button, GTK_ALIGN_START);
    return button;
}

static void clear_field_errors(TimeForm *form)
{
    for(GList *item = form->invalid_fields; item; item = item->next) {
        GtkWidget *field = item->data;
        AtkObject *accessible = gtk_widget_get_accessible(field);
        atk_object_set_description(accessible, "");
        atk_object_notify_state_change(accessible, ATK_STATE_INVALID_ENTRY, FALSE);
        time_style_set(field, "time-error", FALSE);
        if(field == form->signal.choice)
            gtk_widget_hide(form->signal.error);
        if(field == form->done_sound.choice)
            gtk_widget_hide(form->done_sound.error);
    }
    g_clear_pointer(&form->invalid_fields, g_list_free);
}

static void mark_field_error(TimeForm *form, GtkWidget *field, const gchar *message)
{
    form->invalid_fields = g_list_append(form->invalid_fields, field);
    AtkObject *accessible = gtk_widget_get_accessible(field);
    atk_object_set_description(accessible, message);
    atk_object_notify_state_change(accessible, ATK_STATE_INVALID_ENTRY, TRUE);
    time_style_set(field, "time-error", TRUE);
}

static void add_field_error(TimeForm *form, GString *summary, GtkWidget *field, const gchar *message)
{
    mark_field_error(form, field, message);
    if(summary->len)
        g_string_append_c(summary, '\n');
    g_string_append(summary, message);
}

static void show_summary(TimeForm *form, const gchar *message)
{
    gtk_label_set_text(GTK_LABEL(form->error), message ? message : "");
    gtk_widget_set_visible(form->error, message != NULL);
    if(message)
        gtk_widget_grab_focus(form->invalid_fields ? form->invalid_fields->data : form->error);
}

static gboolean read_digits(GtkWidget *field, guint maximum, guint *value)
{
    const gchar *input = gtk_entry_get_text(GTK_ENTRY(field));
    guint result = 0;
    if(!*input || g_utf8_strlen(input, -1) > 2)
        return FALSE;

    for(const gchar *ch = input; *ch; ch = g_utf8_next_char(ch)) {
        gint digit = g_unichar_digit_value(g_utf8_get_char(ch));
        if(digit < 0)
            return FALSE;
        result = result * 10 + digit;
    }
    *value = result;
    return result <= maximum;
}

static guint time_maximum(const TimeForm *form, guint part)
{
    return part != 0 ? 59 : form->kind == TIME_TIMER ? 99 : 23;
}

static guint read_time(TimeForm *form, gint64 *seconds)
{
    guint values[3];
    guint invalid = 0;
    for(guint i = 0; i < G_N_ELEMENTS(values); ++i) {
        if(!read_digits(form->time_fields[i], time_maximum(form, i), &values[i]))
            invalid |= 1 << i;
    }

    if(!invalid)
        *seconds = values[0] * 3600 + values[1] * 60 + values[2];
    return invalid;
}

static guint read_days(const TimeForm *form)
{
    guint days = 0;
    if(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(form->repeat_days))) {
        for(guint i = 0; i < G_N_ELEMENTS(form->days); ++i) {
            if(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(form->days[i])))
                days |= 1 << i;
        }
    }
    return days;
}

static void update_next_alarm(GtkWidget *widget, TimeForm *form)
{
    gint64 seconds = 0;
    g_autofree gchar *message = NULL;
    guint days = read_days(form);
    gboolean repeats = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(form->repeat_days));

    if(read_time(form, &seconds)) {
        message = g_strdup(_("Enter a valid time."));
    } else if(repeats && !days) {
        message = g_strdup(_("Choose at least one day."));
    } else {
        time_t next = time_next_alarm_for_entry(form->entry, seconds, days, time(NULL));
        if(next > 0) {
            g_autofree gchar *label = time_alarm_label(next, seconds % 60 != 0);
            message = g_strdup_printf(form->preview_on_enable ? _("Next alarm if enabled: %s") : _("Next alarm: %s"), label);
        } else {
            message = g_strdup(_("Enter a valid time."));
        }
    }

    if(g_strcmp0(gtk_label_get_text(GTK_LABEL(form->next_alarm)), message) != 0)
        gtk_label_set_text(GTK_LABEL(form->next_alarm), message);

    gtk_widget_set_visible(form->days_panel, repeats);
}

static gboolean next_alarm_tick(gpointer data)
{
    update_next_alarm(NULL, data);
    return G_SOURCE_CONTINUE;
}

static gboolean on_time_focus(GtkWidget *field, GdkEventFocus *event, TimeForm *form)
{
    if(event->in) {
        g_autoptr(GdkEvent) source = gtk_get_current_event();
        if(!source || source->type == GDK_KEY_PRESS || source->type == GDK_KEY_RELEASE)
            gtk_editable_select_region(GTK_EDITABLE(field), 0, -1);
        return FALSE;
    }

    for(guint i = 0; i < G_N_ELEMENTS(form->time_fields); ++i) {
        guint value = 0;
        if(field == form->time_fields[i] && read_digits(field, time_maximum(form, i), &value)) {
            g_autofree gchar *normalized = g_strdup_printf("%02u", value);
            if(g_strcmp0(normalized, gtk_entry_get_text(GTK_ENTRY(field))) != 0)
                gtk_entry_set_text(GTK_ENTRY(field), normalized);
            break;
        }
    }
    return FALSE;
}

static gboolean on_time_scroll(GtkWidget *field, GdkEventScroll *event, TimeForm *form)
{
    gint step;
    if(event->direction == GDK_SCROLL_SMOOTH) {
        const gdouble delta = -event->delta_y;
        if(form->scroll_field != field || event->is_stop || form->scroll_delta * delta < 0)
            form->scroll_delta = 0;
        form->scroll_field = field;
        if(delta == 0)
            return event->is_stop;
        form->scroll_delta = CLAMP(form->scroll_delta + delta, -99.0, 99.0);
        step = (gint)form->scroll_delta;
        form->scroll_delta -= step;
        if(!step)
            return TRUE;
    } else if(event->direction == GDK_SCROLL_UP || event->direction == GDK_SCROLL_DOWN) {
        form->scroll_delta = 0;
        step = event->direction == GDK_SCROLL_UP ? 1 : -1;
    } else {
        return FALSE;
    }

    for(guint i = 0; i < G_N_ELEMENTS(form->time_fields); ++i) {
        if(field == form->time_fields[i]) {
            guint value = 0;
            read_digits(field, 99, &value);
            gint next = CLAMP((gint)value + step, 0, (gint)time_maximum(form, i));
            g_autofree gchar *digits = g_strdup_printf("%02d", next);
            if(g_strcmp0(digits, gtk_entry_get_text(GTK_ENTRY(field))) != 0)
                gtk_entry_set_text(GTK_ENTRY(field), digits);
            break;
        }
    }
    return TRUE;
}

static void build_time_panel(TimeForm *form, GtkBox *column, gint64 seconds)
{
    const gchar *title = form->kind == TIME_TIMER ? _("Duration") : _("Alarm time");
    if(form->kind == TIME_ALARM)
        seconds %= 86400;
    guint values[] = { seconds / 3600, (seconds / 60) % 60, seconds % 60 };
    form->time_panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    time_style_add(form->time_panel, "time-time-panel");
    gtk_widget_set_direction(form->time_panel, GTK_TEXT_DIR_LTR);

    for(guint i = 0; i < G_N_ELEMENTS(values); ++i) {
        GtkWidget *part = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
        GtkWidget *field = gtk_entry_new();
        g_autofree gchar *accessible_name = g_strdup_printf(_("%1$s, %2$s"), title, _(units[i]));
        g_autofree gchar *digits = g_strdup_printf("%02u", values[i]);
        gtk_entry_set_text(GTK_ENTRY(field), digits);
        gtk_entry_set_width_chars(GTK_ENTRY(field), 2);
        gtk_entry_set_max_width_chars(GTK_ENTRY(field), 2);
        gtk_entry_set_alignment(GTK_ENTRY(field), 0.5);
        gtk_entry_set_input_purpose(GTK_ENTRY(field), GTK_INPUT_PURPOSE_DIGITS);
        gtk_entry_set_activates_default(GTK_ENTRY(field), TRUE);
        time_style_add(field, "time-time-field");
        atk_object_set_name(gtk_widget_get_accessible(field), accessible_name);
        form->time_fields[i] = field;
        gtk_widget_add_events(field, GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK);
        g_signal_connect(field, "scroll-event", G_CALLBACK(on_time_scroll), form);
        g_signal_connect(field, "focus-in-event", G_CALLBACK(on_time_focus), form);
        g_signal_connect(field, "focus-out-event", G_CALLBACK(on_time_focus), form);

        GtkWidget *unit = form_label(_(units[i]), "time-caption");
        gtk_label_set_xalign(GTK_LABEL(unit), 0.5);
        gtk_label_set_mnemonic_widget(GTK_LABEL(unit), field);
        gtk_box_pack_start(GTK_BOX(part), field, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(part), unit, FALSE, FALSE, 0);

        if(i != 0) {
            GtkWidget *separator = gtk_label_new(":");
            time_style_add(separator, "time-time-field");
            gtk_widget_set_valign(separator, GTK_ALIGN_START);
            atk_object_set_role(gtk_widget_get_accessible(separator), ATK_ROLE_REDUNDANT_OBJECT);
            form->time_separators[i - 1] = separator;
            gtk_widget_set_no_show_all(separator, TRUE);
            gtk_box_pack_start(GTK_BOX(form->time_panel), separator, FALSE, FALSE, 0);
        }
        gtk_box_pack_start(GTK_BOX(form->time_panel), part, TRUE, TRUE, 0);
    }

    field_label(column, title, form->time_fields[0]);
    gtk_box_pack_start(column, form->time_panel, FALSE, FALSE, 0);
    gtk_box_pack_start(column, form_label(_("Type a number or scroll over a field."), "time-caption"), FALSE, FALSE, 0);
}

static void select_days(GtkButton *button, TimeForm *form)
{
    guint mask = GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(button), "days"));
    for(guint i = 0; i < G_N_ELEMENTS(form->days); ++i)
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(form->days[i]), (mask & (1 << i)) != 0);
}

static void build_repeat(TimeForm *form, GtkBox *column, guint selected)
{
    static const gchar * const short_days[] = {
        N_("Sun"), N_("Mon"), N_("Tue"), N_("Wed"), N_("Thu"), N_("Fri"), N_("Sat")
    };
    static const gchar * const whole_days[] = {
        N_("Sunday"), N_("Monday"), N_("Tuesday"), N_("Wednesday"), N_("Thursday"), N_("Friday"), N_("Saturday")
    };
    static const struct { const gchar *text; guint mask; } presets[] = {
        { N_("Weekdays"), ALARM_REPEAT_MON | ALARM_REPEAT_TUE | ALARM_REPEAT_WED | ALARM_REPEAT_THU | ALARM_REPEAT_FRI },
        { N_("Weekends"), ALARM_REPEAT_SAT | ALARM_REPEAT_SUN },
        { N_("Every day"), 0x7f }
    };

    GtkWidget *once = gtk_radio_button_new_with_label(NULL, _("Once"));
    form->repeat_days = gtk_radio_button_new_with_label_from_widget(GTK_RADIO_BUTTON(once), _("On days of the week"));
    wrap_button_label(once);
    wrap_button_label(form->repeat_days);
    GtkWidget *repeat_options = gtk_flow_box_new();
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(repeat_options), GTK_SELECTION_NONE);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(repeat_options), 12);
    gtk_container_add(GTK_CONTAINER(repeat_options), once);
    gtk_container_add(GTK_CONTAINER(repeat_options), form->repeat_days);
    gtk_widget_set_can_focus(gtk_widget_get_parent(once), FALSE);
    gtk_widget_set_can_focus(gtk_widget_get_parent(form->repeat_days), FALSE);
    gtk_widget_set_can_focus(repeat_options, FALSE);
    field_label(column, _("Repeat"), once);
    gtk_box_pack_start(column, repeat_options, FALSE, FALSE, 0);

    form->days_panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    GtkWidget *day_grid = gtk_flow_box_new();
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(day_grid), GTK_SELECTION_NONE);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(day_grid), 4);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(day_grid), 7);
    gtk_flow_box_set_homogeneous(GTK_FLOW_BOX(day_grid), TRUE);
    gtk_widget_set_can_focus(day_grid, FALSE);
    gtk_box_pack_start(GTK_BOX(form->days_panel), day_grid, FALSE, FALSE, 0);

    guint first_day = local_first_weekday();
    for(guint i = 0; i < G_N_ELEMENTS(form->days); ++i) {
        guint day = (first_day + i) % 7;
        GtkWidget *button = gtk_toggle_button_new_with_label(_(short_days[day]));
        time_style_add(button, "time-day");
        atk_object_set_name(gtk_widget_get_accessible(button), _(whole_days[day]));
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(button), (selected & (1 << day)) != 0);
        gtk_container_add(GTK_CONTAINER(day_grid), button);
        gtk_widget_set_can_focus(gtk_widget_get_parent(button), FALSE);
        form->days[day] = button;
    }

    GtkWidget *preset_box = gtk_flow_box_new();
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(preset_box), GTK_SELECTION_NONE);
    gtk_widget_set_can_focus(preset_box, FALSE);
    for(guint i = 0; i < G_N_ELEMENTS(presets); ++i) {
        GtkWidget *button = link_button(_(presets[i].text));
        g_object_set_data(G_OBJECT(button), "days", GUINT_TO_POINTER(presets[i].mask));
        g_signal_connect(button, "clicked", G_CALLBACK(select_days), form);
        gtk_container_add(GTK_CONTAINER(preset_box), button);
        gtk_widget_set_can_focus(gtk_widget_get_parent(button), FALSE);
    }
    gtk_box_pack_start(GTK_BOX(form->days_panel), preset_box, FALSE, FALSE, 0);
    gtk_box_pack_start(column, form->days_panel, FALSE, FALSE, 0);
    form->next_alarm = form_label("", "time-caption");
    gtk_box_pack_start(column, form->next_alarm, FALSE, FALSE, 0);

    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(selected ? form->repeat_days : once), TRUE);

    g_signal_connect(form->repeat_days, "toggled", G_CALLBACK(update_next_alarm), form);
    for(guint i = 0; i < G_N_ELEMENTS(form->days); ++i)
        g_signal_connect(form->days[i], "toggled", G_CALLBACK(update_next_alarm), form);
    for(guint i = 0; i < G_N_ELEMENTS(form->time_fields); ++i)
        g_signal_connect(form->time_fields[i], "changed", G_CALLBACK(update_next_alarm), form);
}

static gboolean sound_available(const gchar *uri)
{
    if(!uri || !*uri)
        return FALSE;

    g_autoptr(GFile) file = g_file_new_for_commandline_arg(uri);
    g_autoptr(GFileInfo) info = g_file_query_info(file,
        G_FILE_ATTRIBUTE_STANDARD_TYPE "," G_FILE_ATTRIBUTE_ACCESS_CAN_READ, G_FILE_QUERY_INFO_NONE, NULL, NULL);

    return info && g_file_info_get_file_type(info) == G_FILE_TYPE_REGULAR
        && g_file_info_get_attribute_boolean(info, G_FILE_ATTRIBUTE_ACCESS_CAN_READ);
}

static const gchar *selected_sound(SoundPicker *picker)
{
    const gchar *id = gtk_combo_box_get_active_id(GTK_COMBO_BOX(picker->choice));
    return g_strcmp0(id, choose_sound_row) == 0 ? NULL : id;
}

static void set_sound_error(SoundPicker *picker, const gchar *message)
{
    gtk_label_set_text(GTK_LABEL(picker->error), message ? message : "");
    gtk_widget_set_visible(picker->error, message != NULL);
    atk_object_set_description(gtk_widget_get_accessible(picker->choice), message ? message : "");
}

static void update_preview_button(SoundPicker *picker, gboolean playing)
{
    GtkButton *button = GTK_BUTTON(picker->preview_button);
    const gchar *name;
    if(picker->form->kind == TIME_ALARM)
        name = playing ? _("Stop alarm signal preview") : _("Play alarm signal preview");
    else if(picker == &picker->form->done_sound)
        name = playing ? _("Stop completion sound preview") : _("Play completion sound preview");
    else
        name = playing ? _("Stop end signal preview") : _("Play end signal preview");
    const gchar *icon = playing ? "media-playback-stop-symbolic" : "media-playback-start-symbolic";
    GtkWidget *image = gtk_icon_theme_has_icon(gtk_icon_theme_get_for_screen(gtk_widget_get_screen(GTK_WIDGET(button))), icon)
        ? gtk_image_new_from_icon_name(icon, GTK_ICON_SIZE_MENU) : gtk_label_new(playing ? "■" : "▶");
    gtk_button_set_image(button, image);
    gtk_widget_set_tooltip_text(GTK_WIDGET(button), name);
    atk_object_set_name(gtk_widget_get_accessible(GTK_WIDGET(button)), name);
}

static void reset_preview(TimeForm *form)
{
    SoundPicker *picker = g_steal_pointer(&form->preview_picker);
    MediaPlayer *preview = g_steal_pointer(&form->preview);
    if(preview) {
        media_player_stop(preview);
        media_player_free(preview);
    }

    if(picker && !form->closing)
        update_preview_button(picker, FALSE);
}

static void preview_state(MediaPlayer *player, MediaPlayerState state, gpointer data)
{
    TimeForm *form = data;
    if(state == MEDIA_PLAYER_STOPPED && form->preview == player) {
        SoundPicker *picker = g_steal_pointer(&form->preview_picker);
        form->preview = NULL;
        media_player_free(player);
        if(!form->closing)
            update_preview_button(picker, FALSE);
    }
}

static void preview_error(MediaPlayer *player, GError *error, gpointer data)
{
    TimeForm *form = data;
    if(!form->closing && form->preview == player)
        set_sound_error(form->preview_picker, _("Could not play this sound."));
}

static void toggle_preview(GtkButton *button G_GNUC_UNUSED, SoundPicker *picker)
{
    TimeForm *form = picker->form;
    gboolean was_playing = form->preview_picker == picker;
    reset_preview(form);
    if(was_playing)
        return;

    const gchar *source = selected_sound(picker);
    if(!sound_available(source)) {
        set_sound_error(picker, _("Choose a readable sound file."));
        return;
    }

    set_sound_error(picker, NULL);
    g_autoptr(GFile) file = g_file_new_for_commandline_arg(source);
    g_autofree gchar *uri = g_file_get_uri(file);
    form->preview = media_player_new(uri, FALSE, preview_state, form, preview_error, form);
    if(!form->preview) {
        set_sound_error(picker, _("Could not play this sound."));
        return;
    }
    form->preview_picker = picker;
    update_preview_button(picker, TRUE);
    media_player_start(form->preview);
}

static void select_sound_file(SoundPicker *picker, const gchar *uri)
{
    if(gtk_combo_box_set_active_id(GTK_COMBO_BOX(picker->choice), uri))
        return;

    GtkTreeModel *model = gtk_combo_box_get_model(GTK_COMBO_BOX(picker->choice));
    gint position = gtk_tree_model_iter_n_children(model, NULL) - 1;
    if(picker->has_custom)
        gtk_combo_box_text_remove(GTK_COMBO_BOX_TEXT(picker->choice), --position);

    g_autoptr(GFile) file = g_file_new_for_commandline_arg(uri);
    g_autofree gchar *basename = g_file_get_basename(file);
    g_autofree gchar *label = basename ? alarm_list_entry_filename_label(basename) : NULL;
    gtk_combo_box_text_insert(GTK_COMBO_BOX_TEXT(picker->choice), position, uri, label ? label : uri);
    picker->has_custom = TRUE;
    gtk_combo_box_set_active_id(GTK_COMBO_BOX(picker->choice), uri);
}

static void sound_file_chosen(GtkNativeDialog *chooser, gint response, SoundPicker *picker)
{
    if(response == GTK_RESPONSE_ACCEPT) {
        g_autofree gchar *uri = gtk_file_chooser_get_uri(GTK_FILE_CHOOSER(chooser));
        if(uri) {
            select_sound_file(picker, uri);
            if(!sound_available(uri))
                set_sound_error(picker, _("Choose a readable sound file."));
        }
    }
    g_clear_object(&picker->chooser);
    gtk_widget_grab_focus(picker->choice);
}

static void choose_sound_file(SoundPicker *picker)
{
    if(picker->chooser)
        return;

    GtkFileChooserNative *chooser = gtk_file_chooser_native_new(_("Choose sound file"), GTK_WINDOW(picker->form->dialog),
        GTK_FILE_CHOOSER_ACTION_OPEN, _("Open"), _("Cancel"));
    picker->chooser = chooser;
    GtkFileFilter *filter = gtk_file_filter_new();
    gtk_file_filter_set_name(filter, _("Audio files"));
    gtk_file_filter_add_mime_type(filter, "audio/*");
    gtk_file_filter_add_mime_type(filter, "application/ogg");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(chooser), filter);

    gtk_native_dialog_set_modal(GTK_NATIVE_DIALOG(chooser), TRUE);
    g_signal_connect(chooser, "response", G_CALLBACK(sound_file_chosen), picker);
    gtk_native_dialog_show(GTK_NATIVE_DIALOG(chooser));
}

static void sound_changed(GtkComboBox *combo, SoundPicker *picker)
{
    if(picker->form->closing)
        return;

    if(g_strcmp0(gtk_combo_box_get_active_id(combo), choose_sound_row) == 0) {
        g_signal_handlers_block_by_func(combo, sound_changed, picker);
        gtk_combo_box_set_active_id(combo, picker->selected_uri);
        g_signal_handlers_unblock_by_func(combo, sound_changed, picker);
        choose_sound_file(picker);
        return;
    }

    if(picker->form->preview_picker == picker)
        reset_preview(picker->form);
    set_sound_error(picker, NULL);

    const gchar *uri = selected_sound(picker);
    g_free(picker->selected_uri);
    picker->selected_uri = g_strdup(uri);
    g_autoptr(GFile) file = uri ? g_file_new_for_commandline_arg(uri) : NULL;
    g_autofree gchar *filename = file ? g_file_get_parse_name(file) : NULL;
    gtk_widget_set_tooltip_text(picker->choice, filename);
}

static void launch_mode_changed(GtkComboBox *combo, TimeForm *form)
{
    gboolean use_app = g_strcmp0(gtk_combo_box_get_active_id(combo), "desktop") == 0;
    gtk_widget_set_visible(form->app_button, use_app);

    GtkWidget *visible = use_app ? form->app_command : form->command;
    gtk_stack_set_visible_child(GTK_STACK(form->command_stack), visible);
    gtk_label_set_mnemonic_widget(GTK_LABEL(form->command_label), visible);
    atk_object_set_name(gtk_widget_get_accessible(visible), _("Launch command"));
}

static void update_app(TimeForm *form)
{
    g_autoptr(GDesktopAppInfo) desktop = form->app_id && *form->app_id ? g_desktop_app_info_new(form->app_id) : NULL;
    GAppInfo *app = desktop ? G_APP_INFO(desktop) : NULL;
    const gchar *name = app ? g_app_info_get_display_name(app) : form->app_id;
    const gchar *command = app ? g_app_info_get_commandline(app) : NULL;
    gtk_button_set_label(GTK_BUTTON(form->app_button), name && *name ? name : _("Choose application…"));
    wrap_button_label(form->app_button);
    gtk_entry_set_text(GTK_ENTRY(form->app_command), command ? command : "");
}

static void choose_application(GtkButton *button, TimeForm *form)
{
    GtkWidget *chooser = gtk_app_chooser_dialog_new_for_content_type(GTK_WINDOW(form->dialog), GTK_DIALOG_MODAL,
                                                                   "application/octet-stream");
    gtk_window_set_title(GTK_WINDOW(chooser), _("Choose application"));
    gtk_app_chooser_dialog_set_heading(GTK_APP_CHOOSER_DIALOG(chooser), _("Choose what to launch."));
    GtkWidget *list = gtk_app_chooser_dialog_get_widget(GTK_APP_CHOOSER_DIALOG(chooser));
    gtk_app_chooser_widget_set_show_all(GTK_APP_CHOOSER_WIDGET(list), TRUE);

    if(gtk_dialog_run(GTK_DIALOG(chooser)) == GTK_RESPONSE_OK) {
        g_autoptr(GAppInfo) app = gtk_app_chooser_get_app_info(GTK_APP_CHOOSER(chooser));
        if(app && g_app_info_get_id(app)) {
            g_free(form->app_id);
            form->app_id = g_strdup(g_app_info_get_id(app));
            update_app(form);
        } else {
            clear_field_errors(form);
            const gchar *message = _("Choose an installed application.");
            mark_field_error(form, form->app_button, message);
            show_summary(form, message);
        }
    }
    gtk_widget_destroy(chooser);
}

static gboolean option_enabled(GtkWidget *toggle)
{
    return gtk_switch_get_active(GTK_SWITCH(toggle));
}

static void sound_option_changed(GtkWidget *toggle G_GNUC_UNUSED, GParamSpec *property G_GNUC_UNUSED, SoundPicker *picker)
{
    gboolean enabled = option_enabled(picker->toggle);
    if(!enabled) {
        if(picker->form->preview_picker == picker)
            reset_preview(picker->form);
        set_sound_error(picker, NULL);
    }
    gtk_widget_set_visible(picker->panel, enabled);
}

static void launch_option_changed(GtkWidget *toggle G_GNUC_UNUSED, GParamSpec *property G_GNUC_UNUSED, TimeForm *form)
{
    gtk_widget_set_visible(form->launch_panel, option_enabled(form->launch_toggle));
}

static void constrain_combo(GtkWidget *widget)
{
    GList *cells = gtk_cell_layout_get_cells(GTK_CELL_LAYOUT(widget));
    for(GList *cell = cells; cell; cell = cell->next)
        g_object_set(cell->data, "ellipsize", PANGO_ELLIPSIZE_END, "max-width-chars", 18, NULL);
    g_list_free(cells);
}

static GtkWidget *build_action_option(GtkBox *column, GtkWidget *panel,
                                      const gchar *title, const gchar *subtitle, gboolean enabled)
{
    GtkWidget *group = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    time_style_add(group, "time-action-group");
    GtkWidget *header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *labels = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_valign(labels, GTK_ALIGN_CENTER);
    GtkWidget *heading = field_label(GTK_BOX(labels), title, NULL);
    atk_object_set_role(gtk_widget_get_accessible(heading), ATK_ROLE_HEADING);
    if(subtitle)
        gtk_box_pack_start(GTK_BOX(labels), form_label(subtitle, "time-caption"), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(header), labels, TRUE, TRUE, 0);

    GtkWidget *toggle = gtk_switch_new();
    atk_object_set_name(gtk_widget_get_accessible(toggle), title);
    gtk_switch_set_active(GTK_SWITCH(toggle), enabled);
    gtk_box_pack_end(GTK_BOX(header), time_style_switch_target(toggle), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(group), header, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(group), panel, FALSE, FALSE, 0);
    gtk_box_pack_start(column, group, FALSE, FALSE, 0);
    return toggle;
}

static void build_sound(TimeForm *form, SoundPicker *picker, GtkBox *column,
                        const TimeActions *actions, const GList *sounds)
{
    gboolean timer = form->kind == TIME_TIMER;
    gboolean done = picker == &form->done_sound;
    const gchar *title = done ? _("Completion sound") : timer ? _("End signal") : _("Alarm signal");
    const gchar *name = done ? _("Completion sound choice") : timer ? _("End signal sound") : _("Alarm signal sound");
    const gchar *uri = actions ? (done ? actions->done_sound_uri : actions->sound_uri) : NULL;
    gboolean enabled = actions ? (done ? !actions->done_sound_disabled : actions->sound) : sounds != NULL;
    picker->form = form;
    picker->panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    picker->toggle = build_action_option(column, picker->panel, title, done ? _("When you press Done") : NULL, enabled);
    picker->choice = gtk_combo_box_text_new();
    gtk_widget_set_hexpand(picker->choice, TRUE);
    atk_object_set_name(gtk_widget_get_accessible(picker->choice), name);
    constrain_combo(picker->choice);
    for(const GList *item = sounds; item; item = item->next) {
        AlarmListEntry *sound = item->data;
        gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(picker->choice), sound->data, sound->name);
    }
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(picker->choice), choose_sound_row, _("Choose audio file…"));
    gtk_combo_box_set_active(GTK_COMBO_BOX(picker->choice), sounds ? 0 : -1);
    if(!done)
        uri = time_model_signal_uri(form->model, form->kind, uri);
    else if(!uri || !*uri)
        uri = form->default_done_sound;
    if(uri && *uri)
        select_sound_file(picker, uri);

    picker->preview_button = gtk_button_new();
    time_style_add(picker->preview_button, "time-outline");
    time_style_add(picker->preview_button, "time-sound-preview");
    update_preview_button(picker, FALSE);
    GtkWidget *sound_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_pack_start(GTK_BOX(sound_row), picker->choice, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(sound_row), picker->preview_button, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(picker->panel), sound_row, FALSE, FALSE, 0);
    if(!done) {
        picker->loop = gtk_check_button_new_with_label(_("Repeat until dismissed"));
        wrap_button_label(picker->loop);
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(picker->loop), actions ? actions->loop : TRUE);
        gtk_box_pack_start(GTK_BOX(picker->panel), picker->loop, FALSE, FALSE, 0);
    }
    picker->error = form_label("", "time-error");
    gtk_box_pack_start(GTK_BOX(picker->panel), picker->error, FALSE, FALSE, 0);
    g_signal_connect(picker->toggle, "notify::active", G_CALLBACK(sound_option_changed), picker);
    g_signal_connect(picker->preview_button, "clicked", G_CALLBACK(toggle_preview), picker);
    g_signal_connect(picker->choice, "changed", G_CALLBACK(sound_changed), picker);
}

static void close_sound(SoundPicker *picker)
{
    if(picker->chooser) {
        g_signal_handlers_disconnect_by_data(picker->chooser, picker);
        gtk_native_dialog_destroy(GTK_NATIVE_DIALOG(picker->chooser));
        g_clear_object(&picker->chooser);
    }
    g_free(picker->selected_uri);
}

static void build_actions(TimeForm *form, GtkBox *column, const TimeActions *actions, const GList *sounds)
{
    gboolean timer = form->kind == TIME_TIMER;
    build_sound(form, &form->signal, column, actions, sounds);

    form->launch_panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    form->launch_toggle = build_action_option(column, form->launch_panel,
        _("Launch application"), NULL, actions && actions->launch);

    form->app_mode = gtk_combo_box_text_new();
    constrain_combo(form->app_mode);
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(form->app_mode), "desktop", _("Installed application"));
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(form->app_mode), "custom", _("Custom command…"));
    field_label(GTK_BOX(form->launch_panel), _("Application"), form->app_mode);
    gtk_box_pack_start(GTK_BOX(form->launch_panel), form->app_mode, FALSE, FALSE, 0);
    form->app_button = gtk_button_new();
    form->app_id = actions ? g_strdup(actions->app_id) : NULL;
    gtk_box_pack_start(GTK_BOX(form->launch_panel), form->app_button, FALSE, FALSE, 0);

    form->command_stack = gtk_stack_new();
    gtk_stack_set_hhomogeneous(GTK_STACK(form->command_stack), TRUE);
    form->command = gtk_entry_new();
    gtk_entry_set_input_purpose(GTK_ENTRY(form->command), GTK_INPUT_PURPOSE_TERMINAL);
    gtk_entry_set_activates_default(GTK_ENTRY(form->command), TRUE);
    gtk_widget_set_direction(form->command, GTK_TEXT_DIR_LTR);
    gtk_entry_set_text(GTK_ENTRY(form->command), actions && actions->command ? actions->command : "");
    form->app_command = gtk_entry_new();
    gtk_editable_set_editable(GTK_EDITABLE(form->app_command), FALSE);
    gtk_widget_set_direction(form->app_command, GTK_TEXT_DIR_LTR);
    gtk_stack_add_named(GTK_STACK(form->command_stack), form->app_command, "desktop");
    gtk_stack_add_named(GTK_STACK(form->command_stack), form->command, "custom");
    form->command_label = field_label(GTK_BOX(form->launch_panel), _("Launch command"), form->command);
    gtk_box_pack_start(GTK_BOX(form->launch_panel), form->command_stack, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(form->launch_panel),
        form_label(timer ? _("Opens once when the timer expires.") : _("The application opens once per event."),
                   "time-caption"), FALSE, FALSE, 0);

    gtk_combo_box_set_active_id(GTK_COMBO_BOX(form->app_mode),
        actions && (!form->app_id || !*form->app_id) ? "custom" : "desktop");
    update_app(form);

    if(timer)
        build_sound(form, &form->done_sound, column, actions, sounds);

    const gchar *help_title = timer ? _("About timer actions") : _("About alarm actions");
    GtkWidget *help = gtk_expander_new(help_title);
    GtkLabel *help_label = GTK_LABEL(gtk_expander_get_label_widget(GTK_EXPANDER(help)));
    gtk_label_set_line_wrap(help_label, TRUE);
    gtk_label_set_line_wrap_mode(help_label, PANGO_WRAP_WORD_CHAR);
    time_style_add(help, "time-action-help");
    GtkWidget *details = form_label(timer
        ? _("The three actions work independently. The timer still shows an alert with all three turned off.")
        : _("Both actions work independently. The alarm still shows an alert with both turned off."), "time-caption");
    gtk_widget_set_margin_start(details, 8);
    gtk_container_add(GTK_CONTAINER(help), details);
    gtk_box_pack_start(column, help, FALSE, FALSE, 0);

    g_signal_connect(form->launch_toggle, "notify::active", G_CALLBACK(launch_option_changed), form);
    g_signal_connect(form->app_mode, "changed", G_CALLBACK(launch_mode_changed), form);
    g_signal_connect(form->app_button, "clicked", G_CALLBACK(choose_application), form);
}

static gint time_row_width(TimeForm *form)
{
    GtkStyleContext *style = gtk_widget_get_style_context(form->time_panel);
    GtkBorder padding;
    gtk_style_context_get_padding(style, GTK_STATE_FLAG_NORMAL, &padding);
    gint width = padding.left + padding.right + 4 * gtk_box_get_spacing(GTK_BOX(form->time_panel));
    for(guint i = 0; i < G_N_ELEMENTS(form->time_fields); ++i) {
        gint minimum;
        gtk_widget_get_preferred_width(form->time_fields[i], &minimum, NULL);
        width += minimum;
    }
    for(guint i = 0; i < G_N_ELEMENTS(form->time_separators); ++i) {
        PangoLayout *separator = gtk_label_get_layout(GTK_LABEL(form->time_separators[i]));
        gint minimum;
        pango_layout_get_pixel_size(separator, &minimum, NULL);
        width += minimum;
    }
    return width;
}

static void adjust_form_width(TimeForm *form, gint width)
{
    GtkOrientation columns = width >= 720 ? GTK_ORIENTATION_HORIZONTAL : GTK_ORIENTATION_VERTICAL;
    if(gtk_orientable_get_orientation(GTK_ORIENTABLE(form->columns)) != columns) {
        gtk_orientable_set_orientation(GTK_ORIENTABLE(form->columns), columns);
        gtk_orientable_set_orientation(GTK_ORIENTABLE(form->separator),
            columns == GTK_ORIENTATION_HORIZONTAL ? GTK_ORIENTATION_VERTICAL : GTK_ORIENTATION_HORIZONTAL);
    }

    gint column_width = width - 68;
    if(columns == GTK_ORIENTATION_HORIZONTAL)
        column_width = (column_width - 49) / 2;
    GtkOrientation time = time_row_width(form) > column_width ? GTK_ORIENTATION_VERTICAL : GTK_ORIENTATION_HORIZONTAL;
    if(gtk_orientable_get_orientation(GTK_ORIENTABLE(form->time_panel)) != time) {
        gtk_orientable_set_orientation(GTK_ORIENTABLE(form->time_panel), time);
        for(guint i = 0; i < G_N_ELEMENTS(form->time_separators); ++i)
            gtk_widget_set_visible(form->time_separators[i], time == GTK_ORIENTATION_HORIZONTAL);
        for(guint i = 0; i < G_N_ELEMENTS(form->time_fields); ++i) {
            GtkWidget *part = gtk_widget_get_parent(form->time_fields[i]);
            gtk_orientable_set_orientation(GTK_ORIENTABLE(part),
                time == GTK_ORIENTATION_HORIZONTAL ? GTK_ORIENTATION_VERTICAL : GTK_ORIENTATION_HORIZONTAL);
        }
    }
}

static void on_form_size(GtkWidget *widget, GtkAllocation *allocation, TimeForm *form)
{
    adjust_form_width(form, allocation->width);
}

static gboolean show_focused_field(gpointer data)
{
    TimeForm *form = data;
    form->focus_source = 0;
    GtkWidget *focus = gtk_window_get_focus(GTK_WINDOW(form->dialog));
    GtkWidget *content = gtk_bin_get_child(GTK_BIN(form->viewport));
    gint top;
    if(!focus || !gtk_widget_is_ancestor(focus, content) ||
       !gtk_widget_translate_coordinates(focus, content, 0, 0, NULL, &top))
        return G_SOURCE_REMOVE;

    GtkAdjustment *adjustment = gtk_scrollable_get_vadjustment(GTK_SCROLLABLE(form->viewport));
    top += gtk_widget_get_margin_top(content);
    gint bottom = top + gtk_widget_get_allocated_height(focus);
    gdouble visible = gtk_adjustment_get_page_size(adjustment);
    gdouble start = gtk_adjustment_get_value(adjustment);
    if(bottom - top + 16 > visible)
        gtk_adjustment_set_value(adjustment, MAX(0, top - 8));
    else if(top - 8 < start || bottom + 8 > start + visible)
        gtk_adjustment_set_value(adjustment, MAX(0, top - (visible - (bottom - top)) / 2));
    return G_SOURCE_REMOVE;
}

static void on_focused_field(GtkWindow *dialog, GtkWidget *focus, TimeForm *form)
{
    if(focus && !form->closing && !form->focus_source)
        form->focus_source = g_idle_add_full(G_PRIORITY_LOW, show_focused_field, form, NULL);
}

static void move_into(GtkWidget *child, GtkBox *destination, gint position)
{
    g_object_ref(child);
    gtk_container_remove(GTK_CONTAINER(gtk_widget_get_parent(child)), child);
    gtk_box_pack_start(destination, child, FALSE, FALSE, 0);
    gtk_box_reorder_child(destination, child, position);
    g_object_unref(child);
}

static void disposition(GtkButton *button, gpointer data)
{
    GtkWidget *dialog = gtk_widget_get_toplevel(GTK_WIDGET(button));
    gtk_dialog_response(GTK_DIALOG(dialog), GPOINTER_TO_INT(data));
}

static void validate_schedule(TimeForm *form, TimeEntry *draft, GString *summary)
{
    guint invalid = read_time(form, &draft->seconds);
    const gchar *title = form->kind == TIME_TIMER ? _("Duration") : _("Alarm time");
    for(guint part = 0; part < G_N_ELEMENTS(form->time_fields); ++part) {
        if(invalid & (1 << part)) {
            g_autofree gchar *message = g_strdup_printf(_("%1$s, %2$s: enter a number from 0 to %3$u."),
                                                       title, _(units[part]), time_maximum(form, part));
            add_field_error(form, summary, form->time_fields[part], message);
        }
    }
    if(!invalid && form->kind == TIME_TIMER && draft->seconds == 0)
        add_field_error(form, summary, form->time_fields[0], _("Duration: enter at least one second."));

    if(form->kind == TIME_ALARM) {
        draft->days = read_days(form);
        if(!draft->days && gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(form->repeat_days)))
            add_field_error(form, summary, form->repeat_days, _("Repeat: choose at least one day."));
    }
}

static gchar *validate_sound(SoundPicker *picker, GString *summary, const gchar *message)
{
    const gchar *uri = selected_sound(picker);
    if(option_enabled(picker->toggle) && !sound_available(uri)) {
        set_sound_error(picker, _("Choose a readable sound file."));
        add_field_error(picker->form, summary, picker->choice, message);
    }
    return (gchar *) uri;
}

static void validate_actions(TimeForm *form, TimeEntry *draft, GString *summary)
{
    draft->actions.sound = option_enabled(form->signal.toggle);
    draft->actions.loop = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(form->signal.loop));
    draft->actions.launch = option_enabled(form->launch_toggle);
    draft->actions.sound_uri = validate_sound(&form->signal, summary, _("Sound: choose a readable sound file."));
    if(form->kind == TIME_TIMER &&
       g_strcmp0(draft->actions.sound_uri, time_model_signal_uri(form->model, form->kind, NULL)) == 0)
        draft->actions.sound_uri = NULL;

    gboolean use_app = g_strcmp0(gtk_combo_box_get_active_id(GTK_COMBO_BOX(form->app_mode)), "desktop") == 0;
    draft->actions.app_id = use_app ? form->app_id : NULL;
    draft->actions.command = use_app ? "" : (gchar *) gtk_entry_get_text(GTK_ENTRY(form->command));
    if(!draft->actions.launch)
        return;

    if(use_app) {
        g_autoptr(GDesktopAppInfo) app = form->app_id && *form->app_id ? g_desktop_app_info_new(form->app_id) : NULL;
        if(!app)
            add_field_error(form, summary, form->app_button, _("Application: choose an installed application."));
    } else {
        gint argc = 0;
        g_auto(GStrv) argv = NULL;
        g_autofree gchar *program = NULL;
        if(g_shell_parse_argv(draft->actions.command, &argc, &argv, NULL) && argc && *argv[0])
            program = g_find_program_in_path(argv[0]);
        if(!program || !g_file_test(program, G_FILE_TEST_IS_REGULAR))
            add_field_error(form, summary, form->command, _("Launch command: enter a valid program and arguments."));
    }
}

static gboolean validate_draft(TimeForm *form, TimeEntry *draft)
{
    g_autoptr(GString) summary = g_string_new(NULL);
    clear_field_errors(form);
    if(!*draft->name)
        add_field_error(form, summary, form->name, _("Name: enter a name."));
    if(form->kind != TIME_STOPWATCH) {
        validate_schedule(form, draft, summary);
        validate_actions(form, draft, summary);
    }
    if(form->kind == TIME_TIMER) {
        draft->actions.done_sound_disabled = !option_enabled(form->done_sound.toggle);
        gchar *uri = validate_sound(&form->done_sound, summary, _("Done sound: choose a readable sound file."));
        if(g_strcmp0(uri, form->default_done_sound) != 0)
            draft->actions.done_sound_uri = uri;
    }
    show_summary(form, summary->len ? summary->str : NULL);
    return summary->len == 0;
}

gboolean time_form_run(GtkWindow *parent, TimeModel *model, TimeKind kind,
                       const TimeEntry *entry, const GList *sounds, guint *id)
{
    static const gchar * const titles[][2] = {
        { N_("New timer"), N_("Edit timer") },
        { N_("New stopwatch"), N_("Rename stopwatch") },
        { N_("New alarm"), N_("Edit alarm") }
    };
    static const gchar * const create_labels[] = { N_("Create timer"), N_("Create stopwatch"), N_("Create alarm") };

    TimeForm form = {
        .model = model,
        .kind = kind,
        .entry = entry,
        .default_done_sound = time_model_default_done_sound(model),
        .preview_on_enable = kind == TIME_ALARM && entry && !entry->enabled
    };
    form.name = gtk_entry_new();
    gtk_entry_set_activates_default(GTK_ENTRY(form.name), TRUE);
    if(entry)
        gtk_entry_set_text(GTK_ENTRY(form.name), entry->name);
    else if(kind == TIME_STOPWATCH)
        gtk_entry_set_placeholder_text(GTK_ENTRY(form.name), _("For example, reading"));

    const gboolean create = entry == NULL;
    const guint entry_id = entry ? entry->id : 0;
    const gchar *title = _(titles[kind][!create]);
    form.dialog = g_object_new(GTK_TYPE_DIALOG, "title", title, "transient-for", parent,
                               "modal", TRUE, "destroy-with-parent", TRUE, NULL);
    g_object_ref_sink(form.dialog);
    gtk_window_set_decorated(GTK_WINDOW(form.dialog), FALSE);

    time_style_root(form.dialog, "time-dialog");
    GtkWidget *cancel = gtk_button_new_with_label(_("Cancel"));
    GtkWidget *accept = gtk_button_new_with_label(create ? _(create_labels[kind]) : _("Save"));
    wrap_button_label(cancel);
    wrap_button_label(accept);
    GtkWidget *actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(actions, GTK_ALIGN_END);
    gtk_box_pack_start(GTK_BOX(actions), cancel, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(actions), accept, FALSE, FALSE, 0);
    time_style_add(cancel, "time-quiet");
    time_style_add(accept, "time-primary");
    gtk_widget_set_can_default(accept, TRUE);
    g_signal_connect(cancel, "clicked", G_CALLBACK(disposition), GINT_TO_POINTER(GTK_RESPONSE_CANCEL));
    g_signal_connect(accept, "clicked", G_CALLBACK(disposition), GINT_TO_POINTER(GTK_RESPONSE_ACCEPT));

    GtkWidget *content = gtk_dialog_get_content_area(GTK_DIALOG(form.dialog));
    time_style_add(content, "time-form");
    gtk_widget_set_margin_start(content, 24);
    gtk_widget_set_margin_end(content, 24);
    gtk_widget_set_margin_top(content, 24);
    gtk_box_set_spacing(GTK_BOX(content), 12);

    GtkWidget *heading = form_label(title, "time-dialog-title");
    atk_object_set_role(gtk_widget_get_accessible(heading), ATK_ROLE_HEADING);
    gtk_box_pack_start(GTK_BOX(content), heading, FALSE, FALSE, 0);

    const gchar *subtitle = NULL;
    if(kind == TIME_TIMER && !create && time_model_timer_has_runs(model, entry_id))
        subtitle = _("Changes will apply on the next start.");
    else if(kind == TIME_STOPWATCH && create)
        subtitle = _("Measures elapsed time. No duration needed.");
    else if(kind == TIME_ALARM)
        subtitle = _("Alerts at the selected local time.");
    GtkWidget *description = subtitle ? form_label(subtitle, "time-caption") : NULL;
    if(description)
        gtk_box_pack_start(GTK_BOX(content), description, FALSE, FALSE, 0);

    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(scroll), TRUE);
    GtkWidget *body = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_start(body, 4);
    gtk_widget_set_margin_end(body, 4);
    gtk_widget_set_margin_top(body, 4);
    gtk_widget_set_margin_bottom(body, 4);
    gtk_container_add(GTK_CONTAINER(scroll), body);
    form.viewport = gtk_bin_get_child(GTK_BIN(scroll));
    g_signal_connect_after(form.dialog, "set-focus", G_CALLBACK(on_focused_field), &form);
    gtk_box_pack_start(GTK_BOX(content), scroll, TRUE, TRUE, 0);

    GtkWidget *left = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    field_label(GTK_BOX(left), _("Name"), form.name);
    gtk_box_pack_start(GTK_BOX(left), form.name, FALSE, FALSE, 0);
    gint parent_width, parent_height;
    gtk_window_get_size(parent, &parent_width, &parent_height);
    const gint width = CLAMP(parent_width - 32, 320, kind == TIME_STOPWATCH ? 600 : 900);
    const gint available_height = MAX(parent_height - 32, 220);
    gtk_window_set_default_size(GTK_WINDOW(form.dialog), width, -1);

    guint clock_update = 0;
    if(kind == TIME_STOPWATCH) {
        gtk_box_pack_start(GTK_BOX(body), left, FALSE, FALSE, 0);
    } else {
        GtkWidget *right = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
        gboolean two_columns = width >= 720;
        form.columns = gtk_box_new(two_columns ? GTK_ORIENTATION_HORIZONTAL : GTK_ORIENTATION_VERTICAL, 24);
        form.separator = gtk_separator_new(two_columns ? GTK_ORIENTATION_VERTICAL : GTK_ORIENTATION_HORIZONTAL);
        GtkSizeGroup *group = gtk_size_group_new(GTK_SIZE_GROUP_HORIZONTAL);
        gtk_size_group_add_widget(group, left);
        gtk_size_group_add_widget(group, right);
        g_object_unref(group);
        gtk_box_pack_start(GTK_BOX(form.columns), left, TRUE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(form.columns), form.separator, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(form.columns), right, TRUE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(body), form.columns, FALSE, FALSE, 0);

        build_time_panel(&form, GTK_BOX(left), entry ? entry->seconds : kind == TIME_TIMER ? 300 : 7 * 3600);
        if(kind == TIME_ALARM)
            build_repeat(&form, GTK_BOX(left), entry ? entry->days : 0);
        build_actions(&form, GTK_BOX(right), entry ? &entry->actions : NULL, sounds);
        g_signal_connect(form.dialog, "size-allocate", G_CALLBACK(on_form_size), &form);
    }

    form.error = form_label("", "time-error");
    gtk_label_set_selectable(GTK_LABEL(form.error), TRUE);
    GtkWidget *footer_line = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_box_pack_start(GTK_BOX(body), form.error, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(content), footer_line, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(content), actions, FALSE, FALSE, 0);
    gtk_widget_show_all(content);
    gtk_widget_hide(form.error);
    gint cancel_width, accept_width;
    gtk_widget_get_preferred_width(cancel, &cancel_width, NULL);
    gtk_widget_get_preferred_width(accept, &accept_width, NULL);
    if(cancel_width + accept_width + 8 > width - 64)
        gtk_orientable_set_orientation(GTK_ORIENTABLE(actions), GTK_ORIENTATION_VERTICAL);
    if(kind != TIME_STOPWATCH) {
        sound_option_changed(NULL, NULL, &form.signal);
        launch_mode_changed(GTK_COMBO_BOX(form.app_mode), &form);
        launch_option_changed(NULL, NULL, &form);
        sound_changed(GTK_COMBO_BOX(form.signal.choice), &form.signal);
    }
    if(kind == TIME_TIMER) {
        sound_option_changed(NULL, NULL, &form.done_sound);
        sound_changed(GTK_COMBO_BOX(form.done_sound.choice), &form.done_sound);
    }

    gint heading_height, description_height = 0, footer_height;
    gtk_widget_get_preferred_height_for_width(heading, width - 56, &heading_height, NULL);
    if(description)
        gtk_widget_get_preferred_height_for_width(description, width - 56, &description_height, NULL);
    gtk_widget_get_preferred_height_for_width(actions, width - 56, &footer_height, NULL);
    gint reserved = heading_height + description_height + footer_height + (description ? 88 : 76);
    gint minimum_viewport = 64;
    if(kind == TIME_STOPWATCH) {
        gint fields_height;
        gtk_widget_get_preferred_height_for_width(body, width - 64, &fields_height, NULL);
        minimum_viewport = MAX(minimum_viewport, fields_height);
    }
    if(available_height - reserved < minimum_viewport) {
        move_into(heading, GTK_BOX(body), 0);
        if(description)
            move_into(description, GTK_BOX(body), 1);
        move_into(footer_line, GTK_BOX(body), -1);
        move_into(actions, GTK_BOX(body), -1);
        reserved = 48;
    }
    gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(scroll), MAX(64, available_height - reserved));
    GdkGeometry geometry = { .max_width = kind == TIME_STOPWATCH ? 600 : 900, .max_height = MAX(360, parent_height) };
    gtk_window_set_geometry_hints(GTK_WINDOW(form.dialog), NULL, &geometry, GDK_HINT_MAX_SIZE);
    gtk_widget_show(form.dialog);
    gint height;
    gtk_widget_get_preferred_height_for_width(form.dialog, width, NULL, &height);
    gtk_window_resize(GTK_WINDOW(form.dialog), width, CLAMP(height, 1, geometry.max_height));
    gtk_window_set_default(GTK_WINDOW(form.dialog), accept);
    if(kind == TIME_ALARM) {
        update_next_alarm(NULL, &form);
        clock_update = g_timeout_add_seconds(1, next_alarm_tick, &form);
    }
    gtk_widget_grab_focus(form.name);

    gboolean saved = FALSE;
    while(gtk_dialog_run(GTK_DIALOG(form.dialog)) == GTK_RESPONSE_ACCEPT) {
        g_autofree gchar *name = g_strdup(gtk_entry_get_text(GTK_ENTRY(form.name)));
        TimeEntry draft = { .id = entry_id, .kind = kind, .name = g_strstrip(name), .enabled = kind == TIME_ALARM };
        if(!validate_draft(&form, &draft))
            continue;
        if(time_model_save(model, &draft, create, id)) {
            saved = TRUE;
            break;
        }
        show_summary(&form, _("Could not save changes. Try again."));
    }
    form.closing = TRUE;
    if(form.focus_source)
        g_source_remove(form.focus_source);
    close_sound(&form.signal);
    close_sound(&form.done_sound);
    if(clock_update)
        g_source_remove(clock_update);
    reset_preview(&form);
    g_list_free(form.invalid_fields);
    g_free(form.app_id);
    gtk_widget_destroy(form.dialog);
    g_object_unref(form.dialog);
    return saved;
}
