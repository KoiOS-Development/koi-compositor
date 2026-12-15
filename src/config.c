/* Settings → picom.conf (picom 12, window rules).
 *
 * The user only picks effects; which windows get them is decided here, so
 * every toolkit looks right:
 *
 *  - GTK windows with client-side decorations (_GTK_FRAME_EXTENTS) draw
 *    their own shadow in a transparent margin: no picom shadow (it would
 *    sit around the margin) and no blur (it would fill the margin).
 *  - Firefox draws its own shadows on its translucent (ARGB) popups.
 *  - Menus, tooltips and notifications are found by window type, which
 *    GTK, Qt, Electron and Xfce all set; translucent ones (Kvantum, Nami)
 *    get the blur behind them.
 *  - Panels and docks: blur only, a shadow would fall on the windows.
 *  - The desktop, drag icons and fullscreen windows: no effects, and a
 *    fullscreen window (game, video) unredirects for speed.
 *  - Corners: a window theme that ships a picom-rules.conf (Nami) gives
 *    its own rules: windows, menus, tooltips and notifications rounded
 *    antialiased to its radii (Nami then draws its xfwm4 frames uncut).
 *    Otherwise only windows that ask the window manager for no frame
 *    (_MOTIF_WM_HINTS decorations = 0: Zen and Firefox with their own
 *    title bar, Electron and Tauri apps) are rounded, with the GTK
 *    theme's window radius (`decoration`), unless maximized.
 *  - Koi windows that want to look frosted (koi-launcher) set
 *    _KOI_EFFECTS = 1 and _KOI_CORNER_RADIUS = their frame's radius:
 *    blur and shadow, rounded to match. The radius comes from the window
 *    (so from the theme); picom can't copy a property into an option, so
 *    there's one rule per radius.
 *
 * Rules apply in order and the last match wins, so the specific cases
 * come after the general ones, and the user's app rules come last. */
#include <string.h>
#include <glib/gstdio.h>
#include <gtk/gtk.h>
#include "koi-compositor.h"

#define NORMAL "(window_type = 'normal' || window_type = 'dialog' || window_type = 'utility' || window_type = 'toolbar' || window_type = 'splash')"
#define MENUS "(window_type = 'popup_menu' || window_type = 'dropdown_menu' || window_type = 'menu' || window_type = 'combo')"
#define NOTIFICATIONS "(window_type = 'notification' || class_g = 'Xfce4-notifyd')"
/* Largest _KOI_CORNER_RADIUS with a rule. */
#define MAX_KOI_RADIUS 32

#define B(v) ((v) ? "true" : "false")

const gchar *const RULE_PROPERTIES[] = {
    "_MOTIF_WM_HINTS", "_GTK_FRAME_EXTENTS", "_NET_WM_STATE", "_KOI_EFFECTS", "_KOI_CORNER_RADIUS", NULL
};

gchar *
pid_path (void)
{
    return g_build_filename (g_get_user_runtime_dir (), "koi-compositor.pid", NULL);
}

gchar *
config_path (void)
{
    return g_build_filename (g_get_user_config_dir (), "koi-compositor", "picom.conf", NULL);
}

gchar *
log_path (void)
{
    return g_build_filename (g_get_user_cache_dir (), "koi-compositor", "picom.log", NULL);
}

/* 0.3 → "0.30" whatever the locale (picom wants a dot). Returns one of
 * a few static buffers, so several can be used in one printf. */
static const gchar *
num (gdouble v)
{
    static gchar bufs[4][G_ASCII_DTOSTR_BUF_SIZE];
    static gint next = 0;
    gchar *buf = bufs[next];
    next = (next + 1) % 4;
    return g_ascii_formatd (buf, G_ASCII_DTOSTR_BUF_SIZE, "%.2f", v);
}

/* Appends s as a double-quoted picom string. */
static void
append_quoted (GString *b, const gchar *s)
{
    g_string_append_c (b, '"');
    for (const gchar *p = s; *p != '\0'; p++) {
        if (*p == '\\' || *p == '"')
            g_string_append_c (b, '\\');
        g_string_append_c (b, *p);
    }
    g_string_append_c (b, '"');
}

static void
rule (GString *b, const gchar *match, const gchar *options)
{
    g_string_append (b, "  { match = ");
    append_quoted (b, match);
    g_string_append_printf (b, ";\n    %s },\n", options);
}

/* rule() with printf-style options. */
G_GNUC_PRINTF (3, 4) static void
rulef (GString *b, const gchar *match, const gchar *format, ...)
{
    va_list args;
    va_start (args, format);
    gchar *options = g_strdup_vprintf (format, args);
    va_end (args);
    rule (b, match, options);
    g_free (options);
}

/* A condition matching an X window class (instance or class). */
static gchar *
class_match (const gchar *window_class)
{
    GString *c = g_string_new (NULL);
    for (const gchar *p = window_class; *p != '\0'; p++) {
        if (*p == '\'')
            g_string_append_c (c, '\\');
        g_string_append_c (c, *p);
    }
    gchar *m = g_strdup_printf ("class_g = '%s' || class_i = '%s'", c->str, c->str);
    g_string_free (c, TRUE);
    return m;
}

/* The theme the user picked: xfconf first, so a theme just chosen counts
 * before xfsettingsd has announced it; else GTK's. NULL if neither. */
static gchar *
gtk_theme_name (void)
{
    const gchar *argv[] = { "xfconf-query", "-c", "xsettings", "-p", "/Net/ThemeName", NULL };
    gchar *out = NULL;
    gint status = 0;
    if (g_spawn_sync (NULL, (gchar **) argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDERR_TO_DEV_NULL,
                      NULL, NULL, &out, NULL, &status, NULL)
        && g_spawn_check_wait_status (status, NULL) && g_strstrip (out)[0] != '\0')
        return out;
    g_free (out);
    gchar *name = NULL;
    g_object_get (gtk_settings_get_default (), "gtk-theme-name", &name, NULL);
    return name;
}

/* The theme's window corner radius: that of a client-side-decorated
 * window's `decoration`, the corners GTK draws itself. 0 without a
 * display (then nothing is rounded). */
static gint
theme_radius (void)
{
    /* Only styles are read: no accessibility bus (and its warning). */
    g_setenv ("NO_AT_BRIDGE", "1", FALSE);
    if (!gtk_init_check (NULL, NULL))
        return 0;
    gchar *name = gtk_theme_name ();
    if (name != NULL)
        g_object_set (gtk_settings_get_default (), "gtk-theme-name", name, NULL);
    g_free (name);

    GtkWidgetPath *path = gtk_widget_path_new ();
    gtk_widget_path_append_type (path, GTK_TYPE_WINDOW);
    gtk_widget_path_iter_set_object_name (path, 0, "window");
    gtk_widget_path_iter_add_class (path, 0, "csd");
    gtk_widget_path_iter_add_class (path, 0, "background");
    gtk_widget_path_append_type (path, G_TYPE_NONE);
    gtk_widget_path_iter_set_object_name (path, 1, "decoration");
    GtkStyleContext *ctx = gtk_style_context_new ();
    gtk_style_context_set_path (ctx, path);
    gint radius = 0;
    gtk_style_context_get (ctx, GTK_STATE_FLAG_NORMAL, GTK_STYLE_PROPERTY_BORDER_RADIUS, &radius, NULL);
    g_object_unref (ctx);
    gtk_widget_path_unref (path);
    return CLAMP (radius, 0, MAX_KOI_RADIUS);
}

/* The window frames' theme (xfwm4) picom-rules.conf: corner rules the
 * theme writes for its own radii (Nami does), or NULL. */
static gchar *
theme_picom_rules (void)
{
    const gchar *argv[] = { "xfconf-query", "-c", "xfwm4", "-p", "/general/theme", NULL };
    gchar *name = NULL;
    gint status = 0;
    if (!g_spawn_sync (NULL, (gchar **) argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDERR_TO_DEV_NULL,
                       NULL, NULL, &name, NULL, &status, NULL)
        || !g_spawn_check_wait_status (status, NULL) || g_strstrip (name)[0] == '\0'
        || strchr (name, '/') != NULL) {
        g_free (name);
        return NULL;
    }
    GPtrArray *dirs = g_ptr_array_new_with_free_func (g_free);
    g_ptr_array_add (dirs, g_build_filename (g_get_user_data_dir (), "themes", NULL));
    g_ptr_array_add (dirs, g_build_filename (g_get_home_dir (), ".themes", NULL));
    for (const gchar *const *d = g_get_system_data_dirs (); *d != NULL; d++)
        g_ptr_array_add (dirs, g_build_filename (*d, "themes", NULL));
    gchar *rules = NULL;
    for (guint i = 0; i < dirs->len && rules == NULL; i++) {
        gchar *path = g_build_filename (g_ptr_array_index (dirs, i), name, "picom-rules.conf", NULL);
        if (!g_file_get_contents (path, &rules, NULL, NULL))
            rules = NULL;
        g_free (path);
    }
    g_ptr_array_unref (dirs);
    g_free (name);
    return rules;
}

gchar *
build_config (Settings *s)
{
    GString *b = g_string_new (NULL);
    gchar *settings = settings_path ();
    gchar *pid = pid_path ();
    gchar *log = log_path ();

    g_string_append_printf (b, "# Written by koi-compositor from %s.\n", settings);
    g_string_append (b, "# Don't edit: it's rewritten on every change. Use the Compositor\n");
    g_string_append (b, "# settings window or that file, then `koi-compositor apply`.\n\n");

    g_string_append (b, "backend = ");
    append_quoted (b, s->backend);
    g_string_append (b, ";\n");
    g_string_append_printf (b, "vsync = %s;\n", B (s->vsync));
    g_string_append (b, "use-damage = true;\n");
    g_string_append (b, "detect-client-opacity = true;\n");
    g_string_append (b, "detect-transient = true;\n");
    g_string_append (b, "detect-client-leader = true;\n");
    g_string_append (b, "detect-rounded-corners = true;\n");
    g_string_append (b, "unredir-if-possible = true;\n");
    g_string_append (b, "write-pid-path = ");
    append_quoted (b, pid);
    g_string_append (b, ";\nlog-file = ");
    append_quoted (b, log);
    g_string_append (b, ";\n\n");

    g_string_append_printf (b, "shadow = %s;\n", B (s->shadows));
    g_string_append_printf (b, "shadow-radius = %d;\n", s->shadow_radius);
    g_string_append_printf (b, "shadow-opacity = %s;\n", num (s->shadow_opacity / 100.0));
    /* picom's offset is the shadow's corner relative to the window: a
     * shadow as wide as the blur, moved by the user's offset. */
    g_string_append_printf (b, "shadow-offset-x = %d;\n", s->shadow_offset_x - s->shadow_radius);
    g_string_append_printf (b, "shadow-offset-y = %d;\n", s->shadow_offset_y - s->shadow_radius);
    g_string_append (b, "shadow-color = \"#000000\";\n\n");

    if (g_strcmp0 (s->backend, "glx") == 0) {
        g_string_append (b, "blur-method = \"dual_kawase\";\n");
        g_string_append_printf (b, "blur-strength = %d;\n", s->blur_strength);
    } else {
        /* The xrender backend has no dual_kawase. */
        g_string_append (b, "blur-method = \"gaussian\";\n");
        g_string_append_printf (b, "blur-size = %d;\n", s->blur_strength * 4 + 1);
        g_string_append_printf (b, "blur-deviation = %s;\n", num (s->blur_strength * 1.5));
    }
    g_string_append (b, "blur-background = false;\n");
    g_string_append (b, "blur-background-fixed = true;\n\n");

    g_string_append_printf (b, "fading = %s;\n", B (s->fading));
    gdouble step = g_strcmp0 (s->fade_speed, "fast") == 0 ? 0.12
                 : g_strcmp0 (s->fade_speed, "slow") == 0 ? 0.03 : 0.06;
    g_string_append_printf (b, "fade-in-step = %s;\n", num (step));
    g_string_append_printf (b, "fade-out-step = %s;\n", num (step));
    g_string_append (b, "fade-delta = 8;\n");
    g_string_append (b, "corner-radius = 0;\n\n");

    g_string_append (b, "rules = (\n");
    rulef (b, NORMAL, "shadow = %s; blur-background = %s;",
           B (s->shadows), B (s->blur && s->blur_windows));
    if (s->inactive_opacity < 100 || s->inactive_dim > 0) {
        GString *opts = g_string_new (NULL);
        if (s->inactive_opacity < 100)
            g_string_append_printf (opts, "opacity = %s; ", num (s->inactive_opacity / 100.0));
        if (s->inactive_dim > 0)
            g_string_append_printf (opts, "dim = %s;", num (s->inactive_dim / 100.0));
        rule (b, NORMAL " && !focused && !group_focused && !fullscreen", g_strstrip (opts->str));
        g_string_free (opts, TRUE);
    }
    GString *menu = g_string_new (NULL);
    g_string_append_printf (menu, "shadow = %s; blur-background = %s;",
                            B (s->shadows && s->menu_shadows), B (s->blur && s->blur_menus));
    if (s->menu_opacity < 100)
        g_string_append_printf (menu, " opacity = %s;", num (s->menu_opacity / 100.0));
    rule (b, MENUS, menu->str);
    g_string_free (menu, TRUE);
    rulef (b, "window_type = 'tooltip'", "shadow = %s; blur-background = %s; full-shadow = false;",
           B (s->shadows && s->menu_shadows), B (s->blur && s->blur_menus));
    rulef (b, NOTIFICATIONS, "shadow = %s; blur-background = %s;",
           B (s->shadows), B (s->blur && s->blur_notifications));
    rulef (b, "window_type = 'dock'", "shadow = false; blur-background = %s;",
           B (s->blur && s->blur_panel));
    rule (b, "window_type = 'desktop'", "shadow = false; blur-background = false; fade = false;");
    rule (b, "window_type = 'dnd'", "shadow = false; blur-background = false;");
    gchar *theme_rules = theme_picom_rules ();
    if (theme_rules != NULL && theme_rules[0] != '\0') {
        g_string_append (b, "  # the window theme's corners (its picom-rules.conf)\n");
        g_string_append (b, theme_rules);
        if (!g_str_has_suffix (theme_rules, "\n"))
            g_string_append_c (b, '\n');
    } else {
        gint radius = theme_radius ();
        if (radius > 0)
            rulef (b, NORMAL " && _MOTIF_WM_HINTS@[2] = 0 && !_GTK_FRAME_EXTENTS@"
                   " && !(_NET_WM_STATE@[*] *= \"MAXIMIZED\") && !fullscreen",
                   "corner-radius = %d;", radius);
    }
    g_free (theme_rules);
    rule (b, "_GTK_FRAME_EXTENTS@", "shadow = false; blur-background = false;");
    rule (b, "class_g = 'firefox' && argb", "shadow = false;");
    rulef (b, "_KOI_EFFECTS@ = 1", "shadow = %s; blur-background = %s; full-shadow = false;",
           B (s->shadows), B (s->blur && s->blur_koi));
    for (gint r = 1; r <= MAX_KOI_RADIUS; r++)
        g_string_append_printf (b, "  { match = \"_KOI_CORNER_RADIUS@ = %d\"; corner-radius = %d; },\n", r, r);
    rule (b, "fullscreen", "shadow = false; blur-background = false; opacity = 1; dim = 0;");

    for (guint i = 0; i < s->apps->len; i++) {
        AppRule *app = g_ptr_array_index (s->apps, i);
        GString *opts = g_string_new (NULL);
        g_string_append_printf (opts, "shadow = %s; blur-background = %s;",
                                B (s->shadows && app->shadow), B (s->blur && app->blur));
        if (app->opacity < 100)
            g_string_append_printf (opts, " opacity = %s;", num (app->opacity / 100.0));
        gchar *cls = class_match (app->window_class);
        gchar *match = g_strdup_printf ("(%s) && !fullscreen", cls);
        rule (b, match, opts->str);
        g_free (match);
        g_free (cls);
        g_string_free (opts, TRUE);
    }
    g_string_append (b, ");\n");

    g_free (settings);
    g_free (pid);
    g_free (log);
    return g_string_free (b, FALSE);
}

/* Writes picom.conf; *changed (if given): its text differs from before. */
gboolean
write_config_changed (Settings *s, gboolean *changed, GError **error)
{
    gchar *dir = settings_dir ();
    gchar *log = log_path ();
    gchar *log_dir = g_path_get_dirname (log);
    gchar *path = config_path ();
    gchar *text = build_config (s);
    gchar *old = NULL;
    gboolean same = g_file_get_contents (path, &old, NULL, NULL) && strcmp (old, text) == 0;
    g_free (old);
    if (changed != NULL)
        *changed = !same;
    g_mkdir_with_parents (dir, 0755);
    g_mkdir_with_parents (log_dir, 0755);
    gboolean ok = same || g_file_set_contents (path, text, -1, error);
    g_free (text);
    g_free (path);
    g_free (log_dir);
    g_free (log);
    g_free (dir);
    return ok;
}

gboolean
write_config (Settings *s, GError **error)
{
    return write_config_changed (s, NULL, error);
}
