// SPDX-License-Identifier: GPL-2.0-or-later
#include "time-window.h"

#include <glib/gi18n.h>
#include <math.h>
#include <string.h>

#include "alarm-applet.h"
#include "alarm-enums.h"
#include "prefs.h"
#include "time-form.h"
#include "time-style.h"
#include "util.h"

typedef enum { RUNS, SAVED, WATCHES, ALARMS, PAGE_COUNT } Page;
typedef enum { START, TOGGLE, STOP, EDIT, DELETE, RESET, CONFIRM, CONFIRM_TIMER, MOVE_UP, MOVE_DOWN } Operation;

enum {
    HALO_RISE_MS = 480,
    HALO_END_MS = 1500,
    SIGNAL_CYCLE_MS = HALO_END_MS + 300,
    VIBRATION_MS = 300,
    HALO_REPAINT_MARGIN = 36,
    DONE_MARK_MS = 140,
    DONE_HOLD_MS = 250,
    DONE_END_MS = 700,
};

typedef struct {
    GtkWidget *body, *scroll, *content, *items, *empty, *hint;
    GtkWidget *heading, *count, *create, *footer;
    GtkWidget *footer_space, *fade, *scroll_content;
    GHashTable *views;
    gboolean cards;
} TimePage;

struct _TimeWindow {
    AlarmApplet *applet;
    TimeModel *model;
    GtkWidget *widget, *root, *header, *header_slot, *navigation, *lower;
    GtkWidget *stack, *message;
    GtkWidget *nav[3], *nav_text[3];
    GtkWidget *settings, *settings_stack, *settings_word, *settings_dialog, *about;
    TimePage pages[PAGE_COUNT];
    gint width, layout_width, outer_width;
    guint message_source, resize_source;
    guint focus_source, scroll_source;
    Page focus_page;
    guint focus_id;
    gboolean focus_event, scroll_to_menu_focus;
    TimeKind kind;
    Page page;
    gboolean compact, syncing;
};

typedef struct {
    TimeWindow *window;
    Page page;
    guint id;
    guint position;
    guint highlight_source;
    guint motion_tick, done_source;
    gint64 motion_start, last_frame, done_start;
    gint64 vibration_start, painted_vibration_start;
    gdouble halo_opacity, button_x, button_y;
    gboolean seen;
    GtkWidget *widget, *row, *actions, *panel, *main, *menu, *popover, *reset;
    GtkWidget *name, *digits, *phase, *dot, *detail, *hint, *progress, *error;
    GtkWidget *toggle, *toggle_state, *event_title, *event_button;
    GtkWidget *main_text, *main_mark;
    GtkWidget *move_up, *move_down;
} TimeView;

typedef struct {
    TimeView *view;
    Operation operation;
} MenuCommand;

static const gchar *const section_names[] = {N_("Timers"), N_("Stopwatches"), N_("Alarms")};

static void begin_timer_confirmation(TimeView *view);

static GtkWidget *box(GtkOrientation direction, gint spacing)
{
    return gtk_box_new(direction, spacing);
}

static void pack(GtkWidget *parent, GtkWidget *child, gboolean expand)
{
    gtk_box_pack_start(GTK_BOX(parent), child, expand, expand, 0);
}

static GtkWidget *label(const gchar *text, const gchar *style, gboolean wrap)
{
    GtkWidget *widget = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(widget), 0);
    if (wrap) {
        gtk_label_set_line_wrap(GTK_LABEL(widget), TRUE);
        gtk_label_set_line_wrap_mode(GTK_LABEL(widget), PANGO_WRAP_WORD_CHAR);
        gtk_label_set_max_width_chars(GTK_LABEL(widget), 62);
    }
    if (style)
        time_style_add(widget, style);
    return widget;
}

static GtkWidget *button(const gchar *text, const gchar *style)
{
    GtkWidget *widget = gtk_button_new_with_label(text);
    if (style)
        time_style_add(widget, style);
    return widget;
}

static void set_label(GtkWidget *widget, const gchar *text)
{
    if (g_strcmp0(gtk_label_get_text(GTK_LABEL(widget)), text) != 0)
        gtk_label_set_text(GTK_LABEL(widget), text ? text : "");
}

static void set_button(GtkWidget *widget, const gchar *text)
{
    if (g_strcmp0(gtk_button_get_label(GTK_BUTTON(widget)), text) != 0)
        gtk_button_set_label(GTK_BUTTON(widget), text);
}

static void conditional(GtkWidget *widget)
{
    gtk_widget_set_no_show_all(widget, TRUE);
}

static void set_visible(GtkWidget *widget, gboolean shown)
{
    if (gtk_widget_get_visible(widget) != shown)
        gtk_widget_set_visible(widget, shown);
}

static void set_name(GtkWidget *widget, const gchar *name)
{
    AtkObject *accessible = gtk_widget_get_accessible(widget);
    if (g_strcmp0(atk_object_get_name(accessible), name) != 0)
        atk_object_set_name(accessible, name);
}

static void set_description(GtkWidget *widget, const gchar *description)
{
    AtkObject *accessible = gtk_widget_get_accessible(widget);
    if (g_strcmp0(atk_object_get_description(accessible), description) != 0)
        atk_object_set_description(accessible, description ? description : "");
}

static void margins(GtkWidget *widget, gint horizontal, gint vertical)
{
    gtk_widget_set_margin_start(widget, horizontal);
    gtk_widget_set_margin_end(widget, horizontal);
    gtk_widget_set_margin_top(widget, vertical);
    gtk_widget_set_margin_bottom(widget, vertical);
}

static const gchar *shown_name(const gchar *name)
{
    return name && *name ? name : _("Untitled");
}

static gchar *speech_time(gint64 seconds, gboolean hours)
{
    g_autofree gchar *h = hours ? g_strdup_printf(ngettext("%u hour", "%u hours", seconds / 3600), (guint)(seconds / 3600)) : NULL;
    g_autofree gchar *m = g_strdup_printf(ngettext("%d minute", "%d minutes", seconds / 60 % 60),
        (gint)(seconds / 60 % 60));
    g_autofree gchar *s = g_strdup_printf(ngettext("%d second", "%d seconds", seconds % 60),
        (gint)(seconds % 60));
    return hours ? g_strjoin(", ", h, m, s, NULL) : g_strjoin(", ", m, s, NULL);
}

static gchar *duration(gint64 seconds)
{
    g_autofree gchar *h = seconds >= 3600 ? g_strdup_printf(_("%u h"), (guint)(seconds / 3600)) : NULL;
    g_autofree gchar *m = (seconds / 60 % 60) ? g_strdup_printf(_("%d min"), (gint)(seconds / 60 % 60)) : NULL;
    g_autofree gchar *s = (seconds % 60 || seconds == 0) ? g_strdup_printf(_("%d sec"), (gint)(seconds % 60)) : NULL;
    GString *result = g_string_new(NULL);
    const gchar *parts[] = {h, m, s};
    for (guint i = 0; i < G_N_ELEMENTS(parts); i++) {
        if (parts[i]) {
            if (result->len)
                g_string_append_c(result, ' ');
            g_string_append(result, parts[i]);
        }
    }
    return g_string_free(result, FALSE);
}

static void set_digits(TimeView *view, gint64 seconds, gboolean hours, gboolean overdue)
{
    g_autofree gchar *text = overdue ? format_overdue(seconds) : format_duration(seconds, hours);
    if (g_strcmp0(gtk_label_get_text(GTK_LABEL(view->digits)), text) == 0)
        return;
    set_label(view->digits, text);
    g_autofree gchar *spoken = speech_time(seconds, hours);
    set_name(view->digits, spoken);
}

static const gchar *timer_phase(TimePhase phase)
{
    switch (phase) {
    case TIME_RUNNING: return _("Counting down");
    case TIME_PAUSED: return _("Paused");
    case TIME_FINISHED: return _("Time is up");
    default: return "";
    }
}

static GtkWidget *status_line(TimeView *view)
{
    GtkWidget *line = box(GTK_ORIENTATION_HORIZONTAL, 6);
    view->dot = box(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_valign(view->dot, GTK_ALIGN_CENTER);
    time_style_add(view->dot, "time-dot");
    view->phase = label(NULL, "time-status", TRUE);
    pack(line, view->dot, FALSE);
    pack(line, view->phase, TRUE);
    return line;
}

static void show_page(TimeWindow *window, Page page)
{
    gboolean syncing = window->syncing;
    window->syncing = TRUE;
    window->page = page;
    window->kind = page == WATCHES ? TIME_STOPWATCH : page == ALARMS ? TIME_ALARM : TIME_TIMER;
    for (guint i = 0; i < G_N_ELEMENTS(window->nav); i++) {
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(window->nav[i]), i == window->kind);
        time_style_set(window->nav[i], "time-active", i == window->kind);
    }
    gtk_stack_set_visible_child(GTK_STACK(window->stack), window->pages[page].body);
    window->syncing = syncing;
}

static gboolean hide_message(gpointer data)
{
    TimeWindow *window = data;
    window->message_source = 0;
    gtk_widget_hide(window->message);
    return G_SOURCE_REMOVE;
}

static void message(TimeWindow *window, const gchar *text)
{
    if (window->message_source)
        g_source_remove(window->message_source);
    set_label(window->message, text);
    gtk_widget_show(window->message);
    window->message_source = g_timeout_add_seconds(6, hide_message, window);
}

static void scroll_widget(GtkWidget *target, GtkWidget *content, GtkAdjustment *adjustment, gint padding, gint covered)
{
    gint top;
    if (!gtk_widget_translate_coordinates(target, content, 0, 0, NULL, &top))
        return;

    /* Child coordinates start at the content inside its margin. */
    top += gtk_widget_get_margin_top(content);
    gint height = gtk_widget_get_allocated_height(target);
    gdouble visible = gtk_adjustment_get_page_size(adjustment) - covered;
    gdouble start = gtk_adjustment_get_value(adjustment);
    if (height + 2 * padding > visible)
        gtk_adjustment_set_value(adjustment, MAX(0, top - padding));
    else if (top - padding < start || top + height + padding > start + visible)
        gtk_adjustment_set_value(adjustment, MAX(0, top - (visible - height) / 2));
}

static gint list_covered_height(TimePage *page)
{
    if (!page->footer_space)
        return 0;
    return gtk_widget_get_allocated_height(page->footer_space) + gtk_widget_get_allocated_height(page->fade);
}

static void scroll_to(TimePage *page, GtkWidget *target)
{
    GtkAdjustment *adjustment = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(page->scroll));
    scroll_widget(target, page->content, adjustment, 6, list_covered_height(page));
}

static gboolean follow_focus(gpointer data)
{
    TimeWindow *window = data;
    window->scroll_source = 0;
    TimePage *page = &window->pages[window->page];
    GtkWidget *focus = gtk_window_get_focus(GTK_WINDOW(window->widget));
    if (focus && gtk_widget_is_ancestor(focus, page->content) &&
        (!GTK_IS_MENU_BUTTON(focus) || window->scroll_to_menu_focus))
        scroll_to(page, focus);
    return G_SOURCE_REMOVE;
}

static void queue_follow_focus(TimeWindow *window)
{
    if (!window->scroll_source)
        window->scroll_source = g_idle_add_full(G_PRIORITY_LOW, follow_focus, window, NULL);
}

static void focus_changed(GtkWindow *widget G_GNUC_UNUSED, GtkWidget *focus, gpointer data)
{
    TimeWindow *window = data;
    if (GTK_IS_MENU_BUTTON(focus)) {
        g_autoptr(GdkEvent) event = gtk_get_current_event();
        /* Mouse clicks and returning with Escape preserve the list's scroll position. */
        window->scroll_to_menu_focus = event &&
            (event->type == GDK_KEY_PRESS || event->type == GDK_KEY_RELEASE) &&
            event->key.keyval != GDK_KEY_Escape;
    }
    if (focus)
        queue_follow_focus(window);
}

static void focus_allocated(GtkWidget *widget, GtkAllocation *size G_GNUC_UNUSED, gpointer data)
{
    TimeWindow *window = data;
    if (widget == gtk_window_get_focus(GTK_WINDOW(window->widget)))
        queue_follow_focus(window);
}

static gboolean bring_into_view(gpointer data)
{
    TimeWindow *window = data;
    window->focus_source = 0;
    if (window->pages[window->page].scroll != window->pages[window->focus_page].scroll)
        return G_SOURCE_REMOVE;
    TimePage *page = &window->pages[window->focus_page];
    TimeView *view = g_hash_table_lookup(page->views, GUINT_TO_POINTER(window->focus_id));
    if (!view)
        return G_SOURCE_REMOVE;
    GtkWidget *area = window->focus_event && view->panel && gtk_widget_get_visible(view->panel) ?
        view->panel : view->widget;
    GtkWidget *target = area == view->panel ? view->event_button : view->main ? view->main : view->toggle;
    if (target)
        gtk_widget_grab_focus(target);
    GtkAdjustment *adjustment = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(page->scroll));
    if (gtk_widget_get_allocated_height(area) + 10 <=
        gtk_adjustment_get_page_size(adjustment) - list_covered_height(page))
        scroll_to(page, area);
    else if (target)
        scroll_to(page, target);
    return G_SOURCE_REMOVE;
}

static void focus_view(TimeWindow *window, Page page, guint id, gboolean event)
{
    if (window->focus_source)
        g_source_remove(window->focus_source);
    window->focus_page = page;
    window->focus_id = id;
    window->focus_event = event;
    window->focus_source = g_idle_add_full(G_PRIORITY_LOW, bring_into_view, window, NULL);
}

static gboolean clear_highlight(gpointer data)
{
    TimeView *view = data;
    view->highlight_source = 0;
    time_style_set(view->row, "time-new-entry", FALSE);
    return G_SOURCE_REMOVE;
}

static void reveal_created(GtkWidget *widget, GtkAllocation *size G_GNUC_UNUSED, gpointer data)
{
    TimeView *view = data;
    g_signal_handlers_disconnect_by_func(widget, G_CALLBACK(reveal_created), view);
    if (view->row) {
        time_style_add(view->row, "time-new-entry");
        view->highlight_source = g_timeout_add(1600, clear_highlight, view);
    }
    focus_view(view->window, view->page, view->id, FALSE);
}

static void edit(TimeWindow *window, TimeKind kind, const TimeEntry *entry)
{
    guint id;
    gboolean editing = entry != NULL;
    if (!time_form_run(GTK_WINDOW(window->widget), window->model, kind, entry, window->applet->sounds, &id))
        return;
    time_window_refresh(window);
    if (editing)
        return;

    Page page = kind == TIME_TIMER ? SAVED : kind == TIME_ALARM ? ALARMS : WATCHES;
    TimeView *view = g_hash_table_lookup(window->pages[page].views, GUINT_TO_POINTER(id));
    /* Scrolling needs the new row's coordinates after layout. */
    if (view)
        g_signal_connect(view->widget, "size-allocate", G_CALLBACK(reveal_created), view);
}

static void create_clicked(GtkButton *source G_GNUC_UNUSED, gpointer data)
{
    TimeWindow *window = data;
    edit(window, window->kind, NULL);
}

static GtkWidget *dialog_new(TimeWindow *window, const gchar *title, gint max_width)
{
    GtkWidget *dialog = gtk_dialog_new();
    time_style_root(dialog, "time-dialog");
    GtkWindow *parent = GTK_WINDOW(window->widget);
    gtk_window_set_title(GTK_WINDOW(dialog), title);
    gtk_window_set_transient_for(GTK_WINDOW(dialog), parent);
    gtk_window_set_destroy_with_parent(GTK_WINDOW(dialog), TRUE);
    gtk_window_set_modal(GTK_WINDOW(dialog), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(dialog), MIN(max_width, MAX(320,
        gtk_widget_get_allocated_width(window->widget) - 32)), -1);
    gtk_window_set_titlebar(GTK_WINDOW(dialog), gtk_box_new(GTK_ORIENTATION_VERTICAL, 0));
    return dialog;
}

static void scroll_dialog_focus(GtkWindow *dialog G_GNUC_UNUSED, GtkWidget *focus, GtkWidget *scroll)
{
    if (!focus)
        return;
    GtkWidget *viewport = gtk_bin_get_child(GTK_BIN(scroll));
    GtkWidget *content = gtk_bin_get_child(GTK_BIN(viewport));
    if (gtk_widget_is_ancestor(focus, content))
        scroll_widget(focus, content, gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(scroll)), 8, 0);
}

static GtkWidget *dialog_body(GtkWidget *dialog, TimeWindow *window)
{
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(scroll), TRUE);
    gint height = gtk_widget_get_allocated_height(window->widget);
    gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(scroll), MAX(100, height - 96));
    GtkWidget *content = box(GTK_ORIENTATION_VERTICAL, 12);
    margins(content, 24, 16);
    gtk_container_add(GTK_CONTAINER(scroll), content);
    pack(gtk_dialog_get_content_area(GTK_DIALOG(dialog)), scroll, TRUE);
    g_signal_connect_object(dialog, "set-focus", G_CALLBACK(scroll_dialog_focus), scroll, G_CONNECT_AFTER);
    return content;
}

static gboolean confirm_delete(TimeView *view, TimeEntry *entry)
{
    const gchar *action = entry->kind == TIME_TIMER ? _("Delete timer") : entry->kind == TIME_ALARM ?
        _("Delete alarm") : _("Delete stopwatch");
    GtkWidget *dialog = dialog_new(view->window, action, 500);
    GtkWidget *content = dialog_body(dialog, view->window);
    g_autofree gchar *name = g_strdup_printf(_("Delete “%s”?"), shown_name(entry->name));
    pack(content, label(name, "time-dialog-title", TRUE), FALSE);
    if (entry->kind == TIME_TIMER && time_model_timer_has_runs(view->window->model, entry->id))
        pack(content, label(_("Current countdowns will continue."), "time-muted", TRUE), FALSE);
    if (entry->kind == TIME_ALARM && entry->event.at)
        pack(content, label(_("The current signal will stop."), "time-muted", TRUE), FALSE);
    GtkWidget *cancel = gtk_dialog_add_button(GTK_DIALOG(dialog), _("Cancel"), GTK_RESPONSE_CANCEL);
    GtkWidget *remove = gtk_dialog_add_button(GTK_DIALOG(dialog), action, GTK_RESPONSE_ACCEPT);
    time_style_add(remove, "time-danger");
    margins(gtk_widget_get_parent(remove), 24, 12);
    gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_CANCEL);
    gtk_widget_show_all(dialog);
    gtk_widget_grab_focus(cancel);
    gboolean accepted = gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT;
    gtk_widget_destroy(dialog);
    return accepted;
}

static void focus_after_remove(TimeWindow *window, Page page, guint id)
{
    TimePage *details = &window->pages[page];
    GList *widgets = gtk_container_get_children(GTK_CONTAINER(details->items));
    GList *current = NULL;
    TimeView *view = g_hash_table_lookup(details->views, GUINT_TO_POINTER(id));
    if (view)
        current = g_list_find(widgets, details->cards ? gtk_widget_get_parent(view->widget) : view->widget);
    TimeView *next = NULL;
    for (guint direction = 0; current && !next && direction < 2; direction++) {
        for (GList *neighbor = direction ? current->prev : current->next; neighbor;
             neighbor = direction ? neighbor->prev : neighbor->next) {
            GtkWidget *widget = details->cards ? gtk_bin_get_child(GTK_BIN(neighbor->data)) : neighbor->data;
            TimeView *candidate = g_object_get_data(G_OBJECT(widget), "time-view");
            if (candidate && !candidate->done_source) {
                next = candidate;
                break;
            }
        }
    }
    if (next)
        focus_view(window, page, next->id, FALSE);
    else
        gtk_widget_grab_focus(page == RUNS ? window->nav[TIME_TIMER] : details->create);
    g_list_free(widgets);
}

static gboolean move_saved_row(TimeView *target, guint id, gboolean after)
{
    TimeWindow *window = target->window;
    if (!time_model_move_timer(window->model, id, target->id, after)) {
        message(window, _("The change could not be saved."));
        return FALSE;
    }
    time_window_refresh(window);
    return TRUE;
}

static void move_saved_neighbor(TimeView *view, gboolean down)
{
    g_autoptr(GList) rows = gtk_container_get_children(
        GTK_CONTAINER(view->window->pages[SAVED].items));
    GList *row = g_list_find(rows, view->widget);
    GList *neighbor = down ? g_list_next(row) : g_list_previous(row);
    if (neighbor)
        move_saved_row(g_object_get_data(G_OBJECT(neighbor->data), "time-view"), view->id, down);
}

static void perform(TimeView *view, Operation operation)
{
    TimeWindow *window = view->window;
    const Page page = view->page;
    const guint id = view->id;
    TimeKind kind = page == WATCHES ? TIME_STOPWATCH : page == ALARMS ? TIME_ALARM : TIME_TIMER;
    TimeEntry *entry = time_model_find(window->model, kind, id);
    gboolean result = FALSE;

    switch (operation) {
    case START:
        result = time_model_start(window->model, id) != NULL;
        break;
    case TOGGLE:
        result = page == WATCHES ? time_model_stopwatch_toggle(window->model, id) :
            time_model_run_toggle(window->model, id);
        break;
    case STOP:
        focus_after_remove(window, page, id);
        result = time_model_stop(window->model, id);
        break;
    case CONFIRM_TIMER:
        result = time_model_confirm_timer(window->model, id);
        if (result) {
            focus_after_remove(window, page, id);
            begin_timer_confirmation(view);
        }
        break;
    case EDIT:
        if (entry)
            edit(window, kind, entry);
        return;
    case DELETE:
        if (!entry || !confirm_delete(view, entry))
            return;
        focus_after_remove(window, page, id);
        result = time_model_delete(window->model, kind, id);
        break;
    case RESET:
        result = time_model_stopwatch_reset(window->model, id);
        if (result)
            gtk_widget_grab_focus(view->main);
        break;
    case CONFIRM:
        result = time_model_confirm_alarm(window->model, id);
        if (result)
            gtk_widget_grab_focus(view->toggle);
        break;
    case MOVE_UP:
    case MOVE_DOWN:
        move_saved_neighbor(view, operation == MOVE_DOWN);
        return;
    }
    time_window_refresh(window);
    if (!result)
        message(window, _("The change could not be saved."));
}

static void command_clicked(GtkButton *widget G_GNUC_UNUSED, gpointer data)
{
    MenuCommand *command = data;
    TimeView *view = command->view;
    gtk_popover_popdown(GTK_POPOVER(view->popover));
    gtk_widget_grab_focus(view->menu);
    perform(view, command->operation);
}

static void command_free(gpointer data, GClosure *closure G_GNUC_UNUSED)
{
    g_free(data);
}

static GtkWidget *menu_item(TimeView *view, GtkWidget *list, const gchar *text,
                            Operation operation, gboolean destructive)
{
    GtkWidget *item = button(text, destructive ? "time-destructive" : "time-quiet");
    GtkWidget *item_text = gtk_bin_get_child(GTK_BIN(item));
    gtk_label_set_xalign(GTK_LABEL(item_text), 0);
    pack(list, item, FALSE);
    MenuCommand *command = g_new(MenuCommand, 1);
    *command = (MenuCommand) {view, operation};
    g_signal_connect_data(item, "clicked", G_CALLBACK(command_clicked), command, command_free, 0);
    return item;
}

static GtkWidget *more_menu(TimeView *view)
{
    GtkWidget *widget = gtk_menu_button_new();
    /* GTK returns focus to this button when the menu closes. */
    gtk_widget_set_focus_on_click(widget, TRUE);
    GtkWidget *symbol = gtk_label_new("⋯");
    gtk_container_add(GTK_CONTAINER(widget), symbol);
    time_style_add(widget, "time-menu-button");
    view->popover = gtk_popover_new(widget);
    time_style_root(view->popover, "time-menu");
    gtk_popover_set_position(GTK_POPOVER(view->popover), GTK_POS_BOTTOM);
    gtk_menu_button_set_popover(GTK_MENU_BUTTON(widget), view->popover);
    GtkWidget *items = box(GTK_ORIENTATION_VERTICAL, 2);
    gtk_container_add(GTK_CONTAINER(view->popover), items);
    if (view->page == RUNS) {
        menu_item(view, items, _("Stop countdown"), STOP, TRUE);
    } else if (view->page == WATCHES) {
        view->reset = menu_item(view, items, _("Reset"), RESET, FALSE);
        menu_item(view, items, _("Rename"), EDIT, FALSE);
        menu_item(view, items, _("Delete stopwatch"), DELETE, TRUE);
    } else {
        menu_item(view, items, _("Edit"), EDIT, FALSE);
        if (view->page == SAVED) {
            view->move_up = menu_item(view, items, _("Move up"), MOVE_UP, FALSE);
            view->move_down = menu_item(view, items, _("Move down"), MOVE_DOWN, FALSE);
        }
        menu_item(view, items, view->page == SAVED ? _("Delete timer") : _("Delete alarm"), DELETE, TRUE);
    }
    gtk_widget_show_all(items);
    return widget;
}

static void primary_clicked(GtkButton *widget G_GNUC_UNUSED, gpointer data)
{
    TimeView *view = data;
    if (view->page == SAVED) {
        perform(view, START);
    } else if (view->page == RUNS) {
        TimeRun *run = time_model_run(view->window->model, view->id);
        if (run)
            perform(view, run->snapshot.phase == TIME_FINISHED ? CONFIRM_TIMER : TOGGLE);
    } else {
        perform(view, TOGGLE);
    }
}

static void event_clicked(GtkButton *widget G_GNUC_UNUSED, gpointer data)
{
    perform(data, CONFIRM);
}

static gboolean alarm_toggled(GtkSwitch *widget, gboolean active, gpointer data)
{
    TimeView *view = data;
    if (view->window->syncing)
        return FALSE;
    if (!time_model_enable(view->window->model, view->id, active))
        message(view->window, _("The alarm schedule could not be saved."));
    time_window_refresh(view->window);
    return TRUE;
}

static gboolean switch_released(GtkWidget *area, GdkEventButton *event, gpointer data)
{
    TimeView *view = data;
    if (event->button != GDK_BUTTON_PRIMARY || gtk_get_event_widget((GdkEvent *)event) != area ||
        event->x < 0 || event->x >= gtk_widget_get_allocated_width(area) ||
        event->y < 0 || event->y >= gtk_widget_get_allocated_height(area))
        return GDK_EVENT_PROPAGATE;

    /* GtkSwitch handles clicks on the track natively. */
    GtkSwitch *toggle = GTK_SWITCH(view->toggle);
    gtk_widget_grab_focus(view->toggle);
    gtk_switch_set_active(toggle, !gtk_switch_get_active(toggle));
    return GDK_EVENT_STOP;
}

static gboolean draw_switch_focus(GtkWidget *frame, cairo_t *cr, gpointer data)
{
    GtkWidget *toggle = data;
    gint x, y;
    if (!gtk_widget_has_visible_focus(toggle) ||
        !gtk_widget_translate_coordinates(toggle, frame, 0, 0, &x, &y))
        return GDK_EVENT_PROPAGATE;

    GtkStyleContext *context = gtk_widget_get_style_context(frame);
    gtk_style_context_save(context);
    gtk_style_context_add_class(context, "time-switch-focus");
    gtk_render_focus(context, cr, x, y, gtk_widget_get_allocated_width(toggle),
        gtk_widget_get_allocated_height(toggle));
    gtk_style_context_restore(context);
    return GDK_EVENT_PROPAGATE;
}

static void redraw_switch(GtkWidget *widget G_GNUC_UNUSED, GtkStateFlags previous G_GNUC_UNUSED, gpointer data)
{
    gtk_widget_queue_draw(GTK_WIDGET(data));
}

static void resize_view(TimeView *view)
{
    if (!view->row)
        return;
    gboolean compact = view->window->compact;
    gtk_orientable_set_orientation(GTK_ORIENTABLE(view->row),
        compact ? GTK_ORIENTATION_VERTICAL : GTK_ORIENTATION_HORIZONTAL);
    gtk_widget_set_halign(view->actions, compact ? GTK_ALIGN_END : GTK_ALIGN_FILL);
    if (view->panel)
        gtk_orientable_set_orientation(GTK_ORIENTABLE(view->panel),
            compact ? GTK_ORIENTATION_VERTICAL : GTK_ORIENTATION_HORIZONTAL);
}

static GtkWidget *digit_label(const gchar *style)
{
    GtkWidget *widget = label(NULL, style, FALSE);
    gtk_widget_set_direction(widget, GTK_TEXT_DIR_LTR);
    return widget;
}

static GtkTargetEntry timer_row_target = {"application/x-alarm-clock-timer", GTK_TARGET_SAME_APP, 0};

static void saved_drag_data(GtkWidget *widget G_GNUC_UNUSED, GdkDragContext *context G_GNUC_UNUSED,
                            GtkSelectionData *selection, guint info G_GNUC_UNUSED,
                            guint time G_GNUC_UNUSED, gpointer data)
{
    const guint id = GPOINTER_TO_UINT(data);
    gtk_selection_data_set(selection, gtk_selection_data_get_target(selection), 8,
        (const guchar *)&id, sizeof(id));
}

static gboolean saved_drag_drop(GtkWidget *widget, GdkDragContext *context,
                                gint x G_GNUC_UNUSED, gint y G_GNUC_UNUSED, guint time,
                                gpointer data G_GNUC_UNUSED)
{
    GdkAtom target = gtk_drag_dest_find_target(widget, context, NULL);
    if (target == GDK_NONE)
        return FALSE;
    gtk_drag_get_data(widget, context, target, time);
    return TRUE;
}

static void saved_drag_received(GtkWidget *widget, GdkDragContext *context, gint x G_GNUC_UNUSED,
                                gint y, GtkSelectionData *selection, guint info G_GNUC_UNUSED,
                                guint time, gpointer data)
{
    guint id;
    gboolean moved = FALSE;
    if (gtk_selection_data_get_length(selection) == sizeof(id)) {
        memcpy(&id, gtk_selection_data_get_data(selection), sizeof(id));
        moved = move_saved_row(data, id, y >= gtk_widget_get_allocated_height(widget) / 2);
    }
    gtk_drag_finish(context, moved, FALSE, time);
}

static void add_drag_handle(TimeView *view, GtkWidget *identity)
{
    GtkWidget *handle = gtk_event_box_new();
    gtk_event_box_set_visible_window(GTK_EVENT_BOX(handle), FALSE);
    gtk_widget_set_size_request(handle, 24, 36);
    gtk_widget_set_valign(handle, GTK_ALIGN_CENTER);
    GtkWidget *grip = gtk_image_new_from_icon_name("list-drag-handle-symbolic", GTK_ICON_SIZE_MENU);
    gtk_container_add(GTK_CONTAINER(handle), grip);
    gtk_widget_set_tooltip_text(handle, _("Drag to reorder timer"));
    set_name(handle, _("Drag to reorder timer"));
    pack(identity, handle, FALSE);

    gtk_drag_source_set(handle, GDK_BUTTON1_MASK, &timer_row_target, 1, GDK_ACTION_MOVE);
    gtk_drag_source_set_icon_name(handle, "list-drag-handle-symbolic");
    g_signal_connect(handle, "drag-data-get", G_CALLBACK(saved_drag_data), GUINT_TO_POINTER(view->id));
    gtk_drag_dest_set(view->widget, GTK_DEST_DEFAULT_MOTION | GTK_DEST_DEFAULT_HIGHLIGHT,
        &timer_row_target, 1, GDK_ACTION_MOVE);
    g_signal_connect(view->widget, "drag-drop", G_CALLBACK(saved_drag_drop), NULL);
    g_signal_connect(view->widget, "drag-data-received", G_CALLBACK(saved_drag_received), view);
}

static void build_row(TimeView *view)
{
    view->widget = box(GTK_ORIENTATION_VERTICAL, 0);
    view->row = box(GTK_ORIENTATION_HORIZONTAL, 12);
    time_style_add(view->row, "time-row");
    if (view->page == ALARMS)
        time_style_add(view->row, "time-row-alarm");
    view->hint = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
    pack(view->widget, view->hint, FALSE);
    pack(view->widget, view->row, FALSE);
    GtkWidget *identity = box(GTK_ORIENTATION_HORIZONTAL, 12);
    pack(view->row, identity, TRUE);
    if (view->page == SAVED)
        add_drag_handle(view, identity);
    view->digits = digit_label("time-row-number");
    gtk_widget_set_size_request(view->digits, 106, -1);
    gtk_widget_set_valign(view->digits, GTK_ALIGN_CENTER);
    pack(identity, view->digits, FALSE);
    GtkWidget *text = box(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_valign(text, GTK_ALIGN_CENTER);
    pack(identity, text, TRUE);
    view->name = label(NULL, "time-field-label", TRUE);
    view->detail = label(NULL, "time-muted", TRUE);
    pack(text, view->name, FALSE);
    pack(text, view->detail, FALSE);

    view->actions = box(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_valign(view->actions, GTK_ALIGN_CENTER);
    pack(view->row, view->actions, FALSE);
    if (view->page == SAVED) {
        view->main = button(_("Start timer"), "time-outline");
        gtk_widget_set_size_request(view->main, 176, -1);
        g_signal_connect(view->main, "clicked", G_CALLBACK(primary_clicked), view);
        pack(view->actions, view->main, FALSE);
    } else {
        view->toggle = gtk_switch_new();
        gtk_widget_set_valign(view->toggle, GTK_ALIGN_CENTER);
        g_signal_connect(view->toggle, "state-set", G_CALLBACK(alarm_toggled), view);
        GtkWidget *switch_area = gtk_event_box_new();
        gtk_event_box_set_visible_window(GTK_EVENT_BOX(switch_area), FALSE);
        gtk_widget_set_size_request(switch_area, 36, 36);
        gtk_widget_set_valign(switch_area, GTK_ALIGN_CENTER);
        gtk_widget_add_events(switch_area, GDK_BUTTON_RELEASE_MASK);
        g_signal_connect(switch_area, "button-release-event", G_CALLBACK(switch_released), view);
        gtk_container_add(GTK_CONTAINER(switch_area), view->toggle);
        GtkWidget *switch_frame = box(GTK_ORIENTATION_HORIZONTAL, 0);
        margins(switch_area, 6, 0);
        pack(switch_frame, switch_area, FALSE);
        g_signal_connect_after(switch_frame, "draw", G_CALLBACK(draw_switch_focus), view->toggle);
        g_signal_connect_object(view->toggle, "state-flags-changed", G_CALLBACK(redraw_switch), switch_frame, 0);
        pack(view->actions, switch_frame, FALSE);
        view->toggle_state = label(NULL, "time-muted", FALSE);
        gtk_label_set_width_chars(GTK_LABEL(view->toggle_state), 4);
        pack(view->actions, view->toggle_state, FALSE);

        view->panel = box(GTK_ORIENTATION_HORIZONTAL, 12);
        time_style_add(view->panel, "time-event");
        GtkWidget *event_body = box(GTK_ORIENTATION_VERTICAL, 4);
        pack(view->panel, event_body, TRUE);
        pack(event_body, status_line(view), FALSE);
        view->event_title = label(NULL, "time-field-label", TRUE);
        view->error = label(NULL, "time-error", TRUE);
        pack(event_body, view->event_title, FALSE);
        pack(event_body, view->error, FALSE);
        view->event_button = button(_("Done"), "time-primary");
        gtk_widget_set_valign(view->event_button, GTK_ALIGN_CENTER);
        g_signal_connect(view->event_button, "clicked", G_CALLBACK(event_clicked), view);
        pack(view->panel, view->event_button, FALSE);
        pack(view->widget, view->panel, FALSE);
    }
    view->menu = more_menu(view);
    pack(view->actions, view->menu, FALSE);
}

static gboolean motion_enabled(GtkWidget *widget)
{
    gboolean enabled;
    g_object_get(gtk_widget_get_settings(widget), "gtk-enable-animations", &enabled, NULL);
    return enabled;
}

static gdouble smooth_progress(gdouble progress)
{
    return progress * progress * (3.0 - 2.0 * progress);
}

static gdouble ease_progress(gdouble progress, gdouble second_x)
{
    /* Solve for the parameter of cubic-bezier(0.42, 0, second_x, 1) at this time. */
    if (progress <= 0 || progress >= 1)
        return CLAMP(progress, 0.0, 1.0);
    gdouble lower = 0, upper = 1;
    for (guint i = 0; i < 12; i++) {
        const gdouble t = (lower + upper) / 2;
        const gdouble rest = 1 - t;
        const gdouble x = 3 * rest * t * (0.42 * rest + second_x * t) + t * t * t;
        if (x < progress)
            lower = t;
        else
            upper = t;
    }
    return smooth_progress((lower + upper) / 2);
}

static gboolean draw_card_halos(GtkWidget *layer, cairo_t *cr, gpointer data)
{
    TimePage *page = data;
    GdkRectangle damage;
    if (!gdk_cairo_get_clip_rectangle(cr, &damage))
        return FALSE;

    GHashTableIter iter;
    gpointer value;
    g_hash_table_iter_init(&iter, page->views);
    while (g_hash_table_iter_next(&iter, NULL, &value)) {
        TimeView *view = value;
        GtkWidget *card = view->widget;
        gint x, y;
        if (view->halo_opacity == 0 || !gtk_widget_get_mapped(card) ||
            !gtk_widget_translate_coordinates(card, layer, 0, 0, &x, &y))
            continue;
        const gint width = gtk_widget_get_allocated_width(card);
        const gint height = gtk_widget_get_allocated_height(card);
        const GdkRectangle bounds = {x - HALO_REPAINT_MARGIN, y - HALO_REPAINT_MARGIN,
            width + 2 * HALO_REPAINT_MARGIN, height + 2 * HALO_REPAINT_MARGIN};
        if (!gdk_rectangle_intersect(&damage, &bounds, NULL))
            continue;

        GtkStyleContext *context = gtk_widget_get_style_context(card);
        cairo_push_group(cr);
        gtk_style_context_save(context);
        gtk_style_context_add_class(context, "time-halo");
        gtk_render_background(context, cr, x, y, width, height);
        gtk_style_context_restore(context);
        cairo_pop_group_to_source(cr);
        cairo_paint_with_alpha(cr, view->halo_opacity);
    }
    return FALSE;
}

static void redraw_signal(TimeView *view)
{
    GtkWidget *card = view->widget;
    GtkWidget *layer = view->window->pages[RUNS].scroll_content;
    gint x, y;
    if (gtk_widget_translate_coordinates(card, layer, 0, 0, &x, &y)) {
        gtk_widget_queue_draw_area(layer, x - HALO_REPAINT_MARGIN, y - HALO_REPAINT_MARGIN,
            gtk_widget_get_allocated_width(card) + 2 * HALO_REPAINT_MARGIN,
            gtk_widget_get_allocated_height(card) + 2 * HALO_REPAINT_MARGIN);
    }
    gtk_widget_queue_draw(view->main);
}

static gboolean draw_done_button(GtkWidget *button, cairo_t *cr, gpointer data)
{
    TimeView *view = data;
    if (!view->button_x && !view->button_y)
        return FALSE;
    /* Offset the drawing while keeping the native button's hit area fixed. */
    cairo_translate(cr, view->button_x, view->button_y);
    GTK_WIDGET_GET_CLASS(button)->draw(button, cr);
    if (view->button_x)
        view->painted_vibration_start = view->vibration_start;
    return TRUE;
}

static gboolean draw_done_mark(GtkWidget *mark, cairo_t *cr, gpointer data)
{
    TimeView *view = data;
    GtkStyleContext *context = gtk_widget_get_style_context(view->main);
    const gdouble size = MIN(gtk_widget_get_allocated_width(mark), gtk_widget_get_allocated_height(mark));
    cairo_translate(cr, (gtk_widget_get_allocated_width(mark) - size) / 2,
                    (gtk_widget_get_allocated_height(mark) - size) / 2);
    cairo_scale(cr, size, size);
    GdkRGBA ink;
    gtk_style_context_get_color(context, gtk_widget_get_state_flags(view->main), &ink);
    gdk_cairo_set_source_rgba(cr, &ink);
    if (view->done_source) {
        cairo_arc(cr, 0.5, 0.5, 0.49, 0, 2 * G_PI);
        cairo_fill(cr);
        if (gtk_style_context_lookup_color(context, "time_success", &ink))
            gdk_cairo_set_source_rgba(cr, &ink);
        cairo_translate(cr, 0.15, 0.15);
        cairo_scale(cr, 0.7, 0.7);
    }
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_set_line_width(cr, 0.10);
    cairo_move_to(cr, 0.17, 0.50);
    cairo_line_to(cr, 0.39, 0.71);
    cairo_line_to(cr, 0.83, 0.28);
    cairo_stroke(cr);
    return FALSE;
}

static gboolean advance_card_motion(GtkWidget *card, GdkFrameClock *clock, gpointer data)
{
    TimeView *view = data;
    const gint64 now = gdk_frame_clock_get_frame_time(clock);
    if (view->done_source) {
        const gdouble elapsed = (now - view->done_start) / (gdouble)G_TIME_SPAN_MILLISECOND;
        const gdouble release = ease_progress(elapsed / DONE_MARK_MS, 0.58);
        view->button_y = 2 * (1 - release);
        gtk_widget_set_opacity(view->main_mark, release);
        if (elapsed > DONE_HOLD_MS)
            gtk_widget_set_opacity(card, 1 - ease_progress((elapsed - DONE_HOLD_MS) / (DONE_END_MS - DONE_HOLD_MS), 0.58));
        gtk_widget_queue_draw(view->main);
    } else {
        if (!view->motion_start)
            view->motion_start = now;
        const gint64 phase_us = (now - view->motion_start) % (SIGNAL_CYCLE_MS * G_TIME_SPAN_MILLISECOND);
        const gdouble phase = phase_us / (gdouble)G_TIME_SPAN_MILLISECOND;
        const gdouble vibration = (phase - HALO_RISE_MS) / VIBRATION_MS;
        const gboolean vibrating = vibration >= 0 && vibration < 1;
        view->vibration_start = vibrating ? now - phase_us + HALO_RISE_MS * G_TIME_SPAN_MILLISECOND : 0;
        gdouble level = 0;
        if (phase < HALO_RISE_MS)
            level = ease_progress(phase / HALO_RISE_MS, 1.0);
        /* Hold the peak until the first offset is drawn, even if a frame is skipped. */
        else if (vibrating && view->painted_vibration_start != view->vibration_start)
            level = 1;
        else if (phase < HALO_END_MS)
            level = (HALO_END_MS - phase) / (HALO_END_MS - HALO_RISE_MS);
        view->halo_opacity = 0.35 * level;
        view->button_x = vibrating ?
            -4 * sin(10 * G_PI * vibration) * pow(MIN(1.0, (1 - vibration) / 0.95), 1.25) : 0;
        const GtkStateFlags state = gtk_widget_get_state_flags(view->main);
        const gdouble target_y = state & GTK_STATE_FLAG_ACTIVE ? 2 : state & GTK_STATE_FLAG_PRELIGHT ? -1 : 0;
        const gdouble step = view->last_frame ? MIN(1.0, (now - view->last_frame) / 50000.0) : 1;
        view->button_y += (target_y - view->button_y) * step;
        view->last_frame = now;
        redraw_signal(view);
    }
    return G_SOURCE_CONTINUE;
}

static void sync_card_motion(GtkWidget *card, gpointer data)
{
    TimeView *view = data;
    const gboolean animate = gtk_widget_get_mapped(card) && motion_enabled(card) &&
        gtk_style_context_has_class(gtk_widget_get_style_context(card), "time-signal");
    if (animate && !view->motion_tick) {
        view->motion_tick = gtk_widget_add_tick_callback(card, advance_card_motion, view, NULL);
    } else if (!animate && view->motion_tick) {
        gtk_widget_remove_tick_callback(card, view->motion_tick);
        view->motion_tick = 0;
        view->motion_start = 0;
        view->last_frame = 0;
        view->painted_vibration_start = 0;
        view->halo_opacity = 0;
        view->button_x = 0;
        view->button_y = 0;
        if (view->done_source)
            gtk_widget_set_opacity(view->main_mark, 1);
        redraw_signal(view);
    }
}

static gboolean finish_timer_confirmation(gpointer data)
{
    TimeView *view = data;
    view->done_source = 0;
    time_window_refresh(view->window);
    return G_SOURCE_REMOVE;
}

static void sync_done_cursor(GtkWidget *button, gpointer data G_GNUC_UNUSED)
{
    GdkWindow *event_window = gtk_button_get_event_window(GTK_BUTTON(button));
    if (!event_window)
        return;

    const gboolean pointer = gtk_widget_is_sensitive(button) &&
        gtk_style_context_has_class(gtk_widget_get_style_context(button), "time-done");
    if (pointer == (gdk_window_get_cursor(event_window) != NULL))
        return;

    g_autoptr(GdkCursor) cursor = NULL;
    if (pointer) {
        GdkDisplay *display = gdk_window_get_display(event_window);
        cursor = gdk_cursor_new_from_name(display, "pointer");
        if (!cursor)
            cursor = gdk_cursor_new_for_display(display, GDK_HAND2);
    }
    gdk_window_set_cursor(event_window, cursor);
}

static void begin_timer_confirmation(TimeView *view)
{
    const gboolean animate = motion_enabled(view->widget);
    view->done_start = g_get_monotonic_time();
    view->done_source = g_timeout_add(DONE_END_MS, finish_timer_confirmation, view);
    view->halo_opacity = 0;
    view->button_x = 0;
    view->button_y = animate ? 2 : 0;
    gtk_widget_set_opacity(view->main_mark, animate ? 0 : 1);
    set_label(view->main_text, _("Completed"));
    set_name(view->main, _("Completed"));
    gtk_widget_set_sensitive(view->main, FALSE);
    sync_done_cursor(view->main, NULL);
    redraw_signal(view);
}

static void signal_motion_changed(GtkSettings *settings G_GNUC_UNUSED, GParamSpec *property G_GNUC_UNUSED,
                                  gpointer data)
{
    TimeWindow *window = data;
    GHashTableIter iter;
    gpointer value;
    g_hash_table_iter_init(&iter, window->pages[RUNS].views);
    while (g_hash_table_iter_next(&iter, NULL, &value)) {
        TimeView *view = value;
        sync_card_motion(view->widget, view);
    }
}

static void build_card(TimeView *view)
{
    const gboolean timer = view->page == RUNS;
    view->widget = box(GTK_ORIENTATION_VERTICAL, 10);
    time_style_add(view->widget, "time-card");
    time_style_set(view->widget, "time-stopwatch", !timer);
    gtk_widget_set_size_request(view->widget, timer ? 258 : 264, -1);
    if (timer) {
        g_signal_connect(view->widget, "map", G_CALLBACK(sync_card_motion), view);
        g_signal_connect(view->widget, "unmap", G_CALLBACK(sync_card_motion), view);
    }

    GtkWidget *top = box(GTK_ORIENTATION_HORIZONTAL, 8);
    pack(view->widget, top, FALSE);
    GtkWidget *headline = box(GTK_ORIENTATION_VERTICAL, 2);
    view->name = label(NULL, "time-field-label", TRUE);
    pack(headline, view->name, FALSE);
    pack(headline, status_line(view), FALSE);
    pack(top, headline, TRUE);
    view->menu = more_menu(view);
    gtk_widget_set_valign(view->menu, GTK_ALIGN_START);
    pack(top, view->menu, FALSE);

    GtkWidget *number = box(GTK_ORIENTATION_VERTICAL, 2);
    view->digits = digit_label("time-display");
    pack(number, view->digits, FALSE);
    pack(view->widget, number, TRUE);
    if (timer) {
        view->detail = label(NULL, "time-caption", TRUE);
        pack(number, view->detail, FALSE);
        view->progress = gtk_progress_bar_new();
        time_style_add(view->progress, "time-progress");
        set_name(view->progress, _("Countdown progress"));
        pack(view->widget, view->progress, FALSE);
    }
    view->hint = label(NULL, "time-muted", TRUE);
    pack(view->widget, view->hint, FALSE);
    view->error = label(NULL, "time-error", TRUE);
    pack(view->widget, view->error, FALSE);
    if (timer) {
        view->main = gtk_button_new();
        GtkWidget *face = box(GTK_ORIENTATION_HORIZONTAL, 8);
        gtk_widget_set_halign(face, GTK_ALIGN_CENTER);
        view->main_mark = gtk_drawing_area_new();
        gtk_widget_set_has_window(view->main_mark, FALSE);
        gtk_widget_set_valign(view->main_mark, GTK_ALIGN_CENTER);
        conditional(view->main_mark);
        view->main_text = label(NULL, NULL, FALSE);
        pack(face, view->main_mark, FALSE);
        pack(face, view->main_text, FALSE);
        gtk_container_add(GTK_CONTAINER(view->main), face);
        g_signal_connect(view->main, "realize", G_CALLBACK(sync_done_cursor), NULL);
        g_signal_connect(view->main, "draw", G_CALLBACK(draw_done_button), view);
        g_signal_connect(view->main_mark, "draw", G_CALLBACK(draw_done_mark), view);
    } else {
        view->main = button(NULL, "time-primary");
    }
    g_signal_connect(view->main, "clicked", G_CALLBACK(primary_clicked), view);
    pack(view->widget, view->main, FALSE);
}

static gint compare_run_cards(GtkFlowBoxChild *first, GtkFlowBoxChild *second,
                             gpointer data G_GNUC_UNUSED)
{
    const TimeView *a = g_object_get_data(G_OBJECT(gtk_bin_get_child(GTK_BIN(first))), "time-view");
    const TimeView *b = g_object_get_data(G_OBJECT(gtk_bin_get_child(GTK_BIN(second))), "time-view");
    if (a->position != b->position)
        return a->position < b->position ? -1 : 1;
    return !!b->done_source - !!a->done_source;
}

static TimeView *ensure_view(TimeWindow *window, Page page, guint id, guint index)
{
    TimePage *details = &window->pages[page];
    TimeView *view = g_hash_table_lookup(details->views, GUINT_TO_POINTER(id));
    if (view && view->done_source) {
        /* Restarting a saved timer can immediately reuse the same ID. */
        gtk_widget_destroy(gtk_widget_get_parent(view->widget));
        g_hash_table_remove(details->views, GUINT_TO_POINTER(id));
        view = NULL;
    }
    if (!view) {
        view = g_new0(TimeView, 1);
        view->window = window;
        view->page = page;
        view->id = id;
        view->position = index;
        if (details->cards)
            build_card(view);
        else
            build_row(view);
        g_object_set_data(G_OBJECT(view->widget), "time-view", view);
        if (details->cards) {
            gtk_flow_box_insert(GTK_FLOW_BOX(details->items), view->widget, index);
            GtkWidget *child = gtk_widget_get_parent(view->widget);
            gtk_widget_set_can_focus(child, FALSE);
            gtk_widget_show(child);
        } else {
            pack(details->items, view->widget, FALSE);
            gtk_box_reorder_child(GTK_BOX(details->items), view->widget, index);
        }
        gtk_widget_show_all(view->widget);
        GtkWidget *controls[] = {view->main, view->menu, view->toggle, view->event_button};
        for (guint i = 0; i < G_N_ELEMENTS(controls); i++) {
            if (controls[i])
                g_signal_connect(controls[i], "size-allocate", G_CALLBACK(focus_allocated), window);
        }
        if (view->panel)
            conditional(view->panel);
        conditional(view->menu);
        conditional(view->hint);
        if (view->error)
            conditional(view->error);
        g_hash_table_insert(details->views, GUINT_TO_POINTER(id), view);
        resize_view(view);
    }
    view->seen = TRUE;
    set_visible(view->hint, details->cards || index > 0);
    return view;
}

static void update_name(TimeView *view, const gchar *name)
{
    const gchar *title = shown_name(name);
    if (g_strcmp0(gtk_label_get_text(GTK_LABEL(view->name)), title) != 0 ||
        !atk_object_get_name(gtk_widget_get_accessible(view->menu))) {
        set_label(view->name, title);
        g_autofree gchar *accessible = g_strdup_printf(_("Actions: %s"), title);
        set_name(view->menu, accessible);
    }
}

static void update_error(TimeView *view, const TimeEvent *event)
{
    g_autofree gchar *combined = event->storage_error && event->error
        ? g_strjoin("\n", event->storage_error, event->error, NULL) : NULL;
    const gchar *message = combined ? combined : event->storage_error;
    set_label(view->error, message ? message : event->error);
    set_visible(view->error, message || event->error);
}

static void update_run(TimeView *view, const TimeRun *run)
{
    const TimeEntry *entry = &run->snapshot;
    const gint64 left = time_run_remaining(run);
    const gboolean ended = entry->phase == TIME_FINISHED;
    const gboolean paused = entry->phase == TIME_PAUSED;
    const gint64 displayed = ended ? time_run_overdue(run) : left;
    const gboolean hours = (ended ? displayed : entry->seconds) >= 3600;
    const gboolean playing = ended && time_event_playing(&entry->event);
    update_name(view, entry->name);
    set_digits(view, displayed, hours, ended);
    time_style_set(view->widget, "time-signal", ended);
    sync_card_motion(view->widget, view);
    time_style_set(view->dot, "time-paused", paused);
    set_label(view->phase, timer_phase(entry->phase));

    g_autofree gchar *total = duration(entry->seconds);
    g_autofree gchar *description = ended ? g_strdup(_("Time since completion")) :
        g_strdup_printf(paused ? _("Remaining out of %s") : _("Out of %s"), total);
    set_label(view->detail, description);
    gdouble progress = ended ? 1 : CLAMP(1.0 - (gdouble)left / entry->seconds, 0, 1);
    if (gtk_progress_bar_get_fraction(GTK_PROGRESS_BAR(view->progress)) != progress)
        gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(view->progress), progress);

    g_autofree gchar *hint = NULL;
    if (ended) {
        hint = g_strdup(playing ? (entry->actions.loop ? _("Signal repeats until silenced") :
            _("Signal is playing")) : _("Waiting for confirmation"));
    } else if (paused) {
        hint = g_strdup(_("Resumes with the remaining time"));
    } else {
        g_autoptr(GDateTime) due = g_date_time_new_from_unix_local(time(NULL) + left);
        g_autofree gchar *when = g_date_time_format(due, "%H:%M");
        hint = g_strdup_printf(_("Ends at %s"), when);
    }
    set_label(view->hint, hint);
    update_error(view, &entry->event);
    const gchar *action = ended ? _("Done") : paused ? _("Resume") : _("Pause");
    set_label(view->main_text, action);
    set_name(view->main, action);
    if (ended) {
        const PangoFontDescription *font = pango_context_get_font_description(gtk_widget_get_pango_context(view->main_text));
        gint size = pango_font_description_get_size(font);
        if (!pango_font_description_get_size_is_absolute(font))
            size = size * 96 / 72;
        size = MAX(1, PANGO_PIXELS(size));
        gtk_widget_set_size_request(view->main_mark, size, size);
    }
    time_style_set(view->main, "time-done", ended);
    sync_done_cursor(view->main, NULL);
    set_visible(view->main_mark, ended);
    time_style_set(view->main, "time-primary", paused);
    time_style_set(view->main, "time-secondary", !ended && !paused);
    if (ended && gtk_widget_has_focus(view->menu))
        gtk_widget_grab_focus(view->main);
    if (ended && gtk_widget_get_visible(view->popover))
        gtk_popover_popdown(GTK_POPOVER(view->popover));
    set_visible(view->menu, !ended);
}

static void update_saved(TimeView *view, const TimeEntry *entry)
{
    update_name(view, entry->name);
    set_digits(view, entry->seconds, entry->seconds >= 3600, FALSE);
    g_autofree gchar *length = duration(entry->seconds);
    const gchar *actions = entry->actions.sound ? (entry->actions.launch ? _("Sound and application") :
        _("Sound")) : entry->actions.launch ? _("Application") : _("Visual signal only");
    guint count = 0;
    TimePhase phase = TIME_READY;
    for (const GList *item = time_model_runs(view->window->model); item; item = item->next) {
        const TimeRun *run = item->data;
        if (run->timer_id == entry->id) {
            count++;
            phase = run->snapshot.phase;
        }
    }
    g_autofree gchar *multiple = count > 1 ?
        g_strdup_printf(ngettext("%u countdown", "%u countdowns", count), count) : NULL;
    const gchar *summary = count == 1 ? timer_phase(phase) : multiple;
    g_autofree gchar *meta = summary ? g_strjoin(" · ", length, summary, actions, NULL) :
        g_strjoin(" · ", length, actions, NULL);
    set_label(view->detail, meta);
}

static void update_watch(TimeView *view, const TimeEntry *entry)
{
    const gboolean running = entry->phase == TIME_RUNNING, paused = entry->phase == TIME_PAUSED;
    update_name(view, entry->name);
    set_digits(view, time_stopwatch_elapsed(entry), TRUE, FALSE);
    set_label(view->phase, running ? _("Measuring") : paused ? _("Paused") : _("Ready to start"));
    time_style_set(view->dot, "time-paused", !running);
    set_label(view->hint, running ? _("Time since starting") : paused ?
        _("Measured time is saved") : _("Start when ready"));
    set_button(view->main, running ? _("Pause") : paused ? _("Resume") : _("Start"));
    time_style_set(view->main, "time-primary", !running);
    time_style_set(view->main, "time-secondary", running);
    gtk_widget_set_sensitive(view->reset, entry->phase != TIME_READY);
    gtk_widget_hide(view->error);
}

static gchar *schedule(guint days)
{
    if (!days)
        return g_strdup(_("Once"));
    if (days == (ALARM_REPEAT_MON | ALARM_REPEAT_TUE | ALARM_REPEAT_WED | ALARM_REPEAT_THU | ALARM_REPEAT_FRI))
        return g_strdup(_("Weekdays"));
    if (days == (ALARM_REPEAT_SAT | ALARM_REPEAT_SUN))
        return g_strdup(_("Weekends"));
    if (days == 127)
        return g_strdup(_("Every day"));
    GString *text = g_string_new(NULL);
    guint first_day = local_first_weekday();
    /* January 1, 2023 was a Sunday, which is day zero in the repeat mask. */
    for (guint i = 0; i < 7; i++) {
        guint day = (first_day + i) % 7;
        if (!(days & (1u << day)))
            continue;
        g_autoptr(GDateTime) date = g_date_time_new_utc(2023, 1, day + 1, 12, 0, 0);
        g_autofree gchar *name = g_date_time_format(date, "%a");
        if (text->len)
            g_string_append(text, ", ");
        g_string_append(text, name);
    }
    return g_string_free(text, FALSE);
}

static void update_alarm(TimeView *view, const TimeEntry *entry)
{
    update_name(view, entry->name);
    g_autofree gchar *value = entry->seconds % 60 ? format_duration(entry->seconds, TRUE) :
        g_strdup_printf("%02d:%02d", (gint)(entry->seconds / 3600), (gint)(entry->seconds / 60 % 60));
    if (g_strcmp0(gtk_label_get_text(GTK_LABEL(view->digits)), value) != 0) {
        set_label(view->digits, value);
        g_autofree gchar *spoken = speech_time(entry->seconds, TRUE);
        set_name(view->digits, spoken);
    }
    time_style_set(view->digits, "time-muted", !entry->enabled);
    g_autofree gchar *rule = schedule(entry->days);
    g_autofree gchar *next = NULL;
    if (entry->enabled && entry->deadline > 0) {
        g_autofree gchar *when = time_alarm_label(entry->deadline, entry->seconds % 60 != 0);
        next = g_strdup_printf(_("Next: %s"), when);
    } else {
        next = g_strdup(_("Disabled"));
    }
    g_autofree gchar *meta = g_strjoin(" · ", rule, next, NULL);
    set_label(view->detail, meta);
    if (gtk_switch_get_active(GTK_SWITCH(view->toggle)) != entry->enabled)
        gtk_switch_set_active(GTK_SWITCH(view->toggle), entry->enabled);
    if (gtk_switch_get_state(GTK_SWITCH(view->toggle)) != entry->enabled)
        gtk_switch_set_state(GTK_SWITCH(view->toggle), entry->enabled);
    set_label(view->toggle_state, entry->enabled ? _("On") : _("Off"));
    g_autofree gchar *accessible = g_strdup_printf(_("Schedule: %s"), shown_name(entry->name));
    set_name(view->toggle, accessible);
    set_description(view->toggle, meta);

    if (entry->event.at) {
        g_autofree gchar *when = time_alarm_label(entry->event.at, entry->seconds % 60 != 0);
        g_autofree gchar *event = g_strjoin(" · ", shown_name(entry->name), when, NULL);
        set_label(view->phase, _("Alarm went off"));
        set_label(view->event_title, event);
        set_button(view->event_button, time_event_playing(&entry->event) ? _("Silence signal") : _("Done"));
        update_error(view, &entry->event);
    }
    set_visible(view->panel, entry->event.at != 0);
}

static void update_page(TimeWindow *window, Page page)
{
    TimePage *details = &window->pages[page];
    GHashTableIter iter;
    gpointer data;
    g_hash_table_iter_init(&iter, details->views);
    while (g_hash_table_iter_next(&iter, NULL, &data))
        ((TimeView *)data)->seen = FALSE;
    guint count = 0;
    gboolean sort_changed = FALSE;
    if (page == RUNS) {
        g_autoptr(GList) ordered = g_list_sort(g_list_copy((GList *)time_model_runs(window->model)),
            time_run_compare);
        for (const GList *link = ordered; link; link = link->next) {
            TimeRun *run = link->data;
            TimeView *view = ensure_view(window, page, run->snapshot.id, count);
            sort_changed |= view->position != count;
            view->position = count++;
            update_run(view, run);
        }
    } else {
        TimeView *previous = NULL;
        for (const GList *link = time_model_entries(window->model); link; link = link->next) {
            TimeEntry *entry = link->data;
            if ((entry->kind == TIME_TIMER && page != SAVED) || (entry->kind == TIME_STOPWATCH && page != WATCHES) ||
                (entry->kind == TIME_ALARM && page != ALARMS))
                continue;
            TimeView *view = ensure_view(window, page, entry->id, count);
            if (page == SAVED) {
                if (view->position != count) {
                    gtk_box_reorder_child(GTK_BOX(details->items), view->widget, count);
                    view->position = count;
                }
                gtk_widget_set_sensitive(view->move_up, previous != NULL);
                if (previous)
                    gtk_widget_set_sensitive(previous->move_down, TRUE);
                update_saved(view, entry);
                previous = view;
            } else if (page == WATCHES) {
                update_watch(view, entry);
            } else {
                update_alarm(view, entry);
            }
            count++;
        }
        if (previous)
            gtk_widget_set_sensitive(previous->move_down, FALSE);
    }
    gboolean closing = FALSE;
    g_hash_table_iter_init(&iter, details->views);
    while (g_hash_table_iter_next(&iter, NULL, &data)) {
        TimeView *view = data;
        if (view->done_source) {
            closing = TRUE;
        } else if (!view->seen) {
            gtk_widget_destroy(details->cards ? gtk_widget_get_parent(view->widget) : view->widget);
            g_hash_table_iter_remove(&iter);
        }
    }
    if (sort_changed)
        gtk_flow_box_invalidate_sort(GTK_FLOW_BOX(details->items));
    if (page <= SAVED) {
        g_autofree gchar *amount = g_strdup_printf("%u", count);
        set_label(details->count, amount);
        g_autofree gchar *accessible = g_strdup_printf("%s, %u", page == RUNS ? _("Running") : _("My timers"), count);
        set_name(details->heading, accessible);
    }
    if (details->empty)
        set_visible(details->empty, count == 0 && !closing);
    set_visible(details->items, count > 0 || closing || page == WATCHES);
    if (details->hint)
        set_visible(details->hint, count > 0 || closing);
}

void time_window_refresh(TimeWindow *window)
{
    window->syncing = TRUE;
    for (guint i = 0; i < PAGE_COUNT; i++)
        update_page(window, i);
    window->syncing = FALSE;
}

static void navigate(TimeWindow *window, TimeKind kind)
{
    show_page(window, kind == TIME_TIMER ? RUNS : kind == TIME_STOPWATCH ? WATCHES : ALARMS);
}

static void nav_clicked(GtkButton *widget, gpointer data)
{
    TimeWindow *window = data;
    if (window->syncing)
        return;
    for (guint i = 0; i < G_N_ELEMENTS(window->nav); i++) {
        if (GTK_WIDGET(widget) == window->nav[i]) {
            window->syncing = TRUE;
            navigate(window, i);
            window->syncing = FALSE;
            break;
        }
    }
}

static void nav_action(GSimpleAction *action, GVariant *parameter G_GNUC_UNUSED, gpointer data)
{
    TimeWindow *window = data;
    const gchar *name = g_action_get_name(G_ACTION(action));
    guint index = name[strlen(name) - 1] - '1';
    window->syncing = TRUE;
    navigate(window, index);
    window->syncing = FALSE;
    gtk_widget_grab_focus(window->nav[index]);
}

static void create_action(GSimpleAction *action G_GNUC_UNUSED,
                          GVariant *parameter G_GNUC_UNUSED, gpointer data)
{
    create_clicked(NULL, data);
}

static gboolean group_key(GtkWidget *widget, GdkEventKey *event, gpointer data)
{
    TimeWindow *window = data;
    if (event->keyval != GDK_KEY_Left && event->keyval != GDK_KEY_Right)
        return FALSE;
    GtkWidget **group = window->nav;
    gint count = G_N_ELEMENTS(window->nav);
    gint shift = event->keyval == GDK_KEY_Right ? 1 : -1;
    if (gtk_widget_get_direction(widget) == GTK_TEXT_DIR_RTL)
        shift = -shift;
    for (gint i = 0; i < count; i++) {
        if (widget == group[i]) {
            GtkWidget *next = group[(i + count + shift) % count];
            gtk_button_clicked(GTK_BUTTON(next));
            gtk_widget_grab_focus(next);
            break;
        }
    }
    return TRUE;
}

static GtkWidget *add_timer_heading(TimePage *page, GtkWidget *section, const gchar *text)
{
    GtkWidget *heading = box(GTK_ORIENTATION_HORIZONTAL, 6);
    page->heading = label(text, "time-field-label", TRUE);
    atk_object_set_role(gtk_widget_get_accessible(page->heading), ATK_ROLE_HEADING);
    page->count = label("0", "time-count", FALSE);
    gtk_label_set_xalign(GTK_LABEL(page->count), 0.5);
    atk_object_set_role(gtk_widget_get_accessible(page->count), ATK_ROLE_REDUNDANT_OBJECT);
    gtk_widget_set_valign(page->count, GTK_ALIGN_CENTER);
    pack(heading, page->heading, FALSE);
    pack(heading, page->count, FALSE);
    pack(section, heading, FALSE);
    return heading;
}

static void add_creation(TimeWindow *window, Page id)
{
    TimePage *page = &window->pages[id];
    GtkWidget *create = page->create = gtk_button_new();
    const gchar *name = id == WATCHES ? _("Stopwatch") : id == ALARMS ? _("Add alarm") : _("Add timer");
    time_style_add(create, "time-create");
    set_name(create, name);
    g_signal_connect(create, "clicked", G_CALLBACK(create_clicked), window);
    g_signal_connect(create, "size-allocate", G_CALLBACK(focus_allocated), window);
    if (id == WATCHES) {
        time_style_add(create, "time-create-card");
        gtk_widget_set_size_request(create, 264, -1);
        GtkWidget *content = box(GTK_ORIENTATION_VERTICAL, 6);
        gtk_widget_set_halign(content, GTK_ALIGN_CENTER);
        gtk_widget_set_valign(content, GTK_ALIGN_CENTER);
        GtkWidget *plus = label("+", "time-create-plus", FALSE);
        gtk_label_set_xalign(GTK_LABEL(plus), 0.5);
        gtk_widget_set_halign(plus, GTK_ALIGN_CENTER);
        pack(content, plus, FALSE);
        GtkWidget *title = label(name, "time-field-label", TRUE);
        gtk_label_set_xalign(GTK_LABEL(title), 0.5);
        pack(content, title, FALSE);
        GtkWidget *caption = label(_("New measurement"), "time-caption", TRUE);
        gtk_label_set_xalign(GTK_LABEL(caption), 0.5);
        pack(content, caption, FALSE);
        gtk_container_add(GTK_CONTAINER(create), content);
        gtk_flow_box_insert(GTK_FLOW_BOX(page->items), create, -1);
        gtk_widget_set_can_focus(gtk_widget_get_parent(create), FALSE);
    } else {
        GtkWidget *content = box(GTK_ORIENTATION_HORIZONTAL, 8);
        GtkWidget *plus;
        if (gtk_icon_theme_has_icon(gtk_icon_theme_get_default(), "list-add-symbolic")) {
            plus = gtk_image_new_from_icon_name("list-add-symbolic", GTK_ICON_SIZE_BUTTON);
            gtk_image_set_pixel_size(GTK_IMAGE(plus), 20);
        } else {
            plus = label("+", "time-create-icon", FALSE);
            gtk_label_set_xalign(GTK_LABEL(plus), 0.5);
        }
        atk_object_set_role(gtk_widget_get_accessible(plus), ATK_ROLE_REDUNDANT_OBJECT);
        pack(content, plus, FALSE);
        pack(content, label(name, NULL, TRUE), TRUE);
        gtk_container_add(GTK_CONTAINER(create), content);
        time_style_add(create, "time-create-row");
        pack(page->footer, create, FALSE);
    }
}

static gboolean position_list_overlay(GtkOverlay *overlay G_GNUC_UNUSED, GtkWidget *widget,
                                      GdkRectangle *allocation, TimePage *page)
{
    GtkWidget *viewport = gtk_bin_get_child(GTK_BIN(page->scroll));
    gint x = 0, y = 0;
    gtk_widget_translate_coordinates(viewport, page->scroll, 0, 0, &x, &y);
    gint width = gtk_widget_get_allocated_width(viewport);
    gint height = gtk_widget_get_allocated_height(viewport);
    gint footer_height = gtk_widget_get_allocated_height(page->footer_space);
    gint content_height = gtk_widget_get_allocated_height(page->content) +
        gtk_widget_get_margin_top(page->content) + gtk_widget_get_margin_bottom(page->content);

    /* The footer follows a short list and stops at the bottom of the viewport. */
    gint top = MIN(content_height, MAX(0, height - footer_height));
    if (widget == page->fade) {
        gint fade_height;
        gtk_widget_get_preferred_height(widget, NULL, &fade_height);
        allocation->height = MIN(top, fade_height);
        top -= allocation->height;
    } else {
        allocation->height = footer_height;
    }
    allocation->x = x;
    allocation->y = y + top;
    allocation->width = width;
    return TRUE;
}

static void init_list_scroll(TimePage *page)
{
    time_style_add(page->scroll, "time-list-scroll");
    page->footer_space = box(GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget *scroll_content = page->scroll_content = box(GTK_ORIENTATION_VERTICAL, 0);
    pack(scroll_content, page->content, FALSE);
    pack(scroll_content, page->footer_space, FALSE);
    gtk_container_add(GTK_CONTAINER(page->scroll), scroll_content);

    page->body = gtk_overlay_new();
    GtkOverlay *overlay = GTK_OVERLAY(page->body);
    gtk_container_add(GTK_CONTAINER(overlay), page->scroll);
    page->fade = box(GTK_ORIENTATION_VERTICAL, 0);
    time_style_add(page->fade, "time-list-fade");
    gtk_overlay_add_overlay(overlay, page->fade);
    gtk_overlay_set_overlay_pass_through(overlay, page->fade, TRUE);
    page->footer = box(GTK_ORIENTATION_VERTICAL, 0);
    time_style_add(page->footer, "time-create-footer");
    gtk_overlay_add_overlay(overlay, page->footer);
    g_signal_connect(overlay, "get-child-position", G_CALLBACK(position_list_overlay), page);

    g_autoptr(GtkSizeGroup) height = gtk_size_group_new(GTK_SIZE_GROUP_VERTICAL);
    gtk_size_group_add_widget(height, page->footer);
    gtk_size_group_add_widget(height, page->footer_space);
}

static void view_free(gpointer data)
{
    TimeView *view = data;
    if (view->highlight_source)
        g_source_remove(view->highlight_source);
    if (view->done_source)
        g_source_remove(view->done_source);
    g_free(view);
}

static void init_page(TimeWindow *window, Page id, const gchar *empty, const gchar *hint)
{
    TimePage *page = &window->pages[id];
    page->cards = id == RUNS || id == WATCHES;
    page->views = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, view_free);
    if (id == SAVED) {
        TimePage *runs = &window->pages[RUNS];
        page->scroll = runs->scroll;
        page->content = runs->content;
        page->body = runs->body;
        page->footer = runs->footer;
        page->footer_space = runs->footer_space;
        page->fade = runs->fade;
    } else {
        page->scroll = gtk_scrolled_window_new(NULL, NULL);
        page->body = page->scroll;
        gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(page->scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
        if (id != WATCHES)
            gtk_scrolled_window_set_overlay_scrolling(GTK_SCROLLED_WINDOW(page->scroll), FALSE);
        page->content = box(GTK_ORIENTATION_VERTICAL, 16);
        margins(page->content, 24, 12);
        if (id == WATCHES) {
            gtk_container_add(GTK_CONTAINER(page->scroll), page->content);
        } else {
            init_list_scroll(page);
            if (id == RUNS)
                g_signal_connect(page->scroll_content, "draw", G_CALLBACK(draw_card_halos), page);
        }
        /* follow_focus handles vertical scrolling when focus changes. */
        GtkWidget *viewport = gtk_bin_get_child(GTK_BIN(page->scroll));
        gtk_container_set_focus_vadjustment(GTK_CONTAINER(viewport), NULL);
        gtk_stack_add_named(GTK_STACK(window->stack), page->body,
            id == RUNS ? "timers" : id == WATCHES ? "stopwatches" : "alarms");
    }
    GtkWidget *section = box(GTK_ORIENTATION_VERTICAL, 10);
    pack(page->content, section, FALSE);
    GtkWidget *heading = NULL;
    if (id <= SAVED)
        heading = add_timer_heading(page, section, id == RUNS ? _("Running") : _("My timers"));
    if (id == RUNS) {
        GtkWidget *separator = label("·", "time-muted", FALSE);
        atk_object_set_role(gtk_widget_get_accessible(separator), ATK_ROLE_REDUNDANT_OBJECT);
        page->empty = box(GTK_ORIENTATION_HORIZONTAL, 6);
        pack(page->empty, separator, FALSE);
        pack(page->empty, label(empty, "time-muted", TRUE), TRUE);
        pack(heading, page->empty, TRUE);
        gtk_widget_show_all(page->empty);
    } else if (empty) {
        page->empty = label(empty, "time-muted", TRUE);
        margins(page->empty, 4, 8);
        pack(section, page->empty, FALSE);
    }
    if (page->empty)
        conditional(page->empty);
    if (hint) {
        page->hint = label(hint, "time-muted", TRUE);
        margins(page->hint, 4, 0);
        conditional(page->hint);
        if (id == ALARMS) {
            /* In a wide window, the hint uses one line without reserving extra height. */
            gtk_label_set_max_width_chars(GTK_LABEL(page->hint), -1);
            pack(section, page->hint, FALSE);
        }
    }
    if (page->cards) {
        page->items = gtk_flow_box_new();
        GtkFlowBox *flow = GTK_FLOW_BOX(page->items);
        if (id == RUNS)
            gtk_flow_box_set_sort_func(flow, compare_run_cards, NULL, NULL);
        gtk_flow_box_set_selection_mode(flow, GTK_SELECTION_NONE);
        gtk_flow_box_set_homogeneous(flow, TRUE);
        gtk_flow_box_set_max_children_per_line(flow, 3);
        gtk_flow_box_set_row_spacing(flow, 10);
        gtk_flow_box_set_column_spacing(flow, 10);
        gtk_widget_set_can_focus(page->items, FALSE);
    } else {
        page->items = box(GTK_ORIENTATION_VERTICAL, 0);
        time_style_add(page->items, "time-list");
    }
    pack(section, page->items, FALSE);
    if (page->hint && id != ALARMS)
        pack(section, page->hint, FALSE);
    if (id != RUNS)
        add_creation(window, id);
    gtk_widget_show_all(page->items);
    conditional(page->items);
}

static void layout_navigation(TimeWindow *window, gint width)
{
    GtkWidget *current = gtk_widget_get_parent(window->navigation);
    gboolean below_header = window->compact;
    if (!below_header) {
        gint header_width;
        gtk_widget_get_preferred_width(window->header, NULL, &header_width);
        if (current == window->lower) {
            header_width += gtk_box_get_spacing(GTK_BOX(window->navigation)) * (G_N_ELEMENTS(window->nav) - 1);
            for (guint i = 0; i < G_N_ELEMENTS(window->nav); i++) {
                gint tab_width;
                gtk_widget_get_preferred_width(window->nav[i], NULL, &tab_width);
                header_width += tab_width;
            }
        }
        below_header = width < header_width;
    }
    GtkWidget *target = below_header ? window->lower : window->header_slot;
    if (target == current)
        return;

    GtkWindow *main = GTK_WINDOW(window->widget);
    GtkWidget *focused = gtk_window_get_focus(main);
    gboolean restore_focus = focused && gtk_widget_is_ancestor(focused, window->navigation);
    gtk_box_set_homogeneous(GTK_BOX(window->navigation), below_header);
    for (guint i = 0; i < G_N_ELEMENTS(window->nav_text); i++) {
        GtkLabel *text = GTK_LABEL(window->nav_text[i]);
        gtk_label_set_ellipsize(text, below_header ? PANGO_ELLIPSIZE_NONE : PANGO_ELLIPSIZE_END);
        gtk_widget_set_valign(window->nav[i], below_header ? GTK_ALIGN_FILL : GTK_ALIGN_CENTER);
    }
    g_object_ref(window->navigation);
    gtk_container_remove(GTK_CONTAINER(current), window->navigation);
    pack(target, window->navigation, below_header);
    g_object_unref(window->navigation);
    set_visible(window->lower, below_header);
    if (restore_focus)
        gtk_window_set_focus(main, focused);
}

static void apply_size(TimeWindow *window, gint width)
{
    window->layout_width = width;
    GtkWidget *previous = gtk_window_get_focus(GTK_WINDOW(window->widget));
    gboolean compact = width < 640;
    window->compact = compact;
    gint about_width;
    gtk_widget_get_preferred_width(window->about, NULL, &about_width);
    gint settings_width;
    gtk_widget_get_preferred_width(window->settings_word, NULL, &settings_width);
    GtkSettings *settings = gtk_settings_get_default();
    g_autofree gchar *font_name = NULL;
    g_object_get(settings, "gtk-font-name", &font_name, NULL);
    g_autoptr(PangoFontDescription) font = pango_font_description_from_string(font_name);
    const gboolean large = pango_font_description_get_size(font) > 16 * PANGO_SCALE;
    time_style_set(window->widget, "time-large-text", large);
    gtk_stack_set_visible_child_name(GTK_STACK(window->settings_stack),
        width >= settings_width + about_width + (large ? 326 : 236) ? "label" : "icon");
    time_style_set(window->widget, "time-compact", compact);
    time_style_set(window->header, "time-compact", compact);

    gint edge = MAX(width > 1200 ? (width - 1200) / 2 + 24 : 0, compact ? 16 : 24);
    margins(window->message, edge, 8);
    for (guint i = 0; i < PAGE_COUNT; i++) {
        TimePage *page = &window->pages[i];
        if (i != SAVED) {
            gtk_widget_set_margin_start(page->content, edge);
            gtk_widget_set_margin_end(page->content, edge);
        }
        if (i == SAVED || i == ALARMS)
            margins(page->create, edge, 0);
        if (page->cards) {
            gint columns = compact ? 1 : (width >= 960 ? 3 : 2);
            gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(page->items), columns);
        } else {
            GHashTableIter iter;
            gpointer view;
            g_hash_table_iter_init(&iter, page->views);
            while (g_hash_table_iter_next(&iter, NULL, &view))
                resize_view(view);
        }
    }
    if (previous && gtk_widget_get_mapped(previous))
        gtk_widget_grab_focus(previous);
    layout_navigation(window, width);
}

static gboolean size_changed(GtkWidget *widget, GdkEventConfigure *event, gpointer data)
{
    /* On Wayland, the popup menu also sends a configure event with its own size. */
    if (event->window != gtk_widget_get_window(widget))
        return FALSE;

    TimeWindow *window = data;
    if (window->outer_width != event->width) {
        gint horizontal_frame = window->outer_width ? MAX(0, window->outer_width - window->width) : 10;
        window->outer_width = event->width;
        apply_size(window, event->width - horizontal_frame);
    }
    return FALSE;
}

static gboolean update_layout(gpointer data)
{
    TimeWindow *window = data;
    window->resize_source = 0;
    if (window->layout_width != window->width)
        apply_size(window, window->width);
    else
        layout_navigation(window, window->width);
    return G_SOURCE_REMOVE;
}

static void queue_layout(TimeWindow *window)
{
    if (!window->resize_source)
        window->resize_source = g_idle_add_full(G_PRIORITY_HIGH_IDLE, update_layout, window, NULL);
}

static void navigation_allocated(GtkWidget *widget G_GNUC_UNUSED, GtkAllocation *allocation G_GNUC_UNUSED, gpointer data)
{
    queue_layout(data);
}

static void body_allocated(GtkWidget *widget G_GNUC_UNUSED, GtkAllocation *allocation, gpointer data)
{
    TimeWindow *window = data;
    window->width = allocation->width;
    /* Change the layout after the current size allocation completes. */
    if (window->layout_width != window->width)
        queue_layout(window);
}

static void font_changed(GtkSettings *settings G_GNUC_UNUSED, GParamSpec *property G_GNUC_UNUSED, gpointer data)
{
    TimeWindow *window = data;
    if (window->width > 0)
        apply_size(window, window->width);
}

static gboolean hide_on_close(GtkWidget *widget, GdkEvent *event G_GNUC_UNUSED, gpointer data G_GNUC_UNUSED)
{
    gtk_widget_hide(widget);
    return TRUE;
}

static void settings_clicked(GtkButton *widget G_GNUC_UNUSED, gpointer data)
{
    time_window_show_settings(data);
}

typedef struct {
    TimeWindow *window;
    GtkWidget *errors[2];
    GtkWidget *language_error;
    gboolean updating;
} SettingsControls;

static void setting_changed(GtkToggleButton *check, gpointer data)
{
    SettingsControls *controls = data;
    if (controls->updating)
        return;
    gboolean indicator = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(check), "time-indicator"));
    gboolean desired = gtk_toggle_button_get_active(check);
    AlarmApplet *applet = controls->window->applet;
    gboolean saved = indicator ? prefs_show_label_set(applet, desired) : prefs_autostart_set_state(desired);
    if (!saved) {
        controls->updating = TRUE;
        gtk_toggle_button_set_active(check, indicator ? prefs_show_label_get(applet) : prefs_autostart_get_state());
        controls->updating = FALSE;
    }
    gtk_widget_set_visible(controls->errors[indicator], !saved);
    const gchar *help = g_object_get_data(G_OBJECT(check), "time-setting-help");
    set_description(GTK_WIDGET(check), saved ? help : _("The setting could not be saved."));
}

static void preference(GtkWidget *parent, SettingsControls *controls, gboolean indicator,
                       const gchar *text, const gchar *help)
{
    GtkWidget *check = gtk_check_button_new_with_label(text);
    GtkWidget *title = gtk_bin_get_child(GTK_BIN(check));
    gtk_label_set_line_wrap(GTK_LABEL(title), TRUE);
    gtk_label_set_line_wrap_mode(GTK_LABEL(title), PANGO_WRAP_WORD_CHAR);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(check), indicator ?
        prefs_show_label_get(controls->window->applet) : prefs_autostart_get_state());
    g_object_set_data(G_OBJECT(check), "time-indicator", GINT_TO_POINTER(indicator));
    set_description(check, help);
    g_object_set_data(G_OBJECT(check), "time-setting-help", (gpointer)help);
    pack(parent, check, FALSE);
    GtkWidget *description = label(help, "time-muted", TRUE);
    gtk_widget_set_margin_start(description, 24);
    pack(parent, description, FALSE);
    controls->errors[indicator] = label(_("The setting could not be saved."), "time-error", TRUE);
    conditional(controls->errors[indicator]);
    gtk_widget_set_margin_start(controls->errors[indicator], 24);
    pack(parent, controls->errors[indicator], FALSE);
    g_signal_connect(check, "toggled", G_CALLBACK(setting_changed), controls);
}

static void language_changed(GtkComboBox *choice, gpointer data)
{
    SettingsControls *controls = data;
    const gchar *language = gtk_combo_box_get_active_id(choice);
    if (controls->updating || !language)
        return;

    gboolean saved = prefs_language_set(language);
    if (!saved) {
        g_autofree gchar *previous = prefs_language_get();
        controls->updating = TRUE;
        gtk_combo_box_set_active_id(choice, previous);
        controls->updating = FALSE;
    }
    gtk_widget_set_visible(controls->language_error, !saved);
    set_description(GTK_WIDGET(choice), saved ? _("Restart Alarm Clock to apply the selected language.") :
        _("The setting could not be saved."));
}

static void language_preference(GtkWidget *parent, SettingsControls *controls)
{
    const gchar *title = _("Interface language");
    const gchar *help = _("Restart Alarm Clock to apply the selected language.");
    GtkWidget *caption = label(title, "time-field-label", TRUE);
    GtkWidget *choice = gtk_combo_box_text_new();
    gtk_widget_set_halign(choice, GTK_ALIGN_START);
    gtk_label_set_mnemonic_widget(GTK_LABEL(caption), choice);
    set_name(choice, title);
    set_description(choice, help);
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(choice), "system", _("System language"));
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(choice), "en", "English");
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(choice), "ru", _("Russian"));
    g_autofree gchar *language = prefs_language_get();
    gtk_combo_box_set_active_id(GTK_COMBO_BOX(choice), language);
    pack(parent, caption, FALSE);
    pack(parent, choice, FALSE);
    pack(parent, label(help, "time-muted", TRUE), FALSE);
    controls->language_error = label(_("The setting could not be saved."), "time-error", TRUE);
    conditional(controls->language_error);
    pack(parent, controls->language_error, FALSE);
    g_signal_connect(choice, "changed", G_CALLBACK(language_changed), controls);
}

static void theme_changed(GtkComboBox *choice, GSettings *settings)
{
    const gchar *selected = gtk_combo_box_get_active_id(choice);
    g_autofree gchar *current = g_settings_get_string(settings, "theme");
    if (!selected || g_str_equal(selected, current))
        return;

    GtkWidget *error = g_object_get_data(G_OBJECT(choice), "time-theme-error");
    gboolean saved = g_settings_set_string(settings, "theme", selected);
    if (!saved)
        gtk_combo_box_set_active_id(choice, current);
    gtk_widget_set_visible(error, !saved);
    set_description(GTK_WIDGET(choice), saved ? NULL : _("The setting could not be saved."));
}

static void theme_preference(GtkWidget *body, GSettings *settings)
{
    const gchar *title = _("Theme");
    GtkWidget *caption = label(title, "time-field-label", TRUE);
    GtkWidget *choice = gtk_combo_box_text_new();
    gtk_widget_set_halign(choice, GTK_ALIGN_START);
    gtk_label_set_mnemonic_widget(GTK_LABEL(caption), choice);
    set_name(choice, title);
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(choice), "system", _("System"));
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(choice), "light", _("Light"));
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(choice), "dark", _("Dark"));
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(choice), "contrast", _("High contrast"));
    time_style_add(choice, "time-theme-choice");
    pack(body, caption, FALSE);
    pack(body, choice, FALSE);

    GtkWidget *error = label(_("The setting could not be saved."), "time-error", TRUE);
    conditional(error);
    pack(body, error, FALSE);
    g_object_set_data(G_OBJECT(choice), "time-theme-error", error);
    g_settings_bind(settings, "theme", choice, "active-id", G_SETTINGS_BIND_GET);
    g_signal_connect(choice, "changed", G_CALLBACK(theme_changed), settings);
}

void time_window_show_settings(TimeWindow *window)
{
    if (window->settings_dialog) {
        gtk_window_present(GTK_WINDOW(window->settings_dialog));
        return;
    }
    GtkWidget *focus = gtk_window_get_focus(GTK_WINDOW(window->widget));
    if (focus)
        g_object_ref(focus);
    GtkWidget *dialog = dialog_new(window, _("Settings"), 600);
    window->settings_dialog = dialog;
    GtkWidget *body = dialog_body(dialog, window);
    pack(body, label(_("Settings"), "time-dialog-title", TRUE), FALSE);
    pack(body, label(_("General application preferences"), "time-muted", TRUE), FALSE);
    pack(body, gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), FALSE);
    theme_preference(body, window->applet->settings_global);
    pack(body, gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), FALSE);
    SettingsControls controls = {.window = window};
    preference(body, &controls, FALSE, _("Start at login"),
        _("Timers and alarms will be available after you log in."));
    pack(body, gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), FALSE);
    preference(body, &controls, TRUE, _("Show countdown in the indicator"),
        _("Show the time until the next timer or alarm beside the icon in the system panel."));
    if (!alarm_applet_indicator_supports_label(window->applet)) {
        GtkWidget *note = label(_("This system panel does not support an indicator label."), "time-muted", TRUE);
        gtk_widget_set_margin_start(note, 24);
        pack(body, note, FALSE);
    }
    pack(body, gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), FALSE);
    language_preference(body, &controls);
    GtkWidget *done = gtk_dialog_add_button(GTK_DIALOG(dialog), _("Done"), GTK_RESPONSE_CLOSE);
    time_style_add(done, "time-primary");
    margins(gtk_widget_get_parent(done), 24, 12);
    gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_CLOSE);
    gtk_widget_show_all(dialog);
    gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);
    window->settings_dialog = NULL;
    gtk_widget_grab_focus(focus && gtk_widget_get_toplevel(focus) == window->widget ? focus : window->settings);
    g_clear_object(&focus);
}

static void window_free(gpointer data)
{
    TimeWindow *window = data;
    if (window->message_source)
        g_source_remove(window->message_source);
    if (window->resize_source)
        g_source_remove(window->resize_source);
    if (window->focus_source)
        g_source_remove(window->focus_source);
    if (window->scroll_source)
        g_source_remove(window->scroll_source);
    g_signal_handlers_disconnect_by_data(gtk_settings_get_default(), window);
    for (guint i = 0; i < PAGE_COUNT; i++)
        g_hash_table_unref(window->pages[i].views);
    g_free(window);
}

TimeWindow *time_window_new(AlarmApplet *applet, TimeModel *model)
{
    TimeWindow *window = g_new0(TimeWindow, 1);
    window->applet = applet;
    window->model = model;
    window->widget = gtk_application_window_new(applet->application);
    GtkWindow *main = GTK_WINDOW(window->widget);
    g_object_set_data_full(G_OBJECT(main), "time-window", window, window_free);
    gtk_window_set_title(main, _("Time"));
    gtk_window_set_icon_name(main, APP_ICON);
    gtk_window_set_default_size(main, 1024, 536);
    gtk_widget_set_size_request(window->widget, 480, 360);
    time_style_root(window->widget, "time-window");
    g_signal_connect(main, "delete-event", G_CALLBACK(hide_on_close), window);

    window->header = gtk_header_bar_new();
    time_style_add(window->header, "time-header");
    gtk_header_bar_set_show_close_button(GTK_HEADER_BAR(window->header), TRUE);
    gtk_header_bar_set_has_subtitle(GTK_HEADER_BAR(window->header), FALSE);
    GtkWidget *brand = box(GTK_ORIENTATION_HORIZONTAL, 5);
    pack(brand, label(_("Time"), "time-brand", FALSE), FALSE);
    GtkWidget *dot = box(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_valign(dot, GTK_ALIGN_CENTER);
    time_style_add(dot, "time-dot");
    pack(brand, dot, FALSE);
    gtk_header_bar_pack_start(GTK_HEADER_BAR(window->header), brand);
    window->header_slot = box(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_margin_start(window->header_slot, 12);
    gtk_header_bar_pack_start(GTK_HEADER_BAR(window->header), window->header_slot);
    gtk_header_bar_set_custom_title(GTK_HEADER_BAR(window->header), box(GTK_ORIENTATION_HORIZONTAL, 0));
    window->settings = gtk_button_new();
    time_style_add(window->settings, "time-header-action");
    set_name(window->settings, _("Settings"));
    gtk_widget_set_tooltip_text(window->settings, _("Settings"));
    window->settings_stack = gtk_stack_new();
    gtk_stack_set_hhomogeneous(GTK_STACK(window->settings_stack), FALSE);
    window->settings_word = label(_("Settings"), NULL, FALSE);
    GtkWidget *settings_icon = gtk_icon_theme_has_icon(gtk_icon_theme_get_default(), "preferences-system-symbolic") ?
        gtk_image_new_from_icon_name("preferences-system-symbolic", GTK_ICON_SIZE_MENU) : gtk_label_new("⚙");
    gtk_stack_add_named(GTK_STACK(window->settings_stack), window->settings_word, "label");
    gtk_stack_add_named(GTK_STACK(window->settings_stack), settings_icon, "icon");
    gtk_container_add(GTK_CONTAINER(window->settings), window->settings_stack);
    g_signal_connect(window->settings, "clicked", G_CALLBACK(settings_clicked), window);

    window->about = gtk_button_new();
    time_style_add(window->about, "time-header-action");
    set_name(window->about, _("About"));
    gtk_widget_set_tooltip_text(window->about, _("About"));
    GtkWidget *about_icon = gtk_icon_theme_has_icon(gtk_icon_theme_get_default(), "help-about-symbolic") ?
        gtk_image_new_from_icon_name("help-about-symbolic", GTK_ICON_SIZE_MENU) : gtk_label_new("ⓘ");
    gtk_container_add(GTK_CONTAINER(window->about), about_icon);
    gtk_actionable_set_action_name(GTK_ACTIONABLE(window->about), "app.about");

    GtkWidget *header_actions = box(GTK_ORIENTATION_HORIZONTAL, 4);
    pack(header_actions, window->settings, FALSE);
    pack(header_actions, window->about, FALSE);
    gtk_header_bar_pack_end(GTK_HEADER_BAR(window->header), header_actions);
    gtk_window_set_titlebar(main, window->header);
    gtk_widget_show_all(window->header);

    GtkWidget *root = window->root = box(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(main), root);
    window->lower = box(GTK_ORIENTATION_HORIZONTAL, 0);
    time_style_add(window->lower, "time-navigation-strip");
    margins(window->lower, 16, 5);
    pack(root, window->lower, FALSE);
    conditional(window->lower);
    window->navigation = box(GTK_ORIENTATION_HORIZONTAL, 4);
    pack(window->header_slot, window->navigation, FALSE);
    for (guint i = 0; i < G_N_ELEMENTS(window->nav); i++) {
        window->nav[i] = gtk_toggle_button_new_with_label(_(section_names[i]));
        time_style_add(window->nav[i], "time-nav");
        GtkWidget *text = window->nav_text[i] = gtk_bin_get_child(GTK_BIN(window->nav[i]));
        gtk_label_set_ellipsize(GTK_LABEL(text), PANGO_ELLIPSIZE_END);
        gtk_label_set_line_wrap(GTK_LABEL(text), TRUE);
        gtk_label_set_line_wrap_mode(GTK_LABEL(text), PANGO_WRAP_WORD_CHAR);
        gtk_widget_set_valign(window->nav[i], GTK_ALIGN_CENTER);
        g_signal_connect(window->nav[i], "clicked", G_CALLBACK(nav_clicked), window);
        g_signal_connect(window->nav[i], "key-press-event", G_CALLBACK(group_key), window);
        pack(window->navigation, window->nav[i], TRUE);
    }
    gtk_widget_show_all(window->navigation);

    window->message = label(NULL, "time-error", TRUE);
    pack(root, window->message, FALSE);
    conditional(window->message);
    window->stack = gtk_stack_new();
    /* The active tab sets the stack's minimum width. */
    gtk_stack_set_hhomogeneous(GTK_STACK(window->stack), FALSE);
    pack(root, window->stack, TRUE);
    init_page(window, RUNS, _("No active countdowns"),
        _("Finished timers stay here until you confirm them."));
    init_page(window, SAVED, _("No saved timers. Use the Add timer button to create one."), NULL);
    init_page(window, WATCHES, NULL,
        _("Use the menu on each stopwatch to reset, rename or delete it."));
    init_page(window, ALARMS, _("No alarms. Use the Add alarm button to create one."),
        _("The switch controls the schedule. A one-time alarm turns off after it fires."));

    static const GActionEntry actions[] = {
        {.name = "section-1", .activate = nav_action}, {.name = "section-2", .activate = nav_action},
        {.name = "section-3", .activate = nav_action}, {.name = "create", .activate = create_action}
    };
    g_action_map_add_action_entries(G_ACTION_MAP(main), actions, G_N_ELEMENTS(actions), window);
    gtk_application_set_accels_for_action(applet->application, "win.section-1", (const gchar *[]){"<Control>1", NULL});
    gtk_application_set_accels_for_action(applet->application, "win.section-2", (const gchar *[]){"<Control>2", NULL});
    gtk_application_set_accels_for_action(applet->application, "win.section-3", (const gchar *[]){"<Control>3", NULL});
    gtk_application_set_accels_for_action(applet->application, "win.create", (const gchar *[]){"<Control>n", NULL});

    gtk_widget_show_all(root);
    window->syncing = TRUE;
    show_page(window, RUNS);
    time_window_refresh(window);
    apply_size(window, 1024);
    g_signal_connect(window->root, "size-allocate", G_CALLBACK(body_allocated), window);
    g_signal_connect(window->header, "size-allocate", G_CALLBACK(navigation_allocated), window);
    g_signal_connect(window->navigation, "size-allocate", G_CALLBACK(navigation_allocated), window);
    g_signal_connect(main, "configure-event", G_CALLBACK(size_changed), window);
    g_signal_connect_after(main, "set-focus", G_CALLBACK(focus_changed), window);
    g_signal_connect(gtk_settings_get_default(), "notify::gtk-font-name", G_CALLBACK(font_changed), window);
    g_signal_connect(gtk_settings_get_default(), "notify::gtk-enable-animations",
                     G_CALLBACK(signal_motion_changed), window);
    gtk_window_set_focus(main, window->nav[TIME_TIMER]);
    return window;
}

GtkWindow *time_window_widget(TimeWindow *window)
{
    return GTK_WINDOW(window->widget);
}

void time_window_show(TimeWindow *window)
{
    time_window_refresh(window);
    gtk_window_present(GTK_WINDOW(window->widget));
}

void time_window_open_event(TimeWindow *window, TimeKind kind, guint id)
{
    Page page = kind == TIME_ALARM ? ALARMS : RUNS;
    window->syncing = TRUE;
    show_page(window, page);
    time_window_show(window);
    if (id != G_MAXUINT)
        focus_view(window, page, id, TRUE);
    else if (page == RUNS) {
        g_clear_handle_id(&window->focus_source, g_source_remove);
        gtk_widget_grab_focus(window->nav[TIME_TIMER]);
        GtkAdjustment *adjustment = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(window->pages[RUNS].scroll));
        gtk_adjustment_set_value(adjustment, gtk_adjustment_get_lower(adjustment));
    }
}
