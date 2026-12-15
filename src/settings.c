/* The user's choices, in ~/.config/koi-compositor/settings.ini:
 *
 *   [general]  backend = glx | xrender, vsync
 *   [shadows]  enabled, radius, opacity (%), offset-x, offset-y, menus
 *   [blur]     enabled, strength (1-10), panel, menus, notifications, windows,
 *              koi (the launcher and other Koi popups that ask for it)
 *   [opacity]  inactive (%), dim (%), menus (%)
 *   [fading]   enabled, speed = fast | normal | slow
 *   [app <class>]  opacity (%), shadow, blur: one group per app
 *
 * Missing keys take the defaults below, so a hand-edited file with only
 * a few keys works. Whether picom runs at all isn't here: it's the
 * autostart entry (see picom.c). */
#include <glib/gstdio.h>
#include "koi-compositor.h"

AppRule *
app_rule_new (const gchar *window_class)
{
    AppRule *rule = g_new0 (AppRule, 1);
    rule->window_class = g_strdup (window_class);
    rule->opacity = 100;
    rule->shadow = TRUE;
    rule->blur = TRUE;
    return rule;
}

void
app_rule_free (AppRule *rule)
{
    g_free (rule->window_class);
    g_free (rule);
}

gchar *
settings_dir (void)
{
    return g_build_filename (g_get_user_config_dir (), "koi-compositor", NULL);
}

gchar *
settings_path (void)
{
    return g_build_filename (g_get_user_config_dir (), "koi-compositor", "settings.ini", NULL);
}

/* ---- reading ---- */

static gboolean
get_bool (GKeyFile *f, const gchar *group, const gchar *key, gboolean fallback)
{
    GError *error = NULL;
    if (!g_key_file_has_key (f, group, key, NULL))
        return fallback;
    gboolean v = g_key_file_get_boolean (f, group, key, &error);
    if (error != NULL) {
        g_error_free (error);
        return fallback;
    }
    return v;
}

static gint
get_int (GKeyFile *f, const gchar *group, const gchar *key, gint fallback, gint min, gint max)
{
    GError *error = NULL;
    if (!g_key_file_has_key (f, group, key, NULL))
        return fallback;
    gint v = g_key_file_get_integer (f, group, key, &error);
    if (error != NULL) {
        g_error_free (error);
        return fallback;
    }
    return CLAMP (v, min, max);
}

/* Replaces *value with the key's value if it's one of `choices`. */
static void
get_choice (GKeyFile *f, const gchar *group, const gchar *key, gchar **value,
            const gchar *const *choices)
{
    gchar *v = g_key_file_get_string (f, group, key, NULL);
    if (v == NULL)
        return;
    g_strstrip (v);
    if (g_strv_contains (choices, v)) {
        g_free (*value);
        *value = v;
    } else {
        g_free (v);
    }
}

Settings *
settings_load (void)
{
    Settings *s = g_new0 (Settings, 1);
    s->backend = g_strdup ("glx");
    s->vsync = TRUE;
    s->shadows = TRUE;
    s->shadow_radius = 20;
    s->shadow_opacity = 55;
    s->shadow_offset_x = 0;
    s->shadow_offset_y = 6;
    s->menu_shadows = TRUE;
    s->blur = TRUE;
    s->blur_strength = 5;
    s->blur_panel = TRUE;
    s->blur_menus = TRUE;
    s->blur_notifications = TRUE;
    s->blur_windows = TRUE;
    s->blur_koi = TRUE;
    s->inactive_opacity = 100;
    s->inactive_dim = 0;
    s->menu_opacity = 100;
    s->fading = TRUE;
    s->fade_speed = g_strdup ("normal");
    s->apps = g_ptr_array_new_with_free_func ((GDestroyNotify) app_rule_free);

    GKeyFile *f = g_key_file_new ();
    gchar *path = settings_path ();
    gboolean loaded = g_key_file_load_from_file (f, path, G_KEY_FILE_NONE, NULL);
    g_free (path);
    if (!loaded) {   /* no file yet: defaults */
        g_key_file_free (f);
        return s;
    }

    static const gchar *const backends[] = { "glx", "xrender", NULL };
    static const gchar *const speeds[] = { "fast", "normal", "slow", NULL };
    get_choice (f, "general", "backend", &s->backend, backends);
    s->vsync = get_bool (f, "general", "vsync", s->vsync);

    s->shadows = get_bool (f, "shadows", "enabled", s->shadows);
    s->shadow_radius = get_int (f, "shadows", "radius", s->shadow_radius, 0, 60);
    s->shadow_opacity = get_int (f, "shadows", "opacity", s->shadow_opacity, 0, 100);
    s->shadow_offset_x = get_int (f, "shadows", "offset-x", s->shadow_offset_x, -40, 40);
    s->shadow_offset_y = get_int (f, "shadows", "offset-y", s->shadow_offset_y, -40, 40);
    s->menu_shadows = get_bool (f, "shadows", "menus", s->menu_shadows);

    s->blur = get_bool (f, "blur", "enabled", s->blur);
    s->blur_strength = get_int (f, "blur", "strength", s->blur_strength, 1, 10);
    s->blur_panel = get_bool (f, "blur", "panel", s->blur_panel);
    s->blur_menus = get_bool (f, "blur", "menus", s->blur_menus);
    s->blur_notifications = get_bool (f, "blur", "notifications", s->blur_notifications);
    s->blur_windows = get_bool (f, "blur", "windows", s->blur_windows);
    s->blur_koi = get_bool (f, "blur", "koi", s->blur_koi);

    s->inactive_opacity = get_int (f, "opacity", "inactive", s->inactive_opacity, 10, 100);
    s->inactive_dim = get_int (f, "opacity", "dim", s->inactive_dim, 0, 80);
    s->menu_opacity = get_int (f, "opacity", "menus", s->menu_opacity, 10, 100);

    s->fading = get_bool (f, "fading", "enabled", s->fading);
    get_choice (f, "fading", "speed", &s->fade_speed, speeds);

    gchar **groups = g_key_file_get_groups (f, NULL);
    for (gchar **g = groups; *g != NULL; g++) {
        if (!g_str_has_prefix (*g, "app "))
            continue;
        gchar *name = g_strstrip (g_strdup (*g + 4));
        if (*name != '\0') {
            AppRule *rule = app_rule_new (name);
            rule->opacity = get_int (f, *g, "opacity", 100, 10, 100);
            rule->shadow = get_bool (f, *g, "shadow", TRUE);
            rule->blur = get_bool (f, *g, "blur", TRUE);
            g_ptr_array_add (s->apps, rule);
        }
        g_free (name);
    }
    g_strfreev (groups);
    g_key_file_free (f);
    return s;
}

void
settings_free (Settings *s)
{
    g_free (s->backend);
    g_free (s->fade_speed);
    g_ptr_array_unref (s->apps);
    g_free (s);
}

gboolean
settings_save (Settings *s, GError **error)
{
    GKeyFile *f = g_key_file_new ();
    g_key_file_set_comment (f, NULL, NULL,
        " koi-compositor settings. Edit here or with koi-compositor's window;\n"
        " run `koi-compositor apply` after editing by hand.", NULL);
    g_key_file_set_string (f, "general", "backend", s->backend);
    g_key_file_set_boolean (f, "general", "vsync", s->vsync);

    g_key_file_set_boolean (f, "shadows", "enabled", s->shadows);
    g_key_file_set_integer (f, "shadows", "radius", s->shadow_radius);
    g_key_file_set_integer (f, "shadows", "opacity", s->shadow_opacity);
    g_key_file_set_integer (f, "shadows", "offset-x", s->shadow_offset_x);
    g_key_file_set_integer (f, "shadows", "offset-y", s->shadow_offset_y);
    g_key_file_set_boolean (f, "shadows", "menus", s->menu_shadows);

    g_key_file_set_boolean (f, "blur", "enabled", s->blur);
    g_key_file_set_integer (f, "blur", "strength", s->blur_strength);
    g_key_file_set_boolean (f, "blur", "panel", s->blur_panel);
    g_key_file_set_boolean (f, "blur", "menus", s->blur_menus);
    g_key_file_set_boolean (f, "blur", "notifications", s->blur_notifications);
    g_key_file_set_boolean (f, "blur", "windows", s->blur_windows);
    g_key_file_set_boolean (f, "blur", "koi", s->blur_koi);

    g_key_file_set_integer (f, "opacity", "inactive", s->inactive_opacity);
    g_key_file_set_integer (f, "opacity", "dim", s->inactive_dim);
    g_key_file_set_integer (f, "opacity", "menus", s->menu_opacity);

    g_key_file_set_boolean (f, "fading", "enabled", s->fading);
    g_key_file_set_string (f, "fading", "speed", s->fade_speed);

    for (guint i = 0; i < s->apps->len; i++) {
        AppRule *rule = g_ptr_array_index (s->apps, i);
        gchar *group = g_strconcat ("app ", rule->window_class, NULL);
        g_key_file_set_integer (f, group, "opacity", rule->opacity);
        g_key_file_set_boolean (f, group, "shadow", rule->shadow);
        g_key_file_set_boolean (f, group, "blur", rule->blur);
        g_free (group);
    }

    gchar *dir = settings_dir ();
    gchar *path = settings_path ();
    g_mkdir_with_parents (dir, 0755);
    gboolean ok = g_key_file_save_to_file (f, path, error);
    g_free (dir);
    g_free (path);
    g_key_file_free (f);
    return ok;
}

AppRule *
settings_find_app (Settings *s, const gchar *window_class)
{
    for (guint i = 0; i < s->apps->len; i++) {
        AppRule *rule = g_ptr_array_index (s->apps, i);
        if (g_strcmp0 (rule->window_class, window_class) == 0)
            return rule;
    }
    return NULL;
}

void
settings_remove_app (Settings *s, AppRule *rule)
{
    g_ptr_array_remove (s->apps, rule);
}
