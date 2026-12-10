// SPDX-License-Identifier: GPL-2.0-or-later
#include <string.h>
#include <glib/gi18n.h>

#include "time-style.h"
#include "util.h"

typedef enum {
    TIME_PALETTE_LIGHT,
    TIME_PALETTE_DARK,
    TIME_PALETTE_CONTRAST,
} TimePalette;

typedef struct {
    const gchar *role;
    const gchar *colors[3];
} TimeColor;

static const TimeColor colors[] = {
    /* Colors from docs/design-system/tokens.json, in light, dark, and contrast order. */
    { "canvas",         { "#F4F6F6",   "#1C2026",   "#000000"   } },
    { "surface",        { "#FFFFFF",   "#252A32",   "#000000"   } },
    { "subtle",         { "#EBEDF0",   "#313843",   "#171717"   } },
    { "line",           { "#DFE2E6",   "#434C59",   "#FFFFFF"   } },
    { "control",        { "#78828F",   "#818E9F",   "#FFFFFF"   } },
    { "text",           { "#212831",   "#F1F3F6",   "#FFFFFF"   } },
    { "muted",          { "#606977",   "#B5BDCA",   "#E6E6E6"   } },
    { "accent",         { "#315DD8",   "#9CB6FF",   "#C0D3FF"   } },
    { "accentHover",    { "#254EC2",   "#B3C7FF",   "#DFE8FF"   } },
    { "accentPressed",  { "#1D409F",   "#88A5F7",   "#AAC4FF"   } },
    { "onAccent",       { "#FFFFFF",   "#151D32",   "#000000"   } },
    { "success",        { "#216E50",   "#88DBAE",   "#98E5B7"   } },
    { "successHover",   { "#267758",   "#A3E8C1",   "#BDFFD7"   } },
    { "successPressed", { "#18583F",   "#69C995",   "#7DD7A1"   } },
    { "onSuccess",      { "#FFFFFF",   "#10261D",   "#000000"   } },
    { "createBg",       { "#E9EEFC",   "#303B54",   "#1B2132"   } },
    { "createHover",    { "#F3F6FE",   "#374561",   "#2C354A"   } },
    { "createPressed",  { "#DCE6FA",   "#2A344B",   "#111624"   } },
    { "createBorder",   { "#7181A4",   "#8194B9",   "#C0D3FF"   } },
    { "entryHighlight", { "#E3EBFF",   "#354465",   "#334368"   } },
    { "danger",         { "#B33333",   "#FFABAB",   "#FFBFBF"   } },
    { "dangerHover",    { "#962828",   "#FFC1C1",   "#FFDEDE"   } },
    { "dangerPressed",  { "#7F2121",   "#F79595",   "#FFA5A5"   } },
    { "onDanger",       { "#FFFFFF",   "#3A1414",   "#000000"   } },
    { "signalBg",       { "#FFF2E8",   "#382A22",   "#25190D"   } },
    { "signal",         { "#93491F",   "#FFBA88",   "#FFD2A0"   } },
    { "focus",          { "#315DD8",   "#ABC0FF",   "#FFFF72"   } },
    { "hover",          { "#E4E8ED",   "#3D4654",   "#262626"   } },
    { "pressed",        { "#D8DEE6",   "#495465",   "#363636"   } },
    { "disabledBg",     { "#EBEDF0",   "#313843",   "#171717"   } },
    { "disabledText",   { "#606977",   "#A1AAB8",   "#C2C2C2"   } },
    { "overlay",        { "#21283166", "#00000099", "#000000BB" } },
    { "shadow",         { "#21283126", "#00000066", "#00000000" } },
};

static GtkCssProvider *provider;
static GtkSettings *gtk_settings;
static GSettings *interface_settings;
static GSettings *accessibility_settings;
static gchar *component_css;
static gint applied_palette = -1;

static gboolean switch_released(GtkWidget *area, GdkEventButton *event, GtkWidget *toggle)
{
    if(event->button != GDK_BUTTON_PRIMARY || gtk_get_event_widget((GdkEvent *)event) != area ||
       event->x < 0 || event->x >= gtk_widget_get_allocated_width(area) ||
       event->y < 0 || event->y >= gtk_widget_get_allocated_height(area))
        return GDK_EVENT_PROPAGATE;

    gtk_widget_grab_focus(toggle);
    gtk_switch_set_active(GTK_SWITCH(toggle), !gtk_switch_get_active(GTK_SWITCH(toggle)));
    return GDK_EVENT_STOP;
}

static gboolean draw_switch_focus(GtkWidget *frame, cairo_t *cr, GtkWidget *toggle)
{
    gint x, y;
    if(!gtk_widget_has_visible_focus(toggle) || !gtk_widget_translate_coordinates(toggle, frame, 0, 0, &x, &y))
        return GDK_EVENT_PROPAGATE;

    GtkStyleContext *context = gtk_widget_get_style_context(frame);
    gtk_style_context_save(context);
    gtk_style_context_add_class(context, "time-switch-focus");
    gtk_render_focus(context, cr, x, y, gtk_widget_get_allocated_width(toggle), gtk_widget_get_allocated_height(toggle));
    gtk_style_context_restore(context);
    return GDK_EVENT_PROPAGATE;
}

static void redraw_switch(GtkWidget *widget G_GNUC_UNUSED, GtkStateFlags previous G_GNUC_UNUSED, GtkWidget *frame)
{
    gtk_widget_queue_draw(frame);
}

GtkWidget *time_style_switch_target(GtkWidget *toggle)
{
    gtk_widget_set_valign(toggle, GTK_ALIGN_CENTER);
    GtkWidget *area = gtk_event_box_new();
    gtk_event_box_set_visible_window(GTK_EVENT_BOX(area), FALSE);
    gtk_widget_set_size_request(area, 36, 36);
    gtk_widget_set_valign(area, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_start(area, 6);
    gtk_widget_set_margin_end(area, 6);
    gtk_widget_add_events(area, GDK_BUTTON_RELEASE_MASK);
    g_signal_connect(area, "button-release-event", G_CALLBACK(switch_released), toggle);
    gtk_container_add(GTK_CONTAINER(area), toggle);

    GtkWidget *frame = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_box_pack_start(GTK_BOX(frame), area, FALSE, FALSE, 0);
    g_signal_connect_after(frame, "draw", G_CALLBACK(draw_switch_focus), toggle);
    g_signal_connect_object(toggle, "state-flags-changed", G_CALLBACK(redraw_switch), frame, 0);
    return frame;
}

static GSettings *desktop_setting(const gchar *schema_id, const gchar *key)
{
    GSettingsSchemaSource *source = g_settings_schema_source_get_default();
    if(!source)
        return NULL;

    g_autoptr(GSettingsSchema) schema = g_settings_schema_source_lookup(source, schema_id, TRUE);
    if(!schema || !g_settings_schema_has_key(schema, key))
        return NULL;

    return g_settings_new_full(schema, NULL, NULL);
}

static gboolean native_theme_is_dark(void)
{
    g_autoptr(GtkStyleContext) context = gtk_style_context_new();
    gtk_style_context_set_screen(context, gdk_screen_get_default());

    GtkWidgetPath *path = gtk_widget_path_new();
    gint position = gtk_widget_path_append_type(path, GTK_TYPE_WINDOW);
    gtk_widget_path_iter_set_object_name(path, position, "window");
    gtk_style_context_set_path(context, path);
    gtk_widget_path_unref(path);

    GdkRGBA background;
    if(!gtk_style_context_lookup_color(context, "theme_bg_color", &background)) {
        GdkRGBA *color = NULL;
        gtk_style_context_get(context, GTK_STATE_FLAG_NORMAL, "background-color", &color, NULL);
        if(!color)
            return FALSE;
        background = *color;
        gdk_rgba_free(color);
    }

    return background.alpha >= 0.5 &&
           0.2126 * background.red + 0.7152 * background.green + 0.0722 * background.blue < 0.5;
}

static TimePalette system_palette(void)
{
    g_autofree gchar *name = NULL;
    gboolean prefer_dark = FALSE;
    g_object_get(gtk_settings,
                 "gtk-theme-name", &name,
                 "gtk-application-prefer-dark-theme", &prefer_dark,
                 NULL);

    const gchar *override = g_getenv("GTK_THEME");
    g_autofree gchar *lower = g_ascii_strdown(override && *override ? override : (name ? name : ""), -1);
    if(strstr(lower, "highcontrast") || strstr(lower, "high-contrast") ||
       (accessibility_settings && g_settings_get_boolean(accessibility_settings, "high-contrast")))
        return TIME_PALETTE_CONTRAST;

    if(strstr(lower, "dark") || g_str_has_suffix(lower, "-black"))
        return TIME_PALETTE_DARK;

    if(g_str_has_suffix(lower, ":light") || g_str_has_suffix(lower, "-light"))
        return TIME_PALETTE_LIGHT;

    if(interface_settings && (!override || !*override)) {
        g_autofree gchar *scheme = g_settings_get_string(interface_settings, "color-scheme");
        if(g_str_equal(scheme, "prefer-dark"))
            return TIME_PALETTE_DARK;
        if(g_str_equal(scheme, "prefer-light"))
            return TIME_PALETTE_LIGHT;
    }

    return prefer_dark || native_theme_is_dark() ? TIME_PALETTE_DARK : TIME_PALETTE_LIGHT;
}

static TimePalette preferred_palette(GSettings *settings)
{
    g_autofree gchar *theme = g_settings_get_string(settings, "theme");
    if(g_str_equal(theme, "light"))
        return TIME_PALETTE_LIGHT;
    if(g_str_equal(theme, "dark"))
        return TIME_PALETTE_DARK;
    if(g_str_equal(theme, "contrast"))
        return TIME_PALETTE_CONTRAST;
    return system_palette();
}

static void apply_palette(GSettings *settings)
{
    TimePalette palette = preferred_palette(settings);
    if(applied_palette == (gint)palette)
        return;

    GString *css = g_string_new(NULL);
    for(guint i = 0; i < G_N_ELEMENTS(colors); i++) {
        const gchar *color = colors[i].colors[palette];
        if(strlen(color) == 9) {
            /* Convert the #RRGGBBAA token to rgba() for GTK 3. */
            guint32 rgba = (guint32)g_ascii_strtoull(color + 1, NULL, 16);
            gchar opacity[G_ASCII_DTOSTR_BUF_SIZE];
            g_ascii_dtostr(opacity, sizeof(opacity), (rgba & 0xff) / 255.0);
            g_string_append_printf(css, "@define-color time_%s rgba(%u, %u, %u, %s);\n",
                                   colors[i].role, rgba >> 24, (rgba >> 16) & 0xff, (rgba >> 8) & 0xff, opacity);
        } else {
            g_string_append_printf(css, "@define-color time_%s %s;\n", colors[i].role, color);
        }
    }
    g_string_append(css, component_css);

    if(palette == TIME_PALETTE_CONTRAST) {
        g_string_append(css,
            ".time-ui button:not(.titlebutton):focus, .time-ui entry:focus, "
            ".time-ui .time-header button.titlebutton:focus, "
            ".time-ui .time-switch-focus, .time-ui checkbutton:focus, .time-ui radiobutton:focus "
            "{ outline-width: 3px; }\n");
    }

    g_autoptr(GError) error = NULL;
    if(gtk_css_provider_load_from_data(provider, css->str, css->len, &error))
        applied_palette = palette;
    else
        g_warning(_("Could not apply the Alarm Clock theme: %s"), error->message);
    g_string_free(css, TRUE);
}

static void gtk_theme_changed(GtkSettings *source G_GNUC_UNUSED, GParamSpec *property G_GNUC_UNUSED,
                              GSettings *settings)
{
    apply_palette(settings);
}

static void settings_theme_changed(GSettings *source G_GNUC_UNUSED, gchar *key G_GNUC_UNUSED,
                                   GSettings *settings)
{
    apply_palette(settings);
}

void time_style_init(GSettings *settings)
{
    if(provider)
        return;

    g_autofree gchar *path = alarm_applet_get_data_path("time-style.css");
    g_autoptr(GError) error = NULL;
    if(!path || !g_file_get_contents(path, &component_css, NULL, &error)) {
        g_warning(_("Could not load the Alarm Clock theme: %s"),
                  error ? error->message : "time-style.css");
        return;
    }

    gtk_settings = gtk_settings_get_default();
    interface_settings = desktop_setting("org.gnome.desktop.interface", "color-scheme");
    accessibility_settings = desktop_setting("org.gnome.desktop.a11y.interface", "high-contrast");
    provider = gtk_css_provider_new();
    apply_palette(settings);
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(provider),
                                              GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);

    g_signal_connect(settings, "changed::theme", G_CALLBACK(settings_theme_changed), settings);
    g_signal_connect_object(gtk_settings, "notify::gtk-theme-name", G_CALLBACK(gtk_theme_changed), settings, 0);
    g_signal_connect_object(gtk_settings, "notify::gtk-application-prefer-dark-theme",
                            G_CALLBACK(gtk_theme_changed), settings, 0);
    if(interface_settings)
        g_signal_connect_object(interface_settings, "changed::color-scheme",
                                G_CALLBACK(settings_theme_changed), settings, 0);
    if(accessibility_settings)
        g_signal_connect_object(accessibility_settings, "changed::high-contrast",
                                G_CALLBACK(settings_theme_changed), settings, 0);
}

void time_style_set(GtkWidget *widget, const gchar *css_class, gboolean enabled)
{
    GtkStyleContext *context = gtk_widget_get_style_context(widget);
    if(enabled)
        gtk_style_context_add_class(context, css_class);
    else
        gtk_style_context_remove_class(context, css_class);
}

void time_style_add(GtkWidget *widget, const gchar *css_class)
{
    time_style_set(widget, css_class, TRUE);
}

void time_style_root(GtkWidget *widget, const gchar *css_class)
{
    time_style_add(widget, "time-ui");
    time_style_add(widget, css_class);
}
