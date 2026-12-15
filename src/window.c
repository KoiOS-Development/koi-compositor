/* The settings window. Every change is saved and applied right away
 * (batched: a dragged slider reloads picom once it rests).
 *
 *   window.koi-compositor (the window manager's own title bar: no
 *   GtkHeaderBar, so it looks like every other Xfce settings dialog)
 *     infobar.error (when picom fails)
 *     scrolled > box.content
 *       list.card: "Compositor" row with the switch (on = running + starts
 *         with the session) and the status line under it
 *       sections: label.heading, list.card of rows (title, hint, control)
 *         Shadows, Blur, Transparency, Fading, Apps, Advanced
 *
 * Only GTK's standard colours and Nami's .card in the CSS, so it looks
 * right under any theme.
 *
 * Controls edit the settings in place: each one holds a pointer to the
 * field it changes (`field` object data). */
#define WNCK_I_KNOW_THIS_IS_UNSTABLE
#include <gtk/gtk.h>
#include <libwnck/libwnck.h>
#include "koi-compositor.h"

static const gchar *CSS =
    ".koi-compositor .heading {"
    "    font-weight: 600;"
    "    margin: 6px 2px 0 2px;"
    "}"
    ".koi-compositor list.card {"
    "    padding: 0;"
    "}"
    ".koi-compositor list.card > row {"
    "    padding: 10px 14px;"
    "    background: none;"
    "}"
    ".koi-compositor list.card > row:not(:last-child) {"
    "    border-bottom: 1px solid alpha(@theme_fg_color, 0.08);"
    "}"
    ".koi-compositor .hint {"
    "    opacity: 0.6;"
    "    font-size: 0.9em;"
    "}"
    ".koi-compositor scale {"
    "    min-width: 220px;"
    "}"
    ".koi-compositor .master-title {"
    "    font-weight: 600;"
    "}";

typedef struct {
    GtkWidget *window;
    Settings *settings;
    WnckHandle *wnck;
    gboolean loading;
    gboolean starting;
    guint apply_timer;
    guint status_timer;

    GtkWidget *content;
    GtkWidget *master;
    GtkWidget *status;
    GtkWidget *error_bar;
    GtkWidget *error_label;
    GtkWidget *apps_list;
    /* Rows to grey out when their section is off. */
    GPtrArray *shadow_rows;
    GPtrArray *blur_rows;
    GPtrArray *fade_rows;
} Win;

static void update_status (Win *w);

/* ---- state ---- */

static void
show_error (Win *w, const gchar *message)
{
    gtk_label_set_text (GTK_LABEL (w->error_label), message);
    gtk_widget_show (w->error_bar);
}

static void
set_rows_sensitive (GPtrArray *rows, gboolean on)
{
    for (guint i = 0; i < rows->len; i++)
        gtk_widget_set_sensitive (g_ptr_array_index (rows, i), on);
}

static void
update_sensitive (Win *w)
{
    set_rows_sensitive (w->shadow_rows, w->settings->shadows);
    set_rows_sensitive (w->blur_rows, w->settings->blur);
    set_rows_sensitive (w->fade_rows, w->settings->fading);
}

static void
set_master (Win *w, gboolean on)
{
    w->loading = TRUE;
    gtk_switch_set_active (GTK_SWITCH (w->master), on);
    w->loading = FALSE;
}

static void
update_status (Win *w)
{
    gint pid = running_pid ();
    if (pid > 0) {
        gchar *text = g_strdup_printf ("Running with %s · picom",
            g_strcmp0 (w->settings->backend, "glx") == 0 ? "OpenGL" : "XRender");
        gtk_label_set_text (GTK_LABEL (w->status), text);
        g_free (text);
    } else if (gdk_screen_is_composited (gdk_screen_get_default ())) {
        gtk_label_set_text (GTK_LABEL (w->status),
            "Off · another compositor is running; turning this on replaces it");
    } else {
        gtk_label_set_text (GTK_LABEL (w->status),
            "Off · windows have no shadows, blur or transparency");
    }
    if (!w->loading && gtk_switch_get_active (GTK_SWITCH (w->master)) != (pid > 0)
        && w->apply_timer == 0 && !w->starting)
        set_master (w, pid > 0 || is_enabled ());
}

/* picom started or stopped from elsewhere (the CLI). */
static gboolean
status_tick (gpointer data)
{
    update_status (data);
    return G_SOURCE_CONTINUE;
}

static void
toggle_master (GObject *sw, GParamSpec *pspec, Win *w)
{
    if (w->loading)
        return;
    gboolean on = gtk_switch_get_active (GTK_SWITCH (w->master));
    GError *error = NULL;
    gboolean ok = set_enabled (on, &error);
    if (ok && on) {
        w->starting = TRUE;
        ok = settings_save (w->settings, &error) && start_or_reload (w->settings, &error);
        w->starting = FALSE;
        if (ok)
            gtk_widget_hide (w->error_bar);
    } else if (ok) {
        stop_picom ();
    }
    if (!ok) {
        show_error (w, error->message);
        g_error_free (error);
        set_master (w, FALSE);
        set_enabled (FALSE, NULL);
    }
    update_status (w);
}

static gboolean
apply_now (gpointer data)
{
    Win *w = data;
    w->apply_timer = 0;
    GError *error = NULL;
    if (settings_save (w->settings, &error) && write_config (w->settings, &error)
        && (running_pid () <= 0 || start_or_reload (w->settings, &error))) {
        gtk_widget_hide (w->error_bar);
    } else {
        show_error (w, error->message);
        g_error_free (error);
    }
    update_status (w);
    return G_SOURCE_REMOVE;
}

/* Something changed: save and apply once things rest. */
static void
changed (Win *w)
{
    if (w->loading)
        return;
    if (w->apply_timer != 0)
        g_source_remove (w->apply_timer);
    w->apply_timer = g_timeout_add (250, apply_now, w);
}

/* ---- controls ---- */

static void
switch_toggled (GObject *sw, GParamSpec *pspec, Win *w)
{
    gboolean *field = g_object_get_data (sw, "field");
    *field = gtk_switch_get_active (GTK_SWITCH (sw));
    update_sensitive (w);
    changed (w);
}

static GtkWidget *
switch_for (Win *w, gboolean *field)
{
    GtkWidget *sw = gtk_switch_new ();
    gtk_switch_set_active (GTK_SWITCH (sw), *field);
    g_object_set_data (G_OBJECT (sw), "field", field);
    g_signal_connect (sw, "notify::active", G_CALLBACK (switch_toggled), w);
    return sw;
}

static gchar *
scale_format (GtkScale *scale, gdouble value, gpointer unused)
{
    return g_strdup_printf ("%d%s", (gint) value,
                            (const gchar *) g_object_get_data (G_OBJECT (scale), "unit"));
}

static void
scale_moved (GtkRange *scale, Win *w)
{
    gint *field = g_object_get_data (G_OBJECT (scale), "field");
    *field = (gint) gtk_range_get_value (scale);
    changed (w);
}

/* `unit` must be a static string. */
static GtkWidget *
scale_for (Win *w, gint *field, gint min, gint max, const gchar *unit)
{
    GtkWidget *scale = gtk_scale_new_with_range (GTK_ORIENTATION_HORIZONTAL, min, max, 1);
    gtk_scale_set_digits (GTK_SCALE (scale), 0);
    gtk_scale_set_value_pos (GTK_SCALE (scale), GTK_POS_RIGHT);
    gtk_range_set_value (GTK_RANGE (scale), *field);
    g_object_set_data (G_OBJECT (scale), "field", field);
    g_object_set_data (G_OBJECT (scale), "unit", (gpointer) unit);
    g_signal_connect (scale, "format-value", G_CALLBACK (scale_format), NULL);
    g_signal_connect (scale, "value-changed", G_CALLBACK (scale_moved), w);
    return scale;
}

static void
choice_toggled (GtkToggleButton *b, Win *w)
{
    if (!gtk_toggle_button_get_active (b))
        return;
    gchar **field = g_object_get_data (G_OBJECT (b), "field");
    g_free (*field);
    *field = g_strdup (g_object_get_data (G_OBJECT (b), "value"));
    changed (w);
}

/* Linked toggle buttons, one active. `values` and `labels` are static,
 * NULL-terminated. */
static GtkWidget *
choices (Win *w, const gchar *const *values, const gchar *const *labels, gchar **field)
{
    GtkWidget *box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_style_context_add_class (gtk_widget_get_style_context (box), "linked");
    GtkWidget *group = NULL;
    for (gint i = 0; values[i] != NULL; i++) {
        GtkWidget *b = gtk_radio_button_new_with_label_from_widget (
            group != NULL ? GTK_RADIO_BUTTON (group) : NULL, labels[i]);
        gtk_toggle_button_set_mode (GTK_TOGGLE_BUTTON (b), FALSE);
        gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (b), g_strcmp0 (values[i], *field) == 0);
        g_object_set_data (G_OBJECT (b), "field", field);
        g_object_set_data (G_OBJECT (b), "value", (gpointer) values[i]);
        g_signal_connect (b, "toggled", G_CALLBACK (choice_toggled), w);
        group = b;
        gtk_box_pack_start (GTK_BOX (box), b, FALSE, FALSE, 0);
    }
    return box;
}

/* ---- sections ---- */

static GtkWidget *
card (void)
{
    GtkWidget *list = gtk_list_box_new ();
    gtk_list_box_set_selection_mode (GTK_LIST_BOX (list), GTK_SELECTION_NONE);
    gtk_style_context_add_class (gtk_widget_get_style_context (list), "card");
    return list;
}

static GtkWidget *
heading (const gchar *title)
{
    GtkWidget *label = gtk_label_new (title);
    gtk_label_set_xalign (GTK_LABEL (label), 0);
    gtk_style_context_add_class (gtk_widget_get_style_context (label), "heading");
    return label;
}

static GtkWidget *
section (Win *w, const gchar *title)
{
    gtk_box_pack_start (GTK_BOX (w->content), heading (title), FALSE, FALSE, 0);
    GtkWidget *list = card ();
    gtk_box_pack_start (GTK_BOX (w->content), list, FALSE, FALSE, 0);
    return list;
}

static GtkWidget *
row (GtkWidget *list, const gchar *title, const gchar *hint, GtkWidget *control)
{
    GtkWidget *box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 16);
    GtkWidget *text = gtk_box_new (GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_valign (text, GTK_ALIGN_CENTER);
    GtkWidget *label = gtk_label_new (title);
    gtk_label_set_xalign (GTK_LABEL (label), 0);
    gtk_box_pack_start (GTK_BOX (text), label, FALSE, FALSE, 0);
    if (hint != NULL) {
        GtkWidget *h = gtk_label_new (hint);
        gtk_label_set_xalign (GTK_LABEL (h), 0);
        gtk_label_set_line_wrap (GTK_LABEL (h), TRUE);
        gtk_label_set_max_width_chars (GTK_LABEL (h), 40);
        gtk_style_context_add_class (gtk_widget_get_style_context (h), "hint");
        gtk_box_pack_start (GTK_BOX (text), h, FALSE, FALSE, 0);
    }
    gtk_box_pack_start (GTK_BOX (box), text, TRUE, TRUE, 0);
    gtk_widget_set_valign (control, GTK_ALIGN_CENTER);
    gtk_box_pack_end (GTK_BOX (box), control, FALSE, FALSE, 0);
    GtkWidget *r = gtk_list_box_row_new ();
    gtk_list_box_row_set_activatable (GTK_LIST_BOX_ROW (r), FALSE);
    gtk_container_add (GTK_CONTAINER (r), box);
    gtk_container_add (GTK_CONTAINER (list), r);
    return r;
}

/* The on/off row: title, status line, switch. */
static void
build_master (Win *w)
{
    GtkWidget *list = card ();
    gtk_box_pack_start (GTK_BOX (w->content), list, FALSE, FALSE, 0);

    GtkWidget *box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 16);
    GtkWidget *text = gtk_box_new (GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_valign (text, GTK_ALIGN_CENTER);
    GtkWidget *title = gtk_label_new ("Compositor");
    gtk_label_set_xalign (GTK_LABEL (title), 0);
    gtk_style_context_add_class (gtk_widget_get_style_context (title), "master-title");
    gtk_box_pack_start (GTK_BOX (text), title, FALSE, FALSE, 0);
    w->status = gtk_label_new ("");
    gtk_label_set_xalign (GTK_LABEL (w->status), 0);
    gtk_label_set_line_wrap (GTK_LABEL (w->status), TRUE);
    gtk_style_context_add_class (gtk_widget_get_style_context (w->status), "hint");
    gtk_box_pack_start (GTK_BOX (text), w->status, FALSE, FALSE, 0);
    gtk_box_pack_start (GTK_BOX (box), text, TRUE, TRUE, 0);
    w->master = gtk_switch_new ();
    gtk_widget_set_valign (w->master, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text (w->master, "Run the compositor now and with every session");
    gtk_box_pack_end (GTK_BOX (box), w->master, FALSE, FALSE, 0);
    GtkWidget *r = gtk_list_box_row_new ();
    gtk_list_box_row_set_activatable (GTK_LIST_BOX_ROW (r), FALSE);
    gtk_container_add (GTK_CONTAINER (r), box);
    gtk_container_add (GTK_CONTAINER (list), r);
}

static void
build_shadows (Win *w)
{
    Settings *s = w->settings;
    GtkWidget *list = section (w, "Shadows");
    row (list, "Window shadows", "A soft shadow under windows, menus and notifications",
         switch_for (w, &s->shadows));
    g_ptr_array_add (w->shadow_rows, row (list, "Size", NULL,
        scale_for (w, &s->shadow_radius, 2, 48, " px")));
    g_ptr_array_add (w->shadow_rows, row (list, "Darkness", NULL,
        scale_for (w, &s->shadow_opacity, 5, 80, "%")));
    g_ptr_array_add (w->shadow_rows, row (list, "Drop", "How far the shadow falls below the window",
        scale_for (w, &s->shadow_offset_y, 0, 24, " px")));
    g_ptr_array_add (w->shadow_rows, row (list, "Menus and tooltips", NULL,
        switch_for (w, &s->menu_shadows)));
}

static void
build_blur (Win *w)
{
    Settings *s = w->settings;
    GtkWidget *list = section (w, "Blur");
    row (list, "Blur behind translucent windows", "Only shows where a window lets the background through",
         switch_for (w, &s->blur));
    g_ptr_array_add (w->blur_rows, row (list, "Strength", NULL,
        scale_for (w, &s->blur_strength, 1, 10, "")));
    g_ptr_array_add (w->blur_rows, row (list, "Panels", NULL, switch_for (w, &s->blur_panel)));
    g_ptr_array_add (w->blur_rows, row (list, "Menus and tooltips", NULL, switch_for (w, &s->blur_menus)));
    g_ptr_array_add (w->blur_rows, row (list, "Notifications", NULL,
        switch_for (w, &s->blur_notifications)));
    g_ptr_array_add (w->blur_rows, row (list, "App windows", "Terminals and Qt apps with see-through backgrounds",
        switch_for (w, &s->blur_windows)));
    g_ptr_array_add (w->blur_rows, row (list, "Launcher", "Frosted glass behind the Koi launcher",
        switch_for (w, &s->blur_koi)));
}

static void
build_transparency (Win *w)
{
    Settings *s = w->settings;
    GtkWidget *list = section (w, "Transparency");
    row (list, "Inactive windows", "Windows you're not using",
         scale_for (w, &s->inactive_opacity, 50, 100, "%"));
    row (list, "Dim inactive windows", NULL, scale_for (w, &s->inactive_dim, 0, 50, "%"));
    row (list, "Menus", NULL, scale_for (w, &s->menu_opacity, 50, 100, "%"));
}

static void
build_fading (Win *w)
{
    static const gchar *const values[] = { "fast", "normal", "slow", NULL };
    static const gchar *const labels[] = { "Fast", "Normal", "Slow", NULL };
    GtkWidget *list = section (w, "Fading");
    row (list, "Fade windows in and out", NULL, switch_for (w, &w->settings->fading));
    g_ptr_array_add (w->fade_rows, row (list, "Speed", NULL,
        choices (w, values, labels, &w->settings->fade_speed)));
}

static void
build_advanced (Win *w)
{
    static const gchar *const values[] = { "glx", "xrender", NULL };
    static const gchar *const labels[] = { "OpenGL", "XRender", NULL };
    GtkWidget *list = section (w, "Advanced");
    row (list, "Renderer", "OpenGL is faster and blurs better; XRender works everywhere",
         choices (w, values, labels, &w->settings->backend));
    row (list, "VSync", "Stops tearing; turn off if windows lag", switch_for (w, &w->settings->vsync));
}

/* ---- apps ---- */

static void
app_check_toggled (GtkToggleButton *b, Win *w)
{
    gboolean *field = g_object_get_data (G_OBJECT (b), "field");
    *field = gtk_toggle_button_get_active (b);
    changed (w);
}

static GtkWidget *
app_check (Win *w, const gchar *label, gboolean *field)
{
    GtkWidget *b = gtk_check_button_new_with_label (label);
    gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (b), *field);
    g_object_set_data (G_OBJECT (b), "field", field);
    g_signal_connect (b, "toggled", G_CALLBACK (app_check_toggled), w);
    return b;
}

static void
app_remove (GtkButton *button, Win *w)
{
    AppRule *rule = g_object_get_data (G_OBJECT (button), "rule");
    GtkWidget *r = g_object_get_data (G_OBJECT (button), "row");
    /* The row's controls point into the rule: drop them first. */
    gtk_widget_destroy (r);
    settings_remove_app (w->settings, rule);
    changed (w);
}

static void
add_app_row (Win *w, AppRule *rule)
{
    GtkWidget *controls = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *opacity = scale_for (w, &rule->opacity, 30, 100, "%");
    gtk_style_context_add_class (gtk_widget_get_style_context (opacity), "app-opacity");
    gtk_widget_set_size_request (opacity, 150, -1);
    gtk_widget_set_tooltip_text (opacity, "Transparency");
    gtk_box_pack_start (GTK_BOX (controls), opacity, FALSE, FALSE, 0);
    gtk_box_pack_start (GTK_BOX (controls), app_check (w, "Shadow", &rule->shadow), FALSE, FALSE, 0);
    gtk_box_pack_start (GTK_BOX (controls), app_check (w, "Blur", &rule->blur), FALSE, FALSE, 0);
    GtkWidget *remove = gtk_button_new_from_icon_name ("edit-delete-symbolic", GTK_ICON_SIZE_BUTTON);
    gtk_button_set_relief (GTK_BUTTON (remove), GTK_RELIEF_NONE);
    gtk_widget_set_tooltip_text (remove, "Remove");
    gtk_box_pack_start (GTK_BOX (controls), remove, FALSE, FALSE, 0);

    GtkWidget *r = row (w->apps_list, rule->window_class, NULL, controls);
    g_object_set_data (G_OBJECT (remove), "rule", rule);
    g_object_set_data (G_OBJECT (remove), "row", r);
    g_signal_connect (remove, "clicked", G_CALLBACK (app_remove), w);
    gtk_widget_show_all (r);
}

static void
add_app (Win *w, const gchar *window_class)
{
    AppRule *rule = app_rule_new (window_class);
    rule->opacity = 95;
    g_ptr_array_add (w->settings->apps, rule);
    add_app_row (w, rule);
    changed (w);
}

static void
add_window_clicked (GtkButton *item, Win *w)
{
    add_app (w, g_object_get_data (G_OBJECT (item), "class"));
}

static void
add_entry_activated (GtkEntry *entry, Win *w)
{
    gchar *cls = g_strstrip (g_strdup (gtk_entry_get_text (entry)));
    if (*cls != '\0' && settings_find_app (w->settings, cls) == NULL) {
        add_app (w, cls);
        gtk_popover_popdown (GTK_POPOVER (g_object_get_data (G_OBJECT (entry), "popover")));
    }
    g_free (cls);
}

/* Open windows' classes, plus an entry for any class. */
static void
fill_add_popover (Win *w, GtkWidget *pop)
{
    GtkWidget *old = gtk_bin_get_child (GTK_BIN (pop));
    if (old != NULL)
        gtk_widget_destroy (old);
    GtkWidget *box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 2);
    g_object_set (box, "margin", 6, NULL);
    GtkWidget *title = gtk_label_new ("Open windows");
    gtk_label_set_xalign (GTK_LABEL (title), 0);
    gtk_style_context_add_class (gtk_widget_get_style_context (title), "hint");
    g_object_set (title, "margin", 4, NULL);
    gtk_box_pack_start (GTK_BOX (box), title, FALSE, FALSE, 0);

    GHashTable *seen = g_hash_table_new (g_str_hash, g_str_equal);
    WnckScreen *screen = wnck_handle_get_default_screen (w->wnck);
    if (screen != NULL) {
        wnck_screen_force_update (screen);
        for (GList *l = wnck_screen_get_windows (screen); l != NULL; l = l->next) {
            WnckWindow *win = l->data;
            if (wnck_window_is_skip_tasklist (win))
                continue;
            const gchar *cls = wnck_window_get_class_group_name (win);
            if (cls == NULL || *cls == '\0' || g_hash_table_contains (seen, cls)
                || settings_find_app (w->settings, cls) != NULL)
                continue;
            g_hash_table_add (seen, (gpointer) cls);
            GtkWidget *item = gtk_model_button_new ();
            gchar *text = g_strdup_printf ("%s  —  %s", cls, wnck_window_get_name (win));
            g_object_set (item, "text", text, NULL);
            g_free (text);
            g_object_set_data_full (G_OBJECT (item), "class", g_strdup (cls), g_free);
            g_signal_connect (item, "clicked", G_CALLBACK (add_window_clicked), w);
            gtk_box_pack_start (GTK_BOX (box), item, FALSE, FALSE, 0);
        }
    }
    if (g_hash_table_size (seen) == 0) {
        GtkWidget *none = gtk_label_new ("No other windows open");
        g_object_set (none, "margin", 4, NULL);
        gtk_box_pack_start (GTK_BOX (box), none, FALSE, FALSE, 0);
    }
    g_hash_table_unref (seen);
    gtk_box_pack_start (GTK_BOX (box), gtk_separator_new (GTK_ORIENTATION_HORIZONTAL), FALSE, FALSE, 4);
    GtkWidget *entry = gtk_entry_new ();
    gtk_entry_set_placeholder_text (GTK_ENTRY (entry), "Window class, e.g. Alacritty");
    g_object_set_data (G_OBJECT (entry), "popover", pop);
    g_signal_connect (entry, "activate", G_CALLBACK (add_entry_activated), w);
    gtk_box_pack_start (GTK_BOX (box), entry, FALSE, FALSE, 0);
    gtk_widget_show_all (box);
    gtk_container_add (GTK_CONTAINER (pop), box);
}

static void
add_button_toggled (GtkToggleButton *add, Win *w)
{
    if (gtk_toggle_button_get_active (add))
        fill_add_popover (w, GTK_WIDGET (gtk_menu_button_get_popover (GTK_MENU_BUTTON (add))));
}

static void
build_apps (Win *w)
{
    GtkWidget *add = gtk_menu_button_new ();
    gtk_button_set_label (GTK_BUTTON (add), "Add App");
    gtk_widget_set_halign (add, GTK_ALIGN_END);
    gtk_button_set_relief (GTK_BUTTON (add), GTK_RELIEF_NONE);
    gtk_menu_button_set_popover (GTK_MENU_BUTTON (add), gtk_popover_new (add));
    g_signal_connect (add, "toggled", G_CALLBACK (add_button_toggled), w);
    GtkWidget *head = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_box_pack_start (GTK_BOX (head), heading ("Apps"), TRUE, TRUE, 0);
    gtk_box_pack_end (GTK_BOX (head), add, FALSE, FALSE, 0);
    gtk_box_pack_start (GTK_BOX (w->content), head, FALSE, FALSE, 0);

    w->apps_list = card ();
    GtkWidget *empty = gtk_label_new ("Own transparency, shadow and blur for an app");
    gtk_style_context_add_class (gtk_widget_get_style_context (empty), "hint");
    g_object_set (empty, "margin", 14, NULL);
    gtk_widget_show (empty);
    gtk_list_box_set_placeholder (GTK_LIST_BOX (w->apps_list), empty);
    gtk_box_pack_start (GTK_BOX (w->content), w->apps_list, FALSE, FALSE, 0);
    for (guint i = 0; i < w->settings->apps->len; i++)
        add_app_row (w, g_ptr_array_index (w->settings->apps, i));
}

/* ---- the window ---- */

static void
win_destroyed (GtkWidget *window, Win *w)
{
    if (w->apply_timer != 0) {
        /* Don't lose a change made just before closing (no UI left to
         * show an error in). */
        g_source_remove (w->apply_timer);
        GError *error = NULL;
        if (!settings_save (w->settings, &error) || !write_config (w->settings, &error)
            || (running_pid () > 0 && !start_or_reload (w->settings, &error))) {
            g_warning ("%s", error->message);
            g_error_free (error);
        }
    }
    if (w->status_timer != 0)
        g_source_remove (w->status_timer);
    g_ptr_array_unref (w->shadow_rows);
    g_ptr_array_unref (w->blur_rows);
    g_ptr_array_unref (w->fade_rows);
    g_object_unref (w->wnck);
    settings_free (w->settings);
    g_free (w);
}

static void
error_response (GtkInfoBar *bar, gint response, Win *w)
{
    gtk_widget_hide (GTK_WIDGET (bar));
}

static GtkWidget *
settings_window_new (GtkApplication *app)
{
    Win *w = g_new0 (Win, 1);
    w->settings = settings_load ();
    w->wnck = wnck_handle_new (WNCK_CLIENT_TYPE_PAGER);
    w->loading = TRUE;
    w->shadow_rows = g_ptr_array_new ();
    w->blur_rows = g_ptr_array_new ();
    w->fade_rows = g_ptr_array_new ();

    w->window = gtk_application_window_new (app);
    gtk_window_set_title (GTK_WINDOW (w->window), "Compositor");
    gtk_window_set_default_size (GTK_WINDOW (w->window), 560, 720);
    gtk_window_set_icon_name (GTK_WINDOW (w->window), "preferences-desktop-effects");
    gtk_style_context_add_class (gtk_widget_get_style_context (w->window), "koi-compositor");
    g_signal_connect (w->window, "destroy", G_CALLBACK (win_destroyed), w);

    GtkWidget *outer = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
    w->error_bar = gtk_info_bar_new ();
    gtk_info_bar_set_message_type (GTK_INFO_BAR (w->error_bar), GTK_MESSAGE_ERROR);
    gtk_info_bar_set_show_close_button (GTK_INFO_BAR (w->error_bar), TRUE);
    w->error_label = gtk_label_new ("");
    gtk_label_set_line_wrap (GTK_LABEL (w->error_label), TRUE);
    gtk_label_set_xalign (GTK_LABEL (w->error_label), 0);
    gtk_label_set_selectable (GTK_LABEL (w->error_label), TRUE);
    gtk_container_add (GTK_CONTAINER (gtk_info_bar_get_content_area (GTK_INFO_BAR (w->error_bar))),
                       w->error_label);
    g_signal_connect (w->error_bar, "response", G_CALLBACK (error_response), w);
    gtk_widget_set_no_show_all (w->error_bar, TRUE);
    gtk_widget_show (w->error_label);
    gtk_box_pack_start (GTK_BOX (outer), w->error_bar, FALSE, FALSE, 0);

    GtkWidget *scroll = gtk_scrolled_window_new (NULL, NULL);
    gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    w->content = gtk_box_new (GTK_ORIENTATION_VERTICAL, 10);
    g_object_set (w->content, "margin", 18, "margin-top", 12, NULL);
    gtk_container_add (GTK_CONTAINER (scroll), w->content);
    gtk_box_pack_start (GTK_BOX (outer), scroll, TRUE, TRUE, 0);
    gtk_container_add (GTK_CONTAINER (w->window), outer);

    build_master (w);
    build_shadows (w);
    build_blur (w);
    build_transparency (w);
    build_fading (w);
    build_apps (w);
    build_advanced (w);

    gtk_switch_set_active (GTK_SWITCH (w->master), is_enabled () || running_pid () > 0);
    g_signal_connect (w->master, "notify::active", G_CALLBACK (toggle_master), w);
    gtk_widget_show_all (outer);
    update_sensitive (w);
    update_status (w);
    w->loading = FALSE;
    w->status_timer = g_timeout_add_seconds (2, status_tick, w);
    return w->window;
}

static void
startup (GApplication *app, gpointer unused)
{
    GtkCssProvider *css = gtk_css_provider_new ();
    GError *error = NULL;
    if (!gtk_css_provider_load_from_data (css, CSS, -1, &error)) {
        g_warning ("window css: %s", error->message);
        g_error_free (error);
    }
    gtk_style_context_add_provider_for_screen (gdk_screen_get_default (), GTK_STYLE_PROVIDER (css),
                                               GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref (css);
}

static void
activate (GApplication *app, gpointer unused)
{
    GtkWindow *win = gtk_application_get_active_window (GTK_APPLICATION (app));
    if (win == NULL)
        win = GTK_WINDOW (settings_window_new (GTK_APPLICATION (app)));
    gtk_window_present (win);
}

int
run_window (int argc, char **argv)
{
    GtkApplication *app = gtk_application_new ("org.koi.Compositor", G_APPLICATION_DEFAULT_FLAGS);
    g_signal_connect (app, "startup", G_CALLBACK (startup), NULL);
    g_signal_connect (app, "activate", G_CALLBACK (activate), NULL);
    int status = g_application_run (G_APPLICATION (app), argc, argv);
    g_object_unref (app);
    return status;
}
